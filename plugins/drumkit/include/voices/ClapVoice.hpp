// ClapVoice.hpp
// Clap synthesis with multi-impulse burst and bandpass filtering
// Parameters: Density (impulse count + spacing), Tone (BP frequency)

#ifndef CLAP_VOICE_HPP
#define CLAP_VOICE_HPP

#include "../modules/NoiseGenerator.hpp"
#include "../modules/BiquadFilter.hpp"
#include "../modules/ADEnvelope.hpp"
#include "../modules/Resonators.hpp"
#include "../drumkit_params.hpp"
#include <algorithm>
#include <cmath>

namespace downspout::drumkit {

class ClapVoice {
private:
    float sampleRate;

    NoiseGenerator noise;
    BiquadFilter bandpass;
    BiquadFilter metalBand;
    ADEnvelope env;

    float densityParam;
    float toneParam;
    float metalParam;
    float level;
    float velocity;

    // Multi-impulse state
    int impulseCount;
    int currentImpulse;
    int samplesUntilNext;
    int impulseSpacing;
    int burstLength;
    int burstSamples;
    // v0.2
    CombResonator roomA;
    CombResonator roomB;
    RingModulator ringMod;
    float scatterParam = 0.0f;
    float roomParam = 0.0f;
    float ringParam = 0.0f;
    float foldParam = 0.0f;
    float tailGain = 0.0f;   // Decay above its default: a noisy room tail between and after the claps
    int extraClappers = 0;
    std::uint32_t scatterRng = 0x2545F491u;

    float scatterRandom() {
        scatterRng = scatterRng * 1664525u + 1013904223u;
        return static_cast<float>(scatterRng >> 8) / 16777216.0f;
    }

    static float expoMap(float value, float min, float max) {
        return min * std::pow(max / min, std::clamp(value, 0.0f, 1.0f));
    }

public:
    explicit ClapVoice(float sampleRate = 48000.0f)
        : sampleRate(sampleRate)
        , noise(444555666u)
        , bandpass(sampleRate, BiquadFilter::Type::Bandpass)
        , metalBand(sampleRate, BiquadFilter::Type::Bandpass)
        , env(sampleRate)
        , densityParam(0.55f)
        , toneParam(0.45f)
        , metalParam(0.0f)
        , level(1.0f)
        , velocity(1.0f)
        , impulseCount(5)
        , currentImpulse(0)
        , samplesUntilNext(0)
        , impulseSpacing(480)  // 10ms at 48kHz
        , burstLength(240)     // 5ms burst at 48kHz
        , burstSamples(0)
        , roomA(sampleRate)
        , roomB(sampleRate)
        , ringMod(sampleRate)
    {
        bandpass.setParameters(1500.0f, 6.0f);  // Higher Q for more resonance
        metalBand.setParameters(3600.0f, 8.0f);
        env.setAttackTime(0.001f);  // Very fast attack
        env.setDecayTime(0.3f);     // Longer decay
    }

    void setDensity(float value) {
        densityParam = std::clamp(value, 0.0f, 1.0f);
        impulseCount = static_cast<int>(3.0f + densityParam * 4.0f);  // 3-7 impulses
        impulseSpacing = static_cast<int>(sampleRate * (0.025f - densityParam * 0.015f));  // 25-10ms
        burstLength = static_cast<int>(sampleRate * (0.003f + densityParam * 0.004f));  // 3-7ms bursts
    }

    void setTone(float value) {
        toneParam = std::clamp(value, 0.0f, 1.0f);
        const float freq = expoMap(toneParam, 1000.0f, 4500.0f);  // Higher frequency range
        const float q = 4.0f + toneParam * 4.0f;  // Q from 4-8 (more resonance at high tone)
        bandpass.setParameters(freq, q);
        metalBand.setParameters(std::min(freq * 2.35f, sampleRate * 0.43f), 8.0f + toneParam * 4.0f);
    }

    void setMetal(float value) {
        metalParam = std::clamp(value, 0.0f, 1.0f);
    }

    // Decay: the clap's tail (300 ms at the default, as before).
    void setDecay(float value) {
        env.setDecayTime(clapDecaySeconds(value));
        tailGain = std::max(0.0f, std::clamp(value, 0.0f, 1.0f) - 0.4f) / 0.6f * 0.45f;
    }

    // Scatter: ragged timing between the hands and up to eight more clappers: from a tight clap to a crowd.
    void setScatter(float value) {
        scatterParam = std::clamp(value, 0.0f, 1.0f);
        extraClappers = static_cast<int>(std::lround(scatterParam * 8.0f));
    }

    // Room: two short feedback combs, from a small tiled room to a ringing metal box.
    void setRoom(float value) {
        roomParam = std::clamp(value, 0.0f, 1.0f);
        roomA.configure(1.0f / 0.0117f, 0.12f + roomParam * 1.4f, 0.45f);
        roomB.configure(1.0f / 0.0173f, 0.12f + roomParam * 1.2f, 0.55f);
        if (roomParam <= 0.0f) {
            roomA.reset();
            roomB.reset();
        }
    }

    // Ring: ring modulation, rising from a 60 Hz growl to a 3 kHz robotic clang.
    void setRing(float value) { ringParam = std::clamp(value, 0.0f, 1.0f); }

    void setFold(float value) { foldParam = std::clamp(value, 0.0f, 1.0f); }

    void setLevel(float value) {
        level = std::clamp(value, 0.0f, 1.5f);
    }

    void trigger(float vel = 1.0f) {
        velocity = std::clamp(vel, 0.0f, 1.0f);
        currentImpulse = 0;
        samplesUntilNext = 0;
        burstSamples = 0;
        env.trigger();
        bandpass.reset();
        metalBand.reset();
    }

    float process() {
        if (!env.isActive()) {
            return processTails(0.0f);
        }

        float sample = 0.0f;

        // Generate impulse bursts
        if (currentImpulse < impulseCount + (scatterParam > 0.0f ? extraClappers : 0)) {
            if (burstSamples > 0) {
                // Continue current burst
                sample = noise.process() * 1.2f;  // Louder bursts
                burstSamples--;
            } else if (samplesUntilNext <= 0) {
                // Start new burst
                sample = noise.process() * 1.2f;
                burstSamples = burstLength;
                currentImpulse++;
                samplesUntilNext = impulseSpacing;
                if (scatterParam > 0.0f) {
                    const float jitter = 1.0f + scatterParam * (scatterRandom() * 1.8f - 0.75f);
                    samplesUntilNext = std::max(8, static_cast<int>(static_cast<float>(impulseSpacing) * jitter));
                }
            } else {
                samplesUntilNext--;
            }
        }
        if (tailGain > 0.0f && burstSamples <= 0) {
            sample += noise.process() * 1.2f * tailGain;
        }

        const float rawBurst = sample;
        sample = bandpass.process(rawBurst);
        if (metalParam > 0.0f) {
            const float m = metalParam * metalParam;
            const float bite = rawBurst * std::fabs(rawBurst);
            const float ping = metalBand.process(rawBurst * 1.8f + bite * 1.2f);
            sample = sample * (1.0f - m * 0.72f) + std::tanh(ping * 4.2f) * (1.55f * m);
        }
        if (ringParam > 0.0f) {
            sample = ringMod.process(sample, 60.0f * std::pow(50.0f, ringParam), std::min(1.0f, ringParam * 2.0f));
        }
        if (foldParam > 0.0f) {
            sample = waveFold(sample, foldParam);
        }
        sample *= env.process();

        return processTails(sample * 0.8f * level * velocity);  // Higher output level
    }

    bool isActive() const { return env.isActive() || roomA.active() || roomB.active(); }
    void reset() { env.reset(); bandpass.reset(); metalBand.reset(); roomA.reset(); roomB.reset(); ringMod.reset(); }

private:
    float processTails(const float dry) {
        if (roomParam <= 0.0f) {
            return dry;
        }
        const float wet = dry + (roomA.process(dry) + roomB.process(dry * 0.9f)) * roomParam * 0.75f;
        return std::tanh(wet);
    }
};

} // namespace downspout::drumkit

#endif // CLAP_VOICE_HPP
