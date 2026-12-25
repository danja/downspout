#pragma once

#include "dapple_params.hpp"
#include "dapple_pattern.hpp"

#include <array>
#include <cstdint>

namespace downspout::dapple {

inline constexpr int kVoices = 8;
inline constexpr std::size_t kTable = 1024;        // samples in one rendered cycle
inline constexpr double kFramesPerSecond = 400.0;  // how often a voice's pattern is advanced and redrawn

struct MidiEvent {
    enum class Type : std::uint8_t { NoteOn, NoteOff, Controller, PitchBend };
    std::uint32_t frame = 0;
    Type type = Type::NoteOn;
    std::uint8_t data1 = 0;
    std::uint8_t data2 = 0;
    std::uint8_t channel = 0;
    int bend = 0;                                  // -8192..8191
};

// Attack is a straight line; decay and release fall exponentially, reaching a thousandth of the way in their time.
class Envelope {
public:
    enum class Stage : std::uint8_t { Off, Attack, Decay, Release };

    void start() noexcept { stage_ = Stage::Attack; value_ = 0.0; }
    void release() noexcept { if (stage_ != Stage::Off) stage_ = Stage::Release; }
    void stop() noexcept { stage_ = Stage::Off; value_ = 0.0; }

    struct Rates { double attack, decay, sustain, release; };   // per sample; decay and release are multipliers
    double next(const Rates& r) noexcept;

    [[nodiscard]] double value() const noexcept { return value_; }
    [[nodiscard]] Stage stage() const noexcept { return stage_; }

private:
    Stage stage_ = Stage::Off;
    double value_ = 0.0;
};

class Engine {
public:
    Engine();

    void setSampleRate(double sampleRate) noexcept;    // also silences
    void setControl(std::uint32_t index, float value) noexcept;
    [[nodiscard]] float control(const std::uint32_t index) const noexcept { return controls_[index]; }
    void reset() noexcept;                             // silences every voice; the controls are kept

    // Replaces the outputs' contents. Mono, written to both. Events must be in frame order.
    void process(float* left, float* right, std::uint32_t frames, const MidiEvent* events, std::uint32_t eventCount) noexcept;

    [[nodiscard]] int activeVoices() const noexcept;
    [[nodiscard]] const Spectrum& shownSpectrum() const noexcept;   // the newest sounding voice

private:
    struct Voice {
        Pattern pattern;
        Envelope envelope;
        std::array<std::array<float, kTable + 3>, 2> tables {};   // one guard sample before, two after
        int current = 0;              // the table being left; the other is being approached
        std::uint32_t untilFrame = 0; // samples left before the next pattern step
        double phase = 0.0;           // 0-1 round the ring
        double gain = 0.0;
        double last = 0.0;            // last output, to fade from when the voice is taken over
        double tail = 0.0;            // the fade itself
        std::uint64_t age = 0;
        int note = -1;
        int channel = 0;
        bool held = false;            // the key is down
        bool pedalled = false;        // the key is up and the sustain pedal is holding the note
    };

    void handle(const MidiEvent& e) noexcept;
    void noteOn(int channel, int note, int velocity) noexcept;
    void noteOff(int channel, int note) noexcept;
    void renderVoice(Voice& v, float* out, std::uint32_t frames) noexcept;
    void draw(const Voice& v, std::array<float, kTable + 3>& table) const noexcept;
    [[nodiscard]] double frequency(const Voice& v) const noexcept;
    void updateRates() noexcept;

    Controls controls_ = defaultControls();
    std::array<Voice, kVoices> voices_ {};
    std::array<double, 16> bend_ {};                   // -1..1 per channel
    std::array<bool, 16> pedal_ {};
    Envelope::Rates rates_ {};
    double sampleRate_ = 48000.0;
    std::uint32_t frameLength_ = 120;
    double tailDecay_ = 0.0;
    double level_ = 0.0;                               // smoothed Level, with the loudness compensation
    double levelGlide_ = 0.0;
    std::uint64_t counter_ = 0;
    std::uint64_t noteCount_ = 0;                      // makes each note differ when Seed is 0
    int newest_ = 0;
};

}  // namespace downspout::dapple
