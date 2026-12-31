#pragma once

#include "qune_history.hpp"
#include "qune_params.hpp"
#include "qune_shifters.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace downspout::qune {

inline constexpr int kSubBlock = 32;

// Sings the held chord with the incoming voice. Each held key gets a voice of
// its own: a pitch shifter fed with the mono sum, whose shift is the distance
// from the sung pitch to the key. Nothing is generated, so a voice is heard only
// while the singer holds a pitch, and the singer's phrasing, words and dynamics
// carry into the harmony.
//
// Time: the audio leaves the plugin one latency after it arrived. Keys are
// delayed by the same amount, so a chord change lands on the syllable it was
// played with, and the pitch used to work out a shift is the pitch of the audio
// being shifted rather than the newest one.
class Harmony {
public:
    // Allocates. Call from a non-realtime thread.
    void prepare(double sampleRate);

    // Clears notes and audio.
    void reset();

    // Clears audio only, for a quality or range change; held notes carry on.
    void restartShifters(int quality);

    void setLowestPitch(float minHz);

    // The input, as a mono sum.
    void pushAudio(const float* mono, int frames);

    // One tracker hop. `detected` is a fractional MIDI note.
    void pushPitch(bool voiced, float detected, float period);

    // Keys. They take effect `delay` samples from now.
    void noteOn(int note, int velocity, int delay, int quality);
    void noteOff(int note, int delay);
    void allNotesOff(int delay);

    // Forgets queued keys and fades every voice out.
    void release();

    // Adds the sounding voices to left/right. `latency` is the active tier's.
    void process(const Parameters& p, float bendSemitones, int quality, int latency, float* left, float* right,
                 int frames);

    // The note voice `index` is singing (octave moves included), 0 when free.
    [[nodiscard]] float voiceNote(std::size_t index) const noexcept;

private:
    struct Voice {
        FastShifter fast;
        PsolaShifter psola;
        SpectralShifter spectral;

        int note = -1;      // -1 = free
        bool armed = false; // key seen, not due yet: running, but silent
        bool held = false;
        int nextNote = -1;  // takes over once this one has faded (voice stealing)
        int nextVelocity = 0;
        bool stolen = false;
        std::uint32_t age = 0;

        float velocity = 1.0f;
        float envelope = 0.0f;  // linear 0..1, shaped when applied
        float gainLeft = 0.0f;
        float gainRight = 0.0f;
        int octave = 0;
        double drift = 0.0;
        std::vector<float> delay;
        int delayWrite = 0;
        int delaySamples = -1;  // chosen on the first block
    };

    struct Event {
        std::int64_t due = 0;
        int note = 0;      // -1 = all notes off
        int velocity = 0;  // 0 = off
    };

    struct PitchPoint {
        std::int64_t time = 0;
        float note = 0.0f;
        float expression = 0.0f;  // vibrato and scoops around the sung note
        float period = 0.0f;
        bool voiced = false;
    };

    void pushEvent(const Event& event);
    void apply(const Event& event);
    void start(Voice& voice, int note, int velocity, int quality);
    void open(int note, int velocity);
    [[nodiscard]] Voice* find(int note) noexcept;
    [[nodiscard]] Voice* findFree() noexcept;
    [[nodiscard]] PitchPoint pitchAt(double time) const noexcept;

    double sampleRate_ = 48000.0;
    int quality_ = 1;
    std::uint32_t age_ = 0;

    History history_;
    std::array<Voice, kHarmonyVoices> voices_;

    std::array<Event, 128> events_ {};
    std::size_t eventHead_ = 0;
    std::size_t eventCount_ = 0;

    std::array<PitchPoint, 64> pitch_ {};
    std::size_t pitchHead_ = 0;  // next slot to write
    float centre_ = 0.0f;        // slow average of the sung pitch
    float sounding_ = 0.0f;      // 1 while the emitted audio is voiced

    std::array<float, kSubBlock> scratch_ {};
    std::array<float, kSubBlock> unused_ {};
};

}  // namespace downspout::qune
