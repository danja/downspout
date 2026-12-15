// SnareVoice.hpp
// Snare drum synthesis with dual resonators and noise burst
// Parameters: Tone (body/shell mix + Q), Snap (noise level + HPF cutoff)

#ifndef SNARE_VOICE_HPP
#define SNARE_VOICE_HPP

#include "../modules/BiquadFilter.hpp"
#include "../modules/NoiseGenerator.hpp"
#include "../modules/ADEnvelope.hpp"
#include "../modules/Resonators.hpp"
#include "../drumkit_params.hpp"
#include <algorithm>
#include <cmath>

namespace downspout::drumkit {

class SnareVoice {
private:
    float sampleRate;

    // Modules
    BiquadFilter bodyResonator;    // 180 Hz resonator
    BiquadFilter shellResonator;   // 330 Hz resonator
    BiquadFilter noiseFilter;      // HPF for snap
    BiquadFilter crackResonator;   // Upper-mid crack band
    BiquadFilter metalResonator;   // Narrow inharmonic ping
    NoiseGenerator noise;
    ADEnvelope ampEnv;             // Main amplitude envelope
    ADEnvelope noiseEnv;           // Noise burst envelope
    ADEnvelope crackEnv;           // Short crack envelope
    // v0.2
    BiquadFilter wireBand;         // snare-wire buzz band
    ADEnvelope wireEnv;            // how long the wires rattle
    ModalBank ring;                // membrane modes: a ringing head, up to a steel drum
    CombResonator tube;            // a pipe under the drum
    float rattleParam = 0.0f;
    float ringParam = 0.0f;
    float tubeParam = 0.0f;
    float foldParam = 0.0f;

    // Parameters
    float toneParam;       // Body/shell mix and Q
    float snapParam;       // Noise level and filter frequency
    float metalParam;      // Inharmonic resonant component
    float level;           // Output level
    float velocity;

    /**
     * Exponential parameter mapping
     */
    static float expoMap(float value, float min, float max) {
        const float clamped = std::clamp(value, 0.0f, 1.0f);
        return min * std::pow(max / min, clamped);
    }

public:
    explicit SnareVoice(float sampleRate = 48000.0f)
        : sampleRate(sampleRate)
        , bodyResonator(sampleRate, BiquadFilter::Type::Bandpass)
        , shellResonator(sampleRate, BiquadFilter::Type::Bandpass)
        , noiseFilter(sampleRate, BiquadFilter::Type::Highpass)
        , crackResonator(sampleRate, BiquadFilter::Type::Bandpass)
        , metalResonator(sampleRate, BiquadFilter::Type::Bandpass)
        , noise(111222333u)
        , ampEnv(sampleRate)
        , noiseEnv(sampleRate)
        , crackEnv(sampleRate)
        , wireBand(sampleRate, BiquadFilter::Type::Bandpass)
        , wireEnv(sampleRate)
        , ring(sampleRate)
        , tube(sampleRate)
        , toneParam(0.5f)
        , snapParam(0.6f)
        , metalParam(0.0f)
        , level(1.0f)
        , velocity(1.0f)
    {
        // Configure resonators (fixed frequencies)
        bodyResonator.setParameters(185.0f, 8.0f);
        shellResonator.setParameters(360.0f, 9.0f);
        crackResonator.setParameters(2200.0f, 1.8f);
        metalResonator.setParameters(4200.0f, 7.0f);

        // Configure noise filter
        noiseFilter.setParameters(2200.0f, 0.85f);

        // Configure envelopes
        ampEnv.setAttackTime(0.0004f);
        ampEnv.setDecayTime(0.17f);

        noiseEnv.setAttackTime(0.0001f);
        noiseEnv.setDecayTime(0.12f);

        crackEnv.setAttackTime(0.0001f);
        crackEnv.setDecayTime(0.032f);

        wireBand.setParameters(5200.0f, 0.9f);
        wireEnv.setAttackTime(0.002f);
        wireEnv.setDecayTime(0.2f);
    }

    // Decay: the body (170 ms at the default, as before) and the noise burst with it.
    void setDecay(float value) {
        const float decay = snareDecaySeconds(value);
        ampEnv.setDecayTime(decay);
        noiseEnv.setDecayTime(0.12f * (decay / 0.17f));
    }

    // Rattle: snare wires buzzing as long as the head moves them, from a tight snap to a loose trashy rattle.
    void setRattle(float value) {
        rattleParam = std::clamp(value, 0.0f, 1.0f);
        wireEnv.setDecayTime(0.06f + rattleParam * 0.9f);
        if (rattleParam <= 0.0f) wireEnv.reset();
    }

    // Ring: membrane modes on the body pitch, ringing up to 3.2 s.
    void setRing(float value) {
        ringParam = std::clamp(value, 0.0f, 1.0f);
        configureTails();
        if (ringParam <= 0.0f) ring.reset();
    }

    // Tube: a feedback comb under the shell: a snare played down a drainpipe.
    void setTube(float value) {
        tubeParam = std::clamp(value, 0.0f, 1.0f);
        configureTails();
        if (tubeParam <= 0.0f) tube.reset();
    }

    void setFold(float value) { foldParam = std::clamp(value, 0.0f, 1.0f); }

    /**
     * Set tone parameter (normalized 0-1)
     * Controls body/shell mix and resonator Q
     * 0 = more body (low), 1 = more shell (high)
     */
    void setTone(float value) {
        toneParam = std::clamp(value, 0.0f, 1.0f);

        const float bodyFreq = 165.0f + toneParam * 65.0f;
        const float shellFreq = 300.0f + toneParam * 140.0f;
        const float bodyQ = 4.5f + toneParam * 8.0f;
        const float shellQ = 6.0f + toneParam * 10.0f;
        const float crackFreq = 1500.0f + toneParam * 2200.0f;

        bodyResonator.setParameters(bodyFreq, bodyQ);
        shellResonator.setParameters(shellFreq, shellQ);
        crackResonator.setParameters(crackFreq, 1.3f + toneParam * 1.4f);
        metalResonator.setParameters(std::min(crackFreq * 1.72f, sampleRate * 0.43f), 7.0f + toneParam * 3.0f);
        configureTails();
    }

    /**
     * Set snap parameter (normalized 0-1)
     * Controls noise level and HPF cutoff
     */
    void setSnap(float value) {
        snapParam = std::clamp(value, 0.0f, 1.0f);

        const float cutoff = expoMap(snapParam, 700.0f, 6500.0f);
        noiseFilter.setParameters(cutoff, 0.75f + snapParam * 0.45f);
    }

    void setLevel(float value) {
        level = std::clamp(value, 0.0f, 1.5f);
    }

    void setMetal(float value) {
        metalParam = std::clamp(value, 0.0f, 1.0f);
    }

    /**
     * Trigger the snare
     * @param vel - Velocity 0-1
     */
    void trigger(float vel = 1.0f) {
        velocity = std::clamp(vel, 0.0f, 1.0f);

        ampEnv.trigger();
        noiseEnv.trigger();
        crackEnv.trigger();

        bodyResonator.reset();
        shellResonator.reset();
        noiseFilter.reset();
        crackResonator.reset();
        metalResonator.reset();
        if (rattleParam > 0.0f) {
            wireEnv.trigger();
            wireBand.reset();
        }
        if (ringParam > 0.0f) {
            ring.strike(velocity * 0.6f);
        }
    }

    /**
     * Process one sample
     */
    float process() {
        if (!ampEnv.isActive() && !noiseEnv.isActive() && !crackEnv.isActive() && !wireEnv.isActive()) {
            return processTails(0.0f);
        }

        const float bodyEnv = ampEnv.process();
        const float noiseAmt = 0.32f + snapParam * 0.88f;
        const float rawNoise = noise.process();
        const float tonalExcite = rawNoise * (0.65f + 0.18f * velocity);

        const float bodyOut = bodyResonator.process(tonalExcite);
        const float shellOut = shellResonator.process(tonalExcite * 0.92f);

        const float bodyMix = 1.0f - toneParam;
        const float shellMix = toneParam;
        float tonal = (bodyOut * bodyMix + shellOut * shellMix) * bodyEnv;

        const float filteredNoise = noiseFilter.process(rawNoise);
        const float noiseOut = filteredNoise * noiseEnv.process() * noiseAmt;
        const float crackEnvValue = crackEnv.process();
        const float crack = crackResonator.process(filteredNoise * (0.9f + snapParam * 0.5f)) * crackEnvValue;

        float sample = tonal * 0.95f + noiseOut * 0.72f + crack * 0.58f;
        if (metalParam > 0.0f) {
            const float m = metalParam * metalParam;
            const float metal = metalResonator.process(filteredNoise * 2.2f + tonalExcite * 0.9f) * (crackEnvValue + bodyEnv * 0.35f);
            sample = sample * (1.0f - m * 0.58f) + std::tanh(metal * 3.8f) * (1.7f * m);
        }
        if (rattleParam > 0.0f) {
            const float wires = wireBand.process(rawNoise) * (std::fabs(tonal) * 5.0f + 0.12f) * wireEnv.process();
            sample += wires * rattleParam * 1.4f;
        }
        if (foldParam > 0.0f) {
            sample = waveFold(sample, foldParam);
        }
        sample = std::tanh(sample * (1.15f + snapParam * 0.55f + metalParam * 0.85f));
        sample *= velocity;

        return processTails(sample * 0.72f * level);
    }

    /**
     * Check if voice is active
     */
    bool isActive() const {
        return ampEnv.isActive() || noiseEnv.isActive() || crackEnv.isActive() || wireEnv.isActive() ||
               ring.active() || tube.active();
    }

    /**
     * Force stop the voice
     */
    void reset() {
        ampEnv.reset();
        noiseEnv.reset();
        crackEnv.reset();
        bodyResonator.reset();
        shellResonator.reset();
        noiseFilter.reset();
        crackResonator.reset();
        metalResonator.reset();
        wireEnv.reset();
        wireBand.reset();
        ring.reset();
        tube.reset();
    }

private:
    void configureTails() {
        const float bodyFreq = 165.0f + toneParam * 65.0f;
        ring.configure(bodyFreq, Material::Membrane, 0.2f + ringParam * 3.0f, 0.35f, 0.15f);
        tube.configure(bodyFreq * 0.75f, 0.12f + tubeParam * 2.2f, 0.15f);
    }

    float processTails(const float dry) {
        if (ringParam <= 0.0f && tubeParam <= 0.0f) {
            return dry;
        }
        float wet = dry;
        if (ringParam > 0.0f) {
            wet += ring.process(dry * 0.5f) * ringParam * 1.2f * level;
        }
        if (tubeParam > 0.0f) {
            wet += tube.process(dry) * tubeParam;
        }
        return std::tanh(wet);
    }
};

} // namespace downspout::drumkit

#endif // SNARE_VOICE_HPP
