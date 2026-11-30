#include "genie_effects.hpp"

#include "genie_dsp.hpp"

#include <algorithm>
#include <cmath>

namespace genie {

namespace {

constexpr double kModBaseMs = 8.0;
constexpr double kModMaxDepthMs = 10.0;
// Mutually prime-ish lengths in ms (Jot-style spread, 30-73 ms).
constexpr double kLineMs[EffectStage::kLines] = {29.7, 37.1, 41.1, 43.7, 53.3, 59.9, 67.7, 73.1};

float onePoleCoeff(double hz, double sr) { return static_cast<float>(std::exp(-2.0 * kPi * hz / sr)); }

} // namespace

void EffectStage::prepare(double sampleRate)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    modBuffer_.assign(static_cast<std::size_t>(std::ceil((kModBaseMs + kModMaxDepthMs) * 0.001 * sampleRate_)) + 4, 0.0f);
    for (int i = 0; i < kLines; ++i) {
        lineLength_[static_cast<std::size_t>(i)] =
            std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(kLineMs[i] * 0.001 * sampleRate_)));
        lines_[static_cast<std::size_t>(i)].assign(lineLength_[static_cast<std::size_t>(i)], 0.0f);
    }
    toneCoeff_ = onePoleCoeff(1000.0, sampleRate_);
    setParams(params_);
    reset();
}

void EffectStage::reset()
{
    toneState_ = 0.0f;
    std::fill(modBuffer_.begin(), modBuffer_.end(), 0.0f);
    modWrite_ = 0;
    modPhase_ = 0.0;
    for (std::size_t i = 0; i < kLines; ++i) {
        std::fill(lines_[i].begin(), lines_[i].end(), 0.0f);
        linePos_[i] = 0;
        damp_[i] = 0.0f;
    }
}

void EffectStage::setParams(const EffectParams& p)
{
    params_ = p;
    params_.reverbMix = std::clamp(p.reverbMix, 0.0f, 1.0f);
    params_.reverbDecayS = std::clamp(p.reverbDecayS, 0.2f, 8.0f);
    params_.reverbTone = std::clamp(p.reverbTone, 0.0f, 1.0f);
    params_.modDepthMs = std::clamp(p.modDepthMs, 0.0f, static_cast<float>(kModMaxDepthMs));
    params_.modRateHz = std::clamp(p.modRateHz, 0.05f, 8.0f);
    params_.modMix = std::clamp(p.modMix, 0.0f, 1.0f);
    params_.toneDb = std::clamp(p.toneDb, -12.0f, 12.0f);

    toneLow_ = std::pow(10.0f, -params_.toneDb / 40.0f);
    toneHigh_ = std::pow(10.0f, params_.toneDb / 40.0f);
    for (std::size_t i = 0; i < kLines; ++i) {
        const double seconds = static_cast<double>(lineLength_[i]) / sampleRate_;
        lineGain_[i] = static_cast<float>(std::pow(10.0, -3.0 * seconds / params_.reverbDecayS));
    }
    // Damping corner from 1.5 kHz (dark) to 12 kHz (bright), geometric.
    const double corner = 1500.0 * std::pow(8.0, static_cast<double>(params_.reverbTone));
    dampCoeff_ = onePoleCoeff(std::min(corner, 0.45 * sampleRate_), sampleRate_);
}

void EffectStage::process(const float* in, float* left, float* right, std::size_t n)
{
    const bool tone = params_.toneDb != 0.0f;
    const bool mod = params_.modMix > 0.0f;
    const bool reverb = params_.reverbMix > 0.0f;
    const std::size_t modSize = modBuffer_.size();
    const double lfoStep = params_.modRateHz / sampleRate_;
    const double baseSamples = kModBaseMs * 0.001 * sampleRate_;
    const double depthSamples = params_.modDepthMs * 0.001 * sampleRate_;
    const float modWet = 0.5f * params_.modMix, modDry = 1.0f - modWet;
    const float revWet = params_.reverbMix, revDry = 1.0f - revWet;

    for (std::size_t s = 0; s < n; ++s) {
        float x = in[s];
        if (tone) {
            toneState_ = x + toneCoeff_ * (toneState_ - x);    // one-pole lowpass at 1 kHz
            x = toneLow_ * toneState_ + toneHigh_ * (x - toneState_);
        }
        float l = x, r = x;
        if (mod) {
            modBuffer_[modWrite_] = x;
            auto tap = [&](double phase) {
                const double d = baseSamples + depthSamples * (0.5 + 0.5 * static_cast<double>(sinCycles(phase)));
                double pos = static_cast<double>(modWrite_) - d;
                while (pos < 0.0)
                    pos += static_cast<double>(modSize);
                const auto i0 = static_cast<std::size_t>(pos);
                const auto i1 = (i0 + 1) % modSize;
                const float frac = static_cast<float>(pos - static_cast<double>(i0));
                return modBuffer_[i0] + frac * (modBuffer_[i1] - modBuffer_[i0]);
            };
            l = modDry * x + modWet * tap(modPhase_);
            r = modDry * x + modWet * tap(modPhase_ + 0.25);
            modWrite_ = (modWrite_ + 1) % modSize;
            modPhase_ += lfoStep;
            modPhase_ -= std::floor(modPhase_);
        }
        if (reverb) {
            std::array<float, kLines> out;
            for (std::size_t i = 0; i < kLines; ++i)
                out[i] = lines_[i][linePos_[i]];
            // Fast Walsh-Hadamard transform, normalised (orthogonal mixing: lossless before the gains).
            for (std::size_t h = 1; h < kLines; h <<= 1)
                for (std::size_t i = 0; i < kLines; i += h << 1)
                    for (std::size_t j = i; j < i + h; ++j) {
                        const float a = out[j], b = out[j + h];
                        out[j] = a + b;
                        out[j + h] = a - b;
                    }
            const float norm = 0.35355339f;   // 1/sqrt(8)
            const float input = 0.5f * (l + r) * norm;
            float wl = 0.0f, wr = 0.0f;
            for (std::size_t i = 0; i < kLines; ++i) {
                const float y = lines_[i][linePos_[i]];
                (i % 2 == 0 ? wl : wr) += y;
                float fb = out[i] * norm * lineGain_[i] + ((i % 2) ? -input : input);
                float d = fb + dampCoeff_ * (damp_[i] - fb);
                if (std::fabs(d) < 1e-15f)   // flush below -300 dB: a long tail never runs in denormals
                    d = 0.0f;
                damp_[i] = d;
                lines_[i][linePos_[i]] = d;
                linePos_[i] = linePos_[i] + 1 == lineLength_[i] ? 0 : linePos_[i] + 1;
            }
            l = revDry * l + revWet * wl;
            r = revDry * r + revWet * wr;
        }
        left[s] = l;
        right[s] = r;
    }
}

} // namespace genie
