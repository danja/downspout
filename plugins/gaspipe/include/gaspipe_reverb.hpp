#pragma once

#include <array>
#include <vector>

namespace downspout::gaspipe {

struct ReverbSettings {
    float sizeMetres = 24.0f;
    float decaySeconds = 2.5f;
    float preDelayMs = 10.0f;
    float bass = 0.6f;      // 0-1: decay of the lows against the mids
    float treble = 0.5f;    // 0-1: decay of the highs against the mids
    float spin = 0.25f;     // 0-1: delay modulation, heard as detuning
    float spread = 1.0f;    // 0-1: stereo width
    bool freeze = false;    // hold the tail and take no input
};

// Eight delay lines coupled by an orthonormal Hadamard matrix, behind a pre-delay and four all-pass
// diffusers. The room length sets the lines, 2.6 to 666 m, so a huge room is heard as separate echoes.
class Reverb {
public:
    void prepare(double sampleRate);   // allocates
    void reset() noexcept;
    void configure(const ReverbSettings& s) noexcept;   // once per control block
    void process(float inL, float inR, float& outL, float& outR) noexcept;

private:
    static constexpr int kLines = 8;
    static constexpr int kDiffusers = 4;
    struct Line {
        std::vector<float> buffer;
        int write = 0;
        float delay = 0.0f, target = 100.0f;
        float gain = 0.0f, bassGain = 0.0f, trebleGain = 0.0f;
        float low = 0.0f, high = 0.0f;
        float phase = 0.0f, phaseStep = 0.0f;
    };
    struct Diffuser {
        std::vector<float> buffer;
        int write = 0;
    };
    double sampleRate_ = 48000.0;
    std::array<Line, kLines> lines_ {};
    std::array<std::array<Diffuser, kDiffusers>, 2> diffusers_ {};
    std::array<std::vector<float>, 2> pre_ {};
    int preWrite_ = 0;
    float preDelay_ = 0.0f, preTarget_ = 0.0f;
    float lowCoef_ = 0.0f, highCoef_ = 0.0f, glide_ = 0.0f;
    float modDepth_ = 0.0f, spread_ = 1.0f, inputGain_ = 1.0f, inputTarget_ = 1.0f;
    bool primed_ = false;
};

}  // namespace downspout::gaspipe
