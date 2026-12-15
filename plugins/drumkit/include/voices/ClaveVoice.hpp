// ClaveVoice.hpp
// Sharp wooden clave click using filtered noise burst
// Parameters: Tone, Decay

#ifndef CLAVE_VOICE_HPP
#define CLAVE_VOICE_HPP

#include "../modules/NoiseGenerator.hpp"
#include "../modules/ADEnvelope.hpp"
#include "../modules/BiquadFilter.hpp"
#include "../modules/Resonators.hpp"
#include "../drumkit_params.hpp"
#include <algorithm>
#include <cmath>

namespace downspout::drumkit {

class ClaveVoice {
private:
    float sampleRate;

    NoiseGenerator noise;
    ADEnvelope env;
    BiquadFilter bandpass;
    BiquadFilter metalBand;

    float toneFreq;
    float decayTime;
    float metalParam;
    float velocity;
    float level;

    // v0.2
    ModalBank wood;           // free-bar modes: a marimba or xylophone bar
    CombResonator tube;       // a slit drum's hollow body
    Decimator decimator;
    float woodParam = 0.0f;
    float tubeParam = 0.0f;
    float gritParam = 0.0f;
    float bendParam = 0.0f;
    float bendEnv = 0.0f;
    float bendCoeff = 0.999f;
    int ratchetCount = 0;     // repeats after the first hit
    int ratchetsLeft = 0;
    int ratchetTimer = 0;
    int ratchetInterval = 0;
    float ratchetVelocity = 1.0f;

    void configureTails() {
        wood.configure(toneFreq * 0.25f, Material::Bar, 0.15f + woodParam * 1.6f, 0.6f, 0.3f);
        tube.configure(toneFreq * 0.125f, 0.1f + tubeParam * 1.8f, 0.25f);
    }

    void strikeOnce(float vel) {
        velocity = vel;
        env.trigger();
        bandpass.reset();
        metalBand.reset();
        bendEnv = 1.0f;
        if (woodParam > 0.0f) {
            wood.strike(vel * 0.7f);
        }
    }

    static float expoMap(float value, float min, float max) {
        const float clamped = std::clamp(value, 0.0f, 1.0f);
        return min * std::pow(max / min, clamped);
    }

public:
    explicit ClaveVoice(float sampleRate = 48000.0f)
        : sampleRate(sampleRate)
        , noise(910231u)
        , env(sampleRate)
        , bandpass(sampleRate, BiquadFilter::Type::Bandpass)
        , metalBand(sampleRate, BiquadFilter::Type::Bandpass)
        , toneFreq(1800.0f)
        , decayTime(0.08f)
        , metalParam(0.0f)
        , velocity(1.0f)
        , level(1.0f)
        , wood(sampleRate)
        , tube(sampleRate)
    {
        env.setAttackTime(0.0008f);
        setTone(0.5f);
        setDecay(0.25f);
    }

    void setTone(float value) {
        toneFreq = expoMap(value, 900.0f, 4200.0f);
        bandpass.setParameters(toneFreq, 10.0f);
        metalBand.setParameters(std::min(toneFreq * 2.45f, sampleRate * 0.43f), 8.0f);
        configureTails();
    }

    void setDecay(float value) {
        decayTime = expoMap(value, 0.02f, 0.4f);
        env.setDecayTime(decayTime);
    }

    void setLevel(float value) {
        level = std::clamp(value, 0.0f, 1.5f);
    }

    void setMetal(float value) {
        metalParam = std::clamp(value, 0.0f, 1.0f);
    }

    // Wood: free-bar modes two octaves under Tone: a marimba bar, then a long-ringing xylophone.
    void setWood(float value) {
        woodParam = std::clamp(value, 0.0f, 1.0f);
        configureTails();
        if (woodParam <= 0.0f) wood.reset();
    }

    // Ratchet: up to 11 accelerating repeats that fade: a guiro scrape, then a machine-gun roll.
    void setRatchet(float value) {
        const float r = std::clamp(value, 0.0f, 1.0f);
        ratchetCount = static_cast<int>(std::lround(r * 11.0f));
        ratchetInterval = static_cast<int>((0.07f - r * 0.045f) * sampleRate);
    }

    // Bend: the resonance starts up to three octaves high and dives: a clave turned into a laser chirp.
    void setBend(float value) {
        bendParam = std::clamp(value, 0.0f, 1.0f);
        bendCoeff = std::exp(-1.0f / ((0.006f + bendParam * 0.05f) * sampleRate));
    }

    // Tube: a comb three octaves under Tone: the hollow body of a slit drum.
    void setTube(float value) {
        tubeParam = std::clamp(value, 0.0f, 1.0f);
        configureTails();
        if (tubeParam <= 0.0f) tube.reset();
    }

    // Grit: sample-and-hold decimation and bit reduction.
    void setGrit(float value) { gritParam = std::clamp(value, 0.0f, 1.0f); }

    void trigger(float vel = 1.0f) {
        ratchetVelocity = std::clamp(vel, 0.0f, 1.0f);
        decimator.reset();
        strikeOnce(ratchetVelocity);
        ratchetsLeft = ratchetCount;
        ratchetTimer = ratchetInterval;
    }

    float process() {
        if (ratchetsLeft > 0 && --ratchetTimer <= 0) {
            --ratchetsLeft;
            ratchetVelocity *= 0.86f;
            strikeOnce(ratchetVelocity);
            ratchetTimer = std::max(64, static_cast<int>(static_cast<float>(ratchetInterval) *
                                                         (0.55f + 0.45f * static_cast<float>(ratchetsLeft) /
                                                                      static_cast<float>(std::max(1, ratchetCount)))));
        }
        if (!env.isActive()) {
            return processTails(0.0f);
        }

        const float envValue = env.process();
        if (bendParam > 0.0f) {
            const float bent = std::min(toneFreq * std::pow(8.0f, bendParam * bendEnv), sampleRate * 0.45f);
            bandpass.setParameters(bent, 10.0f);
            bendEnv *= bendCoeff;
        }
        const float excitation = noise.process() * (0.8f + envValue * 0.4f);
        float sample = bandpass.process(excitation);
        if (metalParam > 0.0f) {
            const float m = metalParam * metalParam;
            const float bite = excitation * std::fabs(excitation);
            const float ping = metalBand.process(excitation * 1.9f + bite * 1.4f) * (0.7f + envValue * 0.85f);
            sample = sample * (1.0f - m * 0.7f) + std::tanh(ping * 4.0f) * (1.45f * m);
        }

        if (gritParam > 0.0f) {
            sample = decimator.process(sample * 2.0f, gritParam) * 0.5f;
        }
        return processTails(sample * envValue * velocity * 0.5f * level);
    }

    bool isActive() const { return env.isActive() || ratchetsLeft > 0 || wood.active() || tube.active(); }

    void reset() {
        env.reset();
        bandpass.reset();
        metalBand.reset();
        wood.reset();
        tube.reset();
        ratchetsLeft = 0;
        if (bendParam > 0.0f) {
            bandpass.setParameters(toneFreq, 10.0f);
        }
    }

private:
    float processTails(const float dry) {
        if (woodParam <= 0.0f && tubeParam <= 0.0f) {
            return dry;
        }
        float wet = dry;
        if (woodParam > 0.0f) {
            wet += wood.process(dry * 0.3f) * woodParam * 1.2f * level;
        }
        if (tubeParam > 0.0f) {
            wet += tube.process(dry) * tubeParam * 0.9f;
        }
        return std::tanh(wet);
    }
};

} // namespace downspout::drumkit

#endif // CLAVE_VOICE_HPP
