// CowbellVoice.hpp
// Metallic cowbell voice using dual oscillators and resonant bandpass
// Parameters: Tone, Decay

#ifndef COWBELL_VOICE_HPP
#define COWBELL_VOICE_HPP

#include "../modules/ADEnvelope.hpp"
#include "../modules/BiquadFilter.hpp"
#include "../modules/Distortion.hpp"
#include "../modules/Resonators.hpp"
#include "../drumkit_params.hpp"
#include <algorithm>
#include <cmath>

namespace downspout::drumkit {

class CowbellVoice {
private:
    static constexpr float TWO_PI = 6.28318530718f;

    float sampleRate;

    ADEnvelope env;
    BiquadFilter bandpass;
    Distortion saturator;

    float phaseA;
    float phaseB;

    float baseFreq;
    float decayTime;
    float metalParam;
    float velocity;
    float level;

    // v0.2
    float partialRatio = 1.45f;  // the second oscillator's ratio (the original 1.45 at the default)
    float bellParam = 0.0f;
    float ringParam = 0.0f;
    float bendParam = 0.0f;
    float foldParam = 0.0f;
    float bendEnv = 0.0f;
    float bendCoeff = 0.999f;
    ModalBank bell;
    CombResonator ring;

    void configureTails() {
        bell.configure(baseFreq, Material::Bell, 0.6f + bellParam * 4.4f, 0.3f, 0.2f);
        ring.configure(baseFreq, 0.2f + ringParam * 3.0f, 0.1f);
    }

    static float expoMap(float value, float min, float max) {
        const float clamped = std::clamp(value, 0.0f, 1.0f);
        return min * std::pow(max / min, clamped);
    }

public:
    explicit CowbellVoice(float sampleRate = 48000.0f)
        : sampleRate(sampleRate)
        , env(sampleRate)
        , bandpass(sampleRate, BiquadFilter::Type::Bandpass)
        , saturator()
        , phaseA(0.0f)
        , phaseB(0.0f)
        , baseFreq(540.0f)
        , decayTime(0.25f)
        , metalParam(0.0f)
        , velocity(1.0f)
        , level(1.0f)
        , bell(sampleRate)
        , ring(sampleRate)
    {
        env.setAttackTime(0.0015f);
        setTone(0.45f);
        setDecay(0.35f);
        saturator.setDrive(2.0f);
    }

    void setTone(float value) {
        baseFreq = expoMap(value, 380.0f, 1400.0f);
        bandpass.setParameters(baseFreq * 1.15f, 6.0f);
        configureTails();
    }

    void setDecay(float value) {
        decayTime = expoMap(value, 0.05f, 1.0f);
        env.setDecayTime(decayTime);
    }

    void setLevel(float value) {
        level = std::clamp(value, 0.0f, 1.5f);
    }

    void setMetal(float value) {
        metalParam = std::clamp(value, 0.0f, 1.0f);
        saturator.setDrive(2.0f + metalParam * metalParam * 4.0f);
    }

    // Detune: the second partial, from unison through the classic 1.45 to a wide 2.6 clang.
    void setDetune(float value) { partialRatio = cowbellRatio(value); }

    // Bell: church-bell partials on the cowbell's pitch, struck with it.
    void setBell(float value) {
        bellParam = std::clamp(value, 0.0f, 1.0f);
        configureTails();
        if (bellParam <= 0.0f) bell.reset();
    }

    // Ring: a tuned feedback comb that holds the note: an agogo, then a singing pipe.
    void setRing(float value) {
        ringParam = std::clamp(value, 0.0f, 1.0f);
        configureTails();
        if (ringParam <= 0.0f) ring.reset();
    }

    // Bend: starts up to three octaves sharp and dives down to pitch: a dropped bell, a laser.
    void setBend(float value) {
        bendParam = std::clamp(value, 0.0f, 1.0f);
        bendCoeff = std::exp(-1.0f / ((0.015f + bendParam * 0.12f) * sampleRate));
    }

    void setFold(float value) { foldParam = std::clamp(value, 0.0f, 1.0f); }

    void trigger(float vel = 1.0f) {
        velocity = std::clamp(vel, 0.0f, 1.0f);
        phaseA = 0.0f;
        phaseB = 0.0f;
        env.trigger();
        bandpass.reset();
        bendEnv = 1.0f;
        if (bellParam > 0.0f) {
            bell.strike(velocity * 0.6f);
        }
    }

    float process() {
        if (!env.isActive()) {
            return processTails(0.0f);
        }

        const float envValue = env.process();
        float bendFactor = 1.0f;
        if (bendParam > 0.0f) {
            bendFactor = std::pow(8.0f, bendParam * bendEnv);
            bendEnv *= bendCoeff;
        }
        const float freqA = baseFreq * bendFactor;
        const float freqB = baseFreq * partialRatio * bendFactor;

        phaseA += TWO_PI * freqA / sampleRate;
        phaseB += TWO_PI * freqB / sampleRate;
        if (phaseA >= TWO_PI) phaseA -= TWO_PI;
        if (phaseB >= TWO_PI) phaseB -= TWO_PI;

        const float oscA = std::sin(phaseA);
        const float oscB = std::sin(phaseB);
        const float squareA = oscA >= 0.0f ? 1.0f : -1.0f;
        const float squareB = oscB >= 0.0f ? 1.0f : -1.0f;

        const float clang = squareA * squareB + (oscA * squareB - oscB * squareA) * 0.32f;
        float sample = 0.55f * squareA + 0.45f * squareB + 0.2f * (oscA + oscB);
        if (metalParam > 0.0f) {
            const float m = metalParam * metalParam;
            sample = sample * (1.0f - m * 0.52f) + clang * (1.7f * m);
        }
        sample = bandpass.process(sample * (0.8f + metalParam * 0.35f));
        sample = saturator.process(sample);
        if (foldParam > 0.0f) {
            sample = waveFold(sample, foldParam);
        }

        return processTails(sample * envValue * velocity * 0.6f * level);
    }

    bool isActive() const { return env.isActive() || bell.active() || ring.active(); }

    void reset() {
        env.reset();
        bandpass.reset();
        bell.reset();
        ring.reset();
        phaseA = 0.0f;
        phaseB = 0.0f;
    }

private:
    float processTails(const float dry) {
        if (bellParam <= 0.0f && ringParam <= 0.0f) {
            return dry;
        }
        float wet = dry;
        if (bellParam > 0.0f) {
            wet += bell.process(dry * 0.3f) * bellParam * 0.9f * level;
        }
        if (ringParam > 0.0f) {
            wet += ring.process(dry) * ringParam * 0.8f;
        }
        return std::tanh(wet);
    }
};

} // namespace downspout::drumkit

#endif // COWBELL_VOICE_HPP
