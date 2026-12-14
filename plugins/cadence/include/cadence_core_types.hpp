#pragma once

#include "downspout/meter.hpp"

#include <array>
#include <cstdint>

namespace downspout::cadence {

inline constexpr int kMaxSegments = 32;
inline constexpr int kMaxChordNotes = 6;
inline constexpr int kMaxCandidates = 192;
inline constexpr int kTimingBins = 8;
inline constexpr int kMaxCompHits = 4;
inline constexpr int kProgressionStateVersion = 2;
inline constexpr int kVariationStateVersion = 1;
inline constexpr int kMaxMidiMessageData = 4;
inline constexpr int kMaxScheduledMidiEvents = 2048;
inline constexpr double kBeatEpsilon = 1e-6;

inline constexpr int CADENCE_MAX_SEGMENTS = kMaxSegments;
inline constexpr int CADENCE_MAX_CHORD_NOTES = kMaxChordNotes;
inline constexpr int CADENCE_MAX_CANDIDATES = kMaxCandidates;
inline constexpr int CADENCE_TIMING_BINS = kTimingBins;
inline constexpr int CADENCE_MAX_COMP_HITS = kMaxCompHits;
inline constexpr int CADENCE_PROGRESSION_STATE_VERSION = kProgressionStateVersion;
inline constexpr int CADENCE_VARIATION_STATE_VERSION = kVariationStateVersion;
inline constexpr double CADENCE_BEAT_EPSILON = kBeatEpsilon;

enum ScaleId {
    SCALE_CHROMATIC = 0,
    SCALE_MAJOR,
    SCALE_IONIAN,
    SCALE_NAT_MINOR,
    SCALE_HARM_MINOR,
    SCALE_MELODIC_MINOR,
    SCALE_DORIAN,
    SCALE_PHRYGIAN,
    SCALE_LYDIAN,
    SCALE_MIXOLYDIAN,
    SCALE_LOCRIAN,
    SCALE_PHRYGIAN_DOMINANT,
    SCALE_NEO_MAJOR,
    SCALE_NEO_MINOR,
    SCALE_PENT_MAJOR,
    SCALE_PENT_MINOR,
    SCALE_BLUES,
    SCALE_WHOLE_TONE,
    SCALE_ALTERED,
    SCALE_HALF_WHOLE_DIMINISHED,
    SCALE_WHOLE_HALF_DIMINISHED,
    SCALE_BEBOP_DOMINANT,
    SCALE_BEBOP_MAJOR,
    SCALE_BEBOP_MINOR,
    SCALE_COUNT
};

enum GranularityMode {
    GRANULARITY_BEAT = 0,
    GRANULARITY_HALF_BAR,
    GRANULARITY_BAR
};

enum ChordSizeMode {
    CHORD_SIZE_TRIADS = 0,
    CHORD_SIZE_SEVENTHS,
    CHORD_SIZE_EXTENDED
};

enum RegisterMode {
    REGISTER_LOW = 0,
    REGISTER_MID,
    REGISTER_HIGH
};

enum QualityId {
    QUALITY_POWER = 0,
    QUALITY_MAJOR,
    QUALITY_MINOR,
    QUALITY_SUS2,
    QUALITY_SUS4,
    QUALITY_DIM,
    QUALITY_DOM7,
    QUALITY_MAJ7,
    QUALITY_MIN7,
    QUALITY_DOM9,
    QUALITY_MAJ9,
    QUALITY_MIN9,
    QUALITY_DOM13,
    QUALITY_MAJ13,
    QUALITY_MIN11
};

struct Controls {
    int key = 0;
    int scale = SCALE_NAT_MINOR;
    int cycle_bars = 2;
    int granularity = GRANULARITY_HALF_BAR;
    float complexity = 0.45f;
    float movement = 0.65f;
    float color = 0.0f;
    int chord_size = CHORD_SIZE_TRIADS;
    float note_length = 1.0f;
    int reg = REGISTER_MID;
    float spread = 0.0f;
    float arpeggio = 0.0f;
    bool pass_input = true;
    int output_channel = 0;
    int action_learn = 0;
    float vary = 0.0f;
    float comp = 0.0f;
};

struct SegmentCapture {
    std::array<double, 12> duration {};
    std::array<double, 12> onset {};
    std::array<double, kTimingBins> timing_bins {};
    double onset_total = 0.0;
    // The input's register: onset-weighted pitch, and the lowest and highest notes started (on a beat, and at all;
    // -1 when none), so chords can be voiced under a melody or over a bass line.
    double pitch_sum = 0.0;
    double pitch_weight = 0.0;
    int beat_low = -1;
    int beat_high = -1;
    int low = -1;
    int high = -1;
};

struct ChordSlot {
    bool valid = false;
    std::uint8_t root_pc = 0;
    std::uint8_t quality = 0;
    std::uint8_t note_count = 0;
    std::uint8_t velocity = 96;
    std::array<std::uint8_t, kMaxChordNotes> notes {};
};

struct ProgressionState {
    int version = kProgressionStateVersion;
    int segmentCount = 0;
    bool ready = false;
    std::array<ChordSlot, kMaxSegments> slots {};
};

struct VariationState {
    int version = kVariationStateVersion;
    std::int64_t completed_cycles = 0;
    std::int64_t last_mutation_cycle = 0;
    std::int32_t mutation_serial = 0;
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

struct MidiMessage {
    std::uint32_t frame = 0;
    std::uint8_t size = 0;
    std::array<std::uint8_t, kMaxMidiMessageData> data {};
};

using InputMidiEvent = MidiMessage;
using ScheduledMidiEvent = MidiMessage;

[[nodiscard]] inline constexpr Controls defaultControls() noexcept
{
    return Controls {};
}

[[nodiscard]] inline constexpr VariationState defaultVariationState() noexcept
{
    return VariationState {};
}

[[nodiscard]] inline int clampi(const int value, const int minValue, const int maxValue) noexcept
{
    return value < minValue ? minValue : (value > maxValue ? maxValue : value);
}

[[nodiscard]] inline float clampf(const float value, const float minValue, const float maxValue) noexcept
{
    return value < minValue ? minValue : (value > maxValue ? maxValue : value);
}

[[nodiscard]] inline double clampd(const double value, const double minValue, const double maxValue) noexcept
{
    return value < minValue ? minValue : (value > maxValue ? maxValue : value);
}

[[nodiscard]] inline Controls clampControls(const Controls& raw) noexcept
{
    Controls controls = raw;
    controls.key = clampi(controls.key, 0, 11);
    controls.scale = clampi(controls.scale, 0, SCALE_COUNT - 1);
    controls.cycle_bars = clampi(controls.cycle_bars, 1, 8);
    controls.granularity = clampi(controls.granularity, 0, 2);
    controls.complexity = clampf(controls.complexity, 0.0f, 1.0f);
    controls.movement = clampf(controls.movement, 0.0f, 1.0f);
    controls.color = clampf(controls.color, 0.0f, 1.0f);
    controls.chord_size = clampi(controls.chord_size, 0, 2);
    controls.note_length = clampf(controls.note_length, 0.10f, 1.0f);
    controls.reg = clampi(controls.reg, 0, 2);
    controls.spread = clampf(controls.spread, 0.0f, 1.0f);
    controls.arpeggio = clampf(controls.arpeggio, 0.0f, 1.0f);
    controls.output_channel = clampi(controls.output_channel, 0, 16);
    controls.action_learn = clampi(controls.action_learn, 0, 1048576);
    controls.vary = clampf(controls.vary, 0.0f, 1.0f);
    controls.comp = clampf(controls.comp, 0.0f, 1.0f);
    return controls;
}

// Conductor CC set (docs/midi-mapping.md): CC 21 Density -> complexity, 22 Energy -> movement, 23 Mutation -> vary, and
// CC 24 = 127 (Reset) relearns from the input. CC 20 (Scene) is not used. Returns true when `cc` is one of these.
[[nodiscard]] inline bool applyConductorCc(Controls& controls, const int cc, const int value) noexcept
{
    const int clamped = value < 0 ? 0 : (value > 127 ? 127 : value);
    const float unit = static_cast<float>(clamped) / 127.0f;
    switch (cc) {
    case 21: controls.complexity = unit; return true;
    case 22: controls.movement = unit; return true;
    case 23: controls.vary = unit; return true;
    case 24:
        if (clamped == 127) ++controls.action_learn;
        return true;
    default: return false;
    }
}

[[nodiscard]] inline bool harmonyControlsMatch(const Controls& a, const Controls& b) noexcept
{
    return a.key == b.key &&
           a.scale == b.scale &&
           a.cycle_bars == b.cycle_bars &&
           a.granularity == b.granularity &&
           (a.complexity - b.complexity < 0.0001f && a.complexity - b.complexity > -0.0001f) &&
           (a.movement - b.movement < 0.0001f && a.movement - b.movement > -0.0001f) &&
           (a.color - b.color < 0.0001f && a.color - b.color > -0.0001f) &&
           a.chord_size == b.chord_size &&
           a.reg == b.reg &&
           (a.spread - b.spread < 0.0001f && a.spread - b.spread > -0.0001f);
}

}  // namespace downspout::cadence
