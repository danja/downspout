// HiHatVoice.hpp
// Hi-hat synthesis with inharmonic oscillators and noise
// Parameters: Brightness (HPF cutoff), Decay (note-dependent: closed/open)

#ifndef HIHAT_VOICE_HPP
#define HIHAT_VOICE_HPP

#include "../modules/NoiseGenerator.hpp"
#include "../modules/BiquadFilter.hpp"
#include "../modules/ADEnvelope.hpp"
#include "../modules/Resonators.hpp"
#include "../drumkit_params.hpp"
#include <algorithm>
#include <cmath>

namespace downspout::drumkit {

class HiHatVoice {
private:
    static constexpr float TWO_PI = 6.28318530718f;

    float sampleRate;
    NoiseGenerator noise;
    BiquadFilter hpf;
    BiquadFilter sizzleBand;
    ADEnvelope env;

    // 6 square wave oscillators (inharmonic ratios)
    float phases[6];
    const float ratios[6] = {1.0f, 1.34f, 1.71f, 2.08f, 2.56f, 3.01f};
    const float baseFreq = 320.0f;  // Base frequency

    float brightnessParam;
    float metalParam;
    float decayTime;
    bool isClosed;
    float level;
    float velocity;

    // v0.2
    float pitchRatio = 1.0f;   // multiplies the oscillator stack (1 = the original 432 Hz)
    float spreadParam = 0.0f;  // stretches the ratios apart
    float bellParam = 0.0f;
    float foldParam = 0.0f;
    float gritParam = 0.0f;
    float oscFreqs[6] {};
    ModalBank bell;
    Decimator decimator;

    void updateOscillators() {
        for (int i = 0; i < 6; ++i) {
            const float stretched = std::pow(ratios[i], 1.0f + spreadParam * 1.6f);
            oscFreqs[i] = (baseFreq * 1.35f) * stretched * pitchRatio;
        }
    }

    static float expoMap(float value, float min, float max) {
        return min * std::pow(max / min, std::clamp(value, 0.0f, 1.0f));
    }

public:
    explicit HiHatVoice(float sampleRate = 48000.0f, bool closed = true)
        : sampleRate(sampleRate)
        , noise(123123123u)
        , hpf(sampleRate, BiquadFilter::Type::Highpass)
        , sizzleBand(sampleRate, BiquadFilter::Type::Bandpass)
        , env(sampleRate)
        , brightnessParam(0.6f)
        , metalParam(0.0f)
        , decayTime(0.1f)
        , isClosed(closed)
        , level(1.0f)
        , velocity(1.0f)
        , bell(sampleRate)
    {
        updateOscillators();
        for (int i = 0; i < 6; ++i) {
            phases[i] = 0.0f;
        }

        hpf.setParameters(7000.0f, 0.85f);
        sizzleBand.setParameters(9000.0f, 1.3f);
        env.setAttackTime(0.0001f);
        env.setDecayTime(closed ? 0.1f : 0.5f);
    }

    void setClosed(bool closed) {
        isClosed = closed;
        decayTime = closed ? 0.1f : 0.5f;
        env.setDecayTime(decayTime);
    }

    void setBrightness(float value) {
        brightnessParam = std::clamp(value, 0.0f, 1.0f);
        const float cutoff = expoMap(brightnessParam, 5500.0f, 14500.0f) * pitchRatio;
        hpf.setParameters(cutoff, 0.85f + brightnessParam * 0.35f);
        sizzleBand.setParameters(std::min(cutoff * 1.12f, sampleRate * 0.42f), 1.15f + brightnessParam * 0.9f);
    }

    void setDecay(float value) {
        const float minDecay = isClosed ? 0.05f : 0.2f;
        const float maxDecay = isClosed ? 0.2f : 1.2f;
        decayTime = expoMap(value, minDecay, maxDecay);
        env.setDecayTime(decayTime);
    }

    void setLevel(float value) {
        level = std::clamp(value, 0.0f, 1.5f);
    }

    void setMetal(float value) {
        metalParam = std::clamp(value, 0.0f, 1.0f);
    }

    // Pitch: the metallic oscillator stack, two octaves down (gong-like) to two up (a tin hat).
    void setPitch(float value) {
        pitchRatio = hatPitchRatio(value);
        updateOscillators();
        configureBell();
        setBrightness(brightnessParam);
    }

    // Spread: stretches the partial ratios apart, from the classic six-square cluster to a clanging inharmonic spray.
    void setSpread(float value) {
        spreadParam = std::clamp(value, 0.0f, 1.0f);
        updateOscillators();
    }

    // Bell: cymbal-plate modes struck with the hat, a ride-bell ping that rings past the hat's own decay.
    void setBell(float value) {
        bellParam = std::clamp(value, 0.0f, 1.0f);
        configureBell();
        if (bellParam <= 0.0f) bell.reset();
    }

    void setFold(float value) { foldParam = std::clamp(value, 0.0f, 1.0f); }

    // Grit: sample-and-hold decimation and bit reduction: from lo-fi drum-machine ROM to broken digital hash.
    void setGrit(float value) { gritParam = std::clamp(value, 0.0f, 1.0f); }

    void trigger(float vel = 1.0f) {
        velocity = std::clamp(vel, 0.0f, 1.0f);
        for (int i = 0; i < 6; ++i) {
            phases[i] = 0.0f;
        }
        env.trigger();
        hpf.reset();
        sizzleBand.reset();
        decimator.reset();
        if (bellParam > 0.0f) {
            bell.strike(velocity * 0.6f);
        }
    }

    float process() {
        if (!env.isActive()) {
            return processBell(0.0f);
        }

        // Build a more metallic source than a plain summed square stack.
        float oscSum = 0.0f;
        float ring = 0.0f;
        float previous = 0.0f;
        for (int i = 0; i < 6; ++i) {
            phases[i] += oscFreqs[i] / sampleRate;
            if (phases[i] >= 1.0f) phases[i] -= 1.0f;

            const float square = (phases[i] < 0.5f) ? 1.0f : -1.0f;
            oscSum += square * (0.85f / (i + 1));
            if (i > 0) {
                ring += square * previous * (0.34f / (float)i);
            }
            previous = square;
        }

        const float noiseSample = noise.process();
        const float m = metalParam * metalParam;
        if (spreadParam > 0.0f) {
            oscSum *= 1.0f + spreadParam * 2.0f;
            ring *= 1.0f + spreadParam * 1.5f;
        }
        float sample = oscSum * (0.19f + m * 0.32f)
            + ring * (0.42f + m * 1.65f)
            + noiseSample * (0.95f - m * 0.58f);
        const float filtered = hpf.process(sample);
        const float sizzle = sizzleBand.process(noise.process() * (0.75f - m * 0.22f) + ring * (0.28f + m * 1.25f));
        sample = filtered * (0.92f + m * 0.25f) + sizzle * (0.48f + m * 1.35f) + ring * (m * 0.38f);
        if (foldParam > 0.0f) {
            sample = waveFold(sample, foldParam);
        }
        sample = std::tanh(sample * (1.08f + 0.45f * brightnessParam + m * 1.55f));
        if (gritParam > 0.0f) {
            sample = decimator.process(sample, gritParam);
        }
        sample *= env.process();

        return processBell(sample * (isClosed ? 0.66f : 0.74f) * level * velocity);
    }

    bool isActive() const { return env.isActive() || bell.active(); }

    void reset() {
        env.reset();
        hpf.reset();
        sizzleBand.reset();
        bell.reset();
        for (int i = 0; i < 6; ++i) {
            phases[i] = 0.0f;
        }
    }

    void kill() {
        reset();
    }

private:
    void configureBell() {
        bell.configure(std::min(2400.0f * pitchRatio, sampleRate * 0.1f), Material::Cymbal,
                       (isClosed ? 0.35f : 1.2f) + bellParam * (isClosed ? 1.2f : 3.0f), 0.3f, 0.2f);
    }

    float processBell(const float dry) {
        if (bellParam <= 0.0f) {
            return dry;
        }
        return std::tanh(dry + bell.process(dry * 0.25f) * bellParam * 0.7f * level);
    }
};

} // namespace downspout::drumkit

#endif // HIHAT_VOICE_HPP
