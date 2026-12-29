#pragma once

#include "gaspipe_params.hpp"
#include "gaspipe_reverb.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace downspout::gaspipe {

struct Transport {
    bool playing = false;
    double quarters = 0.0;   // song position
    double bpm = 120.0;
};

// Everything about one pipe's loop that follows from its controls and the pitch. Exposed for the tests.
struct LoopTuning {
    double period = 100.0;      // samples at the loop rate
    double delayA = 50.0;       // first part of the delay box
    double delayB = 50.0;       // second part; only used when split
    double halfDelay = 50.0;    // the inverted read that gives a stopped pipe's odd harmonics
    double splitSin = 0.0, splitCos = 1.0;
    double stiffness = 0.0;     // all-pass coefficient; stages 0 = none
    int stiffStages = 0;
    double highpass = 0.0, lowpass = 0.0;   // one-pole TPT gains
    double normalise = 1.0;     // brings the strongest harmonic's filter gain to 1
    double jetDelay = 50.0;     // Flue
    double jetG = 0.1;          // the jet's own low-pass
    double lipG = 0.1;          // Lip resonator tan()
};

struct LoopControls {
    Mouth mouth = Mouth::Steam;
    double harmonics = 0.0, splitPoint = 0.4, split = 0.0, bore = 0.0;
    double highpassOct = -3.0, lowpassOct = 3.5;
    double hpComp = 1.0, lpComp = 1.0;
    double embouchure = 0.5, overblow = 0.0;
    double loopGain = 0.95;     // the ring gain, before the steam adds to it
    double pressure = 1.0;      // how much of the mouth's own phase shift to correct, 0-1
};

[[nodiscard]] LoopTuning tuneLoop(double frequencyHz, const LoopControls& c, double loopRate) noexcept;

// The whole loop's phase lag in cycles at `hz` (1.0 = in tune), from the finished tuning. For the tests.
[[nodiscard]] double loopCycles(const LoopTuning& t, double hz, double loopRate) noexcept;

class Engine {
public:
    void prepare(double sampleRate);   // allocates; clears the sound, keeps the patch
    void reset() noexcept;

    // New control values. They are glided to over `morphSeconds`, or smoothed over 10 ms when it is 0.
    void setTargets(const Values& v, float morphSeconds = 0.0f) noexcept;

    void noteOn(int note, int velocity, int channel) noexcept;
    void noteOff(int note, int channel) noexcept;
    void pitchBend(int channel, float semitones) noexcept;
    void sustain(bool down) noexcept;
    void expression(float amount) noexcept { expression_ = amount; }   // multiplies Breath
    void pressure(float amount) noexcept { pressure_ = amount; }       // aftertouch: up to half as much Breath again
    void modulation(float amount) noexcept { modWheel_ = amount; }     // adds to Overblow
    void strike() noexcept;
    void allNotesOff() noexcept;
    void allSoundOff() noexcept;
    void setTransport(const Transport& t) noexcept { transport_ = t; }

    // Adds nothing to the inputs; writes the outputs. Null inputs are silence.
    void render(const float* inL, const float* inR, float* outL, float* outR, std::uint32_t frames) noexcept;

    [[nodiscard]] int activeVoices() const noexcept;
    [[nodiscard]] float pipeLevel(int pipe) const noexcept { return pipeMeter_[static_cast<std::size_t>(pipe)]; }
    [[nodiscard]] float pipeCents(int pipe) const noexcept { return pipeCents_[static_cast<std::size_t>(pipe)]; }
    [[nodiscard]] float meter(int channel) const noexcept { return meter_[static_cast<std::size_t>(channel)]; }
    [[nodiscard]] float lfoPhase(int lfo) const noexcept { return static_cast<float>(lfos_[static_cast<std::size_t>(lfo)].phase); }
    [[nodiscard]] int lastNote() const noexcept { return lastNote_; }
    [[nodiscard]] bool morphing() const noexcept { return morphLeft_ > 0.0; }

private:
    static constexpr int kControlFrames = 32;
    static constexpr int kBufferSize = 16384;
    static constexpr int kMask = kBufferSize - 1;
    static constexpr int kTaps = 47;

    enum class Stage : std::uint8_t { Idle, Attack, Decay, Release };

    // A circular buffer that is emptied by forgetting: `valid` samples behind the write position are real, and older ones are
    // zeroed only when a read is about to reach them. Wiping whole buffers cost a burst of memory traffic at each note.
    struct Line {
        std::vector<float> data;
        int valid = 0;
        void ensure(int write, int reach) noexcept;
        void advance(const int frames) noexcept { valid = valid + frames < kBufferSize ? valid + frames : kBufferSize; }
    };

    struct Pipe {
        Line lineA, lineB, history;
        int write = 0;
        LoopTuning tuning {}, previous {};
        bool tuned = false;
        bool splitOn = false;
        bool asleep = true;
        Stage stage = Stage::Idle;
        float envelope = 0.0f;
        float steam1 = 0.0f, steam2 = 0.0f;
        float hp = 0.0f, lp = 0.0f;
        float lip1 = 0.0f, lip2 = 0.0f;
        std::array<float, 4> apX {}, apY {};
        float last = 0.0f;
        float shaped = 0.0f;       // the saturator's last output
        float step = 0.0f;         // what is left of a jump when the mouth changed; dies away
        bool mouthChanged = false;
        float peak = 0.0f;
        float fade = 0.0f;         // on/off ramp
        float drift = 0.0f, driftTarget = 0.0f;
        int strikeLeft = 0, strikeLength = 1;
        int quietFrames = 0;
        Mouth mouth = Mouth::Steam;
    };

    struct Voice {
        bool active = false, held = false, sustained = false, droned = false;
        int note = 60, channel = 0;
        float velocity = 1.0f;
        double pitch = 60.0;       // glides to the note
        std::uint64_t age = 0;
        double seconds = 0.0;      // since note-on
        float unison = 0.0f;       // -1..1
        float level = 1.0f;
        float gainL = -1.0f, gainR = -1.0f;   // -1: not placed yet
        std::array<Pipe, kPipes> pipes {};
    };

    struct Lfo {
        double phase = 0.0;
        double fadeSeconds = 0.0;
        float random = 0.0f, value = 0.0f;
    };

    // One pipe's controls after modulation, worked out once per control block.
    struct PipeSettings {
        bool on = true;
        float airNoise, cutoff, resonance, attack, decay, sustain, release, envAmount, keytrack;
        float gain, push, embouchure, cents, harmonics, splitPoint, split, bore;
        float softHard, symmetry, loopDecay, loopRelease, highpass, lowpass, level;
        float bias, biasOut, biasScale, phaseMod;
        float panL, panR;
        Mouth mouth;
    };

    [[nodiscard]] float effective(int index) const noexcept { return effective_[static_cast<std::size_t>(index)]; }
    [[nodiscard]] float global(const int p) const noexcept { return effective(globalIndex(p)); }
    [[nodiscard]] bool gate(const Voice& v) const noexcept { return v.held || v.sustained || v.droned; }
    void controlTick(int frames) noexcept;
    void updateLfos(double seconds) noexcept;
    void tuneVoice(Voice& v, double seconds) noexcept;
    void renderVoice(Voice& v, int loopFrames) noexcept;
    void startVoice(Voice& v, int note, float velocity, int channel, bool retrigger) noexcept;
    void clearVoice(Voice& v) noexcept;
    Voice& chooseVoice(int note, int channel) noexcept;
    void measurePitch() noexcept;
    [[nodiscard]] float random() noexcept;

    double sampleRate_ = 48000.0, loopRate_ = 96000.0;
    int oversample_ = 2;
    Values target_ = defaultValues();
    std::array<float, kValueCount> live_ {};         // normalised 0-1
    std::array<float, kValueCount> goal_ {};         // normalised 0-1
    std::array<float, kValueCount> effective_ {};    // real units, after modulation
    bool primed_ = false;
    double morphLeft_ = 0.0, morphTotal_ = 0.0;

    std::array<Voice, kVoices> voices_ {};
    std::array<Lfo, kLfos> lfos_ {};
    std::array<PipeSettings, kPipes> settings_ {};
    std::array<std::array<float, kPipes>, kPipes> coupling_ {};
    std::array<float, 16> bend_ {};
    std::array<int, 16> keyStack_ {};   // Mono and Unison: held keys, latest last
    int keyCount_ = 0;
    bool sustain_ = false, droneOn_ = false;
    float expression_ = 1.0f, modWheel_ = 0.0f, pressure_ = 0.0f;
    float gust_ = 0.0f, choke_ = 0.0f;
    float breath_ = 1.0f, overblow_ = 0.0f, coupleGain_ = 0.0f;
    std::uint64_t counter_ = 0;
    int lastNote_ = 48;
    std::uint32_t rng_ = 0x6a5b1c3du;
    Transport transport_ {};

    float follower_ = 0.0f, extLast_ = 0.0f, followerFast_ = 1.0f, followerSlow_ = 1.0f;
    std::array<float, kControlFrames * 2> ext_ {}, extEnv_ {}, busL_ {}, busR_ {};
    std::array<float, kTaps> taps_ {};
    std::array<std::array<float, kTaps * 2>, 2> decimator_ {};
    int decimatorPos_ = 0;
    std::array<float, kControlFrames> blockL_ {}, blockR_ {};
    int blockPos_ = kControlFrames;
    Reverb reverb_ {};
    float spaceSmooth_ = 0.2f, volumeSmooth_ = 0.7f;
    float wetFor_ = -1.0f, wet_ = 0.0f, dry_ = 1.0f;

    std::array<float, kPipes> pipeMeter_ {}, pipeCents_ {};
    std::array<float, 2> meter_ {};
    int measurePipe_ = 0, measureCountdown_ = 0;
};

}  // namespace downspout::gaspipe
