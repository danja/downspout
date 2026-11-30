#include "genie_adapter.hpp"

#include "genie_dsp.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace genie {

namespace {

float dbToGain(float db) { return std::pow(10.0f, db / 20.0f); }

} // namespace

std::size_t adaptFrame(const Adapter& a, const ModelInfo& info, const DecoderFrame& in, float f0Hz,
                       float* amps, float* noise)
{
    const std::size_t n = std::min(info.harmonics, kMaxPartials);
    const float cutoff = static_cast<float>(info.sampleRate * 0.5);

    const float amplitude = a.ampGamma == 1.0f ? in.amplitude : std::pow(std::max(in.amplitude, 0.0f), a.ampGamma);

    std::array<float, kMaxPartials> dist{};
    if (a.formantWarp == 1.0f) {
        std::copy(in.harmonics.begin(), in.harmonics.begin() + static_cast<std::ptrdiff_t>(n), dist.begin());
    } else {
        // The envelope value at harmonic number h moves to h*warp: read harmonic k+1 from (k+1)/warp.
        for (std::size_t k = 0; k < n; ++k) {
            const float src = static_cast<float>(k + 1) / a.formantWarp - 1.0f;
            if (src < 0.0f || src > static_cast<float>(n - 1))
                continue;
            const auto i = static_cast<std::size_t>(src);
            const float frac = src - static_cast<float>(i);
            const float hi = i + 1 < n ? in.harmonics[i + 1] : in.harmonics[i];
            dist[k] = in.harmonics[i] + frac * (hi - in.harmonics[i]);
        }
    }
    if (a.tiltDbOct != 0.0f || a.oddEven != 0.0f) {
        const float evenGain = dbToGain(-12.0f * std::max(a.oddEven, 0.0f));
        const float oddGain = dbToGain(12.0f * std::min(a.oddEven, 0.0f));
        for (std::size_t k = 0; k < n; ++k) {
            float g = a.tiltDbOct != 0.0f ? dbToGain(a.tiltDbOct * std::log2(static_cast<float>(k + 1))) : 1.0f;
            if (k > 0)   // the fundamental is neither
                g *= (k + 1) % 2 == 0 ? evenGain : oddGain;
            dist[k] *= g;
        }
    }
    const auto limit = static_cast<std::size_t>(std::clamp(a.harmonicLimit, 1.0f, static_cast<float>(kMaxPartials)));
    for (std::size_t k = std::min(limit, n); k < n; ++k)
        dist[k] = 0.0f;

    normalizeHarmonics(dist.data(), n, f0Hz, cutoff);

    std::size_t count = n;
    if (a.air > 0.0f && f0Hz > 0.0f) {
        // Continue the spectrum past the model Nyquist. Reference: the mean partial power in the
        // top learned octave [cutoff/2, cutoff) (the very top partials are unreliable: the violin's
        // can sit 100 dB below that octave). Partial level then falls 6 dB/oct, so energy per
        // octave falls 3 dB/oct. air 0.5 continues at the learned level; 1.0 is +6 dB.
        double power = 0.0;
        int inOctave = 0;
        float highest = 0.0f;
        for (std::size_t k = 0; k < n; ++k) {
            const float f = f0Hz * static_cast<float>(k + 1);
            if (dist[k] > 0.0f)
                highest = dist[k];
            if (f >= cutoff * 0.5f && f < cutoff) {
                power += static_cast<double>(dist[k]) * dist[k];
                ++inOctave;
            }
        }
        const float ref = inOctave > 0 ? static_cast<float>(std::sqrt(power / inOctave)) : highest;
        const std::size_t end = std::min(limit, kMaxPartials);
        for (std::size_t k = 0; k < end; ++k) {
            const float f = f0Hz * static_cast<float>(k + 1);
            if (f < cutoff)
                continue;
            dist[k] = 2.0f * a.air * ref * (cutoff / f);
            count = std::max(count, k + 1);
        }
    }

    for (std::size_t k = 0; k < kMaxPartials; ++k)
        amps[k] = k < count ? amplitude * dist[k] : 0.0f;

    const std::size_t bands = info.noiseBands;
    const bool shapeNoise = a.noiseGainDb != 0.0f || a.noiseTiltDbOct != 0.0f;
    const float bandHz = bands > 1 ? cutoff / static_cast<float>(bands - 1) : cutoff;
    for (std::size_t b = 0; b < bands; ++b) {
        float m = in.noise[b];
        if (shapeNoise) {
            const float fc = std::max(125.0f, bandHz * static_cast<float>(b));
            m *= dbToGain(a.noiseGainDb + a.noiseTiltDbOct * std::log2(fc / 1000.0f));
        }
        noise[b] = m;
    }
    return count;
}

void blendFrames(const DecoderFrame& a, const DecoderFrame& b, float t, std::size_t harmonics,
                 std::size_t noiseBands, DecoderFrame& out)
{
    if (t <= 0.0f) {
        if (&out != &a) out = a;
        return;
    }
    if (t >= 1.0f) {
        out = b;
        return;
    }
    // Decoder outputs are exp_sigmoid'd, so >= 1e-7 > 0 and the logs are finite.
    const float s = 1.0f - t;
    auto mix = [s, t](float x, float y) { return std::exp(s * std::log(std::max(x, 1e-30f)) + t * std::log(std::max(y, 1e-30f))); };
    out.amplitude = mix(a.amplitude, b.amplitude);
    for (std::size_t k = 0; k < std::min(harmonics, kMaxHarmonics); ++k)
        out.harmonics[k] = mix(a.harmonics[k], b.harmonics[k]);
    for (std::size_t k = 0; k < std::min(noiseBands, kMaxNoiseBands); ++k)
        out.noise[k] = mix(a.noise[k], b.noise[k]);
}

void partialRatios(const Adapter& a, float* ratios, std::size_t count)
{
    const double b = std::max(0.0f, a.inharmonicity);
    for (std::size_t k = 0; k < count; ++k) {
        const double h = static_cast<double>(k + 1);
        ratios[k] = static_cast<float>(h * std::sqrt(1.0 + b * h * h));
    }
}

} // namespace genie
