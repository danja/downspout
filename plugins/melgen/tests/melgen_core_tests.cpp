#include "melgen_engine.hpp"
#include "melgen_pattern.hpp"
#include "melgen_serialization.hpp"
#include "melgen_transport.hpp"
#include "melgen_variation.hpp"

#include "downspout/test_assert.h"
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

using namespace downspout::melgen;

namespace {

bool patternsEqual(const PatternState& a, const PatternState& b)
{
    if (a.eventCount != b.eventCount ||
        a.phraseCount != b.phraseCount ||
        a.patternSteps != b.patternSteps ||
        a.stepsPerBar != b.stepsPerBar) {
        return false;
    }
    for (int i = 0; i < a.eventCount; ++i) {
        if (a.events[i].startStep != b.events[i].startStep ||
            a.events[i].durationSteps != b.events[i].durationSteps ||
            a.events[i].note != b.events[i].note ||
            a.events[i].velocity != b.events[i].velocity) {
            return false;
        }
    }
    return true;
}

int phraseEndNote(const PatternState& pattern, int phraseIndex)
{
    const PhraseInfo& phrase = pattern.phrases[phraseIndex];
    const int end = phrase.startStep + phrase.lengthSteps;
    int note = -1;
    int latest = -1;
    for (int i = 0; i < pattern.eventCount; ++i) {
        const NoteEvent& event = pattern.events[i];
        if (event.startStep >= phrase.startStep && event.startStep < end && event.startStep >= latest) {
            latest = event.startStep;
            note = event.note;
        }
    }
    return note;
}

int phraseStartNote(const PatternState& pattern, int phraseIndex)
{
    const PhraseInfo& phrase = pattern.phrases[phraseIndex];
    const int end = phrase.startStep + phrase.lengthSteps;
    int note = -1;
    int earliest = pattern.patternSteps + 1;
    for (int i = 0; i < pattern.eventCount; ++i) {
        const NoteEvent& event = pattern.events[i];
        if (event.startStep >= phrase.startStep && event.startStep < end && event.startStep < earliest) {
            earliest = event.startStep;
            note = event.note;
        }
    }
    return note;
}

InputMidiEvent noteOn(std::uint32_t frame, std::uint8_t note, std::uint8_t velocity = 100)
{
    InputMidiEvent event {};
    event.frame = frame;
    event.size = 3;
    event.data[0] = 0x90;
    event.data[1] = note;
    event.data[2] = velocity;
    return event;
}

void testDeterministicGeneration()
{
    Controls controls;
    controls.seed = 1234u;
    controls.period = PeriodId::callAnswer;
    controls.structure = 0.85f;

    PatternState first;
    PatternState second;
    regeneratePattern(first, controls, ::downspout::Meter {}, true, true);
    regeneratePattern(second, controls, ::downspout::Meter {}, true, true);

    assert(patternsEqual(first, second));
    assert(first.phraseCount > 1);
}

void testSubdivisionStepCounts()
{
    assert(stepsPerBeatForSubdivision(SubdivisionId::quarter) == 1);
    assert(stepsPerBeatForSubdivision(SubdivisionId::eighth) == 2);
    assert(stepsPerBeatForSubdivision(SubdivisionId::sixteenth) == 4);
    assert(stepsPerBeatForSubdivision(SubdivisionId::sixteenthTriplet) == 6);
}

void testCallAnswerPhraseMetadata()
{
    Controls controls;
    controls.lengthBeats = 16;
    controls.phraseLengthBars = 2;
    controls.period = PeriodId::callAnswer;
    controls.structure = 0.95f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    assert(pattern.phraseCount == 2);
    assert(pattern.phrases[0].role == PhraseRole::call);
    assert(pattern.phrases[1].role == PhraseRole::answer);
    assert(pattern.phrases[1].sourcePhrase == 0);
    assert(pattern.events[0].startStep < pattern.phrases[1].startStep);
}

void testStructureChangesPhraseRelationship()
{
    Controls structured;
    structured.seed = 77u;
    structured.period = PeriodId::aa;
    structured.structure = 1.0f;
    structured.range = 0.2f;
    structured.leap = 0.0f;

    PatternState high;
    regeneratePattern(high, structured, ::downspout::Meter {}, true, true);

    Controls loose = structured;
    loose.structure = 0.0f;
    loose.period = PeriodId::free;
    PatternState low;
    regeneratePattern(low, loose, ::downspout::Meter {}, true, true);

    assert(high.phraseCount >= 2);
    assert(low.phraseCount >= 2);
    assert(!patternsEqual(high, low));
}

void testCadenceTargetsRoot()
{
    Controls controls;
    controls.rootNote = 60;
    controls.scale = ScaleId::major;
    controls.period = PeriodId::callAnswer;
    controls.cadence = 1.0f;
    controls.structure = 1.0f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    const int answerEnd = phraseEndNote(pattern, 1);
    assert(answerEnd >= 0);
    assert((answerEnd - controls.rootNote) % 12 == 0);
}

void testColorInfluencesGeneratedLine()
{
    Controls low;
    low.seed = 4242u;
    low.scale = ScaleId::bebopDominant;
    low.period = PeriodId::callAnswer;
    low.density = 0.8f;
    low.rest = 0.05f;
    low.color = 0.0f;

    Controls high = low;
    high.color = 1.0f;

    PatternState restrained;
    PatternState colored;
    regeneratePattern(restrained, low, ::downspout::Meter {}, true, true);
    regeneratePattern(colored, high, ::downspout::Meter {}, true, true);

    assert(restrained.eventCount > 0);
    assert(colored.eventCount > 0);
    assert(!patternsEqual(restrained, colored));
}

// Color's contract: an out-of-key note is a short, off-beat chromatic approach that steps by a semitone onto an
// in-key note; downbeats and held notes stay in the scale. Holds after Vary mutations too, and Color still
// adds more of them as it rises. Scale sets are written out here, independent of the plugin's tables.
void testColorOnlyAddsShortApproachNotes()
{
    struct ScaleCase {
        ScaleId id;
        std::vector<int> intervals;
    };
    const std::vector<ScaleCase> scales = {{ScaleId::major, {0, 2, 4, 5, 7, 9, 11}},
                                           {ScaleId::dorian, {0, 2, 3, 5, 7, 9, 10}},
                                           {ScaleId::bebopDominant, {0, 2, 4, 5, 7, 9, 10, 11}}};
    const auto inScale = [](const ScaleCase& sc, const int root, const int note) {
        const int interval = ((note - root) % 12 + 12) % 12;
        for (const int i : sc.intervals)
            if (i == interval)
                return true;
        return false;
    };
    const auto check = [&](const ScaleCase& sc, const Controls& c, const PatternState& p) {
        int chromatic = 0;
        for (int i = 0; i < p.eventCount; ++i) {
            const NoteEvent& e = p.events[static_cast<std::size_t>(i)];
            if (inScale(sc, c.rootNote, e.note))
                continue;
            ++chromatic;
            assert(e.startStep % p.stepsPerBeat != 0);  // never on a beat
            assert(e.durationSteps <= p.stepsPerBeat);   // never held
            assert(i + 1 < p.eventCount);
            const int next = p.events[static_cast<std::size_t>(i + 1)].note;
            assert(std::abs(next - e.note) == 1);      // steps by a semitone...
            assert(inScale(sc, c.rootNote, next));      // ...onto an in-key note
        }
        return chromatic;
    };

    for (const ScaleCase& sc : scales) {
        int previousTotal = -1;
        for (const float color : {0.0f, 0.5f, 1.0f}) {
            int total = 0;
            for (int grid = 0; grid < 4; ++grid) {
                for (std::uint32_t seed = 1; seed <= 25; ++seed) {
                    Controls c;
                    c.seed = seed;
                    c.scale = sc.id;
                    c.color = color;
                    c.density = 0.75f;
                    c.subdivision = static_cast<SubdivisionId>(grid);
                    PatternState p;
                    regeneratePattern(p, c, ::downspout::Meter {}, true, true);
                    total += check(sc, c, p);
                    for (int round = 0; round < 3; ++round) {
                        partialNoteMutation(p, c, 0.5f);
                        check(sc, c, p);
                    }
                }
            }
            if (color == 0.0f)
                assert(total == 0);
            else
                assert(total > previousTotal);  // more Color, more approach notes
            previousTotal = total;
        }
    }
}

std::uint64_t patternFingerprint(const PatternState& p)
{
    std::uint64_t h = 1469598103934665603ull;
    const auto mix = [&h](const std::int64_t v) {
        h ^= static_cast<std::uint64_t>(v);
        h *= 1099511628211ull;
    };
    mix(p.eventCount);
    for (int i = 0; i < p.eventCount; ++i) {
        const NoteEvent& e = p.events[static_cast<std::size_t>(i)];
        mix(e.startStep);
        mix(e.durationSteps);
        mix(e.note);
        mix(e.velocity);
    }
    return h;
}

// Harmony's default is off and leaves every line exactly as it would be without Harmony: fingerprints of 12 varied
// configurations. Recorded before Harmony (v0.2), re-recorded after the phrase joins (an intended change); any other
// change to these values means a random stream moved.
void testHarmonyDefaultIsInert()
{
    const Controls defaults;
    assert(defaults.harmony == 0.0f);
    constexpr std::uint64_t kBefore[] = {
        0xb9d56cf8d5320d5eull,
        0x2f005c67d50b1264ull,
        0x601df51a147b77b8ull,
        0x27d04c9313378f56ull,
        0x86dd268ebf2b501bull,
        0xa3aee824336e04beull,
        0x6887b072f7986de4ull,
        0x5d0b2d5400f1e007ull,
        0x22a391833b526426ull,
        0x87e57844c892b7c7ull,
        0xc4c7ef31e3d35492ull,
        0x4a228ba5abcf9354ull,
    };
    for (int k = 0; k < 12; ++k) {
        Controls c;
        c.seed = 1u + static_cast<std::uint32_t>(k) * 37u;
        c.subdivision = static_cast<SubdivisionId>(k % 4);
        c.period = static_cast<PeriodId>(k % 6);
        c.scale = static_cast<ScaleId>((k * 5) % 23);
        c.color = static_cast<float>(k % 3) * 0.4f;
        PatternState p;
        regeneratePattern(p, c, ::downspout::Meter {}, true, true);
        assert(patternFingerprint(p) == kBefore[k]);
    }
}

// Harmony puts the notes on beats onto the implied chord (its own progression table here), keeps the line as
// smooth, and every control involved re-fits and round-trips.
void testHarmonyPutsBeatsOnTheChords()
{
    constexpr int kRoots[6][4] = {{0, 3, 4, 0}, {0, 5, 3, 4}, {0, 4, 5, 3}, {1, 4, 0, 0}, {0, 3, 0, 4}, {5, 3, 0, 4}};
    constexpr int kMajor[7] = {0, 2, 4, 5, 7, 9, 11};
    const auto stepOf = [&kMajor](const int note) {
        const int pc = ((note - 60) % 12 + 12) % 12;
        for (int i = 0; i < 7; ++i)
            if (kMajor[i] == pc)
                return i;
        return -1;
    };
    struct Measure {
        double chordShare = 0.0;
        double meanInterval = 0.0;
    };
    const auto measure = [&](const float harmony, const int progression) {
        int beats = 0, chord = 0, intervals = 0, sum = 0;
        for (std::uint32_t seed = 1; seed <= 40; ++seed) {
            Controls c;
            c.seed = seed;
            c.harmony = harmony;
            c.progression = progression;
            PatternState p;
            regeneratePattern(p, c, ::downspout::Meter {}, true, true);
            const int phraseSteps = c.phraseLengthBars * p.stepsPerBar;
            for (int i = 0; i < p.eventCount; ++i) {
                const NoteEvent& e = p.events[static_cast<std::size_t>(i)];
                if (i > 0) {
                    sum += std::abs(e.note - p.events[static_cast<std::size_t>(i - 1)].note);
                    ++intervals;
                }
                const int step = stepOf(e.note);
                if (e.startStep % p.stepsPerBeat != 0 || step < 0)
                    continue;
                ++beats;
                const int root = kRoots[progression][(e.startStep % phraseSteps) * 4 / phraseSteps];
                const int offset = ((step - root) % 7 + 7) % 7;
                chord += (offset == 0 || offset == 2 || offset == 4) ? 1 : 0;
            }
        }
        return Measure {static_cast<double>(chord) / beats, static_cast<double>(sum) / intervals};
    };
    double offIntervals = 0.0, fullIntervals = 0.0;
    for (int progression = 0; progression < 6; ++progression) {
        const Measure off = measure(0.0f, progression);
        const Measure full = measure(1.0f, progression);
        assert(full.chordShare >= 0.9);
        assert(full.chordShare > off.chordShare + 0.25);
        assert(full.meanInterval <= off.meanInterval + 0.15);
        offIntervals += off.meanInterval;
        fullIntervals += full.meanInterval;
    }
    // Moves go toward the previous note, so on average the line gets no jumpier (random-direction moves
    // measured 2.94 st against 2.83 with Harmony off; toward the previous note, 2.77).
    assert(fullIntervals <= offIntervals);
    assert(measure(0.5f, 0).chordShare > measure(0.0f, 0).chordShare + 0.1);
    assert(measure(0.5f, 0).chordShare < measure(1.0f, 0).chordShare - 0.05);

    // Progression changes the line only when Harmony is on.
    Controls a;
    a.seed = 77u;
    Controls b = a;
    b.progression = 5;
    PatternState pa, pb;
    regeneratePattern(pa, a, ::downspout::Meter {}, true, true);
    regeneratePattern(pb, b, ::downspout::Meter {}, true, true);
    assert(patternsEqual(pa, pb));
    a.harmony = b.harmony = 1.0f;
    regeneratePattern(pa, a, ::downspout::Meter {}, true, true);
    regeneratePattern(pb, b, ::downspout::Meter {}, true, true);
    assert(!patternsEqual(pa, pb));

    // Both re-fit the current line, and moving Harmony back restores it.
    // A seed whose line Harmony actually moves (a sparse line can already sit on the chords).
    Controls c;
    bool found = false;
    for (std::uint32_t seed = 1; seed <= 40 && !found; ++seed) {
        Controls off;
        off.seed = seed;
        Controls on = off;
        on.harmony = 0.7f;
        PatternState x, y;
        regeneratePattern(x, off, ::downspout::Meter {}, true, true);
        regeneratePattern(y, on, ::downspout::Meter {}, true, true);
        if (!patternsEqual(x, y)) {
            c = off;
            found = true;
        }
    }
    assert(found);
    Controls h = c;
    h.harmony = 0.7f;
    assert(structuralControlsChanged(c, h));
    Controls q = c;
    q.progression = 2;
    assert(structuralControlsChanged(c, q));
    PatternState line;
    regeneratePattern(line, c, ::downspout::Meter {}, true, true);
    const std::uint64_t original = patternFingerprint(line);
    regeneratePattern(line, h, ::downspout::Meter {}, false, false);
    assert(patternFingerprint(line) != original);
    regeneratePattern(line, c, ::downspout::Meter {}, false, false);
    assert(patternFingerprint(line) == original);

    Controls saved;
    saved.harmony = 0.6f;
    saved.progression = 3;
    const auto restored = deserializeControls(serializeControls(saved));
    assert(restored.has_value());
    assert(std::fabs(restored->harmony - 0.6f) < 1.0e-6f);
    assert(restored->progression == 3);
}

// Phrases join: a phrase moves by octaves (keeping its shape) so it starts near where the previous one ended and
// the loop wraps back near its start. Over 60 seeds and the five non-fugue forms, phrase starts leapt by more than
// an octave 30 times in 360 before the joins (14 after).
void testPhrasesJoinNearTheLastNote()
{
    int boundaries = 0, overOctave = 0;
    for (int period = 0; period < 6; ++period) {
        for (std::uint32_t seed = 1; seed <= 60; ++seed) {
            Controls c;
            c.seed = seed;
            c.period = static_cast<PeriodId>(period);
            PatternState p;
            regeneratePattern(p, c, ::downspout::Meter {}, true, true);
            const int phraseSteps = c.phraseLengthBars * p.stepsPerBar;
            for (int i = 1; i < p.eventCount; ++i) {
                const NoteEvent& a = p.events[static_cast<std::size_t>(i - 1)];
                const NoteEvent& b = p.events[static_cast<std::size_t>(i)];
                if (a.startStep / phraseSteps == b.startStep / phraseSteps)
                    continue;
                ++boundaries;
                overOctave += std::abs(b.note - a.note) > 12 ? 1 : 0;
            }
        }
    }
    assert(boundaries == 360);
    assert(overOctave <= 20);

    int intervals = 0, sum = 0;
    for (std::uint32_t seed = 1; seed <= 60; ++seed) {
        Controls c;
        c.seed = seed;
        PatternState p;
        regeneratePattern(p, c, ::downspout::Meter {}, true, true);
        for (int i = 1; i < p.eventCount; ++i) {
            sum += std::abs(p.events[static_cast<std::size_t>(i)].note - p.events[static_cast<std::size_t>(i - 1)].note);
            ++intervals;
        }
    }
    assert(static_cast<double>(sum) / intervals < 2.9);  // 2.96 before the joins, 2.84 after
}

void testStrictFugueRegionAnswersAtDominant()
{
    Controls controls;
    controls.rootNote = 60;
    controls.scale = ScaleId::major;
    controls.lengthBeats = 8;
    controls.phraseLengthBars = 1;
    controls.period = PeriodId::callAnswer;
    controls.answer = AnswerId::related;
    controls.structure = 1.0f;
    controls.leap = 0.0f;
    controls.rest = 0.0f;
    controls.density = 1.0f;
    controls.cadence = 0.0f;
    controls.color = 0.0f;
    controls.seed = 2026u;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    assert(pattern.phraseCount == 2);
    assert(pattern.phrases[0].role == PhraseRole::call);
    assert(pattern.phrases[1].role == PhraseRole::answer);
    assert(phraseStartNote(pattern, 0) == 60);
    assert(phraseStartNote(pattern, 1) == 67);
}

void testEngineSchedulesMidi()
{
    Controls controls;
    controls.lengthBeats = 8;
    controls.subdivision = SubdivisionId::sixteenth;

    EngineState engine;
    activate(engine, controls);
    engine.patternValid = true;
    engine.pattern.patternSteps = 32;
    engine.pattern.stepsPerBeat = 4;
    engine.pattern.stepsPerBar = 16;
    engine.pattern.meter = ::downspout::Meter {};
    engine.pattern.eventCount = 1;
    engine.pattern.events[0] = NoteEvent{0, 4, 64, 101};

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.beatsPerBar = 4.0;
    transport.beatType = 4.0;
    transport.bpm = 120.0;
    transport.bar = 0.0;
    transport.barBeat = 0.0;
    transport.meter = ::downspout::Meter {};

    const BlockResult result = processBlock(engine, controls, transport, 64, 48000.0);
    assert(result.eventCount == 1);
    assert(result.events[0].type == MidiEventType::noteOn);
    assert(result.events[0].data1 == 64);
}

void testFollowInfluencesGeneratedNoteWithoutCopyingInput()
{
    Controls controls;
    controls.lengthBeats = 8;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.rootNote = 60;
    controls.scale = ScaleId::major;
    controls.follow = 1.0f;

    EngineState engine;
    activate(engine, controls);
    engine.patternValid = true;
    engine.pattern.patternSteps = 32;
    engine.pattern.stepsPerBeat = 4;
    engine.pattern.stepsPerBar = 16;
    engine.pattern.meter = ::downspout::Meter {};
    engine.pattern.eventCount = 1;
    engine.pattern.events[0] = NoteEvent{0, 4, 72, 101};

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.beatsPerBar = 4.0;
    transport.beatType = 4.0;
    transport.bpm = 120.0;
    transport.bar = 0.0;
    transport.barBeat = 0.0;
    transport.meter = ::downspout::Meter {};

    const InputMidiEvent input = noteOn(0, 62);
    const BlockResult result = processBlock(engine, controls, transport, 64, 48000.0, &input, 1);

    assert(result.eventCount == 1);
    assert(result.events[0].type == MidiEventType::noteOn);
    assert(result.events[0].data1 != 72);
    assert(result.events[0].data1 != 62);
    assert(result.events[0].data1 >= 60);
    assert(result.events[0].data1 <= 72);
}

void testSerializationRoundTrip()
{
    Controls controls;
    controls.rootNote = 62;
    controls.period = PeriodId::aba;
    controls.contour = ContourId::rising;
    controls.answer = AnswerId::invert;
    controls.structure = 0.73f;
    controls.follow = 0.37f;
    controls.color = 0.81f;
    controls.actionNotes = 4;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::makeMeter(6, 8), true, true);

    VariationState variation;
    variation.completedLoops = 3;
    variation.lastMutationLoop = 2;

    const auto controlsRoundTrip = deserializeControls(serializeControls(controls));
    const auto patternRoundTrip = deserializePatternState(serializePatternState(pattern));
    const auto variationRoundTrip = deserializeVariationState(serializeVariationState(variation));

    assert(controlsRoundTrip.has_value());
    assert(patternRoundTrip.has_value());
    assert(variationRoundTrip.has_value());
    assert(controlsRoundTrip->rootNote == controls.rootNote);
    assert(controlsRoundTrip->period == controls.period);
    assert(controlsRoundTrip->contour == controls.contour);
    assert(controlsRoundTrip->answer == controls.answer);
    assert(std::fabs(controlsRoundTrip->follow - controls.follow) < 0.0001f);
    assert(std::fabs(controlsRoundTrip->color - controls.color) < 0.0001f);
    assert(patternRoundTrip->eventCount == pattern.eventCount);
    assert(patternRoundTrip->phraseCount == pattern.phraseCount);
    assert(patternRoundTrip->meter.numerator == 6);
    assert(patternRoundTrip->meter.denominator == 8);
    assert(variationRoundTrip->completedLoops == 3);
}

}  // namespace

double leapReversalRate(float inertia)
{
    int leaps = 0;
    int reversals = 0;
    for (std::uint32_t seed = 1; seed <= 60; ++seed) {
        Controls controls;
        controls.lengthBeats = 32;
        controls.period = PeriodId::free;
        controls.contour = ContourId::wandering;
        controls.structure = 0.1f;
        controls.leap = 0.7f;
        controls.density = 0.9f;
        controls.rest = 0.0f;
        controls.color = 0.0f;
        controls.cadence = 0.0f;
        controls.inertia = inertia;
        controls.seed = seed;
        PatternState pattern;
        regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
        for (int i = 2; i < pattern.eventCount; ++i) {
            const int first = pattern.events[i - 1].note - pattern.events[i - 2].note;
            const int second = pattern.events[i].note - pattern.events[i - 1].note;
            if (std::abs(first) >= 5) {
                ++leaps;
                if (second * first < 0) ++reversals;
            }
        }
    }
    assert(leaps > 50);
    return static_cast<double>(reversals) / static_cast<double>(leaps);
}

void testInertiaReversesLeaps()
{
    const double off = leapReversalRate(0.0f);
    const double on = leapReversalRate(1.0f);
    assert(on > off + 0.15);

    Controls controls;
    controls.inertia = 0.37f;
    const auto decoded = deserializeControls(serializeControls(controls));
    assert(decoded.has_value());
    assert(std::fabs(decoded->inertia - 0.37f) < 1e-4f);
    // State saved before Inertia existed has no key and must still load, as off.
    const auto legacy = deserializeControls("leap=0.5\n");
    assert(legacy.has_value() && legacy->inertia == 0.0f);
}

// ---- v0.2: timing, re-fit, the two serials, grids and cadences --------------------------------------------------

namespace {

TransportSnapshot playingAt(const double beat, const double bpm = 120.0)
{
    TransportSnapshot t;
    t.valid = true;
    t.playing = true;
    t.bpm = bpm;
    t.beatsPerBar = 4.0;
    t.beatType = 4.0;
    t.bar = std::floor(beat / 4.0);
    t.barBeat = beat - t.bar * 4.0;
    return t;
}

bool sameRhythm(const PatternState& a, const PatternState& b)
{
    if (a.eventCount != b.eventCount) return false;
    for (int i = 0; i < a.eventCount; ++i)
        if (a.events[i].startStep != b.events[i].startStep) return false;
    return true;
}

double meanInterval(const PatternState& p)
{
    double sum = 0.0;
    for (int i = 1; i < p.eventCount; ++i) sum += std::abs(p.events[i].note - p.events[i - 1].note);
    return p.eventCount > 1 ? sum / (p.eventCount - 1) : 0.0;
}

// A note starting on a block edge plays once, at every tempo, rate and block size (174 bpm doubled some).
void testBlockEdgeNotesPlayOnce()
{
    for (const double bpm : {97.0, 120.0, 174.0})
        for (const double sr : {44100.0, 48000.0})
            for (const std::uint32_t block : {64u, 100u, 256u}) {
                Controls controls;
                EngineState state;
                activate(state, controls);
                const double framesPerBeat = sr * 60.0 / bpm;
                const long total = static_cast<long>(2.0 * controls.lengthBeats * framesPerBeat - framesPerBeat / 8.0);
                std::vector<long> ons;
                for (long frames = 0; frames < total; frames += block) {
                    const auto r = processBlock(state, controls, playingAt(frames / framesPerBeat, bpm), block, sr);
                    for (int i = 0; i < r.eventCount; ++i)
                        if (r.events[i].type == MidiEventType::noteOn) ons.push_back(frames + r.events[i].frame);
                }
                assert(static_cast<int>(ons.size()) == 2 * state.pattern.eventCount);
                for (std::size_t i = 1; i < ons.size(); ++i) assert(ons[i] - ons[i - 1] >= framesPerBeat / 8.0);
            }
}

// A forward seek onto a note's start plays it.
void testForwardSeekPlaysTheNoteItLandsOn()
{
    Controls controls;
    EngineState engine;
    activate(engine, controls);
    engine.pattern.eventCount = 2;
    engine.pattern.events[0] = NoteEvent {0, 2, 60, 100};
    engine.pattern.events[1] = NoteEvent {8, 2, 67, 100};
    (void)processBlock(engine, controls, playingAt(0.0), 256, 48000.0);
    const auto seek = processBlock(engine, controls, playingAt(2.0), 256, 48000.0);
    bool played = false;
    for (int i = 0; i < seek.eventCount; ++i)
        played = played || (seek.events[i].type == MidiEventType::noteOn && seek.events[i].data1 == 67 && seek.events[i].frame == 0);
    assert(played);
}

// Moving a control and back gives the same line; Hold changes only lengths, Accent only velocities, Color only
// pitches.
void testControlMovesRefitTheLine()
{
    float Controls::* const fields[] = {&Controls::density, &Controls::hold, &Controls::accent, &Controls::structure, &Controls::range,
                                        &Controls::leap, &Controls::rest, &Controls::cadence, &Controls::color, &Controls::inertia};
    for (float Controls::* field : fields) {
        Controls controls;
        controls.seed = 321u;
        EngineState state;
        activate(state, controls);
        const PatternState original = state.pattern;
        Controls moved = controls;
        moved.*field = std::min(1.0f, controls.*field + 0.2f);
        (void)processBlock(state, moved, playingAt(0.0), 256, 48000.0);
        (void)processBlock(state, controls, playingAt(0.01), 256, 48000.0);
        assert(patternsEqual(state.pattern, original));
        assert(state.pattern.generationSerial == original.generationSerial);
    }
    for (std::uint32_t seed = 1; seed <= 10; ++seed) {
        Controls base;
        base.seed = seed;
        PatternState a;
        regeneratePattern(a, base, ::downspout::Meter {}, true, true);
        Controls held = base;
        held.hold = 0.95f;
        Controls loud = base;
        loud.accent = 1.0f;
        Controls coloured = base;
        coloured.color = 1.0f;
        PatternState h, l, c;
        regeneratePattern(h, held, ::downspout::Meter {}, true, true);
        regeneratePattern(l, loud, ::downspout::Meter {}, true, true);
        regeneratePattern(c, coloured, ::downspout::Meter {}, true, true);
        assert(sameRhythm(a, h) && sameRhythm(a, l) && sameRhythm(a, c));
        for (int i = 0; i < a.eventCount; ++i) {
            assert(h.events[i].note == a.events[i].note && h.events[i].velocity == a.events[i].velocity);
            assert(h.events[i].durationSteps >= a.events[i].durationSteps);
            assert(l.events[i].note == a.events[i].note && l.events[i].durationSteps == a.events[i].durationSteps);
        }
    }
}

// New rhythm redraws onsets on every press; New notes keeps the onsets and redraws the pitches.
void testRhythmAndNotesButtons()
{
    Controls controls;
    EngineState state;
    activate(state, controls);
    for (int press = 1; press <= 3; ++press) {
        const PatternState before = state.pattern;
        Controls rhythm = controls;
        rhythm.actionRhythm = press;
        (void)processBlock(state, rhythm, playingAt(0.0), 256, 48000.0);
        assert(!sameRhythm(before, state.pattern));
        const PatternState afterRhythm = state.pattern;
        Controls notes = rhythm;
        notes.actionNotes = press;
        (void)processBlock(state, notes, playingAt(0.01), 256, 48000.0);
        assert(sameRhythm(afterRhythm, state.pattern) && !patternsEqual(afterRhythm, state.pattern));
        controls = notes;
    }
}

// New notes and Vary keep the phrase logic: the line stays as smooth as a generated one (they used to pick any
// degree in the range, doubling the mean interval).
void testNewNotesAndVaryStaySmooth()
{
    double generated = 0.0, renoted = 0.0, varied = 0.0;
    for (std::uint32_t seed = 1; seed <= 30; ++seed) {
        Controls c;
        c.seed = seed;
        PatternState p;
        regeneratePattern(p, c, ::downspout::Meter {}, true, true);
        generated += meanInterval(p);
        PatternState v = p;
        partialNoteMutation(v, c, 0.8f);
        assert(sameRhythm(p, v));
        varied += meanInterval(v);
        regeneratePattern(p, c, ::downspout::Meter {}, false, true);
        renoted += meanInterval(p);
    }
    assert(renoted < generated * 1.25 && varied < generated * 1.35);
}

// 1/16 uses 16th positions and 1/16T triplet positions (both used to play straight eighths).
void testGridsUseTheirSubdivision()
{
    int sixteenths = 0, triplets = 0;
    for (std::uint32_t seed = 1; seed <= 10; ++seed) {
        Controls c;
        c.seed = seed;
        c.density = 0.8f;
        c.subdivision = SubdivisionId::sixteenth;
        PatternState p;
        regeneratePattern(p, c, ::downspout::Meter {}, true, true);
        for (int i = 0; i < p.eventCount; ++i) sixteenths += (p.events[i].startStep % 2) == 1;
        c.subdivision = SubdivisionId::sixteenthTriplet;
        regeneratePattern(p, c, ::downspout::Meter {}, true, true);
        for (int i = 0; i < p.eventCount; ++i) triplets += (p.events[i].startStep % 6) == 2 || (p.events[i].startStep % 6) == 4;
    }
    assert(sixteenths > 10 && triplets > 10);
}

// A cadence resolves near the note before it (it used to drop to the lowest tonic in the range).
void testCadencesResolveNearby()
{
    int phrases = 0, bigLeaps = 0;
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        Controls c;
        c.seed = seed;
        c.cadence = 0.9f;
        c.range = 0.8f;
        PatternState p;
        regeneratePattern(p, c, ::downspout::Meter {}, true, true);
        for (int ph = 0; ph < p.phraseCount; ++ph) {
            int last = -1, prev = -1;
            for (int i = 0; i < p.eventCount; ++i) {
                const int st = p.events[i].startStep;
                if (st >= p.phrases[ph].startStep && st < p.phrases[ph].startStep + p.phrases[ph].lengthSteps) {
                    prev = last;
                    last = i;
                }
            }
            if (prev < 0) continue;
            ++phrases;
            bigLeaps += std::abs(p.events[last].note - p.events[prev].note) > 7 ? 1 : 0;
        }
    }
    assert(phrases > 40 && bigLeaps * 10 < phrases);
}

// The serials round-trip, and a re-fit of a loaded pattern gives the same line.
void testSerialsRoundTrip()
{
    Controls c;
    PatternState p;
    regeneratePattern(p, c, ::downspout::Meter {}, true, true);
    regeneratePattern(p, c, ::downspout::Meter {}, true, false);
    const auto back = deserializePatternState(serializePatternState(p));
    assert(back.has_value() && back->rhythmSerial == p.rhythmSerial && back->noteSerial == p.noteSerial);
    PatternState refit = *back;
    regeneratePattern(refit, c, ::downspout::Meter {}, false, false);
    assert(patternsEqual(refit, p));
}

// ---- Grid edits and Lock ---------------------------------------------------------------------------------------

void testCellEditCodecRoundTrips()
{
    namespace ed = downspout::melgen::edit;
    assert(!ed::decode(0.0f).has_value());
    assert(!ed::decode(-1.0f).has_value());
    for (const int cell : {0, 1, 95, 191}) {
        for (const int note : {0, 60, 127}) {
            for (const int length : {ed::kRemove, 1, 16, 192, ed::kKeepLength}) {
                const float v = ed::encode({cell, note, length});
                assert(v >= 1.0f && v <= ed::kMaxEditValue);
                const double normalised = static_cast<double>(v) / ed::kMaxEditValue;
                const auto back = ed::decode(static_cast<float>(normalised * ed::kMaxEditValue));
                assert(back.has_value() && back->cell == cell && back->note == note && back->length == length);
            }
        }
    }
}

PatternState editPattern(const int steps, std::initializer_list<NoteEvent> events)
{
    PatternState p;
    p.patternSteps = steps;
    p.stepsPerBeat = 4;
    p.stepsPerBar = 16;
    for (const NoteEvent& e : events)
        p.events[static_cast<std::size_t>(p.eventCount++)] = e;
    return p;
}

const NoteEvent* startingAt(const PatternState& p, const int step)
{
    for (int i = 0; i < p.eventCount; ++i)
        if (p.events[i].startStep == step)
            return &p.events[i];
    return nullptr;
}

// One step per cell: set and remove keep a sorted monophonic line, clamp to the next note, and are idempotent.
void testCellEditShapesTheLine()
{
    namespace ed = downspout::melgen::edit;
    PatternState p = editPattern(16, {{0, 6, 60, 100}, {8, 2, 67, 80}, {12, 4, 65, 90}});
    assert(applyCellEdit(p, {6, 62, ed::kKeepLength}));
    assert(p.eventCount == 4 && p.events[1].startStep == 6 && p.events[1].note == 62);
    assert(p.events[1].durationSteps == 1 && p.events[1].velocity == 90);
    const PatternState once = p;
    assert(!applyCellEdit(p, {6, 62, ed::kKeepLength}));
    assert(patternsEqual(p, once));

    p = editPattern(16, {{0, 6, 60, 100}, {8, 2, 67, 80}, {12, 4, 65, 90}});
    assert(applyCellEdit(p, {3, 64, 10}));
    assert(p.events[0].durationSteps == 3);
    assert(startingAt(p, 3)->note == 64 && startingAt(p, 3)->durationSteps == 5);   // stops at the note on 8
    assert(applyCellEdit(p, {8, 69, ed::kKeepLength}));
    assert(startingAt(p, 8)->note == 69 && startingAt(p, 8)->durationSteps == 2 && startingAt(p, 8)->velocity == 80);
    assert(applyCellEdit(p, {12, 64, 9}));
    assert(startingAt(p, 12)->durationSteps == 4);                                  // the loop's end

    assert(!applyCellEdit(p, {9, 0, ed::kRemove}));
    assert(applyCellEdit(p, {8, 0, ed::kRemove}));
    assert(startingAt(p, 8) == nullptr && !applyCellEdit(p, {8, 0, ed::kRemove}));
    assert(!applyCellEdit(p, {16, 60, 1}));
}

// A loop longer than the strip: cells of two steps. A new note starts on the cell's first step and lengths are
// whole cells; a note starting mid-cell is the cell's note; removing clears every note starting in the cell.
void testCellEditOnALongLoop()
{
    namespace ed = downspout::melgen::edit;
    PatternState p = editPattern(384, {{0, 4, 60, 100}, {21, 3, 67, 100}, {40, 2, 64, 100}, {41, 2, 65, 100}});
    assert(applyCellEdit(p, {5, 62, ed::kKeepLength}));
    assert(startingAt(p, 10)->durationSteps == 2);
    assert(applyCellEdit(p, {5, 62, 3}));
    assert(startingAt(p, 10)->durationSteps == 6);
    assert(applyCellEdit(p, {10, 70, ed::kKeepLength}));                 // cell 10 = steps 20-21
    assert(startingAt(p, 21)->note == 70 && startingAt(p, 21)->durationSteps == 3 && startingAt(p, 20) == nullptr);
    assert(applyCellEdit(p, {20, 0, ed::kRemove}));                      // steps 40 and 41
    assert(startingAt(p, 40) == nullptr && startingAt(p, 41) == nullptr);
    assert(applyCellEdit(p, {191, 72, 4}));
    assert(startingAt(p, 382)->durationSteps == 2);                       // clamped to the loop's end
    assert(!applyCellEdit(p, {192, 72, 1}));
}

EngineState manualMelody(const Controls& controls, std::initializer_list<NoteEvent> events, const int steps)
{
    EngineState engine;
    activate(engine, controls);
    engine.pattern = editPattern(steps, events);
    engine.patternValid = true;
    return engine;
}

std::vector<int> noteOnsWhilePlaying(EngineState& engine, const Controls& controls, const double fromBeat, const double toBeat)
{
    std::vector<int> notes;
    for (double beat = fromBeat; beat < toBeat; beat += 256.0 / 24000.0) {
        const BlockResult r = processBlock(engine, controls, playingAt(beat), 256, 48000.0);
        for (int i = 0; i < r.eventCount; ++i)
            if (r.events[i].type == MidiEventType::noteOn)
                notes.push_back(r.events[i].data1);
    }
    return notes;
}

// An edit is heard: a re-pitched note plays its new pitch, an added note plays, and removing the sounding note stops it.
void testPatternEditIsPlayed()
{
    namespace ed = downspout::melgen::edit;
    Controls controls;
    EngineState engine = manualMelody(controls, {{0, 2, 60, 100}, {4, 2, 67, 100}}, 16);
    assert(applyPatternEdit(engine, {4, 72, ed::kKeepLength}));
    assert(applyPatternEdit(engine, {8, 65, 2}));
    const std::vector<int> notes = noteOnsWhilePlaying(engine, controls, 0.0, 2.4);
    assert(notes == (std::vector<int> {60, 72, 65}));

    EngineState held = manualMelody(controls, {{0, 8, 60, 100}}, 16);
    (void)processBlock(held, controls, playingAt(0.0), 256, 48000.0);
    assert(held.activeNote == 60);
    assert(applyPatternEdit(held, {0, 0, ed::kRemove}));
    const BlockResult r = processBlock(held, controls, playingAt(256.0 / 24000.0), 256, 48000.0);
    bool off60 = false;
    for (int i = 0; i < r.eventCount; ++i)
        off60 = off60 || (r.events[i].type == MidiEventType::noteOff && r.events[i].data1 == 60);
    assert(off60 && held.activeNote == -1);
}

PatternState refitStopped(EngineState& engine, const Controls& controls)
{
    TransportSnapshot stopped;
    stopped.valid = true;
    (void)processBlock(engine, controls, stopped, 64, 48000.0);
    return engine.pattern;
}

// Lock freezes the melody against moved controls, New/Notes/Rhythm, Vary and a meter change; unlocking redraws
// nothing until a control moves.
void testLockFreezesTheMelody()
{
    namespace ed = downspout::melgen::edit;
    Controls controls;
    controls.seed = 7u;
    EngineState engine;
    activate(engine, controls);
    controls.lock = true;
    (void)refitStopped(engine, controls);
    const int lastCell = engine.pattern.patternSteps - 1;   // 16 beats of 1/16: one step per cell
    (void)applyPatternEdit(engine, {lastCell, 84, 1});
    const PatternState edited = engine.pattern;
    assert(startingAt(edited, lastCell) != nullptr && startingAt(edited, lastCell)->note == 84);

    controls.density = 0.9f;
    controls.contour = ContourId::falling;
    controls.scale = ScaleId::dorian;
    assert(patternsEqual(refitStopped(engine, controls), edited));
    controls.actionNew += 1;
    controls.actionNotes += 1;
    controls.actionRhythm += 1;
    assert(patternsEqual(refitStopped(engine, controls), edited));

    controls.vary = 1.0f;
    EngineState unlocked = engine;
    Controls unlockedControls = controls;
    unlockedControls.lock = false;
    unlocked.previousControls = unlockedControls;
    (void)noteOnsWhilePlaying(unlocked, unlockedControls, 0.0, 3.0 * 16.0 + 0.1);
    assert(!patternsEqual(unlocked.pattern, edited));   // the same play unlocked does vary the melody
    (void)noteOnsWhilePlaying(engine, controls, 0.0, 3.0 * 16.0 + 0.1);
    assert(patternsEqual(engine.pattern, edited));

    TransportSnapshot waltz = playingAt(0.0);
    waltz.beatsPerBar = 3.0;
    waltz.meter = ::downspout::meterFromTimeSignature(3.0, 4.0);
    (void)processBlock(engine, controls, waltz, 256, 48000.0);
    assert(patternsEqual(engine.pattern, edited));

    controls.vary = 0.0f;
    controls.lock = false;
    assert(patternsEqual(refitStopped(engine, controls), edited));
    controls.density = 0.2f;
    assert(!patternsEqual(refitStopped(engine, controls), edited));

    controls.lock = true;
    const auto back = deserializeControls(serializeControls(controls));
    assert(back.has_value() && back->lock);
    assert(!Controls {}.lock);
}

}  // namespace


int main()
{
    testDeterministicGeneration();
    testSubdivisionStepCounts();
    testCallAnswerPhraseMetadata();
    testStructureChangesPhraseRelationship();
    testCadenceTargetsRoot();
    testColorInfluencesGeneratedLine();
    testStrictFugueRegionAnswersAtDominant();
    testEngineSchedulesMidi();
    testFollowInfluencesGeneratedNoteWithoutCopyingInput();
    testSerializationRoundTrip();
    testInertiaReversesLeaps();
    testBlockEdgeNotesPlayOnce();
    testForwardSeekPlaysTheNoteItLandsOn();
    testControlMovesRefitTheLine();
    testRhythmAndNotesButtons();
    testNewNotesAndVaryStaySmooth();
    testGridsUseTheirSubdivision();
    testCadencesResolveNearby();
    testSerialsRoundTrip();
    testColorOnlyAddsShortApproachNotes();
    testHarmonyDefaultIsInert();
    testHarmonyPutsBeatsOnTheChords();
    testPhrasesJoinNearTheLastNote();
    testCellEditCodecRoundTrips();
    testCellEditShapesTheLine();
    testCellEditOnALongLoop();
    testPatternEditIsPlayed();
    testLockFreezesTheMelody();
    return 0;
}
