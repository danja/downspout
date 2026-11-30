#pragma once

// Scalar maths shared by Genie's decoder and synthesis, ported from DDSP
// (magenta/ddsp core.py, training/preprocessing.py) and from the postprocessing
// baked into the DDSP-VST .tflite graphs. Portable, header-only, no allocation.

#include <cmath>
#include <cstddef>

namespace genie {

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr float kDbRange = 80.0f;   // ddsp core.DB_RANGE
inline constexpr float kF0Range = 127.0f;  // ddsp spectral_ops.F0_RANGE (MIDI)

// preprocessing.scale_f0_hz / inv_scale_f0_hz. The graph's inverse is
// 440 * 2^((s * 127 - 69) / 12).
inline float midiToHz(float midi) { return 440.0f * std::exp2((midi - 69.0f) / 12.0f); }
inline float hzToMidi(float hz) { return 69.0f + 12.0f * std::log2(hz / 440.0f); }
inline float scaleF0Hz(float hz) { return hz > 0.0f ? hzToMidi(hz) / kF0Range : 0.0f; }
inline float unscaleF0(float f0Scaled) { return midiToHz(f0Scaled * kF0Range); }

// preprocessing.scale_db / inv_scale_db: [-80, 0] dB <-> [0, 1].
inline float scaleDb(float db) { return db / kDbRange + 1.0f; }
inline float unscaleDb(float scaled) { return (scaled - 1.0f) * kDbRange; }

// core.exp_sigmoid: max_value * sigmoid(x)^ln(exponent) + threshold.
inline float expSigmoid(float x, float maxValue = 2.0f, float exponent = 10.0f,
                        float threshold = 1e-7f)
{
    const float s = 1.0f / (1.0f + std::exp(-x));
    return maxValue * std::pow(s, std::log(exponent)) + threshold;
}

// The DDSP-VST graph's harmonic postprocessing: zero every harmonic k*f0 at or
// above cutoffHz (the model's Nyquist), then divide by the sum, substituting
// 1e-7 only when the sum is exactly zero (Equal/SelectV2 in the graph).
inline void normalizeHarmonics(float* dist, std::size_t n, float f0Hz, float cutoffHz)
{
    float sum = 0.0f;
    for (std::size_t k = 0; k < n; ++k) {
        if (f0Hz * static_cast<float>(k + 1) >= cutoffHz)
            dist[k] = 0.0f;
        sum += dist[k];
    }
    const float div = sum == 0.0f ? 1e-7f : sum;
    for (std::size_t k = 0; k < n; ++k)
        dist[k] /= div;
}

// sin(2*pi*x) for any finite x (x in cycles). Odd Taylor polynomial (to t^11) on a
// folded half wave; max error < 2e-7 including the float cast (asserted in the
// tests). Used by the oscillator
// bank, where std::sin per partial per sample would dominate the cost.
inline float sinCycles(double x)
{
    double p = x - std::floor(x);                 // [0, 1)
    // Fold to [-0.25, 0.25] around the nearest zero crossing.
    if (p > 0.75) p -= 1.0;                        // (-0.25, 0]
    else if (p > 0.25) p = 0.5 - p;                // [-0.25, 0.25]
    const double t = 2.0 * kPi * p;                // [-pi/2, pi/2]
    const double t2 = t * t;
    // Taylor to t^11: |error| < 6e-8 on [-pi/2, pi/2].
    const double r = t * (1.0 + t2 * (-1.0 / 6 + t2 * (1.0 / 120 + t2 * (-1.0 / 5040
                     + t2 * (1.0 / 362880 + t2 * (-1.0 / 39916800))))));
    return static_cast<float>(r);
}

} // namespace genie
