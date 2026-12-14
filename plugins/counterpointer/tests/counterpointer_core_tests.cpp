#include <cmath>
#include "counterpointer_engine.hpp"
#include "counterpointer_serialization.hpp"
#include "counterpointer_transport.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <vector>
#include "downspout/test_assert.h"

using namespace downspout::counterpointer;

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

TransportSnapshot runningTransport(const double bar, const double barBeat = 0.0)
{
    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.bar = bar;
    transport.barBeat = barBeat;
    transport.beatsPerBar = 4.0;
    transport.beatType = 4.0;
    transport.bpm = 120.0;
    return transport;
}

bool hasNoteOn(const BlockResult& result)
{
    for (int i = 0; i < result.eventCount; ++i)
    {
        const ScheduledMidiEvent& event = result.events[static_cast<std::size_t>(i)];
        if (event.size >= 3 && (event.data[0] & 0xf0) == 0x90 && event.data[2] > 0)
            return true;
    }
    return false;
}

int countNoteOns(const BlockResult& result)
{
    int count = 0;
    for (int i = 0; i < result.eventCount; ++i)
    {
        const ScheduledMidiEvent& event = result.events[static_cast<std::size_t>(i)];
        if (event.size >= 3 && (event.data[0] & 0xf0) == 0x90 && event.data[2] > 0)
            ++count;
    }
    return count;
}

int firstNoteOnPitch(const BlockResult& result)
{
    for (int i = 0; i < result.eventCount; ++i)
    {
        const ScheduledMidiEvent& event = result.events[static_cast<std::size_t>(i)];
        if (event.size >= 3 && (event.data[0] & 0xf0) == 0x90 && event.data[2] > 0)
            return event.data[1];
    }
    return -1;
}

int firstActiveStepNote(const PhraseState& phrase, const int index)
{
    const PhraseStep& step = phrase.steps[static_cast<std::size_t>(index)];
    if (!step.active || step.hitCount <= 0)
        return -1;
    return step.hits[0].note;
}

int wrap12(const int value)
{
    int out = value % 12;
    if (out < 0)
        out += 12;
    return out;
}

bool pitchClassInScale(const int note, const int key, const int* intervals, const int intervalCount)
{
    const int rel = wrap12(note - key);
    for (int i = 0; i < intervalCount; ++i)
    {
        if (intervals[i] == rel)
            return true;
    }
    return false;
}

void testTransportHelpers()
{
    Controls controls = defaultControls();
    controls.cycle_bars = 2;
    controls.granularity = GRANULARITY_BEAT;
    assert(counterpointer_segment_count_for_controls(controls, 4.0) == 8);
    assert(counterpointer_segment_index_for_time(controls, 4.0, 8, 0.0) == 0);
    assert(counterpointer_segment_index_for_time(controls, 4.0, 8, 3.25) == 3);
    assert(counterpointer_segment_index_for_time(controls, 4.0, 8, 7.99) == 7);
}

void testScaleIdsStayAppendOnly()
{
    // Ordinals are serialised in host state — any insertion breaks saved projects.
    // When adding scales, append before SCALE_COUNT and update these pins.
    assert(SCALE_CHROMATIC         == 0);
    assert(SCALE_MAJOR             == 1);
    assert(SCALE_PHRYGIAN          == 7);
    assert(SCALE_LOCRIAN           == 10);
    assert(SCALE_PHRYGIAN_DOMINANT == 11);
    assert(SCALE_BLUES             == 16);
    assert(SCALE_WHOLE_TONE        == 17);
    assert(SCALE_ALTERED           == 18);
    assert(SCALE_BEBOP_DOMINANT    == 21);
    assert(SCALE_BEBOP_MAJOR       == 22);
    assert(SCALE_BEBOP_MINOR       == 23);
    assert(SCALE_COUNT             == 24);

    Controls controls = defaultControls();
    controls.scale = 999;
    assert(clampControls(controls).scale == SCALE_BEBOP_MINOR);  // clamps to COUNT-1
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
    assert(result.events[0].data[0] == 0x90);
    assert(result.events[0].data[1] == 60);
}

void testRunningTransportPassThroughBeforePhraseReady()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.pass_input = true;
    const InputMidiEvent event = makeEvent(0, 0x90, 64, 100);

    const BlockResult result = processBlock(state, controls, runningTransport(0.0), 256, 48000.0, &event, 1);
    assert(!result.ready);
    assert(result.eventCount == 1);
    assert(result.events[0].data[0] == 0x90);
    assert(result.events[0].data[1] == 64);
}

void testSerializationRoundTrip()
{
    Controls controls = defaultControls();
    controls.key = 9;
    controls.scale = SCALE_DORIAN;
    controls.cycle_bars = 3;
    controls.granularity = GRANULARITY_HALF_BAR;
    controls.follow = 0.24f;
    controls.counter = 0.81f;
    controls.short_random = 0.33f;
    controls.long_random = 0.44f;
    controls.density = 0.72f;
    controls.rhythm_follow = 0.61f;
    controls.syncopation = 0.35f;
    controls.consonance = 0.93f;
    controls.color = 0.67f;
    controls.embellish = 0.84f;
    controls.regularity = 0.91f;
    controls.reg = REGISTER_HIGH;
    controls.span = 0.42f;
    controls.gate = 0.58f;
    controls.velocity_follow = 0.25f;
    controls.pass_input = false;
    controls.output_channel = 5;
    controls.action_learn = 7;
    controls.freeze = true;
    controls.response_mode = RESPONSE_BASS_DESCEND;

    const auto controlsRoundTrip = deserializeControls(serializeControls(controls));
    assert(controlsRoundTrip.has_value());
    assert(controlsRoundTrip->key == 9);
    assert(controlsRoundTrip->scale == SCALE_DORIAN);
    assert(controlsRoundTrip->cycle_bars == 3);
    assert(controlsRoundTrip->reg == REGISTER_HIGH);
    assert(controlsRoundTrip->embellish > 0.83f && controlsRoundTrip->embellish < 0.85f);
    assert(controlsRoundTrip->color > 0.66f && controlsRoundTrip->color < 0.68f);
    assert(controlsRoundTrip->regularity > 0.90f && controlsRoundTrip->regularity < 0.92f);
    assert(!controlsRoundTrip->pass_input);
    assert(controlsRoundTrip->output_channel == 5);
    assert(controlsRoundTrip->freeze);
    assert(controlsRoundTrip->response_mode == RESPONSE_BASS_DESCEND);

    PhraseState phrase;
    phrase.segmentCount = 2;
    phrase.ready = true;
    phrase.steps[0].active = true;
    phrase.steps[0].note = 72;
    phrase.steps[0].velocity = 100;
    phrase.steps[0].onset = 0.25;
    phrase.steps[0].gate = 0.50;
    phrase.steps[0].hitCount = 2;
    phrase.steps[0].hits[0].active = true;
    phrase.steps[0].hits[0].note = 72;
    phrase.steps[0].hits[0].velocity = 100;
    phrase.steps[0].hits[0].onset = 0.25;
    phrase.steps[0].hits[0].gate = 0.50;
    phrase.steps[0].hits[1].active = true;
    phrase.steps[0].hits[1].note = 76;
    phrase.steps[0].hits[1].velocity = 88;
    phrase.steps[0].hits[1].onset = 0.72;
    phrase.steps[0].hits[1].gate = 0.30;
    phrase.steps[1].active = false;
    phrase.steps[1].note = 74;

    const auto phraseRoundTrip = deserializePhraseState(serializePhraseState(phrase));
    assert(phraseRoundTrip.has_value());
    assert(phraseRoundTrip->ready);
    assert(phraseRoundTrip->segmentCount == 2);
    assert(phraseRoundTrip->steps[0].active);
    assert(phraseRoundTrip->steps[0].note == 72);
    assert(phraseRoundTrip->steps[0].hitCount == 2);
    assert(phraseRoundTrip->steps[0].hits[1].note == 76);
    assert(phraseRoundTrip->steps[1].note == 74);

    VariationState variation = defaultVariationState();
    variation.completed_cycles = 10;
    variation.last_mutation_cycle = 8;
    variation.mutation_serial = 4;
    const auto variationRoundTrip = deserializeVariationState(serializeVariationState(variation));
    assert(variationRoundTrip.has_value());
    assert(variationRoundTrip->completed_cycles == 10);
    assert(variationRoundTrip->mutation_serial == 4);
}

void testLearnsIncomingPatternAndEmitsCounterMelody()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.pass_input = false;
    controls.output_channel = 2;
    controls.density = 1.0f;
    controls.rhythm_follow = 0.8f;

    constexpr std::uint32_t frameCount = 96000;
    const std::array<InputMidiEvent, 8> firstCycle = {{
        makeEvent(0, 0x90, 48, 100),
        makeEvent(24000, 0x80, 48, 0),
        makeEvent(24000, 0x90, 50, 96),
        makeEvent(48000, 0x80, 50, 0),
        makeEvent(48000, 0x90, 52, 96),
        makeEvent(72000, 0x80, 52, 0),
        makeEvent(72000, 0x90, 55, 104),
        makeEvent(95999, 0x80, 55, 0),
    }};

    const BlockResult learned = processBlock(state,
                                             controls,
                                             runningTransport(0.0),
                                             frameCount,
                                             48000.0,
                                             firstCycle.data(),
                                             static_cast<std::uint32_t>(firstCycle.size()));
    assert(learned.ready);
    assert(state.playbackPhrase.ready);

    const BlockResult playback = processBlock(state,
                                              controls,
                                              runningTransport(1.0),
                                              24000,
                                              48000.0,
                                              nullptr,
                                              0);
    assert(playback.ready);
    assert(hasNoteOn(playback));
    assert(firstNoteOnPitch(playback) >= 0);
    assert((playback.events[0].data[0] & 0x0f) == 1 || playback.eventCount > 1);
}

void testLearnsIncomingPatternAcrossHostBlocks()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.pass_input = false;
    controls.density = 1.0f;
    controls.rhythm_follow = 0.8f;

    constexpr std::uint32_t beatFrames = 24000;
    const std::array<InputMidiEvent, 2> beat0 = {{
        makeEvent(0, 0x90, 48, 100),
        makeEvent(12000, 0x80, 48, 0),
    }};
    const std::array<InputMidiEvent, 2> beat1 = {{
        makeEvent(0, 0x90, 50, 96),
        makeEvent(12000, 0x80, 50, 0),
    }};
    const std::array<InputMidiEvent, 2> beat2 = {{
        makeEvent(0, 0x90, 52, 96),
        makeEvent(12000, 0x80, 52, 0),
    }};
    const std::array<InputMidiEvent, 2> beat3 = {{
        makeEvent(0, 0x90, 55, 104),
        makeEvent(12000, 0x80, 55, 0),
    }};

    BlockResult result = processBlock(state, controls, runningTransport(0.0, 0.0), beatFrames, 48000.0, beat0.data(), beat0.size());
    assert(!result.ready);
    result = processBlock(state, controls, runningTransport(0.0, 1.0), beatFrames, 48000.0, beat1.data(), beat1.size());
    assert(!result.ready);
    result = processBlock(state, controls, runningTransport(0.0, 2.0), beatFrames, 48000.0, beat2.data(), beat2.size());
    assert(!result.ready);
    result = processBlock(state, controls, runningTransport(0.0, 3.0), beatFrames, 48000.0, beat3.data(), beat3.size());
    assert(result.ready);
    assert(state.playbackPhrase.ready);

    const BlockResult playback =
        processBlock(state, controls, runningTransport(1.0), beatFrames, 48000.0, nullptr, 0);
    assert(playback.ready);
    assert(hasNoteOn(playback));
}

void testDeterministicForSameInput()
{
    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.pass_input = false;
    controls.density = 1.0f;
    controls.short_random = 0.35f;

    constexpr std::uint32_t frameCount = 96000;
    const std::array<InputMidiEvent, 4> firstCycle = {{
        makeEvent(0, 0x90, 60, 100),
        makeEvent(24000, 0x80, 60, 0),
        makeEvent(48000, 0x90, 67, 100),
        makeEvent(72000, 0x80, 67, 0),
    }};

    EngineState a;
    EngineState b;
    activate(a);
    activate(b);

    const BlockResult learnedA =
        processBlock(a, controls, runningTransport(0.0), frameCount, 48000.0, firstCycle.data(), firstCycle.size());
    const BlockResult learnedB =
        processBlock(b, controls, runningTransport(0.0), frameCount, 48000.0, firstCycle.data(), firstCycle.size());
    assert(learnedA.ready);
    assert(learnedB.ready);
    const BlockResult outA = processBlock(a, controls, runningTransport(1.0), 48000, 48000.0, nullptr, 0);
    const BlockResult outB = processBlock(b, controls, runningTransport(1.0), 48000, 48000.0, nullptr, 0);

    assert(outA.eventCount == outB.eventCount);
    for (int i = 0; i < outA.eventCount; ++i)
    {
        assert(outA.events[i].frame == outB.events[i].frame);
        assert(outA.events[i].size == outB.events[i].size);
        assert(outA.events[i].data == outB.events[i].data);
    }
}

void testStrictCounterpointAnswersSubjectAtDominant()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.key = 0;
    controls.scale = SCALE_MAJOR;
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.pass_input = false;
    controls.density = 1.0f;
    controls.counter = 0.92f;
    controls.follow = 0.12f;
    controls.regularity = 0.96f;
    controls.short_random = 0.0f;
    controls.long_random = 0.0f;
    controls.embellish = 0.0f;
    controls.reg = REGISTER_MID;

    constexpr std::uint32_t frameCount = 96000;
    const std::array<InputMidiEvent, 8> subject = {{
        makeEvent(0, 0x90, 60, 100),
        makeEvent(12000, 0x80, 60, 0),
        makeEvent(24000, 0x90, 62, 100),
        makeEvent(36000, 0x80, 62, 0),
        makeEvent(48000, 0x90, 64, 100),
        makeEvent(60000, 0x80, 64, 0),
        makeEvent(72000, 0x90, 65, 100),
        makeEvent(84000, 0x80, 65, 0),
    }};

    const BlockResult learned =
        processBlock(state, controls, runningTransport(0.0), frameCount, 48000.0, subject.data(), subject.size());
    assert(learned.ready);
    assert(state.playbackPhrase.ready);
    assert(state.playbackPhrase.segmentCount == 4);
    assert(firstActiveStepNote(state.playbackPhrase, 0) == 67);
    assert(firstActiveStepNote(state.playbackPhrase, 1) == 69);
    assert(firstActiveStepNote(state.playbackPhrase, 2) == 71);
    assert(firstActiveStepNote(state.playbackPhrase, 3) == 72);
}

void testBassDescendModeAnswersAscendingInputBelowIt()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.key = 0;
    controls.scale = SCALE_NAT_MINOR;
    controls.response_mode = RESPONSE_BASS_DESCEND;
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.pass_input = false;
    controls.density = 1.0f;
    controls.counter = 1.0f;
    controls.follow = 0.0f;
    controls.short_random = 0.0f;
    controls.long_random = 0.0f;
    controls.embellish = 0.0f;
    controls.reg = REGISTER_MID;
    controls.span = 0.80f;

    constexpr std::uint32_t frameCount = 96000;
    const std::array<InputMidiEvent, 8> ascending = {{
        makeEvent(0, 0x90, 60, 100),
        makeEvent(12000, 0x80, 60, 0),
        makeEvent(24000, 0x90, 62, 100),
        makeEvent(36000, 0x80, 62, 0),
        makeEvent(48000, 0x90, 64, 100),
        makeEvent(60000, 0x80, 64, 0),
        makeEvent(72000, 0x90, 65, 100),
        makeEvent(84000, 0x80, 65, 0),
    }};

    const BlockResult learned =
        processBlock(state, controls, runningTransport(0.0), frameCount, 48000.0, ascending.data(), ascending.size());
    assert(learned.ready);
    assert(state.playbackPhrase.ready);
    assert(state.playbackPhrase.segmentCount == 4);

    const int first = firstActiveStepNote(state.playbackPhrase, 0);
    const int second = firstActiveStepNote(state.playbackPhrase, 1);
    const int third = firstActiveStepNote(state.playbackPhrase, 2);
    const int fourth = firstActiveStepNote(state.playbackPhrase, 3);
    assert(first >= 0 && second >= 0 && third >= 0 && fourth >= 0);
    assert(first < 60);
    assert(second <= first);
    assert(third <= second);
    assert(fourth <= third);
}

void testNewModalScalesConstrainGeneratedNotes()
{
    struct Case {
        int scale;
        std::array<int, 7> intervals;
    };

    constexpr std::array<Case, 3> cases = {{
        {SCALE_PHRYGIAN, {0, 1, 3, 5, 7, 8, 10}},
        {SCALE_LOCRIAN, {0, 1, 3, 5, 6, 8, 10}},
        {SCALE_PHRYGIAN_DOMINANT, {0, 1, 4, 5, 7, 8, 10}},
    }};

    constexpr std::uint32_t frameCount = 96000;
    const std::array<InputMidiEvent, 8> subject = {{
        makeEvent(0, 0x90, 60, 100),
        makeEvent(12000, 0x80, 60, 0),
        makeEvent(24000, 0x90, 62, 100),
        makeEvent(36000, 0x80, 62, 0),
        makeEvent(48000, 0x90, 64, 100),
        makeEvent(60000, 0x80, 64, 0),
        makeEvent(72000, 0x90, 65, 100),
        makeEvent(84000, 0x80, 65, 0),
    }};

    for (const Case& item : cases)
    {
        EngineState state;
        activate(state);

        Controls controls = defaultControls();
        controls.key = 0;
        controls.scale = item.scale;
        controls.cycle_bars = 1;
        controls.granularity = GRANULARITY_BEAT;
        controls.pass_input = false;
        controls.density = 1.0f;
        controls.counter = 0.92f;
        controls.follow = 0.12f;
        controls.regularity = 0.96f;
        controls.short_random = 0.0f;
        controls.long_random = 0.0f;
        controls.embellish = 0.0f;
        controls.reg = REGISTER_MID;

        const BlockResult learned =
            processBlock(state, controls, runningTransport(0.0), frameCount, 48000.0, subject.data(), subject.size());
        assert(learned.ready);
        assert(state.playbackPhrase.ready);

        for (int segment = 0; segment < state.playbackPhrase.segmentCount; ++segment)
        {
            const int note = firstActiveStepNote(state.playbackPhrase, segment);
            assert(note >= 0);
            assert(pitchClassInScale(note, controls.key, item.intervals.data(), static_cast<int>(item.intervals.size())));
        }
    }
}

void testEmbellishCanOutnumberInputNotes()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BAR;
    controls.pass_input = false;
    controls.density = 1.0f;
    controls.embellish = 1.0f;
    controls.regularity = 1.0f;

    constexpr std::uint32_t frameCount = 96000;
    const std::array<InputMidiEvent, 2> firstCycle = {{
        makeEvent(0, 0x90, 48, 100),
        makeEvent(95999, 0x80, 48, 0),
    }};

    const BlockResult learned =
        processBlock(state, controls, runningTransport(0.0), frameCount, 48000.0, firstCycle.data(), firstCycle.size());
    assert(learned.ready);

    const BlockResult playback = processBlock(state,
                                              controls,
                                              runningTransport(1.0),
                                              frameCount,
                                              48000.0,
                                              nullptr,
                                              0);
    assert(playback.ready);
    assert(countNoteOns(playback) > 1);
}

void testFreezeKeepsLearnedPhrase()
{
    EngineState state;
    activate(state);

    Controls controls = defaultControls();
    controls.cycle_bars = 1;
    controls.granularity = GRANULARITY_BEAT;
    controls.pass_input = false;
    controls.density = 1.0f;

    constexpr std::uint32_t frameCount = 96000;
    const std::array<InputMidiEvent, 2> firstCycle = {{
        makeEvent(0, 0x90, 60, 100),
        makeEvent(95999, 0x80, 60, 0),
    }};
    const BlockResult learned =
        processBlock(state, controls, runningTransport(0.0), frameCount, 48000.0, firstCycle.data(), firstCycle.size());
    assert(learned.ready);
    const int learnedPitch = static_cast<int>(state.playbackPhrase.steps[0].note);

    controls.freeze = true;
    const std::array<InputMidiEvent, 2> differentCycle = {{
        makeEvent(0, 0x90, 36, 100),
        makeEvent(95999, 0x80, 36, 0),
    }};
    const BlockResult frozen =
        processBlock(state, controls, runningTransport(1.0), frameCount, 48000.0, differentCycle.data(), differentCycle.size());
    assert(frozen.ready);
    assert(static_cast<int>(state.playbackPhrase.steps[0].note) == learnedPitch);
}

}  // namespace

double leapReversalRate(const float inertia)
{
    // A subject that itself leaps about, so the output has room to either follow it
    // or settle by its own inertia. Counter and follow are zero so they do not decide.
    const int subjectNotes[8] = {60, 72, 55, 67, 62, 74, 57, 69};
    constexpr std::uint32_t beat = 24000;
    int leaps = 0;
    int reversals = 0;
    for (int key = 0; key < 12; ++key)
    {
        EngineState state;
        activate(state);
        Controls controls = defaultControls();
        controls.key = key;
        controls.scale = SCALE_MAJOR;
        controls.cycle_bars = 2;
        controls.granularity = GRANULARITY_BEAT;
        controls.pass_input = false;
        controls.density = 1.0f;
        controls.counter = 0.0f;
        controls.follow = 0.0f;
        controls.consonance = 0.0f;
        controls.span = 1.0f;
        controls.short_random = 0.8f;
        controls.long_random = 0.0f;
        controls.embellish = 0.0f;
        controls.inertia = inertia;

        std::array<InputMidiEvent, 16> input {};
        for (int i = 0; i < 8; ++i)
        {
            input[static_cast<std::size_t>(i * 2)] = makeEvent(beat * i, 0x90, static_cast<std::uint8_t>(subjectNotes[i]), 100);
            input[static_cast<std::size_t>(i * 2 + 1)] = makeEvent(beat * i + beat / 2, 0x80, static_cast<std::uint8_t>(subjectNotes[i]), 0);
        }
        (void)processBlock(state, controls, runningTransport(0.0), beat * 8, 48000.0, input.data(), input.size());
        const PhraseState& phrase = state.playbackPhrase;
        for (int i = 2; i < phrase.segmentCount; ++i)
        {
            const PhraseStep& a = phrase.steps[static_cast<std::size_t>(i - 2)];
            const PhraseStep& b = phrase.steps[static_cast<std::size_t>(i - 1)];
            const PhraseStep& c = phrase.steps[static_cast<std::size_t>(i)];
            if (!a.active || !b.active || !c.active)
                continue;
            const int first = b.note - a.note;
            const int second = c.note - b.note;
            if (std::abs(first) >= 5)
            {
                ++leaps;
                if (first * second < 0)
                    ++reversals;
            }
        }
    }
    assert(leaps > 5);
    return static_cast<double>(reversals) / static_cast<double>(leaps);
}

// ---- The counter-line's contract (measured over 40 melodies, 2 bars, C natural minor, beat segments) ----------

struct InputNote {
    double start = 0.0;
    double length = 0.0;
    int note = 60;
};

// A stepwise C natural minor melody of eighths and quarters, the same for the same seed.
std::vector<InputNote> testMelody(const unsigned seed)
{
    static const int kMinor[] = {0, 2, 3, 5, 7, 8, 10};
    std::vector<InputNote> melody;
    unsigned x = seed * 2654435761u;
    int degree = 7;
    for (double t = 0.0; t < 8.0 - 1e-9;) {
        x = x * 1103515245u + 12345u;
        const double length = ((x >> 16) % 3) == 0 ? 1.0 : 0.5;
        degree = std::clamp(degree + static_cast<int>((x >> 20) % 5) - 2, 1, 12);
        melody.push_back({t, length, 60 + kMinor[degree % 7] + 12 * (degree / 7)});
        t += length;
    }
    return melody;
}

// Learns one 2-bar cycle of the melody and returns the phrase built from it.
PhraseState learnPhrase(const Controls& controls, const std::vector<InputNote>& melody)
{
    EngineState state;
    activate(state);
    std::vector<InputMidiEvent> events;
    for (const InputNote& n : melody) {
        events.push_back(makeEvent(static_cast<std::uint32_t>(n.start * 24000.0), 0x90, static_cast<std::uint8_t>(n.note), 100));
        events.push_back(makeEvent(static_cast<std::uint32_t>((n.start + n.length) * 24000.0) - 1, 0x80, static_cast<std::uint8_t>(n.note), 0));
    }
    std::stable_sort(events.begin(), events.end(), [](const InputMidiEvent& a, const InputMidiEvent& b) { return a.frame < b.frame; });
    Controls c = controls;
    c.cycle_bars = 2;
    c.granularity = GRANULARITY_BEAT;
    (void)processBlock(state, c, runningTransport(0.0), 192000, 48000.0, events.data(), static_cast<std::uint32_t>(events.size()));
    (void)processBlock(state, c, runningTransport(2.0), 64, 48000.0, nullptr, 0);
    assert(state.playbackPhrase.ready);
    assert(state.playbackPhrase.segmentCount == 8);
    return state.playbackPhrase;
}

struct LineMeasure {
    int hits = 0;
    int offGrid = 0;
    int crowded = 0;     // hits within a quarter segment of the previous one
    int dissonant = 0;   // a second or tritone against the input note sounding at the hit
    int parallels = 0;   // the same fifth or octave twice running, both voices moving the same way
    int moving = 0;
    int contrary = 0;
    int onBeat = 0;
    std::set<int> restPatterns;
};

LineMeasure measureLine(const Controls& controls)
{
    LineMeasure m;
    for (unsigned seed = 1; seed <= 40; ++seed) {
        const std::vector<InputNote> melody = testMelody(seed);
        const PhraseState phrase = learnPhrase(controls, melody);
        int previous = -1, previousSource = -1, previousPerfect = -1, restPattern = 0;
        for (int i = 0; i < phrase.segmentCount; ++i) {
            const PhraseStep& step = phrase.steps[static_cast<std::size_t>(i)];
            double previousOnset = -1.0;
            restPattern |= step.active ? (1 << i) : 0;
            for (int h = 0; h < step.hitCount; ++h) {
                const PhraseHit& hit = step.hits[static_cast<std::size_t>(h)];
                if (!hit.active)
                    continue;
                ++m.hits;
                const double bins = hit.onset * 8.0;
                m.offGrid += std::fabs(bins - std::round(bins)) > 1e-6 ? 1 : 0;
                m.crowded += previousOnset >= 0.0 && hit.onset - previousOnset < 0.25 - 1e-6 ? 1 : 0;
                previousOnset = hit.onset;
                const double beat = static_cast<double>(i) + hit.onset;
                m.onBeat += std::fabs(beat - std::round(beat)) < 1e-6 ? 1 : 0;
                int source = -1;
                for (const InputNote& n : melody) {
                    if (n.start <= beat + 1e-9)
                        source = n.note;
                }
                const int interval = wrap12(hit.note - source);
                const int intervalClass = interval > 6 ? 12 - interval : interval;
                m.dissonant += intervalClass == 1 || intervalClass == 2 || intervalClass == 6 ? 1 : 0;
                const int perfect = interval == 0 || interval == 7 ? interval : -1;
                if (previous >= 0) {
                    const int out = hit.note - previous;
                    const int in = source - previousSource;
                    if (out != 0 && in != 0) {
                        ++m.moving;
                        m.contrary += (out > 0) != (in > 0) ? 1 : 0;
                        m.parallels += (out > 0) == (in > 0) && perfect >= 0 && perfect == previousPerfect ? 1 : 0;
                    }
                }
                previous = hit.note;
                previousSource = source;
                previousPerfect = perfect;
            }
        }
        m.restPatterns.insert(restPattern);
    }
    return m;
}

// The same 40 melodies through v0.1 and v0.2. v0.1: all 372 onsets off the grid (the follow and answer positions were
// averaged, landing 11/48-17/48 of a beat in), 99 within a quarter segment of the hit before, 91 (24 %) a second or
// tritone against the note sounding (consonance was judged against the segment's average pitch), 12 parallel fifths
// or octaves, and 2 rest patterns for 40 melodies (the draws ignored the input). v0.2: 0 off the grid, 0 crowded,
// 15 (4 %) dissonant, 1 parallel, 8 rest patterns.
void testCounterLineIsOnGridConsonantAndFollowsInput()
{
    const Controls defaults = defaultControls();
    const LineMeasure m = measureLine(defaults);
    assert(m.hits > 300);
    assert(m.offGrid == 0);
    assert(m.crowded == 0);
    assert(m.dissonant * 100 <= m.hits * 8);
    assert(m.parallels <= 3);   // a penalty, not a ban: 1 in these 40 lines
    assert(m.restPatterns.size() >= 5);   // which segments rest depends on the input (8 here; most lines rest nowhere)

    // Consonance still governs: off, the line clashes freely.
    Controls loose = defaults;
    loose.consonance = 0.0f;
    assert(measureLine(loose).dissonant * 100 >= measureLine(defaults).dissonant * 100 + m.hits * 15);

    // Counter and Follow steer the motion; Syncopation moves hits off the beat.
    Controls counter = defaults;
    counter.counter = 1.0f;
    counter.follow = 0.0f;
    const LineMeasure c = measureLine(counter);
    assert(c.contrary * 100 >= c.moving * 85);
    Controls follow = defaults;
    follow.counter = 0.0f;
    follow.follow = 1.0f;
    const LineMeasure f = measureLine(follow);
    assert(f.contrary * 100 <= f.moving * 20);
    Controls straight = defaults;
    straight.syncopation = 0.0f;
    Controls syncopated = defaults;
    syncopated.syncopation = 1.0f;
    const LineMeasure s0 = measureLine(straight);
    const LineMeasure s1 = measureLine(syncopated);
    assert(s1.onBeat * 100 / s1.hits + 10 <= s0.onBeat * 100 / s0.hits);
}

void testInertiaReversesLeaps()
{
    const double off = leapReversalRate(0.0f);
    const double on = leapReversalRate(1.0f);
    assert(on > off + 0.10);

    Controls controls = defaultControls();
    controls.inertia = 0.37f;
    const auto decoded = deserializeControls(serializeControls(controls));
    assert(decoded.has_value());
    assert(decoded->inertia > 0.36f && decoded->inertia < 0.38f);
    // State saved before Inertia existed has no key and must load as off.
    const auto legacy = deserializeControls("follow=0.5\n");
    assert(legacy.has_value() && legacy->inertia == 0.0f);
}

void testConductorCcSet()
{
    using namespace downspout::counterpointer;
    Controls controls;
    const Controls defaults = controls;

    // CC 21-23 write their control across 0..1; the value is clamped; unused CCs are reported as not handled.
    assert(applyConductorCc(controls, 21, 0) && controls.density == 0.0f);
    assert(applyConductorCc(controls, 21, 127) && controls.density == 1.0f);
    assert(applyConductorCc(controls, 21, 64) && std::fabs(controls.density - 64.0f / 127.0f) < 1e-6f);
    assert(applyConductorCc(controls, 22, 127) && controls.embellish == 1.0f);
    assert(applyConductorCc(controls, 23, 127) && controls.short_random == 1.0f);
    assert(applyConductorCc(controls, 21, 500) && controls.density == 1.0f);
    assert(applyConductorCc(controls, 21, -5) && controls.density == 0.0f);
    assert(!applyConductorCc(controls, 20, 64));  // Scene is not used
    assert(!applyConductorCc(controls, 7, 64));

    // The other controls are untouched by those three.
    Controls only = defaults;
    assert(applyConductorCc(only, 22, 100));
    assert(only.density == defaults.density && only.short_random == defaults.short_random && only.key == defaults.key);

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
    assert(clamped.density == 1.0f && clamped.embellish == 0.0f);
}

int main()
{
    testConductorCcSet();
    testTransportHelpers();
    testStoppedTransportPassThrough();
    testRunningTransportPassThroughBeforePhraseReady();
    testSerializationRoundTrip();
    testLearnsIncomingPatternAndEmitsCounterMelody();
    testLearnsIncomingPatternAcrossHostBlocks();
    testDeterministicForSameInput();
    testStrictCounterpointAnswersSubjectAtDominant();
    testBassDescendModeAnswersAscendingInputBelowIt();
    testScaleIdsStayAppendOnly();
    testNewModalScalesConstrainGeneratedNotes();
    testEmbellishCanOutnumberInputNotes();
    testFreezeKeepsLearnedPhrase();
    testInertiaReversesLeaps();
    testCounterLineIsOnGridConsonantAndFollowsInput();
    return 0;
}
