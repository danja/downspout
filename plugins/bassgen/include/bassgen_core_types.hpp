#pragma once

#include "downspout/meter.hpp"

#include <array>
#include <cstdint>

namespace downspout::bassgen {

inline constexpr int kMinLengthBeats = 8;
inline constexpr int kMaxLengthBeats = 32;
inline constexpr int kMaxPatternSteps = 192;
inline constexpr int kMaxEvents = 192;
inline constexpr int kMaxInputMidiEvents = 512;
inline constexpr int kMaxMidiMessageData = 4;
inline constexpr int kSafetyGapSamples = 1;
inline constexpr int kMaxScheduledMidiEvents = (kMaxEvents * 2) + 16;
inline constexpr std::int32_t kPatternStateVersion = 2;
inline constexpr std::int32_t kVariationStateVersion = 1;

enum class ScaleId : std::int32_t {
    major = 0,
    ionian,
    minor,
    harmonicMinor,
    melodicMinor,
    dorian,
    phrygian,
    lydian,
    mixolydian,
    locrian,
    phrygianDominant,
    neapolitanMajor,
    neapolitanMinor,
    pentMajor,
    pentMinor,
    blues,
    wholeTone,
    altered,
    halfWholeDiminished,
    wholeHalfDiminished,
    bebopDominant,
    bebopMajor,
    bebopMinor,
    count
};

enum class GenreId : std::int32_t {
    techno = 0,
    acid,
    house,
    electro,
    dub,
    ambient,
    funk,
    sabbath,
    jazz,
    fugue,
    rock,
    moroder,
    descending,
    descendingBars,
    ascending,
    ascendingBars,
    count
};

enum class SubdivisionId : std::int32_t {
    eighth = 0,
    sixteenth,
    sixteenthTriplet,
    quarter,
    quarterTriplet,
    count
};

enum class StyleModeId : std::int32_t {
    autoMode = 0,
    straight,
    reel,
    waltz,
    jig,
    slipJig,
    count
};

// Repeat: riffs repeat a cell of bars with a turnaround in the pattern's last beat. Auto picks per genre.
enum class RepeatId : std::int32_t {
    autoMode = 0,
    off,
    oneBar,
    twoBars,
    count
};

enum class InputMatchModeId : std::int32_t {
    exact = 0,
    channel,
    any,
    count
};

struct Controls {
    int rootNote = 36;
    ScaleId scale = ScaleId::minor;
    GenreId genre = GenreId::techno;
    StyleModeId styleMode = StyleModeId::autoMode;
    int channel = 1;
    int lengthBeats = 16;
    SubdivisionId subdivision = SubdivisionId::sixteenth;
    float density = 0.45f;
    int reg = 1;
    float hold = 0.35f;
    float accent = 0.45f;
    float color = 0.5f;
    float vary = 0.0f;
    float followDodge = 0.0f;
    float offset = 0.0f;  // beats the whole pattern is delayed by, 0..1
    RepeatId repeat = RepeatId::autoMode;
    // Playback-only (they never regenerate the pattern):
    float swing = 0.0f;   // 0..1: every odd step is delayed by swing x half a step (straight 1/8 and 1/16 grids only)
    float slide = 0.0f;   // 0..1: share of notes that are held into the next note and overlap it (legato glide)
    // The guide channel's note-ons steer Follow notes toward their pitch (0 = off; 1 was fixed before).
    int guideChannel = 1;
    // Key follow: transpose the pattern so Root follows the lowest note held on the guide channel
    // (-5..+6 semitones, latched when released). Playback-only, like Swing and Slide.
    bool keyFollow = false;
    // Lock: the pattern is frozen. Moved controls, New/Notes/Rhythm, Vary and a meter change leave it alone
    // (grid edits still apply). Unlocking redraws nothing until a control moves or an action is pressed,
    // except that a host meter changed while locked redraws the line for the new meter.
    bool lock = false;
    int listenChannel = 10;
    int listenNote = 36;
    InputMatchModeId inputMatchMode = InputMatchModeId::exact;
    float inputSensitivity = 1.0f;
    std::uint32_t seed = 1u;
    int actionNew = 0;
    int actionNotes = 0;
    int actionRhythm = 0;
};

struct NoteEvent {
    std::int32_t startStep = 0;
    std::int32_t durationSteps = 0;
    std::int32_t note = 0;
    std::int32_t velocity = 0;
};

struct PatternState {
    std::int32_t version = kPatternStateVersion;
    std::int32_t patternSteps = 0;
    std::int32_t stepsPerBeat = 4;
    std::int32_t stepsPerBar = 16;
    std::int32_t eventCount = 0;
    std::int32_t generationSerial = 0;
    ::downspout::Meter meter {};
    std::array<NoteEvent, kMaxEvents> events {};
};

struct VariationState {
    std::int32_t version = kVariationStateVersion;
    std::int64_t completedLoops = 0;
    std::int64_t lastMutationLoop = 0;
};

struct TransportSnapshot {
    bool valid = false;
    bool playing = false;
    double bar = 0.0;
    double barBeat = 0.0;
    double beatsPerBar = 4.0;
    double beatType = 4.0;
    double bpm = 120.0;
    ::downspout::Meter meter {};
};

enum class MidiEventType : std::uint8_t {
    noteOff = 0,
    noteOn
};

struct InputMidiEvent {
    std::uint32_t frame = 0;
    std::uint8_t size = 0;
    std::array<std::uint8_t, kMaxMidiMessageData> data {};
};

struct ScheduledMidiEvent {
    MidiEventType type = MidiEventType::noteOn;
    std::uint32_t frame = 0;
    std::uint8_t channel = 0;
    std::uint8_t data1 = 0;
    std::uint8_t data2 = 0;
};

}  // namespace downspout::bassgen
