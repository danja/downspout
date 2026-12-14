#include "cadence_ai_state.hpp"
#include "cadence_engine.hpp"
#include "cadence_harmony.hpp"
#include "cadence_serialization.hpp"
#include "cadence_transport.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <vector>
#include "downspout/test_assert.h"
#include <cmath>
#include <string>

using namespace downspout::cadence;

namespace {

InputMidiEvent makeEvent(const std::uint32_t frame,
                         const std::uint8_t status,
                         const std::uint8_t data1,
                         const std::uint8_t data2)
{
    InputMidiEvent event {};
    event.frame = frame;
    event.size = 3;
    event.data[0] = status;
    event.data[1] = data1;
    event.data[2] = data2;
    return event;
}

void testHarmonyBuildFromCapture()
{
    std::array<SegmentCapture, kMaxSegments> capture {};
    capture[0].duration[0] = 1.0;
    capture[0].onset[0] = 1.4;
    capture[1].duration[2] = 1.0;
    capture[1].onset[2] = 1.3;
    capture[2].duration[4] = 1.0;
    capture[2].onset[4] = 1.2;
    capture[3].duration[7] = 1.0;
    capture[3].onset[7] = 1.5;

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;

    std::array<ChordSlot, kMaxSegments> slots {};
    const CadenceBuildOptions options {};
    const bool built = cadence_build_progression_from_capture(capture.data(), 4, controls, nullptr, 0, options, slots.data());
    assert(built);

    int validCount = 0;
    for (int i = 0; i < 4; ++i) {
        validCount += slots[i].valid ? 1 : 0;
    }
    assert(validCount >= 3);
}

void testSerializationRoundTrip()
{
    Controls controls = defaultControls();
    controls.key = 9;
    controls.scale = SCALE_DORIAN;
    controls.cycle_bars = 3;
    controls.granularity = GRANULARITY_BAR;
    controls.complexity = 0.72f;
    controls.movement = 0.48f;
    controls.color = 0.83f;
    controls.chord_size = CHORD_SIZE_SEVENTHS;
    controls.note_length = 0.66f;
    controls.reg = REGISTER_HIGH;
    controls.spread = 0.74f;
    controls.arpeggio = 0.52f;
    controls.pass_input = false;
    controls.output_channel = 5;
    controls.action_learn = 12;
    controls.vary = 0.41f;
    controls.comp = 0.33f;

    const auto controlsRoundTrip = deserializeControls(serializeControls(controls));
    assert(controlsRoundTrip.has_value());
    assert(controlsRoundTrip->key == 9);
    assert(controlsRoundTrip->scale == SCALE_DORIAN);
    assert(controlsRoundTrip->cycle_bars == 3);
    assert(std::fabs(controlsRoundTrip->note_length - 0.66f) < 1e-6f);
    assert(std::fabs(controlsRoundTrip->color - 0.83f) < 1e-6f);
    assert(std::fabs(controlsRoundTrip->spread - 0.74f) < 1e-6f);
    assert(std::fabs(controlsRoundTrip->arpeggio - 0.52f) < 1e-6f);
    assert(!controlsRoundTrip->pass_input);
    assert(controlsRoundTrip->output_channel == 5);

    ProgressionState progression;
    progression.segmentCount = 2;
    progression.ready = true;
    progression.slots[0].valid = true;
    progression.slots[0].root_pc = 0;
    progression.slots[0].quality = QUALITY_MINOR;
    progression.slots[0].note_count = 3;
    progression.slots[0].velocity = 96;
    progression.slots[0].notes = {48, 51, 55, 0};

    progression.slots[1].valid = true;
    progression.slots[1].root_pc = 7;
    progression.slots[1].quality = QUALITY_MAJOR;
    progression.slots[1].note_count = 3;
    progression.slots[1].velocity = 92;
    progression.slots[1].notes = {55, 59, 62, 0};

    const auto progressionRoundTrip = deserializeProgressionState(serializeProgressionState(progression));
    assert(progressionRoundTrip.has_value());
    assert(progressionRoundTrip->segmentCount == 2);
    assert(progressionRoundTrip->ready);
    assert(progressionRoundTrip->slots[0].valid);
    assert(progressionRoundTrip->slots[1].root_pc == 7);

    VariationState variation = defaultVariationState();
    variation.completed_cycles = 7;
    variation.last_mutation_cycle = 6;
    variation.mutation_serial = 3;
    const auto variationRoundTrip = deserializeVariationState(serializeVariationState(variation));
    assert(variationRoundTrip.has_value());
    assert(variationRoundTrip->completed_cycles == 7);
    assert(variationRoundTrip->mutation_serial == 3);
}

void testHighColorFavorsJazzCadenceRoles()
{
    // Provide melodically meaningful capture data to drive a ii-V-I in C.
    // Segment 0 uniform; segments 1/2/3 emphasise D/G/C as dominant pitches
    // so the root-preference scoring aligns with the jazz-cadence bonuses.
    std::array<SegmentCapture, kMaxSegments> capture {};
    for (int s = 0; s < 4; ++s)
        for (int pc = 0; pc < 12; ++pc)
            capture[static_cast<std::size_t>(s)].duration[static_cast<std::size_t>(pc)] = 0.02f;
    capture[1].duration[2] = 0.20f;  // D-heavy → ii (Dm7)
    capture[2].duration[7] = 0.20f;  // G-heavy → V (G7)
    capture[3].duration[0] = 0.20f;  // C-heavy → I (Cmaj7)

    Controls controls = defaultControls();
    controls.key = 0;
    controls.scale = SCALE_BEBOP_MAJOR;
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.chord_size = CHORD_SIZE_SEVENTHS;
    controls.complexity = 0.82f;
    controls.movement = 0.78f;
    controls.color = 1.0f;

    std::array<ChordSlot, kMaxSegments> slots {};
    const CadenceBuildOptions options {};
    const bool built = cadence_build_progression_from_capture(capture.data(), 4, controls, nullptr, 0, options, slots.data());

    assert(built);
    assert(slots[1].valid);
    assert(slots[2].valid);
    assert(slots[3].valid);
    assert(slots[1].root_pc == 2);
    assert(slots[1].quality == QUALITY_MIN7 || slots[1].quality == QUALITY_MINOR);
    assert(slots[2].root_pc == 7);
    assert(slots[2].quality == QUALITY_DOM7);
    assert(slots[3].root_pc == 0);
    assert(slots[3].quality == QUALITY_MAJ7 || slots[3].quality == QUALITY_MAJOR);
}

void testHighColorFavorsCircleOfFifthsAndSuspendedDominant()
{
    // Melodic emphasis on each root so the root-preference scoring reinforces
    // the classical circle-of-fifths bonuses: Am→Dm→Gsus4→C.
    std::array<SegmentCapture, kMaxSegments> capture {};
    for (int s = 0; s < 4; ++s)
        for (int pc = 0; pc < 12; ++pc)
            capture[static_cast<std::size_t>(s)].duration[static_cast<std::size_t>(pc)] = 0.02f;
    capture[0].duration[9] = 0.20f;  // A-heavy → vi (Am)
    capture[1].duration[2] = 0.20f;  // D-heavy → ii (Dm)
    capture[2].duration[7] = 0.20f;  // G-heavy → V (Gsus4)
    capture[3].duration[0] = 0.20f;  // C-heavy → I (C)

    Controls controls = defaultControls();
    controls.key = 0;
    controls.scale = SCALE_MAJOR;
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.chord_size = CHORD_SIZE_TRIADS;
    controls.complexity = 0.90f;
    controls.movement = 0.88f;
    controls.color = 1.0f;

    std::array<ChordSlot, kMaxSegments> slots {};
    const CadenceBuildOptions options {};
    const bool built = cadence_build_progression_from_capture(capture.data(), 4, controls, nullptr, 0, options, slots.data());

    assert(built);
    assert(slots[0].valid);
    assert(slots[1].valid);
    assert(slots[2].valid);
    assert(slots[3].valid);
    assert(slots[0].root_pc == 9);
    assert(slots[0].quality == QUALITY_MINOR);
    assert(slots[1].root_pc == 2);
    assert(slots[1].quality == QUALITY_MINOR);
    assert(slots[2].root_pc == 7);
    assert(slots[2].quality == QUALITY_SUS4);
    assert(slots[3].root_pc == 0);
    assert(slots[3].quality == QUALITY_MAJOR);
}

void testExtendedChordSizeBuildsExtensionVoicings()
{
    std::array<SegmentCapture, kMaxSegments> capture {};
    capture[0].duration[0] = 1.0;
    capture[0].duration[4] = 0.8;
    capture[0].duration[7] = 0.7;
    capture[0].duration[11] = 0.5;
    capture[0].duration[2] = 0.45;
    capture[0].onset[0] = 1.0;
    capture[0].onset[4] = 0.6;
    capture[0].onset[7] = 0.6;
    capture[0].onset[11] = 0.4;
    capture[0].onset[2] = 0.4;

    Controls controls = defaultControls();
    controls.key = 0;
    controls.scale = SCALE_BEBOP_MAJOR;
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BAR;
    controls.chord_size = CHORD_SIZE_EXTENDED;
    controls.complexity = 1.0f;
    controls.color = 1.0f;

    std::array<ChordSlot, kMaxSegments> slots {};
    const CadenceBuildOptions options {};
    const bool built = cadence_build_progression_from_capture(capture.data(), 1, controls, nullptr, 0, options, slots.data());

    assert(built);
    assert(slots[0].valid);
    assert(slots[0].note_count > 4);

    ProgressionState progression;
    progression.segmentCount = 1;
    progression.ready = true;
    progression.slots[0] = slots[0];

    const auto roundTrip = deserializeProgressionState(serializeProgressionState(progression));
    assert(roundTrip.has_value());
    assert(roundTrip->slots[0].quality == slots[0].quality);
    assert(roundTrip->slots[0].note_count == slots[0].note_count);
    assert(roundTrip->slots[0].notes[4] == slots[0].notes[4]);
}

void testAiStateSummaryIncludesProgressionContext()
{
    Controls controls = defaultControls();
    controls.key = 0;
    controls.scale = SCALE_BEBOP_MAJOR;
    controls.chord_size = CHORD_SIZE_EXTENDED;
    controls.color = 0.85f;
    controls.spread = 0.45f;
    controls.arpeggio = 0.25f;

    ProgressionState progression;
    progression.ready = true;
    progression.segmentCount = 2;
    progression.slots[0].valid = true;
    progression.slots[0].root_pc = 2;
    progression.slots[0].quality = QUALITY_MIN9;
    progression.slots[0].note_count = 5;
    progression.slots[0].notes = {50, 53, 57, 60, 64, 0};
    progression.slots[1].valid = true;
    progression.slots[1].root_pc = 7;
    progression.slots[1].quality = QUALITY_DOM13;
    progression.slots[1].note_count = 6;
    progression.slots[1].notes = {55, 59, 62, 65, 69, 76};

    const std::string summary = summarizeCadenceAiState(controls, progression);
    assert(summary.find("\"plugin\":\"cadence\"") != std::string::npos);
    assert(summary.find("\"scale\":\"bebop_major\"") != std::string::npos);
    assert(summary.find("\"chord_size\":\"extended\"") != std::string::npos);
    assert(summary.find("\"progression_ready\":true") != std::string::npos);
    assert(summary.find("\"quality\":\"minor_9\"") != std::string::npos);
    assert(summary.find("\"quality\":\"dominant_13\"") != std::string::npos);
    assert(summary.find("\"notes\":[55,59,62,65,69,76]") != std::string::npos);
}

void testSpreadControlWidensVoicings()
{
    std::array<SegmentCapture, kMaxSegments> capture {};
    capture[0].duration[0] = 1.0;
    capture[0].duration[4] = 0.9;
    capture[0].duration[7] = 0.8;
    capture[0].onset[0] = 1.0;
    capture[0].onset[4] = 0.8;
    capture[0].onset[7] = 0.8;

    Controls closeControls = defaultControls();
    closeControls.key = 0;
    closeControls.scale = SCALE_MAJOR;
    closeControls.cycle_bars = 1;
    closeControls.granularity = GRANULARITY_BAR;
    closeControls.spread = 0.0f;

    Controls wideControls = closeControls;
    wideControls.spread = 1.0f;

    std::array<ChordSlot, kMaxSegments> closeSlots {};
    std::array<ChordSlot, kMaxSegments> wideSlots {};
    const CadenceBuildOptions options {};

    assert(cadence_build_progression_from_capture(capture.data(), 1, closeControls, nullptr, 0, options, closeSlots.data()));
    assert(cadence_build_progression_from_capture(capture.data(), 1, wideControls, nullptr, 0, options, wideSlots.data()));
    assert(closeSlots[0].valid);
    assert(wideSlots[0].valid);

    const int closeRange = closeSlots[0].notes[closeSlots[0].note_count - 1] - closeSlots[0].notes[0];
    const int wideRange = wideSlots[0].notes[wideSlots[0].note_count - 1] - wideSlots[0].notes[0];
    assert(wideRange > closeRange);
}

void testStoppedTransportPassThrough()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.pass_input = true;
    const InputMidiEvent event = makeEvent(0, 0x90, 60, 100);

    TransportSnapshot transport;
    transport.valid = false;

    const BlockResult result = processBlock(state, controls, transport, 256, 48000.0, &event, 1);
    assert(!result.ready);
    assert(result.eventCount == 1);
    assert(result.events[0].size == 3);
    assert(result.events[0].data[0] == 0x90);
    assert(result.events[0].data[1] == 60);
    assert(result.events[0].data[2] == 100);
}

void testTransportFallbackKeepsSegmentModesDistinct()
{
    Controls controls = defaultControls();
    controls.cycle_bars = 2;

    // DPF can report a valid BBT with zero meter/tempo. The source plugin
    // falls back to 4/4 at 120 BPM; all three grids must stay distinct.
    const double beatsPerBar = cadence_valid_beats_per_bar(0.0);
    const double bpm = cadence_valid_bpm(0.0);
    assert(beatsPerBar == 4.0);
    assert(bpm == 120.0);

    controls.granularity = GRANULARITY_BEAT;
    assert(cadence_segment_count_for_controls(controls, beatsPerBar) == 8);
    controls.granularity = GRANULARITY_HALF_BAR;
    assert(cadence_segment_count_for_controls(controls, beatsPerBar) == 4);
    controls.granularity = GRANULARITY_BAR;
    assert(cadence_segment_count_for_controls(controls, beatsPerBar) == 2);

    assert(cadence_valid_beats_per_bar(3.0) == 3.0);
    assert(cadence_valid_bpm(90.0) == 90.0);
}

void testEngineLearnsAndEmitsOnNextCycle()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.pass_input = false;
    controls.output_channel = 1;

    constexpr std::uint32_t frameCount = 96000;
    const std::array<InputMidiEvent, 8> firstCycle = {{
        makeEvent(0, 0x90, 60, 100),
        makeEvent(24000, 0x80, 60, 0),
        makeEvent(24000, 0x90, 64, 100),
        makeEvent(48000, 0x80, 64, 0),
        makeEvent(48000, 0x90, 67, 100),
        makeEvent(72000, 0x80, 67, 0),
        makeEvent(72000, 0x90, 69, 100),
        makeEvent(95999, 0x80, 69, 0),
    }};

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.bar = 0.0;
    transport.barBeat = 0.0;
    transport.beatsPerBar = 4.0;
    transport.bpm = 120.0;

    const BlockResult learned = processBlock(state,
                                             controls,
                                             transport,
                                             frameCount,
                                             48000.0,
                                             firstCycle.data(),
                                             static_cast<std::uint32_t>(firstCycle.size()));
    assert(learned.ready);
    assert(state.ready);

    transport.bar = 1.0;
    transport.barBeat = 0.0;

    const BlockResult playback = processBlock(state,
                                              controls,
                                              transport,
                                              24000,
                                              48000.0,
                                              nullptr,
                                              0);
    assert(playback.ready);

    bool sawNoteOn = false;
    for (int i = 0; i < playback.eventCount; ++i) {
        if ((playback.events[i].data[0] & 0xF0) == 0x90 && playback.events[i].size >= 3 && playback.events[i].data[2] > 0) {
            sawNoteOn = true;
            break;
        }
    }
    assert(sawNoteOn);
}

void testLearnCounterRetriggersLearning()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.pass_input = false;
    controls.output_channel = 1;

    constexpr std::uint32_t frameCount = 96000;
    const std::array<InputMidiEvent, 8> cycle = {{
        makeEvent(0, 0x90, 60, 100),
        makeEvent(24000, 0x80, 60, 0),
        makeEvent(24000, 0x90, 64, 100),
        makeEvent(48000, 0x80, 64, 0),
        makeEvent(48000, 0x90, 67, 100),
        makeEvent(72000, 0x80, 67, 0),
        makeEvent(72000, 0x90, 69, 100),
        makeEvent(95999, 0x80, 69, 0),
    }};

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.bar = 0.0;
    transport.barBeat = 0.0;
    transport.beatsPerBar = 4.0;
    transport.bpm = 120.0;

    const BlockResult learned = processBlock(state,
                                             controls,
                                             transport,
                                             frameCount,
                                             48000.0,
                                             cycle.data(),
                                             static_cast<std::uint32_t>(cycle.size()));
    assert(learned.ready);
    assert(state.haveLearnedCapture);

    // The panel sends a monotonically increasing Learn request rather than a
    // trigger pulse (VST3 suppresses UI writes to trigger parameters).
    ++controls.action_learn;
    transport.bar = 1.0;
    transport.barBeat = 0.0;

    const BlockResult cleared = processBlock(state,
                                             controls,
                                             transport,
                                             24000,
                                             48000.0,
                                             nullptr,
                                             0);
    assert(!cleared.ready);
    assert(!state.ready);
    assert(!state.haveLearnedCapture);
}

void testEngineLearnsFromSparseBassInput()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.pass_input = false;

    const std::array<InputMidiEvent, 2> bassNote = {{
        makeEvent(0, 0x90, 36, 64),
        makeEvent(12000, 0x80, 36, 0),
    }};

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.bar = 0.0;
    transport.barBeat = 0.0;
    transport.beatsPerBar = 4.0;
    transport.bpm = 120.0;

    const BlockResult learned = processBlock(state,
                                             controls,
                                             transport,
                                             96000,
                                             48000.0,
                                             bassNote.data(),
                                             static_cast<std::uint32_t>(bassNote.size()));
    assert(learned.ready);
    assert(state.ready);
    assert(state.haveLearnedCapture);
}

void testHarmonyChangeKeepsLearnedProgressionReady()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.pass_input = false;
    controls.output_channel = 1;

    constexpr std::uint32_t frameCount = 96000;
    const std::array<InputMidiEvent, 8> firstCycle = {{
        makeEvent(0, 0x90, 60, 100),
        makeEvent(24000, 0x80, 60, 0),
        makeEvent(24000, 0x90, 64, 100),
        makeEvent(48000, 0x80, 64, 0),
        makeEvent(48000, 0x90, 67, 100),
        makeEvent(72000, 0x80, 67, 0),
        makeEvent(72000, 0x90, 69, 100),
        makeEvent(95999, 0x80, 69, 0),
    }};

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.bar = 0.0;
    transport.barBeat = 0.0;
    transport.beatsPerBar = 4.0;
    transport.bpm = 120.0;

    const BlockResult learned = processBlock(state,
                                             controls,
                                             transport,
                                             frameCount,
                                             48000.0,
                                             firstCycle.data(),
                                             static_cast<std::uint32_t>(firstCycle.size()));
    assert(learned.ready);
    assert(state.haveLearnedCapture);

    controls.color = 1.0f;
    transport.bar = 1.0;
    transport.barBeat = 0.0;

    const BlockResult changed = processBlock(state,
                                             controls,
                                             transport,
                                             24000,
                                             48000.0,
                                             nullptr,
                                             0);
    assert(changed.ready);
    assert(state.ready);
    assert(state.playbackSegmentCount == 4);
}

void testRestoredProgressionSurvivesVoicingChange()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.output_channel = 1;

    state.ready = true;
    state.baseSegmentCount = 4;
    state.playbackSegmentCount = 4;
    for (int i = 0; i < 4; ++i) {
        ChordSlot& slot = state.baseProgression[static_cast<std::size_t>(i)];
        slot.valid = true;
        slot.root_pc = static_cast<std::uint8_t>((i * 2) % 12);
        slot.quality = QUALITY_MINOR;
        slot.note_count = 3;
        slot.velocity = 96;
        slot.notes = {60, 63, 67, 0, 0, 0};
        state.playback[static_cast<std::size_t>(i)] = slot;
    }
    state.haveLearnedCapture = false;
    state.controlsInitialized = true;
    state.previousControls = controls;

    controls.spread = 1.0f;

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.bar = 0.0;
    transport.barBeat = 0.0;
    transport.beatsPerBar = 4.0;
    transport.bpm = 120.0;

    const BlockResult changed = processBlock(state, controls, transport, 24000, 48000.0, nullptr, 0);
    assert(changed.ready);
    assert(state.ready);
    assert(state.baseSegmentCount == 4);
    assert(state.playbackSegmentCount == 4);
}

void testArpeggioCanEmitSingleNotes()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.pass_input = false;
    controls.output_channel = 1;
    controls.comp = 1.0f;
    controls.arpeggio = 1.0f;

    state.ready = true;
    state.playbackSegmentCount = 4;
    state.baseSegmentCount = 4;
    for (int i = 0; i < 4; ++i) {
        ChordSlot& slot = state.playback[static_cast<std::size_t>(i)];
        slot.valid = true;
        slot.root_pc = 0;
        slot.quality = QUALITY_MAJ7;
        slot.note_count = 4;
        slot.velocity = 96;
        slot.notes = {60, 64, 67, 71};
        state.baseProgression[static_cast<std::size_t>(i)] = slot;
    }
    state.controlsInitialized = true;
    state.previousControls = controls;

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.bar = 0.0;
    transport.barBeat = 0.0;
    transport.beatsPerBar = 4.0;
    transport.bpm = 120.0;

    const BlockResult result = processBlock(state, controls, transport, 96000, 48000.0, nullptr, 0);
    assert(result.ready);

    for (int i = 0; i < result.eventCount; ++i) {
        const ScheduledMidiEvent& event = result.events[static_cast<std::size_t>(i)];
        if (event.size < 3 || (event.data[0] & 0xF0) != 0x90 || event.data[2] == 0)
            continue;

        int notesAtFrame = 0;
        for (int j = 0; j < result.eventCount; ++j) {
            const ScheduledMidiEvent& candidate = result.events[static_cast<std::size_t>(j)];
            if (candidate.frame == event.frame &&
                candidate.size >= 3 &&
                (candidate.data[0] & 0xF0) == 0x90 &&
                candidate.data[2] > 0) {
                ++notesAtFrame;
            }
        }
        assert(notesAtFrame == 1);
    }
}

}  // namespace

void testConductorCcSet()
{
    using namespace downspout::cadence;
    Controls controls;
    const Controls defaults = controls;

    // CC 21-23 write their control across 0..1; the value is clamped; unused CCs are reported as not handled.
    assert(applyConductorCc(controls, 21, 0) && controls.complexity == 0.0f);
    assert(applyConductorCc(controls, 21, 127) && controls.complexity == 1.0f);
    assert(applyConductorCc(controls, 21, 64) && std::fabs(controls.complexity - 64.0f / 127.0f) < 1e-6f);
    assert(applyConductorCc(controls, 22, 127) && controls.movement == 1.0f);
    assert(applyConductorCc(controls, 23, 127) && controls.vary == 1.0f);
    assert(applyConductorCc(controls, 21, 500) && controls.complexity == 1.0f);
    assert(applyConductorCc(controls, 21, -5) && controls.complexity == 0.0f);
    assert(!applyConductorCc(controls, 20, 64));  // Scene is not used
    assert(!applyConductorCc(controls, 7, 64));

    // The other controls are untouched by those three.
    Controls only = defaults;
    assert(applyConductorCc(only, 22, 100));
    assert(only.complexity == defaults.complexity && only.vary == defaults.vary && only.key == defaults.key);

    // CC 24 relearns, and only at 127.
    Controls reset = defaults;
    assert(applyConductorCc(reset, 24, 100) && reset.action_learn == defaults.action_learn);
    assert(applyConductorCc(reset, 24, 127) && reset.action_learn == defaults.action_learn + 1);
    assert(applyConductorCc(reset, 24, 127) && reset.action_learn == defaults.action_learn + 2);

    // After clamping, every written control is still in range.
    Controls wild = defaults;
    assert(applyConductorCc(wild, 21, 127));
    assert(applyConductorCc(wild, 22, 0));
    const Controls clamped = clampControls(wild);
    assert(clamped.complexity == 1.0f && clamped.movement == 0.0f);
}

// ---- Chords against the input (v0.2) ----------------------------------------------------------------------------

struct TestNote {
    double start = 0.0;
    double length = 0.5;
    int note = 60;
};

constexpr int kMinorScale[] = {0, 2, 3, 5, 7, 8, 10};
// Progressions as C natural minor scale degrees (0 = i), one chord per half bar.
constexpr int kWrittenProgressions[][4] = {{0, 3, 4, 0}, {0, 5, 2, 6}, {0, 3, 6, 2}, {0, 5, 3, 4},
                                           {0, 6, 5, 4}, {3, 4, 0, 0}, {0, 2, 5, 4}, {5, 6, 0, 0}};

int minorPc(const int degree)
{
    return kMinorScale[((degree % 7) + 7) % 7];
}

// A stepwise eighth-note melody (about F4-A5) over a written progression: chord notes on the beats, a neighbour
// note (not in the chord) between them.
std::vector<TestNote> melodyOver(const int progression, const unsigned seed)
{
    std::vector<TestNote> melody;
    unsigned x = seed * 2654435761u + static_cast<unsigned>(progression);
    const auto roll = [&x](const int n) {
        x = x * 1103515245u + 12345u;
        return static_cast<int>((x >> 16) % static_cast<unsigned>(n));
    };
    int last = 72;
    for (int segment = 0; segment < 4; ++segment) {
        const int degree = kWrittenProgressions[progression][segment];
        for (int eighth = 0; eighth < 4; ++eighth) {
            const int chordTone = degree + 2 * roll(3);
            const int d = eighth % 2 == 0 ? chordTone : chordTone + (roll(2) != 0 ? 1 : -1);
            int note = 60 + minorPc(d);
            while (note < last - 6) note += 12;
            while (note > last + 6) note -= 12;
            while (note < 65) note += 12;
            while (note > 81) note -= 12;
            last = note;
            melody.push_back({segment * 2.0 + eighth * 0.5, 0.5, note});
        }
    }
    return melody;
}

// A bass line on the written roots (C2-G2), the fifth or octave on beat 2 and the third on its "and".
std::vector<TestNote> bassOver(const int progression, const unsigned seed)
{
    std::vector<TestNote> bass;
    unsigned x = seed * 2654435761u + static_cast<unsigned>(progression);
    for (int segment = 0; segment < 4; ++segment) {
        const int degree = kWrittenProgressions[progression][segment];
        int root = 36 + minorPc(degree);
        if (root > 43) root -= 12;
        x = x * 1103515245u + 12345u;
        const int third = minorPc(degree + 2) - minorPc(degree);
        bass.push_back({segment * 2.0, 0.5, root});
        bass.push_back({segment * 2.0 + 1.0, 0.5, ((x >> 16) & 1u) != 0 ? root + 7 : root + 12});
        bass.push_back({segment * 2.0 + 1.5, 0.5, root + (third < 0 ? third + 12 : third)});
    }
    return bass;
}

// Learns one 2-bar cycle (half-bar segments) and returns the engine holding the progression.
EngineState learnCycle(const Controls& controls, const std::vector<TestNote>& notes)
{
    EngineState state;
    activate(state);
    std::vector<InputMidiEvent> events;
    for (const TestNote& n : notes) {
        events.push_back(makeEvent(static_cast<std::uint32_t>(n.start * 24000.0), 0x90, static_cast<std::uint8_t>(n.note), 100));
        events.push_back(makeEvent(static_cast<std::uint32_t>((n.start + n.length) * 24000.0) - 1, 0x80, static_cast<std::uint8_t>(n.note), 0));
    }
    std::stable_sort(events.begin(), events.end(), [](const InputMidiEvent& a, const InputMidiEvent& b) { return a.frame < b.frame; });
    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.beatsPerBar = 4.0;
    transport.beatType = 4.0;
    transport.bpm = 120.0;
    (void)processBlock(state, controls, transport, 192000, 48000.0, events.data(), static_cast<std::uint32_t>(events.size()));
    transport.bar = 2.0;
    (void)processBlock(state, controls, transport, 64, 48000.0, nullptr, 0);
    assert(state.ready);
    assert(state.playbackSegmentCount == 4);
    return state;
}

Controls chordTestControls()
{
    Controls controls = defaultControls();
    controls.pass_input = false;
    controls.cycle_bars = 2;
    controls.granularity = GRANULARITY_HALF_BAR;
    return controls;
}

// v0.1, on these 80 melodies: 80 % of the beat notes were in the chord chosen (passing notes counted as much as
// beat notes), 33 % of the beat notes had no chord note at or above them, root-position triads were opened by an
// octave at Spread 0, and voices moved 1.9 st per change. v0.2: 93 %, 92 %, close triads, 1.2 st.
void testChordsFitTheBeatNotesAndSitUnderTheMelody()
{
    const Controls controls = chordTestControls();
    int beatNotes = 0, inChord = 0, clear = 0, moves = 0, motion = 0, bigMoves = 0, triads = 0, closeTriads = 0;
    for (int progression = 0; progression < 8; ++progression) {
        for (unsigned seed = 1; seed <= 10; ++seed) {
            const std::vector<TestNote> melody = melodyOver(progression, seed);
            const EngineState state = learnCycle(controls, melody);
            for (int s = 0; s < 4; ++s) {
                const ChordSlot& slot = state.playback[static_cast<std::size_t>(s)];
                assert(slot.valid && slot.note_count > 0);
                int mask = 0;
                for (int i = 0; i < slot.note_count; ++i)
                    mask |= 1 << (slot.notes[static_cast<std::size_t>(i)] % 12);
                const int top = slot.notes[static_cast<std::size_t>(slot.note_count - 1)];
                if (slot.note_count == 3) {
                    ++triads;
                    closeTriads += top - slot.notes[0] <= 10 ? 1 : 0;  // close, sus inversions included; opened ones span 16+
                }
                for (const TestNote& n : melody) {
                    if (n.start < s * 2.0 || n.start >= s * 2.0 + 2.0 || std::fmod(n.start, 1.0) > 1e-9)
                        continue;
                    ++beatNotes;
                    inChord += (mask >> (n.note % 12)) & 1;
                    clear += n.note > top ? 1 : 0;
                }
                if (s > 0) {
                    const ChordSlot& previous = state.playback[static_cast<std::size_t>(s - 1)];
                    const int voices = std::min(slot.note_count, previous.note_count);
                    for (int i = 0; i < voices; ++i) {
                        const int move = std::abs(slot.notes[static_cast<std::size_t>(i)] - previous.notes[static_cast<std::size_t>(i)]);
                        motion += move;
                        bigMoves += move > 7 ? 1 : 0;
                        ++moves;
                    }
                }
            }
        }
    }
    assert(inChord * 1000 >= beatNotes * 920);   // 597 of 640; 584 with held time unweighted, 512 with no metre
    assert(clear * 100 >= beatNotes * 85);
    assert(closeTriads == triads);
    assert(motion * 10 <= moves * 15);   // at most 1.5 st a voice
    assert(bigMoves == 0);
}

// Over a bass line the chords keep above it: v0.1 put a chord note at or under the bass's beat notes 37 % of the
// time in the low register; v0.2 17 %.
void testChordsSitOverABassLine()
{
    Controls controls = chordTestControls();
    controls.reg = REGISTER_LOW;
    int beatNotes = 0, under = 0;
    for (int progression = 0; progression < 8; ++progression) {
        for (unsigned seed = 1; seed <= 10; ++seed) {
            const std::vector<TestNote> bass = bassOver(progression, seed);
            const EngineState state = learnCycle(controls, bass);
            for (int s = 0; s < 4; ++s) {
                const ChordSlot& slot = state.playback[static_cast<std::size_t>(s)];
                for (const TestNote& n : bass) {
                    if (n.start < s * 2.0 || n.start >= s * 2.0 + 2.0 || std::fmod(n.start, 1.0) > 1e-9)
                        continue;
                    ++beatNotes;
                    under += n.note < slot.notes[0] ? 1 : 0;
                }
            }
        }
    }
    assert(under * 100 >= beatNotes * 75);
}

// Comp hits sit on the sixteenth grid (v0.1: 398 of 419 off it at Comp 1); low Comp keeps the downbeat, and higher
// Comp still plays some (7 of 32 at 0.6, 20 of 64 at 1.0 here).
void testCompHitsStayOnTheGrid()
{
    for (const float comp : {0.3f, 0.6f, 1.0f}) {
        Controls controls = chordTestControls();
        controls.comp = comp;
        int hits = 0, offGrid = 0, downbeats = 0;
        for (int progression = 0; progression < 8; ++progression) {
            const std::vector<TestNote> melody = melodyOver(progression, 3);
            const EngineState state = learnCycle(controls, melody);
            for (int s = 0; s < 4; ++s) {
                CompPlaybackState plan;
                cadence_plan_segment_comp(&state.learnedCapture[static_cast<std::size_t>(s)], controls,
                                          &state.playback[static_cast<std::size_t>(s)], s, s * 2.0, 2.0,
                                          977u * static_cast<unsigned>(progression + 1) + static_cast<unsigned>(s), &plan);
                for (int h = 0; h < plan.hit_count; ++h) {
                    const double sixteenths = (plan.hits[static_cast<std::size_t>(h)].beat - s * 2.0) * 4.0;
                    ++hits;
                    offGrid += std::fabs(sixteenths - std::round(sixteenths)) > 1e-6 ? 1 : 0;
                    downbeats += std::fabs(sixteenths) < 1e-6 ? 1 : 0;
                }
            }
        }
        assert(hits >= 32);
        assert(offGrid == 0);
        if (comp < 0.5f)
            assert(downbeats == hits);
        else
            assert(downbeats > 0);   // the input's downbeat onsets answer on the downbeat, not a sixteenth late
    }
}

void testClearedCaptureHasNoRegister()
{
    std::array<SegmentCapture, 2> capture {};
    capture[0].low = 60;
    capture[0].beat_high = 72;
    cadence_clear_capture(capture.data(), 2);
    assert(capture[0].low == -1 && capture[0].high == -1 && capture[0].beat_low == -1 && capture[0].beat_high == -1);
}

int main()
{
    testConductorCcSet();
    testHarmonyBuildFromCapture();
    testSerializationRoundTrip();
    testHighColorFavorsJazzCadenceRoles();
    testHighColorFavorsCircleOfFifthsAndSuspendedDominant();
    testExtendedChordSizeBuildsExtensionVoicings();
    testAiStateSummaryIncludesProgressionContext();
    testSpreadControlWidensVoicings();
    testStoppedTransportPassThrough();
    testTransportFallbackKeepsSegmentModesDistinct();
    testEngineLearnsAndEmitsOnNextCycle();
    testLearnCounterRetriggersLearning();
    testEngineLearnsFromSparseBassInput();
    testHarmonyChangeKeepsLearnedProgressionReady();
    testRestoredProgressionSurvivesVoicingChange();
    testArpeggioCanEmitSingleNotes();
    testChordsFitTheBeatNotesAndSitUnderTheMelody();
    testChordsSitOverABassLine();
    testCompHitsStayOnTheGrid();
    testClearedCaptureHasNoRegister();
    return 0;
}
