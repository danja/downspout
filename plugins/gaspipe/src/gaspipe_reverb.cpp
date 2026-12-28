#include "gaspipe_reverb.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::gaspipe {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr float kSpeedOfSound = 343.0f;
constexpr float kMaxSize = 666.0f;
constexpr float kMaxPreSeconds = 0.25f;
// Line lengths as a fraction of the room length: irregular, so their echoes do not line up.
constexpr std::array<float, 8> kRatios {{1.0f, 0.9127f, 0.8311f, 0.7573f, 0.6871f, 0.6217f, 0.5591f, 0.5023f}};
constexpr std::array<std::array<float, 4>, 2> kDiffuserMs {{{{4.77f, 7.31f, 11.93f, 17.23f}}, {{5.09f, 6.89f, 12.71f, 16.27f}}}};

inline float readLinear(const std::vector<float>& b, const int write, const float delay) noexcept
{
    const int size = static_cast<int>(b.size());
    const int whole = static_cast<int>(delay);
    const float frac = delay - static_cast<float>(whole);
    int a = write - whole;
    if (a < 0) a += size;
    int c = a - 1;
    if (c < 0) c += size;
    return b[static_cast<std::size_t>(a)] + frac * (b[static_cast<std::size_t>(c)] - b[static_cast<std::size_t>(a)]);
}

inline float flush(const float v) noexcept { return std::fabs(v) < 1.0e-20f ? 0.0f : v; }

}  // namespace

void Reverb::prepare(const double sampleRate)
{
    sampleRate_ = sampleRate;
    const float sr = static_cast<float>(sampleRate);
    for (std::size_t i = 0; i < lines_.size(); ++i)
        lines_[i].buffer.assign(static_cast<std::size_t>(kMaxSize / kSpeedOfSound * kRatios[i] * sr) + 128u, 0.0f);
    for (std::size_t c = 0; c < 2; ++c) {
        for (std::size_t d = 0; d < kDiffusers; ++d)
            diffusers_[c][d].buffer.assign(static_cast<std::size_t>(std::max(2.0f, kDiffuserMs[c][d] * 0.001f * sr)), 0.0f);
        pre_[c].assign(static_cast<std::size_t>(kMaxPreSeconds * sr) + 8u, 0.0f);
    }
    lowCoef_ = 1.0f - std::exp(static_cast<float>(-2.0 * kPi * 250.0 / sampleRate));
    highCoef_ = 1.0f - std::exp(static_cast<float>(-2.0 * kPi * std::min(4000.0, sampleRate * 0.4) / sampleRate));
    glide_ = 1.0f - std::exp(-1.0f / (0.25f * sr));
    reset();
}

void Reverb::reset() noexcept
{
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        Line& l = lines_[i];
        std::fill(l.buffer.begin(), l.buffer.end(), 0.0f);
        l.write = 0;
        l.low = l.high = 0.0f;
        l.phase = static_cast<float>(i) / 8.0f;
    }
    for (auto& side : diffusers_)
        for (auto& d : side) {
            std::fill(d.buffer.begin(), d.buffer.end(), 0.0f);
            d.write = 0;
        }
    for (auto& p : pre_) std::fill(p.begin(), p.end(), 0.0f);
    preWrite_ = 0;
    primed_ = false;
}

void Reverb::configure(const ReverbSettings& s) noexcept
{
    const float sr = static_cast<float>(sampleRate_);
    const float decay = std::max(s.decaySeconds, 0.05f);
    // Bass 0.5 and Treble 1 decay like the mids. Extending the lows stays below unity gain by the final clamp.
    const float bassRatio = 0.1f * std::pow(20.0f, std::clamp(s.bass, 0.0f, 1.0f) * 1.0f);
    const float trebleRatio = 0.04f * std::pow(25.0f, std::clamp(s.treble, 0.0f, 1.0f));
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        Line& l = lines_[i];
        const float seconds = std::clamp(s.sizeMetres, 2.6f, kMaxSize) / kSpeedOfSound * kRatios[i];
        l.target = std::clamp(seconds * sr, 40.0f, static_cast<float>(l.buffer.size()) - 48.0f);
        const auto loop = [&](const float t60) { return std::min(std::pow(10.0f, -3.0f * seconds / t60), 0.9999f); };
        l.gain = s.freeze ? 1.0f : loop(decay);
        l.bassGain = s.freeze ? 1.0f : loop(decay * bassRatio);
        l.trebleGain = s.freeze ? 1.0f : loop(decay * trebleRatio);
        l.phaseStep = (0.11f + 0.07f * static_cast<float>(i)) * (0.6f + 1.4f * s.spin) / sr;
        if (!primed_) l.delay = l.target;
    }
    modDepth_ = s.spin * s.spin * 0.0006f * sr;   // up to 0.6 ms
    modDepth_ = std::min(modDepth_, 40.0f);
    preTarget_ = std::clamp(s.preDelayMs * 0.001f, 0.0f, kMaxPreSeconds) * sr;
    if (!primed_) preDelay_ = preTarget_;
    spread_ = std::clamp(s.spread, 0.0f, 1.0f);
    inputTarget_ = s.freeze ? 0.0f : 1.0f;
    if (!primed_) inputGain_ = inputTarget_;
    primed_ = true;
}

void Reverb::process(const float inL, const float inR, float& outL, float& outR) noexcept
{
    inputGain_ += 0.002f * (inputTarget_ - inputGain_);
    preDelay_ += glide_ * (preTarget_ - preDelay_);
    std::array<float, 2> x {inL * inputGain_, inR * inputGain_};
    for (std::size_t c = 0; c < 2; ++c) {
        pre_[c][static_cast<std::size_t>(preWrite_)] = x[c];
        x[c] = readLinear(pre_[c], preWrite_, preDelay_);
        for (Diffuser& d : diffusers_[c]) {
            float& cell = d.buffer[static_cast<std::size_t>(d.write)];
            const float delayed = cell;
            const float v = flush(x[c] - 0.62f * delayed);
            cell = v;
            x[c] = delayed + 0.62f * v;
            if (++d.write >= static_cast<int>(d.buffer.size())) d.write = 0;
        }
    }
    if (++preWrite_ >= static_cast<int>(pre_[0].size())) preWrite_ = 0;

    std::array<float, kLines> y {};
    for (std::size_t i = 0; i < y.size(); ++i) {
        Line& l = lines_[i];
        l.delay += glide_ * (l.target - l.delay);
        l.phase += l.phaseStep;
        if (l.phase >= 1.0f) l.phase -= 1.0f;
        // A parabolic sine: cheap, and smooth enough for a slow delay sweep.
        const float p = l.phase * 2.0f - 1.0f;
        const float wave = 4.0f * p * (1.0f - std::fabs(p));
        const float raw = readLinear(l.buffer, l.write, std::max(l.delay - 1.0f + modDepth_ * wave, 2.0f));
        l.low = flush(l.low + lowCoef_ * (raw - l.low));
        l.high = flush(l.high + highCoef_ * (raw - l.high));
        y[i] = l.bassGain * l.low + l.gain * (l.high - l.low) + l.trebleGain * (raw - l.high);
    }
    const float wetL = 0.5f * (y[0] - y[2] + y[4] - y[6]);
    const float wetR = 0.5f * (y[1] - y[3] + y[5] - y[7]);
    const float mid = 0.5f * (wetL + wetR), side = 0.5f * (wetL - wetR) * spread_;
    outL = mid + side;
    outR = mid - side;

    for (int step = 1; step < kLines; step *= 2)
        for (int i = 0; i < kLines; i += 2 * step)
            for (int j = i; j < i + step; ++j) {
                const float a = y[static_cast<std::size_t>(j)], b = y[static_cast<std::size_t>(j + step)];
                y[static_cast<std::size_t>(j)] = a + b;
                y[static_cast<std::size_t>(j + step)] = a - b;
            }
    constexpr float kNorm = 0.35355339f;   // 1 / sqrt(8): orthonormal
    for (std::size_t i = 0; i < y.size(); ++i) {
        Line& l = lines_[i];
        if (++l.write >= static_cast<int>(l.buffer.size())) l.write = 0;
        l.buffer[static_cast<std::size_t>(l.write)] = flush(std::clamp(y[i] * kNorm + 0.5f * x[i & 1u], -8.0f, 8.0f));
    }
}

}  // namespace downspout::gaspipe
