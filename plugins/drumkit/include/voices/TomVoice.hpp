// TomVoice.hpp
// Tom synthesis with resonant body + attack knock and pitch envelope
// Parameters: Pitch (note-dependent), Decay

#ifndef TOM_VOICE_HPP
#define TOM_VOICE_HPP

#include "../modules/PitchEnvelope.hpp"
#include "../modules/ADEnvelope.hpp"
#include "../modules/BiquadFilter.hpp"
#include "../modules/NoiseGenerator.hpp"
#include "../modules/Resonators.hpp"
#include "../drumkit_params.hpp"
#include <algorithm>
#include <cmath>

namespace downspout::drumkit {

class TomVoice {
private:
    static constexpr float TWO_PI = 6.28318530718f;

    float sampleRate;
    PitchEnvelope pitchEnv;
    ADEnvelope ampEnv;
    ADEnvelope attackEnv;
    BiquadFilter bodyResonator;
    BiquadFilter knockResonator;
    BiquadFilter metalResonator;
    NoiseGenerator noise;

    float phase;
    float basePitch;     // Note-dependent base frequency
    float pitchParam;
    float metalParam;
    float velocity;
    float level;

    // v0.2
    float sweepScale = 1.0f;
    float headParam = 0.0f;
    float tubeParam = 0.0f;
    float buzzParam = 0.0f;
    float foldParam = 0.0f;
    ModalBank head;          // membrane modes: from a ringing concert tom to a tuned timpani
    CombResonator tube;      // a long open tube under the shell
    BiquadFilter buzzBand;   // sympathetic snare wires
    ADEnvelope buzzEnv;

    static float expoMap(float value, float min, float max) {
        return min * std::pow(max / min, std::clamp(value, 0.0f, 1.0f));
    }

public:
    explicit TomVoice(float sampleRate = 48000.0f, float baseFreq = 100.0f)
        : sampleRate(sampleRate)
        , pitchEnv(sampleRate)
        , ampEnv(sampleRate)
        , attackEnv(sampleRate)
        , bodyResonator(sampleRate, BiquadFilter::Type::Bandpass)
        , knockResonator(sampleRate, BiquadFilter::Type::Bandpass)
        , metalResonator(sampleRate, BiquadFilter::Type::Bandpass)
        , noise(777888999u)
        , phase(0.0f)
        , basePitch(baseFreq)
        , pitchParam(0.0f)
        , metalParam(0.0f)
        , velocity(1.0f)
        , level(1.0f)
        , head(sampleRate)
        , tube(sampleRate)
        , buzzBand(sampleRate, BiquadFilter::Type::Bandpass)
        , buzzEnv(sampleRate)
    {
        buzzBand.setParameters(4200.0f, 1.1f);
        buzzEnv.setAttackTime(0.004f);
        buzzEnv.setDecayTime(0.4f);
        bodyResonator.setParameters(baseFreq, 10.0f);
        knockResonator.setParameters(2200.0f, 2.4f);
        metalResonator.setParameters(std::clamp(baseFreq * 7.4f, 700.0f, 7200.0f), 6.0f);
        ampEnv.setAttackTime(0.0003f);
        ampEnv.setDecayTime(0.24f);
        attackEnv.setAttackTime(0.0001f);
        attackEnv.setDecayTime(0.022f);
    }

    void setBasePitch(float freq) {
        basePitch = freq;
    }

    void setPitch(float value) {
        pitchParam = std::clamp(value, 0.0f, 1.0f);
        const float originalStart = basePitch * (1.55f + value * 0.65f);
        const float endFreq = basePitch * (0.86f + value * 0.12f);
        // Sweep 1 (the default) keeps the original start frequency exactly.
        const float startFreq = sweepScale == 1.0f ? originalStart
                                                   : std::max(20.0f, endFreq + (originalStart - endFreq) * sweepScale);
        pitchEnv.setParameters(startFreq, endFreq, 0.09f);
        configureTails();
        metalResonator.setParameters(std::clamp(basePitch * (6.4f + pitchParam * 5.8f), 700.0f, 7600.0f), 6.0f + pitchParam * 2.5f);
    }

    void setDecay(float value) {
        const float decayTime = expoMap(value, 0.08f, 0.8f);
        ampEnv.setDecayTime(decayTime);
    }

    void setLevel(float value) {
        level = std::clamp(value, 0.0f, 1.5f);
    }

    void setMetal(float value) {
        metalParam = std::clamp(value, 0.0f, 1.0f);
    }

    // Sweep: depth of the falling pitch, from none (a flat tuned drum) through the original to an 8x laser zap.
    void setSweep(float value) {
        sweepScale = tomSweepScale(value);
        setPitch(pitchParam);
    }

    // Head: membrane modes on the tuned pitch, ringing up to 4 s.
    void setHead(float value) {
        headParam = std::clamp(value, 0.0f, 1.0f);
        configureTails();
        if (headParam <= 0.0f) head.reset();
    }

    // Tube: a feedback comb a fifth under the drum, a hollow boom down a pipe.
    void setTube(float value) {
        tubeParam = std::clamp(value, 0.0f, 1.0f);
        configureTails();
        if (tubeParam <= 0.0f) tube.reset();
    }

    // Buzz: a snare left on next to the tom, rattled by its body.
    void setBuzz(float value) {
        buzzParam = std::clamp(value, 0.0f, 1.0f);
        buzzEnv.setDecayTime(0.12f + buzzParam * 0.8f);
        if (buzzParam <= 0.0f) buzzEnv.reset();
    }

    void setFold(float value) { foldParam = std::clamp(value, 0.0f, 1.0f); }

    void trigger(float vel = 1.0f) {
        velocity = std::clamp(vel, 0.0f, 1.0f);
        phase = 0.0f;
        pitchEnv.trigger();
        ampEnv.trigger();
        attackEnv.trigger();
        bodyResonator.reset();
        knockResonator.reset();
        metalResonator.reset();
        if (buzzParam > 0.0f) {
            buzzEnv.trigger();
            buzzBand.reset();
        }
        if (headParam > 0.0f) {
            head.strike(velocity * 0.6f);
        }
    }

    float process() {
        if (!ampEnv.isActive()) {
            return processTails(0.0f);
        }

        const float freq = pitchEnv.process();
        const float amp = ampEnv.process();
        const float attack = attackEnv.process();

        // Mixed sine/triangle body keeps the pitch center but avoids a hollow pure ring.
        phase += freq / sampleRate;
        if (phase >= 1.0f) phase -= 1.0f;
        const float sine = std::sin(TWO_PI * phase);
        const float triangle = (phase < 0.5f) ? (4.0f * phase - 1.0f) : (3.0f - 4.0f * phase);
        const float bodyExcite = sine * 0.78f + triangle * 0.22f + noise.process() * 0.04f;

        bodyResonator.setParameters(freq, 8.0f + velocity * 5.0f);
        const float body = bodyResonator.process(bodyExcite);

        const float knockFreq = std::clamp(freq * 8.5f, 1400.0f, 4200.0f);
        knockResonator.setParameters(knockFreq, 1.7f + velocity * 1.4f);
        const float attackNoise = noise.process();
        const float knockExcite = attackNoise * (0.55f + 0.35f * velocity) + triangle * 0.25f;
        const float knock = knockResonator.process(knockExcite) * attack;

        float sample = body * (0.95f + 0.12f * velocity) + knock * 0.44f;
        if (metalParam > 0.0f) {
            const float m = metalParam * metalParam;
            const float clangEnv = attack + amp * 0.48f;
            const float clang = metalResonator.process(attackNoise * 1.6f + triangle * 1.05f + sine * 0.35f) * clangEnv;
            sample = sample * (1.0f - m * 0.62f) + std::tanh(clang * 3.4f) * (1.65f * m);
        }
        if (buzzParam > 0.0f) {
            sample += buzzBand.process(attackNoise) * (std::fabs(body) * 4.0f + 0.1f) * buzzEnv.process() * buzzParam * 1.5f;
        }
        if (foldParam > 0.0f) {
            sample = waveFold(sample, foldParam);
        }
        sample = std::tanh(sample * (1.45f + metalParam * 0.75f));
        sample *= amp * velocity;
        return processTails(sample * 0.52f * level);
    }

    bool isActive() const { return ampEnv.isActive() || head.active() || tube.active(); }
    void reset() {
        ampEnv.reset();
        attackEnv.reset();
        pitchEnv.reset();
        bodyResonator.reset();
        knockResonator.reset();
        metalResonator.reset();
        buzzEnv.reset();
        buzzBand.reset();
        head.reset();
        tube.reset();
        phase = 0.0f;
    }

private:
    void configureTails() {
        const float tuned = basePitch * (0.86f + pitchParam * 0.12f);
        head.configure(tuned, Material::Membrane, 0.25f + headParam * 3.75f, 0.4f, 0.25f);
        tube.configure(tuned * 0.667f, 0.15f + tubeParam * 3.0f, 0.3f);
    }

    float processTails(const float dry) {
        if (headParam <= 0.0f && tubeParam <= 0.0f) {
            return dry;
        }
        float wet = dry;
        if (headParam > 0.0f) {
            wet += head.process(dry * 0.5f) * headParam * 1.2f * level;
        }
        if (tubeParam > 0.0f) {
            wet += tube.process(dry) * tubeParam;
        }
        return std::tanh(wet);
    }
};

} // namespace downspout::drumkit

#endif // TOM_VOICE_HPP
