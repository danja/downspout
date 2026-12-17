#pragma once

#include "downspout/meter.hpp"

#include <array>
#include <cstdint>

namespace downspout::drumgen {

inline constexpr int kMinBars = 1;
inline constexpr int kMaxBars = 4;
inline constexpr int kLaneCount = 11;
inline constexpr int kMaxPatternSteps = 128;
inline constexpr int kMaxScheduledMidiEvents = 512;
inline constexpr int kMaxPendingNoteOffs = 96;
inline constexpr int kGridEditSlots = 8;
inline constexpr int kSafetyGapSamples = 1;
inline constexpr std::int32_t kPatternStateVersion = 2;
inline constexpr std::int32_t kVariationStateVersion = 1;

enum class GenreId : std::int32_t {
    rock = 0,
    disco,
    shuffle,
    electro,
    dub,
    motorik,
    bossa,
    afro,
    breakbeat,
    amen,
    jungle,
    hipHop,
    jazz,
    fugue,
    // Appended after fugue: existing integer values are frozen for host state.
    rumba,
    samba,
    townshipJive,
    count
};

enum class ResolutionId : std::int32_t {
    eighth = 0,
    sixteenth,
    sixteenthTriplet,
    quarter,
    count
};

enum class KitMapId : std::int32_t {
    fluesDrumkit = 0,
    gm,
    count
};

enum class StyleModeId : std::int32_t {
    autoMode = 0,
    straight,
    reel,
    waltz,
    jig,
    slipJig,
    diddley,
    count
};

enum class LaneId : std::int32_t {
    kick = 0,
    clap,
    snare,
    crash,
    closedHat,
    lowTom,
    openHat,
    highTom,
    bash,
    cowbell,
    clave
};

enum StepFlag : std::uint8_t {
    kStepFlagAccent = 1 << 0,
    kStepFlagFill = 1 << 1,
    kStepFlagEdited = 1 << 2  // set or cleared by hand in the grid; kept when the beat is re-fitted
};

struct Controls {
    GenreId genre = GenreId::rock;
    StyleModeId styleMode = StyleModeId::autoMode;
    int channel = 10;
    KitMapId kitMap = KitMapId::fluesDrumkit;
    int bars = 2;
    ResolutionId resolution = ResolutionId::sixteenth;
    float density = 0.58f;
    float variation = 0.35f;
    float fill = 0.30f;
    float vary = 0.0f;
    std::uint32_t seed = 1u;
    float kickAmt = 0.78f;
    // Below the cleanupPattern reinforcement threshold (0.30): the genre
    // signature still provides the backbeat, and raising the control now has a
    // continuous effect instead of being masked from the default upwards.
    float backbeatAmt = 0.28f;
    float hatAmt = 0.82f;
    float auxAmt = 0.28f;
    float tomAmt = 0.30f;
    float metalAmt = 0.26f;
    int actionNew = 0;
    int actionMutate = 0;
    int actionFill = 0;
    // Cellular-automaton layer (see drumgen_automaton.hpp). Index into kCaRules; 0 = off. Appended
    // so saved controls keep their meaning, and not part of pattern generation.
    int caRule = 0;
    int caTarget = 0;
    int caEvery = 1;  // loops per automaton generation, 1-8
    // Voice links (auricle-style Relations): off by default. When on, a
    // deterministic post-pass applies a fixed set of role-aware inter-voice
    // relations (kick->perc gap fill, snare->clap answer, closed_hat<->open_hat
    // interlock) to the generated lanes.
    bool voiceLinksEnabled = false;
    // Hand edits of the grid (see drumgen_edit.hpp): a changed value is a new edit, 0 is none.
    std::array<int, kGridEditSlots> gridEdits {};
};

struct DrumStepCell {
    std::uint8_t velocity = 0;
    std::uint8_t flags = 0;
};

struct DrumLaneState {
    std::int32_t midiNote = 0;
    std::array<DrumStepCell, kMaxPatternSteps> steps {};
};

struct PatternState {
    std::int32_t version = kPatternStateVersion;
    std::int32_t bars = 2;
    std::int32_t stepsPerBeat = 4;
    std::int32_t stepsPerBar = 16;
    std::int32_t totalSteps = 0;
    std::int32_t generationSerial = 0;
    ::downspout::Meter meter {};
    std::array<DrumLaneState, kLaneCount> lanes {};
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

struct ScheduledMidiEvent {
    MidiEventType type = MidiEventType::noteOn;
    std::uint32_t frame = 0;
    std::uint8_t channel = 0;
    std::uint8_t data1 = 0;
    std::uint8_t data2 = 0;
};

struct PendingNoteOff {
    bool active = false;
    int note = 0;
    int channel = 10;
    int remainingSamples = 0;
};

}  // namespace downspout::drumgen
