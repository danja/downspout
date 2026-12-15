// CrashVoice.hpp
// Crash cymbal synthesis with filtered noise cascade
// Parameters: Brightness (BP center shift), Decay

#ifndef CRASH_VOICE_HPP
#define CRASH_VOICE_HPP

#include "../modules/NoiseGenerator.hpp"
#include "../modules/BiquadFilter.hpp"
#include "../modules/ADEnvelope.hpp"
#include "../modules/Distortion.hpp"
#include "../modules/Resonators.hpp"
#include "../drumkit_params.hpp"
#include <algorithm>
#include <cmath>

namespace downspout::drumkit {

class CrashVoice {
private:
    float sampleRate;

    NoiseGenerator noise;
    BiquadFilter bp1, bp2, bp3;  // Cascade of bandpass filters
    BiquadFilter metalBand;
    ADEnvelope env;
    Distortion softClipper;

    float brightnessParam;
    float metalParam;
    float level;
    float velocity;

    // v0.2
    ModalBank bell;          // a struck bell under the wash
    BiquadFilter rivetBand;  // sizzle rivets
    float bellParam = 0.0f;
    float wobbleParam = 0.0f;
    float sizzleParam = 0.0f;
    float foldParam = 0.0f;
    float wobblePhase = 0.0f;

    static float expoMap(float value, float min, float max) {
        return min * std::pow(max / min, std::clamp(value, 0.0f, 1.0f));
    }

public:
    explicit CrashVoice(float sampleRate = 48000.0f)
        : sampleRate(sampleRate)
        , noise(321321321u)
        , bp1(sampleRate, BiquadFilter::Type::Bandpass)
        , bp2(sampleRate, BiquadFilter::Type::Bandpass)
        , bp3(sampleRate, BiquadFilter::Type::Bandpass)
        , metalBand(sampleRate, BiquadFilter::Type::Bandpass)
        , env(sampleRate)
        , softClipper()
        , brightnessParam(0.65f)
        , metalParam(0.0f)
        , level(1.0f)
        , velocity(1.0f)
        , bell(sampleRate)
        , rivetBand(sampleRate, BiquadFilter::Type::Highpass)
    {
        rivetBand.setParameters(6500.0f, 0.9f);
        // Initial bandpass cascade (2.5kHz, 5kHz, 8kHz)
        bp1.setParameters(2500.0f, 2.0f);
        bp2.setParameters(5000.0f, 1.5f);
        bp3.setParameters(8000.0f, 1.2f);
        metalBand.setParameters(9600.0f, 5.0f);

        env.setAttackTime(0.005f);  // 5ms attack
        env.setDecayTime(1.0f);     // 1s decay

        softClipper.setDrive(1.3f);  // Light soft clipping
    }

    void setBrightness(float value) {
        brightnessParam = std::clamp(value, 0.0f, 1.0f);

        // Shift bandpass centers (1.5kHz-10kHz range). v0.2: the range was written in kHz but passed as Hz, so every
        // band clamped to 20 Hz and the crash was a sub-bass rumble; it is now in Hz as the comment always said.
        const float baseShift = expoMap(brightnessParam, 1500.0f, 10000.0f);
        bp1.setFrequency(baseShift);
        bp2.setFrequency(baseShift * 1.8f);
        bp3.setFrequency(baseShift * 2.6f);
        metalBand.setParameters(5200.0f + brightnessParam * 6200.0f, 4.5f + brightnessParam * 3.0f);
        configureBell();
    }

    void setDecay(float value) {
        const float decayTime = expoMap(value, 0.3f, 2.5f);
        env.setDecayTime(decayTime);
    }

    void setLevel(float value) {
        level = std::clamp(value, 0.0f, 1.5f);
    }

    void setMetal(float value) {
        metalParam = std::clamp(value, 0.0f, 1.0f);
    }

    // Swell: attack from the original 5 ms strike up to a 1.6 s reverse-cymbal swell.
    void setSwell(float value) { env.setAttackTime(crashSwellSeconds(value)); }

    // Bell: a church-bell partial set (hum to upper partial) struck with the crash, ringing up to 6 s.
    void setBell(float value) {
        bellParam = std::clamp(value, 0.0f, 1.0f);
        configureBell();
        if (bellParam <= 0.0f) bell.reset();
    }

    // Wobble: a flexing sheet: amplitude flutter from 3 to 13 Hz that deepens and speeds up with the control.
    void setWobble(float value) { wobbleParam = std::clamp(value, 0.0f, 1.0f); }

    // Sizzle: loose rivets rattling for the whole tail.
    void setSizzle(float value) { sizzleParam = std::clamp(value, 0.0f, 1.0f); }

    void setFold(float value) { foldParam = std::clamp(value, 0.0f, 1.0f); }

    void trigger(float vel = 1.0f) {
        velocity = std::clamp(vel, 0.0f, 1.0f);
        env.trigger();
        bp1.reset();
        bp2.reset();
        bp3.reset();
        metalBand.reset();
        wobblePhase = 0.0f;
        if (bellParam > 0.0f) {
            bell.strike(velocity * 0.8f);
        }
    }

    float process() {
        if (!env.isActive()) {
            return processBell(0.0f);
        }

        // White noise through bandpass cascade
        const float rawNoise = noise.process();
        float sample = bp1.process(rawNoise);
        sample = bp2.process(sample);
        sample = bp3.process(sample);
        if (metalParam > 0.0f) {
            const float m = metalParam * metalParam;
            const float brightNoise = rawNoise * std::fabs(rawNoise);
            const float shimmer = metalBand.process(rawNoise * 1.8f + brightNoise * 1.4f);
            sample = sample * (1.0f - m * 0.65f) + std::tanh(shimmer * 3.2f) * (1.45f * m);
        }

        if (sizzleParam > 0.0f) {
            const float n = noise.process();
            const float rivets = n * n * n * n * n * 6.0f;  // sparse spikes
            sample += rivetBand.process(rivets) * sizzleParam * 0.9f;
        }

        // Light soft clipping for edge
        sample = softClipper.process(sample);
        if (foldParam > 0.0f) {
            sample = waveFold(sample * 2.0f, foldParam) * 0.5f;
        }

        // Envelope
        sample *= env.process();
        if (wobbleParam > 0.0f) {
            wobblePhase += (3.0f + wobbleParam * 10.0f) / sampleRate;
            wobblePhase -= std::floor(wobblePhase);
            const float lfo = 0.5f + 0.5f * std::sin(6.28318530718f * wobblePhase);
            sample *= 1.0f - wobbleParam * 0.85f * lfo;
        }

        return processBell(sample * 0.5f * level * velocity);
    }

    bool isActive() const { return env.isActive() || bell.active(); }

    void reset() {
        env.reset();
        bp1.reset();
        bp2.reset();
        bp3.reset();
        metalBand.reset();
        rivetBand.reset();
        bell.reset();
    }

private:
    void configureBell() {
        bell.configure(380.0f + brightnessParam * 520.0f, Material::Bell, 1.0f + bellParam * 5.0f, 0.25f, 0.1f);
    }

    float processBell(const float dry) {
        if (bellParam <= 0.0f) {
            return dry;
        }
        return std::tanh(dry + bell.process(dry * 0.3f) * bellParam * 0.8f * level);
    }
};

} // namespace downspout::drumkit

#endif // CRASH_VOICE_HPP
