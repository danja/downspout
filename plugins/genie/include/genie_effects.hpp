#pragma once

// Genie's effect stage (genome FX genes): mono in, stereo out.
//   tone   first-order tilt around 1 kHz: asymptotically +toneDb/2 above and
//          -toneDb/2 below (at 8 kHz, +12 gives +5.5 dB and -12 gives -3.9 dB)
//   mod    modulated delay (chorus): 8 ms base, +depth ms swept by a sine LFO,
//          left/right in quadrature; mix 1 = equal dry and wet
//   reverb 8-line feedback delay network (Hadamard mixing), per-line gains set for
//          the decay time (RT60 at low frequencies), a one-pole damping filter
//          per line set by reverbTone (0 dark, 1.5 kHz .. 1 bright, 12 kHz), so
//          highs decay faster; mix 1 = fully wet
// Each section with zero mix (or zero tone) is bypassed exactly: the default
// genome's effect stage is a bit-exact copy of the input to both channels.
// prepare() allocates; process() does not.

#include <array>
#include <cstddef>
#include <vector>

namespace genie {

struct EffectParams {
    float reverbMix = 0.0f;
    float reverbDecayS = 1.5f;
    float reverbTone = 0.5f;
    float modDepthMs = 0.0f;
    float modRateHz = 0.5f;
    float modMix = 0.0f;
    float toneDb = 0.0f;
};

class EffectStage {
public:
    static constexpr int kLines = 8;

    void prepare(double sampleRate);
    void reset();
    void setParams(const EffectParams& p);
    void process(const float* in, float* left, float* right, std::size_t n);

private:
    double sampleRate_ = 48000.0;
    EffectParams params_;

    // tone
    float toneCoeff_ = 0.0f, toneLow_ = 1.0f, toneHigh_ = 1.0f, toneState_ = 0.0f;

    // mod delay
    std::vector<float> modBuffer_;
    std::size_t modWrite_ = 0;
    double modPhase_ = 0.0;

    // reverb
    std::array<std::vector<float>, kLines> lines_;
    std::array<std::size_t, kLines> lineLength_{};
    std::array<std::size_t, kLines> linePos_{};
    std::array<float, kLines> lineGain_{};
    std::array<float, kLines> damp_{};
    float dampCoeff_ = 0.0f;
};

} // namespace genie
