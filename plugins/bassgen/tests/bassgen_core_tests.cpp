#include "bassgen_conductor_scene.hpp"
#include "bassgen_engine.hpp"
#include "bassgen_pattern.hpp"
#include "bassgen_selector_map.hpp"
#include "bassgen_conductor.hpp"
#include "bassgen_randomise.hpp"
#include "bassgen_serialization.hpp"
#include "bassgen_state.hpp"
#include "bassgen_transport.hpp"
#include "bassgen_variation.hpp"

#include "downspout/test_assert.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <vector>

using namespace downspout::bassgen;

namespace {

bool hasEventStartingAt(const PatternState& pattern, const int step) {
    for (int index = 0; index < pattern.eventCount; ++index) {
        if (pattern.events[index].startStep == step) {
            return true;
        }
    }
    return false;
}

const NoteEvent* eventStartingAt(const PatternState& pattern, const int step) {
    for (int index = 0; index < pattern.eventCount; ++index) {
        if (pattern.events[index].startStep == step) {
            return &pattern.events[index];
        }
    }
    return nullptr;
}

int relativePitchClass(const int note, const int rootNote) {
    return (note - rootNote + 1200) % 12;
}

bool pitchClassInSet(const int pitchClass, const int* values, const int count) {
    for (int index = 0; index < count; ++index) {
        if (values[index] == pitchClass) {
            return true;
        }
    }
    return false;
}

bool patternsDiffer(const PatternState& left, const PatternState& right) {
    if (left.eventCount != right.eventCount ||
        left.patternSteps != right.patternSteps ||
        left.stepsPerBar != right.stepsPerBar) {
        return true;
    }

    for (int index = 0; index < left.eventCount; ++index) {
        if (left.events[index].startStep != right.events[index].startStep ||
            left.events[index].durationSteps != right.events[index].durationSteps ||
            left.events[index].note != right.events[index].note ||
            left.events[index].velocity != right.events[index].velocity) {
            return true;
        }
    }

    return false;
}

bool hasNoteOffFor(const BlockResult& result, const int note) {
    for (int index = 0; index < result.eventCount; ++index) {
        if (result.events[index].type == MidiEventType::noteOff && result.events[index].data1 == note) {
            return true;
        }
    }
    return false;
}

InputMidiEvent noteOn(std::uint32_t frame, int channel, int note, int velocity = 100) {
    InputMidiEvent event;
    event.frame = frame;
    event.size = 3;
    event.data[0] = static_cast<std::uint8_t>(0x90 | ((channel - 1) & 0x0f));
    event.data[1] = static_cast<std::uint8_t>(note);
    event.data[2] = static_cast<std::uint8_t>(velocity);
    return event;
}

TransportSnapshot playingTransport(double barBeat) {
    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.beatsPerBar = 4.0;
    transport.beatType = 4.0;
    transport.bpm = 120.0;
    transport.bar = 0.0;
    transport.barBeat = barBeat;
    transport.meter = ::downspout::Meter {};
    return transport;
}

void testDeterministicGeneration() {
    Controls controls;
    controls.seed = 12345u;
    controls.genre = GenreId::acid;
    controls.scale = ScaleId::phrygian;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;

    PatternState first;
    PatternState second;
    regeneratePattern(first, controls, ::downspout::Meter {}, true, true);
    regeneratePattern(second, controls, ::downspout::Meter {}, true, true);

    assert(first.patternSteps == second.patternSteps);
    assert(first.stepsPerBeat == second.stepsPerBeat);
    assert(first.stepsPerBar == second.stepsPerBar);
    assert(first.eventCount == second.eventCount);
    assert(first.generationSerial == second.generationSerial);

    for (int index = 0; index < first.eventCount; ++index) {
        assert(first.events[index].startStep == second.events[index].startStep);
        assert(first.events[index].durationSteps == second.events[index].durationSteps);
        assert(first.events[index].note == second.events[index].note);
        assert(first.events[index].velocity == second.events[index].velocity);
    }
}

void testSubdivisionStepCounts() {
    assert(stepsPerBeatForSubdivision(SubdivisionId::quarter) == 1);
    assert(stepsPerBeatForSubdivision(SubdivisionId::quarterTriplet) == 3);
    assert(stepsPerBeatForSubdivision(SubdivisionId::eighth) == 2);
    assert(stepsPerBeatForSubdivision(SubdivisionId::sixteenth) == 4);
    assert(stepsPerBeatForSubdivision(SubdivisionId::sixteenthTriplet) == 6);
}

void testRhythmRegenerationKeepsPreviousNotes() {
    Controls controls;
    controls.seed = 77u;
    controls.genre = GenreId::dub;
    controls.repeat = RepeatId::off;   // with Repeat the first cell keeps them (testRepeatMakesRiffs)

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
    const PatternState original = pattern;

    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, false);

    assert(pattern.eventCount > 0);
    for (int index = 0; index < pattern.eventCount; ++index) {
        const NoteEvent& expected = original.events[index % original.eventCount];
        assert(pattern.events[index].note == expected.note);
        assert(pattern.events[index].velocity == expected.velocity);
    }
}

void testTransportHelpers() {
    PatternState pattern;
    pattern.patternSteps = 16;
    pattern.eventCount = 2;
    pattern.events[0] = NoteEvent{0, 4, 36, 100};
    pattern.events[1] = NoteEvent{8, 2, 40, 90};

    assert(transportRestartDetected(false, -1, 0));
    assert(transportRestartDetected(true, 12, 4));
    assert(!transportRestartDetected(true, 4, 8));

    assert(std::fabs(localStepFromAbsolute(pattern, 18.5) - 2.5) < 1e-9);
    assert(findActiveEvent(pattern, 1.0)->note == 36);
    assert(findActiveEvent(pattern, 9.0)->note == 40);
    assert(findEventStartingAt(pattern, 8)->velocity == 90);
    assert(anyEventEndsAt(pattern, 4));
    assert(!anyEventEndsAt(pattern, 5));
    assert(localStepForBoundary(pattern, 17) == 1);
    assert(frameForBoundary(12.0, 16.0, 64, 14) == 31);
}

void testVariationMutatesAfterLoopThreshold() {
    Controls controls;
    controls.seed = 19u;
    controls.vary = 1.0f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
    const int originalSerial = pattern.generationSerial;

    VariationState variation;
    const bool changed = applyLoopVariation(pattern, variation, controls, ::downspout::Meter {}, 4.0);

    assert(changed);
    assert(variation.completedLoops == 1);
    assert(variation.lastMutationLoop == 1);
    assert(pattern.generationSerial > originalSerial);
}

void testExplicitStyleModesChangePatternShape() {
    Controls controls;
    controls.seed = 314u;
    controls.genre = GenreId::funk;
    controls.lengthBeats = 12;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.68f;
    controls.hold = 0.40f;

    PatternState jig;
    controls.styleMode = StyleModeId::jig;
    regeneratePattern(jig, controls, ::downspout::makeMeter(6, 8), true, true);

    PatternState straight;
    controls.styleMode = StyleModeId::straight;
    regeneratePattern(straight, controls, ::downspout::makeMeter(6, 8), true, true);

    assert(hasEventStartingAt(jig, 12));
    assert(patternsDiffer(jig, straight));
}

void testJazzGenreOutlinesTwoFiveOne() {
    Controls controls;
    controls.seed = 909u;
    controls.genre = GenreId::jazz;
    controls.scale = ScaleId::major;
    controls.rootNote = 36;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.82f;
    controls.hold = 0.25f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    assert(pattern.stepsPerBar == 16);
    assert(pattern.patternSteps == 64);

    const NoteEvent* two = eventStartingAt(pattern, 0);
    const NoteEvent* five = eventStartingAt(pattern, 16);
    const NoteEvent* one = eventStartingAt(pattern, 32);
    const NoteEvent* turnaround = eventStartingAt(pattern, 48);

    assert(two != nullptr);
    assert(five != nullptr);
    assert(one != nullptr);
    assert(turnaround != nullptr);
    assert(relativePitchClass(two->note, controls.rootNote) == 2);
    assert(relativePitchClass(five->note, controls.rootNote) == 7);
    assert(relativePitchClass(one->note, controls.rootNote) == 0);
    assert(relativePitchClass(turnaround->note, controls.rootNote) == 9);
    assert(hasEventStartingAt(pattern, 4));
    assert(hasEventStartingAt(pattern, 8));
}

void testJazzRoleColorsUseModalChordTones() {
    Controls controls;
    controls.seed = 909u;
    controls.genre = GenreId::jazz;
    controls.scale = ScaleId::major;
    controls.rootNote = 36;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.82f;
    controls.hold = 0.25f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    const NoteEvent* twoBeatTwo = eventStartingAt(pattern, 4);
    const NoteEvent* fiveBeatTwo = eventStartingAt(pattern, 20);
    const NoteEvent* oneBeatThree = eventStartingAt(pattern, 40);

    assert(twoBeatTwo != nullptr);
    assert(fiveBeatTwo != nullptr);
    assert(oneBeatThree != nullptr);
    assert(relativePitchClass(twoBeatTwo->note, controls.rootNote) == 5);
    assert(relativePitchClass(fiveBeatTwo->note, controls.rootNote) == 11);
    assert(relativePitchClass(oneBeatThree->note, controls.rootNote) == 7);
}

void testJazzDominantBarCanUseAlteredColor() {
    Controls controls;
    controls.seed = 5u;
    controls.genre = GenreId::jazz;
    controls.scale = ScaleId::major;
    controls.rootNote = 36;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.82f;
    controls.hold = 0.25f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    const NoteEvent* dominantColorTone = eventStartingAt(pattern, 24);

    assert(dominantColorTone != nullptr);
    assert(relativePitchClass(dominantColorTone->note, controls.rootNote) == 8);
}

void testColorControlsJazzDominantIntensity() {
    Controls controls;
    controls.seed = 5u;
    controls.genre = GenreId::jazz;
    controls.scale = ScaleId::major;
    controls.rootNote = 36;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.82f;
    controls.hold = 0.25f;

    PatternState lowColor;
    controls.color = 0.0f;
    regeneratePattern(lowColor, controls, ::downspout::Meter {}, true, true);

    PatternState highColor;
    controls.color = 1.0f;
    regeneratePattern(highColor, controls, ::downspout::Meter {}, true, true);

    const NoteEvent* lowDominantTone = eventStartingAt(lowColor, 24);
    const NoteEvent* highDominantTone = eventStartingAt(highColor, 24);

    assert(lowDominantTone != nullptr);
    assert(highDominantTone != nullptr);
    assert(relativePitchClass(lowDominantTone->note, controls.rootNote) == 2);
    assert(relativePitchClass(highDominantTone->note, controls.rootNote) == 8);
}

void testColorInfluencesNonJazzGenres() {
    Controls controls;
    controls.seed = 77u;
    controls.genre = GenreId::funk;
    controls.scale = ScaleId::blues;
    controls.rootNote = 36;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.80f;
    controls.hold = 0.25f;

    PatternState lowColor;
    controls.color = 0.0f;
    regeneratePattern(lowColor, controls, ::downspout::Meter {}, true, true);

    PatternState highColor;
    controls.color = 1.0f;
    regeneratePattern(highColor, controls, ::downspout::Meter {}, true, true);

    assert(patternsDiffer(lowColor, highColor));
}

void testJazzStrongBeatsTargetChordTones() {
    Controls controls;
    controls.seed = 909u;
    controls.genre = GenreId::jazz;
    controls.scale = ScaleId::major;
    controls.rootNote = 36;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.82f;
    controls.hold = 0.25f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    static constexpr int kTwoChord[] = {2, 5, 9, 0};
    static constexpr int kFiveChord[] = {7, 11, 2, 5};
    static constexpr int kOneChord[] = {0, 4, 7, 11};
    static constexpr int kTurnaroundChord[] = {9, 0, 4, 7};

    const NoteEvent* twoRoot = eventStartingAt(pattern, 0);
    const NoteEvent* twoThird = eventStartingAt(pattern, 4);
    const NoteEvent* twoFifth = eventStartingAt(pattern, 8);
    const NoteEvent* fiveRoot = eventStartingAt(pattern, 16);
    const NoteEvent* fiveThird = eventStartingAt(pattern, 20);
    const NoteEvent* fiveFifth = eventStartingAt(pattern, 24);
    const NoteEvent* fiveSeventh = eventStartingAt(pattern, 28);
    const NoteEvent* oneRoot = eventStartingAt(pattern, 32);
    const NoteEvent* oneThird = eventStartingAt(pattern, 36);
    const NoteEvent* oneFifth = eventStartingAt(pattern, 40);
    const NoteEvent* oneSeventh = eventStartingAt(pattern, 44);
    const NoteEvent* turnaroundRoot = eventStartingAt(pattern, 48);
    const NoteEvent* turnaroundThird = eventStartingAt(pattern, 52);
    const NoteEvent* turnaroundFifth = eventStartingAt(pattern, 56);
    const NoteEvent* turnaroundSeventh = eventStartingAt(pattern, 60);

    assert(twoRoot != nullptr);
    assert(twoThird != nullptr);
    assert(twoFifth != nullptr);
    assert(fiveRoot != nullptr);
    assert(fiveThird != nullptr);
    assert(fiveFifth != nullptr);
    assert(fiveSeventh != nullptr);
    assert(oneRoot != nullptr);
    assert(oneThird != nullptr);
    assert(oneFifth != nullptr);
    assert(oneSeventh != nullptr);
    assert(turnaroundRoot != nullptr);
    assert(turnaroundThird != nullptr);
    assert(turnaroundFifth != nullptr);
    assert(turnaroundSeventh != nullptr);

    assert(pitchClassInSet(relativePitchClass(twoRoot->note, controls.rootNote), kTwoChord, 4));
    assert(pitchClassInSet(relativePitchClass(twoThird->note, controls.rootNote), kTwoChord, 4));
    assert(pitchClassInSet(relativePitchClass(twoFifth->note, controls.rootNote), kTwoChord, 4));
    assert(pitchClassInSet(relativePitchClass(fiveRoot->note, controls.rootNote), kFiveChord, 4));
    assert(pitchClassInSet(relativePitchClass(fiveThird->note, controls.rootNote), kFiveChord, 4));
    assert(pitchClassInSet(relativePitchClass(fiveFifth->note, controls.rootNote), kFiveChord, 4));
    assert(pitchClassInSet(relativePitchClass(fiveSeventh->note, controls.rootNote), kFiveChord, 4));
    assert(pitchClassInSet(relativePitchClass(oneRoot->note, controls.rootNote), kOneChord, 4));
    assert(pitchClassInSet(relativePitchClass(oneThird->note, controls.rootNote), kOneChord, 4));
    assert(pitchClassInSet(relativePitchClass(oneFifth->note, controls.rootNote), kOneChord, 4));
    assert(pitchClassInSet(relativePitchClass(oneSeventh->note, controls.rootNote), kOneChord, 4));
    assert(pitchClassInSet(relativePitchClass(turnaroundRoot->note, controls.rootNote), kTurnaroundChord, 4));
    assert(pitchClassInSet(relativePitchClass(turnaroundThird->note, controls.rootNote), kTurnaroundChord, 4));
    assert(pitchClassInSet(relativePitchClass(turnaroundFifth->note, controls.rootNote), kTurnaroundChord, 4));
    assert(pitchClassInSet(relativePitchClass(turnaroundSeventh->note, controls.rootNote), kTurnaroundChord, 4));
}

void testJazzApproachAndEnclosureNotesTargetChordTones() {
    Controls controls;
    controls.seed = 1u;
    controls.genre = GenreId::jazz;
    controls.scale = ScaleId::major;
    controls.rootNote = 36;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.95f;
    controls.hold = 0.20f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    const NoteEvent* upperEnclosure = eventStartingAt(pattern, 2);
    const NoteEvent* lowerEnclosure = eventStartingAt(pattern, 3);
    const NoteEvent* target = eventStartingAt(pattern, 4);

    assert(upperEnclosure != nullptr);
    assert(lowerEnclosure != nullptr);
    assert(target != nullptr);
    assert(relativePitchClass(upperEnclosure->note, controls.rootNote) == 6);
    assert(relativePitchClass(lowerEnclosure->note, controls.rootNote) == 4);
    assert(relativePitchClass(target->note, controls.rootNote) == 5);

    controls.seed = 5u;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    const NoteEvent* lowerApproach = eventStartingAt(pattern, 31);
    const NoteEvent* nextBarRoot = eventStartingAt(pattern, 32);

    assert(lowerApproach != nullptr);
    assert(nextBarRoot != nullptr);
    assert(relativePitchClass(lowerApproach->note, controls.rootNote) == 11);
    assert(relativePitchClass(nextBarRoot->note, controls.rootNote) == 0);
}

void testScaleIdsAreAppendOnly() {
    // Ordinals are serialised in host state — any insertion breaks saved projects.
    // When adding scales, append before count and update these pins.
    assert(static_cast<int>(ScaleId::major)               == 0);
    assert(static_cast<int>(ScaleId::ionian)              == 1);
    assert(static_cast<int>(ScaleId::minor)               == 2);
    assert(static_cast<int>(ScaleId::harmonicMinor)       == 3);
    assert(static_cast<int>(ScaleId::melodicMinor)        == 4);
    assert(static_cast<int>(ScaleId::neapolitanMajor)     == 11);
    assert(static_cast<int>(ScaleId::neapolitanMinor)     == 12);
    assert(static_cast<int>(ScaleId::wholeTone)           == 16);
    assert(static_cast<int>(ScaleId::altered)             == 17);
    assert(static_cast<int>(ScaleId::halfWholeDiminished) == 18);
    assert(static_cast<int>(ScaleId::wholeHalfDiminished) == 19);
    assert(static_cast<int>(ScaleId::bebopDominant)       == 20);
    assert(static_cast<int>(ScaleId::bebopMajor)          == 21);
    assert(static_cast<int>(ScaleId::bebopMinor)          == 22);
    assert(static_cast<int>(ScaleId::count)               == 23);
}

void testFugueGenreIsAppendedAndAnswersAtDominant() {
    assert(static_cast<int>(GenreId::jazz) == 8);
    assert(static_cast<int>(GenreId::fugue) == 9);
    assert(static_cast<int>(GenreId::rock) == 10);
    assert(static_cast<int>(GenreId::moroder) == 11);
    assert(static_cast<int>(GenreId::descending) == 12);
    assert(static_cast<int>(GenreId::descendingBars) == 13);
    assert(static_cast<int>(GenreId::ascending) == 14);
    assert(static_cast<int>(GenreId::ascendingBars) == 15);
    assert(static_cast<int>(GenreId::count) == 16);

    Controls controls;
    controls.seed = 1701u;
    controls.genre = GenreId::fugue;
    controls.scale = ScaleId::harmonicMinor;
    controls.rootNote = 36;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.55f;
    controls.color = 0.20f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    assert(pattern.stepsPerBar == 16);
    assert(pattern.patternSteps == 64);

    const NoteEvent* subject = eventStartingAt(pattern, 0);
    const NoteEvent* answer = eventStartingAt(pattern, 16);
    const NoteEvent* cadencePedal = eventStartingAt(pattern, 56);

    assert(subject != nullptr);
    assert(answer != nullptr);
    assert(cadencePedal != nullptr);
    assert(relativePitchClass(subject->note, controls.rootNote) == 0);
    assert(relativePitchClass(answer->note, controls.rootNote) == 7);
    assert(relativePitchClass(cadencePedal->note, controls.rootNote) == 0);
}

void testRockGenrePinsBeatAnchors() {
    Controls controls;
    controls.seed = 6161u;
    controls.genre = GenreId::rock;
    controls.scale = ScaleId::minor;
    controls.lengthBeats = 8;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.25f;
    controls.hold = 0.52f;
    controls.accent = 0.78f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    assert(pattern.stepsPerBeat == 4);
    assert(pattern.patternSteps == 32);
    for (int step = 0; step < pattern.patternSteps; step += pattern.stepsPerBeat) {
        const NoteEvent* event = eventStartingAt(pattern, step);
        assert(event != nullptr);
        assert(event->velocity >= 100);
    }
}

void testMoroderGenreUsesRepetitiveBrightPulse() {
    Controls controls;
    controls.seed = 1977u;
    controls.genre = GenreId::moroder;
    controls.scale = ScaleId::major;
    controls.rootNote = 36;
    controls.lengthBeats = 8;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.82f;
    controls.hold = 0.12f;
    controls.accent = 0.70f;
    controls.color = 0.15f;

    PatternState lowColor;
    regeneratePattern(lowColor, controls, ::downspout::Meter {}, true, true);

    assert(lowColor.stepsPerBeat == 4);
    assert(lowColor.patternSteps == 32);
    for (int step = 0; step < 12; ++step) {
        assert(hasEventStartingAt(lowColor, step));
    }

    const NoteEvent* first = eventStartingAt(lowColor, 0);
    const NoteEvent* second = eventStartingAt(lowColor, 1);
    assert(first != nullptr);
    assert(second != nullptr);
    assert(relativePitchClass(first->note, controls.rootNote) == 0);
    assert(relativePitchClass(second->note, controls.rootNote) == 7);
    assert(first->velocity > second->velocity);

    controls.color = 0.95f;
    PatternState highColor;
    regeneratePattern(highColor, controls, ::downspout::Meter {}, true, true);

    bool hasBrightTurn = false;
    bool pitchClasses[12] {};
    int pitchClassCount = 0;
    for (int index = 0; index < highColor.eventCount; ++index) {
        const int pc = relativePitchClass(highColor.events[index].note, controls.rootNote);
        if (!pitchClasses[pc]) {
            pitchClasses[pc] = true;
            ++pitchClassCount;
        }
        if (pc == 4 || pc == 9 || pc == 11 || pc == 2) {
            hasBrightTurn = true;
        }
    }

    assert(hasBrightTurn);
    assert(pitchClassCount >= 4);
    assert(patternsDiffer(lowColor, highColor));
}

// ---- Descending genre --------------------------------------------------------------------------------------------

Controls descendingControls(const std::uint32_t seed, const float color) {
    Controls controls;
    controls.seed = seed;
    controls.genre = GenreId::descending;
    controls.scale = ScaleId::minor;
    controls.rootNote = 36;
    controls.reg = 1;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.5f;
    controls.color = color;
    return controls;
}

Controls ascendingControls(const std::uint32_t seed, const float color) {
    Controls controls;
    controls.seed = seed;
    controls.genre = GenreId::ascending;
    controls.scale = ScaleId::minor;
    controls.rootNote = 36;
    controls.reg = 1;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.5f;
    controls.color = color;
    return controls;
}

// Notes in time order (events are sorted by start step).
std::vector<int> notesOf(const PatternState& pattern) {
    std::vector<int> notes;
    for (int index = 0; index < pattern.eventCount; ++index) {
        notes.push_back(pattern.events[index].note);
    }
    return notes;
}

void testDescendingWithoutColorIsAStrictStaircase() {
    // Every scale, several densities and subdivisions: the line never rises, starts above the root and
    // ends exactly on it.
    for (int scale = 0; scale < static_cast<int>(ScaleId::count); ++scale) {
        for (const float density : {0.15f, 0.5f, 0.9f}) {
            for (const SubdivisionId subdivision : {SubdivisionId::eighth, SubdivisionId::sixteenth, SubdivisionId::quarter}) {
                Controls controls = descendingControls(77u + static_cast<std::uint32_t>(scale), 0.0f);
                controls.scale = static_cast<ScaleId>(scale);
                controls.density = density;
                controls.subdivision = subdivision;

                PatternState pattern;
                regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
                const std::vector<int> notes = notesOf(pattern);
                assert(notes.size() >= 2);
                for (std::size_t i = 1; i < notes.size(); ++i) {
                    assert(notes[i] <= notes[i - 1]);
                }
                assert(notes.back() == controls.rootNote + registerOffset(controls.reg));
                assert(notes.front() >= notes.back() + 3);
                assert(notes.front() <= notes.back() + 24);  // at most a bit over an octave and a half
                assert(eventStartingAt(pattern, 0) != nullptr);
            }
        }
    }
}

void testDescendingColorWandersButStillDescends() {
    bool everRose = false;
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        Controls controls = descendingControls(seed, 1.0f);
        PatternState pattern;
        regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
        const std::vector<int> notes = notesOf(pattern);
        const int root = controls.rootNote + registerOffset(controls.reg);
        assert(notes.size() >= 4);
        assert(notes.back() == root);
        assert(notes.front() > notes.back());
        for (std::size_t i = 0; i < notes.size(); ++i) {
            assert(notes[i] >= root);
            assert(notes[i] <= notes.front() + 4);
            if (i > 0 && notes[i] > notes[i - 1]) {
                everRose = true;
                assert(notes[i] - notes[i - 1] <= 6);  // a step back up, never a leap
            }
        }
        // net trend: the first half sits above the second half
        long firstHalf = 0, secondHalf = 0;
        for (std::size_t i = 0; i < notes.size() / 2; ++i) firstHalf += notes[i];
        for (std::size_t i = notes.size() - notes.size() / 2; i < notes.size(); ++i) secondHalf += notes[i];
        assert(firstHalf > secondHalf);
    }
    assert(everRose);  // at full colour it really does wander

    // ... and with colour 0 it never does, for the same seeds.
    for (std::uint32_t seed = 1; seed <= 40; ++seed) {
        PatternState pattern;
        regeneratePattern(pattern, descendingControls(seed, 0.0f), ::downspout::Meter {}, true, true);
        const std::vector<int> notes = notesOf(pattern);
        for (std::size_t i = 1; i < notes.size(); ++i) assert(notes[i] <= notes[i - 1]);
    }
}

void testDescendingColorControlChangesTheLine() {
    PatternState strict, wandering;
    regeneratePattern(strict, descendingControls(9u, 0.0f), ::downspout::Meter {}, true, true);
    regeneratePattern(wandering, descendingControls(9u, 1.0f), ::downspout::Meter {}, true, true);
    assert(strict.eventCount == wandering.eventCount);  // colour does not touch the rhythm
    assert(notesOf(strict) != notesOf(wandering));
}

void testDescendingLineAdaptsWhenOnlyTheRhythmIsRegenerated() {
    Controls controls = descendingControls(31u, 0.0f);
    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
    for (int round = 0; round < 6; ++round) {
        regeneratePattern(pattern, controls, ::downspout::Meter {}, true, false);
        const std::vector<int> notes = notesOf(pattern);
        assert(notes.size() >= 2);
        for (std::size_t i = 1; i < notes.size(); ++i) assert(notes[i] <= notes[i - 1]);
        assert(notes.back() == controls.rootNote + registerOffset(controls.reg));
    }
}

void testDescendingNotesOnlyRegenerationKeepsTheRhythm() {
    Controls controls = descendingControls(5u, 0.5f);
    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
    const PatternState before = pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false, true);
    assert(pattern.eventCount == before.eventCount);
    for (int index = 0; index < pattern.eventCount; ++index) {
        assert(pattern.events[index].startStep == before.events[index].startStep);
    }
}

void testDescendingGenreStaysInRangeAcrossRegisters() {
    for (int reg = 0; reg <= 3; ++reg) {
        for (const int root : {0, 24, 36, 60, 96}) {
            Controls controls = descendingControls(3u, 0.8f);
            controls.reg = reg;
            controls.rootNote = root;
            PatternState pattern;
            regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
            for (int index = 0; index < pattern.eventCount; ++index) {
                assert(pattern.events[index].note >= 0 && pattern.events[index].note <= 127);
                assert(pattern.events[index].velocity >= 1 && pattern.events[index].velocity <= 127);
            }
        }
    }
}

void testDescendingGenreRoundTripsAndClamps() {
    Controls controls = descendingControls(2u, 0.3f);
    const auto restored = deserializeControls(serializeControls(controls));
    assert(restored.has_value());
    assert(restored->genre == GenreId::descending);
    assert(clampControls(controls).genre == GenreId::descending);
    controls.genre = static_cast<GenreId>(static_cast<int>(GenreId::count) + 5);
    assert(clampControls(controls).genre == GenreId::ascendingBars);  // the highest valid genre
}

void testDescendingPartialMutationKeepsTheDescent() {
    Controls controls = descendingControls(8u, 0.5f);
    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
    for (int round = 0; round < 10; ++round) {
        partialNoteMutation(pattern, controls, 0.6f);
        const std::vector<int> notes = notesOf(pattern);
        long firstHalf = 0, secondHalf = 0;
        for (std::size_t i = 0; i < notes.size() / 2; ++i) firstHalf += notes[i];
        for (std::size_t i = notes.size() - notes.size() / 2; i < notes.size(); ++i) secondHalf += notes[i];
        assert(firstHalf > secondHalf);
    }
}

void testDescendingBarsRestartsTheDescentInEveryBar() {
    for (const float color : {0.0f, 0.8f}) {
        for (std::uint32_t seed = 1; seed <= 20; ++seed) {
            Controls controls = descendingControls(seed, color);
            controls.genre = GenreId::descendingBars;
            PatternState pattern;
            regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
            const int root = controls.rootNote + registerOffset(controls.reg);
            int bars = 0;
            int index = 0;
            while (index < pattern.eventCount) {
                const int bar = pattern.events[index].startStep / pattern.stepsPerBar;
                int last = index;
                while (last + 1 < pattern.eventCount &&
                       pattern.events[last + 1].startStep / pattern.stepsPerBar == bar) {
                    last += 1;
                }
                assert(pattern.events[last].note == root);  // every bar ends on the root
                if (color == 0.0f) {
                    for (int i = index + 1; i <= last; ++i) assert(pattern.events[i].note <= pattern.events[i - 1].note);
                }
                bars += 1;
                index = last + 1;
            }
            assert(bars >= 2);
        }
    }
}

void testDescendingBarsDiffersFromWholePatternDescent() {
    Controls whole = descendingControls(12u, 0.0f);
    Controls bars = whole;
    bars.genre = GenreId::descendingBars;
    PatternState a, b;
    regeneratePattern(a, whole, ::downspout::Meter {}, true, true);
    regeneratePattern(b, bars, ::downspout::Meter {}, true, true);
    assert(notesOf(a) != notesOf(b));
    // The restart: some note after the first bar is higher than the note before it.
    bool rises = false;
    const std::vector<int> n = notesOf(b);
    for (std::size_t i = 1; i < n.size(); ++i) rises = rises || n[i] > n[i - 1];
    assert(rises);
    // Rhythm-only regeneration keeps every bar ending on the root.
    for (int round = 0; round < 4; ++round) {
        regeneratePattern(b, bars, ::downspout::Meter {}, true, false);
        assert(notesOf(b).back() == bars.rootNote + registerOffset(bars.reg));
    }
}

void testAscendingWithoutColorIsAStrictStaircase() {
    for (int scale = 0; scale < static_cast<int>(ScaleId::count); ++scale) {
        for (const float density : {0.15f, 0.5f, 0.9f}) {
            for (const SubdivisionId subdivision : {SubdivisionId::eighth, SubdivisionId::sixteenth, SubdivisionId::quarter}) {
                Controls controls = ascendingControls(90u + static_cast<std::uint32_t>(scale), 0.0f);
                controls.scale = static_cast<ScaleId>(scale);
                controls.density = density;
                controls.subdivision = subdivision;

                PatternState pattern;
                regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
                const std::vector<int> notes = notesOf(pattern);
                assert(notes.size() >= 2);
                for (std::size_t i = 1; i < notes.size(); ++i) {
                    assert(notes[i] >= notes[i - 1]);
                }
                assert(notes.front() == controls.rootNote + registerOffset(controls.reg));
                assert(notes.back() >= notes.front() + 3);
                assert(notes.back() <= notes.front() + 24);
                assert(eventStartingAt(pattern, 0) != nullptr);
            }
        }
    }
}

void testAscendingBarsRestartsTheAscentInEveryBar() {
    for (const float color : {0.0f, 0.8f}) {
        for (std::uint32_t seed = 1; seed <= 20; ++seed) {
            Controls controls = ascendingControls(seed, color);
            controls.genre = GenreId::ascendingBars;
            PatternState pattern;
            regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);
            const int root = controls.rootNote + registerOffset(controls.reg);
            int bars = 0;
            int index = 0;
            while (index < pattern.eventCount) {
                const int bar = pattern.events[index].startStep / pattern.stepsPerBar;
                int last = index;
                while (last + 1 < pattern.eventCount &&
                       pattern.events[last + 1].startStep / pattern.stepsPerBar == bar) {
                    last += 1;
                }
                assert(pattern.events[index].note == root);  // every bar starts on the root
                if (color == 0.0f) {
                    for (int i = index + 1; i <= last; ++i) assert(pattern.events[i].note >= pattern.events[i - 1].note);
                }
                bars += 1;
                index = last + 1;
            }
            assert(bars >= 2);
        }
    }
}

void testBebopDominantScaleConstrainsGeneratedNotes() {
    Controls controls;
    controls.seed = 1001u;
    controls.genre = GenreId::jazz;
    controls.scale = ScaleId::bebopDominant;
    controls.rootNote = 36;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.82f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, true, true);

    static constexpr int kAllowed[] = {0, 2, 4, 5, 7, 9, 10, 11};
    assert(pattern.eventCount > 0);
    for (int index = 0; index < pattern.eventCount; ++index) {
        const int pc = relativePitchClass(pattern.events[index].note, controls.rootNote);
        assert(pitchClassInSet(pc, kAllowed, 8));
    }
}

void testStateSanitization() {
    PatternState raw;
    raw.patternSteps = 999;
    raw.stepsPerBeat = 99;
    raw.meter = ::downspout::makeMeter(6, 8);
    raw.eventCount = 2;
    raw.events[0] = NoteEvent{-5, 0, -1, 200};
    raw.events[1] = NoteEvent{999, 999, 300, -2};

    bool valid = false;
    const PatternState sanitized = sanitizePatternState(raw, &valid);
    assert(valid);
    assert(sanitized.version == kPatternStateVersion);
    assert(sanitized.patternSteps == kMaxPatternSteps);
    assert(sanitized.stepsPerBeat == 6);
    assert(sanitized.stepsPerBar == 36);
    assert(sanitized.meter.numerator == 6);
    assert(sanitized.meter.denominator == 8);
    assert(sanitized.events[0].startStep == 0);
    assert(sanitized.events[0].durationSteps == 1);
    assert(sanitized.events[0].note == 0);
    assert(sanitized.events[0].velocity == 127);
    assert(sanitized.events[1].startStep == kMaxPatternSteps - 1);
    assert(sanitized.events[1].durationSteps == kMaxPatternSteps);
    assert(sanitized.events[1].note == 127);
    assert(sanitized.events[1].velocity == 1);

    VariationState variation;
    variation.version = 99;
    const VariationState sanitizedVariation = sanitizeVariationState(variation);
    assert(sanitizedVariation.version == kVariationStateVersion);

    Controls controls;
    controls.color = 2.0f;
    assert(std::fabs(clampControls(controls).color - 1.0f) < 0.0001f);
    controls.color = -1.0f;
    assert(std::fabs(clampControls(controls).color) < 0.0001f);
}

void testEngineRewindResyncAndStopNoteOff() {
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
    engine.pattern.events[0] = NoteEvent{0, 8, 48, 101};

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.beatsPerBar = 4.0;
    transport.beatType = 4.0;
    transport.bpm = 120.0;
    transport.bar = 0.0;
    transport.barBeat = 1.0;
    transport.meter = ::downspout::Meter {};

    BlockResult result = processBlock(engine, controls, transport, 64, 48000.0);
    assert(result.eventCount == 1);
    assert(result.events[0].type == MidiEventType::noteOn);
    assert(result.events[0].data1 == 48);

    engine.wasPlaying = true;
    engine.lastTransportStep = 10;
    engine.activeNote = 70;
    transport.barBeat = 0.0;
    result = processBlock(engine, controls, transport, 64, 48000.0);
    assert(result.eventCount >= 2);
    assert(result.events[0].type == MidiEventType::noteOff);
    assert(result.events[0].data1 == 70);
    assert(result.events[1].type == MidiEventType::noteOn);
    assert(result.events[1].data1 == 48);

    transport.playing = false;
    result = processBlock(engine, controls, transport, 64, 48000.0);
    assert(result.eventCount == 1);
    assert(result.events[0].type == MidiEventType::noteOff);
    assert(engine.activeNote == -1);
}

void testEngineBoundaryEndThenStartScheduling() {
    Controls controls;
    controls.channel = 2;

    EngineState engine;
    activate(engine, controls);

    engine.patternValid = true;
    engine.pattern.patternSteps = 16;
    engine.pattern.stepsPerBeat = 4;
    engine.pattern.stepsPerBar = 16;
    engine.pattern.meter = ::downspout::Meter {};
    engine.pattern.eventCount = 2;
    engine.pattern.events[0] = NoteEvent{0, 1, 40, 90};
    engine.pattern.events[1] = NoteEvent{1, 2, 43, 95};
    engine.activeNote = 40;
    engine.wasPlaying = true;
    engine.lastTransportStep = 0;

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.beatsPerBar = 4.0;
    transport.beatType = 4.0;
    transport.bpm = 120.0;
    transport.bar = 0.0;
    transport.barBeat = 0.249;
    transport.meter = ::downspout::Meter {};

    const BlockResult result = processBlock(engine, controls, transport, 1024, 48000.0);
    assert(result.eventCount >= 2);
    assert(result.events[0].type == MidiEventType::noteOff);
    assert(result.events[0].data1 == 40);
    assert(result.events[1].type == MidiEventType::noteOn);
    assert(result.events[1].data1 == 43);
    assert(result.events[1].frame >= result.events[0].frame);
    assert(result.events[1].channel == 1);
}

int countNoteOns(const BlockResult& result, const int note) {
    int count = 0;
    for (int index = 0; index < result.eventCount; ++index) {
        count += result.events[index].type == MidiEventType::noteOn && result.events[index].data1 == note ? 1 : 0;
    }
    return count;
}

// A step boundary exactly on a block edge belongs to the block that ends on it. The next block's host
// position can round a hair below that step (floating-point song position), and must not play it again.
void testBlockEdgeBoundaryIsNotPlayedTwice() {
    Controls controls;
    controls.lengthBeats = 4;
    for (const double below : {0.0, 1e-9, 1e-7}) {
        EngineState engine;
        activate(engine, controls);
        engine.patternValid = true;
        engine.pattern.patternSteps = 16;
        engine.pattern.stepsPerBeat = 4;
        engine.pattern.stepsPerBar = 16;
        engine.pattern.meter = ::downspout::Meter {};
        engine.pattern.eventCount = 2;
        engine.pattern.events[0] = NoteEvent{0, 2, 40, 100};
        engine.pattern.events[1] = NoteEvent{4, 2, 48, 100};

        // 6000 frames at 120 bpm and 48 kHz is a quarter beat, one 16th step.
        // Block A covers beats 0.75-1.0, so it ends exactly on step 4; block B starts "at" beat 1.0.
        BlockResult a = processBlock(engine, controls, playingTransport(0.75), 6000, 48000.0);
        BlockResult b = processBlock(engine, controls, playingTransport(1.0 - below), 6000, 48000.0);
        assert(countNoteOns(a, 48) + countNoteOns(b, 48) == 1);

        // The same at the loop point: step 16 is step 0 of the next loop, and the loop is counted once.
        engine = EngineState {};
        activate(engine, controls);
        engine.patternValid = true;
        engine.pattern.patternSteps = 16;
        engine.pattern.stepsPerBeat = 4;
        engine.pattern.stepsPerBar = 16;
        engine.pattern.meter = ::downspout::Meter {};
        engine.pattern.eventCount = 2;
        engine.pattern.events[0] = NoteEvent{0, 2, 40, 100};
        engine.pattern.events[1] = NoteEvent{4, 2, 48, 100};
        a = processBlock(engine, controls, playingTransport(3.75), 6000, 48000.0);
        b = processBlock(engine, controls, playingTransport(4.0 - below), 6000, 48000.0);
        assert(countNoteOns(a, 40) + countNoteOns(b, 40) == 1);
        assert(engine.variation.completedLoops == 1);

        // A real rewind still replays the step.
        b = processBlock(engine, controls, playingTransport(0.0), 6000, 48000.0);
        assert(countNoteOns(b, 40) == 1);
    }
}

// The Channel selector lists "1".."16" for parameter values 1-16 (it used to show and commit index = value).
void testChannelSelectorMapsItemsToChannels() {
    const int first = kMidiChannelSelectorFirstValue;
    assert(first == 1);
    for (int channel = 1; channel <= 16; ++channel) {
        const int item = selectorItemForValue(first, 16, static_cast<float>(channel));
        assert(item == channel - 1);   // items[item] is the text of the channel number
        assert(selectorValueForItem(first, 16, item) == static_cast<float>(channel));
    }
    assert(selectorValueForItem(first, 16, 15) == 16.0f);   // channel 16 is reachable from the list
    assert(selectorItemForValue(first, 16, 0.0f) == 0);     // out-of-range values clamp to the list
    assert(selectorItemForValue(first, 16, 40.0f) == 15);
    // Zero-based selectors (scale, genre ...) are unchanged.
    for (int item = 0; item < 5; ++item) {
        assert(selectorItemForValue(0, 5, static_cast<float>(item)) == item);
        assert(selectorValueForItem(0, 5, item) == static_cast<float>(item));
    }
}

PatternState refit(EngineState& engine, const Controls& controls) {
    TransportSnapshot stopped;
    stopped.valid = true;
    stopped.playing = false;
    stopped.meter = ::downspout::Meter {};
    (void)processBlock(engine, controls, stopped, 64, 48000.0);
    return engine.pattern;
}

bool sameOnsets(const PatternState& a, const PatternState& b) {
    if (a.eventCount != b.eventCount) return false;
    for (int i = 0; i < a.eventCount; ++i)
        if (a.events[i].startStep != b.events[i].startStep) return false;
    return true;
}

bool sameField(const PatternState& a, const PatternState& b, std::int32_t NoteEvent::*field) {
    if (a.eventCount != b.eventCount) return false;
    for (int i = 0; i < a.eventCount; ++i)
        if (a.events[i].*field != b.events[i].*field) return false;
    return true;
}

// Moving a control re-fits the same generation: Accent re-voices velocities only, Hold changes durations
// only, Color keeps the rhythm (Moroder's pulse uses Color by design), and any control moved back restores
// the exact line. New still draws a different one.
void testControlChangesKeepTheLine() {
    for (int genre = 0; genre < static_cast<int>(GenreId::count); ++genre) {
        Controls controls;
        controls.genre = static_cast<GenreId>(genre);
        controls.seed = 7u;
        EngineState engine;
        activate(engine, controls);
        const PatternState base = refit(engine, controls);

        Controls accent = controls;
        accent.accent = 0.9f;
        const PatternState accented = refit(engine, accent);
        assert(sameOnsets(accented, base));
        assert(sameField(accented, base, &NoteEvent::durationSteps));
        assert(sameField(accented, base, &NoteEvent::note));
        assert(!sameField(accented, base, &NoteEvent::velocity));

        Controls hold = controls;
        hold.hold = 0.8f;
        const PatternState held = refit(engine, hold);
        assert(sameOnsets(held, base));
        assert(sameField(held, base, &NoteEvent::note));
        if (controls.genre != GenreId::moroder) {   // Moroder squeezes Hold into short notes
            assert(!sameField(held, base, &NoteEvent::durationSteps));
        }

        if (controls.genre != GenreId::moroder) {
            Controls color = controls;
            color.color = 0.9f;
            const PatternState colored = refit(engine, color);
            assert(sameOnsets(colored, base));
            assert(sameField(colored, base, &NoteEvent::durationSteps));
        }

        // Every control that reshapes the pattern restores the line when moved back.
        const auto restores = [&](auto&& change) {
            Controls moved = controls;
            change(moved);
            (void)refit(engine, moved);
            return !patternsDiffer(refit(engine, controls), base);
        };
        assert(restores([](Controls& c) { c.accent = 0.1f; }));
        assert(restores([](Controls& c) { c.hold = 0.95f; }));
        assert(restores([](Controls& c) { c.color = 0.05f; }));
        assert(restores([](Controls& c) { c.density = 0.9f; }));
        assert(restores([](Controls& c) { c.rootNote = 41; }));
        assert(restores([](Controls& c) { c.scale = ScaleId::dorian; }));
        assert(restores([](Controls& c) { c.reg = 2; }));
        assert(restores([](Controls& c) { c.subdivision = SubdivisionId::eighth; }));
        assert(restores([](Controls& c) { c.lengthBeats = 24; }));
        assert(restores([](Controls& c) { c.styleMode = StyleModeId::reel; }));
        assert(restores([](Controls& c) { c.seed = 99u; }));
        assert(restores([genre](Controls& c) { c.genre = static_cast<GenreId>((genre + 1) % static_cast<int>(GenreId::count)); }));

        Controls fresh = controls;
        fresh.actionNew += 1;
        assert(patternsDiffer(refit(engine, fresh), base));
    }
}

// An Accent sweep (automation or conductor CC 22) must not retrigger the note that is sounding.
void testControlSweepDoesNotRetriggerTheHeldNote() {
    Controls controls;
    controls.seed = 11u;
    controls.hold = 1.0f;
    EngineState engine;
    activate(engine, controls);
    const NoteEvent* held = nullptr;
    for (int i = 0; i < engine.pattern.eventCount; ++i) {
        if (engine.pattern.events[i].durationSteps >= 3) {
            held = &engine.pattern.events[i];
            break;
        }
    }
    assert(held != nullptr);
    const int note = held->note;
    const double startBeat = (static_cast<double>(held->startStep) + 1.1) / 4.0;   // inside the note

    TransportSnapshot transport = playingTransport(startBeat);
    transport.bar = std::floor(startBeat / 4.0);
    transport.barBeat = startBeat - transport.bar * 4.0;
    BlockResult result = processBlock(engine, controls, transport, 64, 48000.0);
    assert(countNoteOns(result, note) == 1);

    const double blockBeats = 64.0 * 120.0 / (60.0 * 48000.0);
    for (int block = 1; block <= 6; ++block) {
        controls.accent = 0.1f * static_cast<float>(block);
        const double beat = startBeat + blockBeats * block;
        transport.bar = std::floor(beat / 4.0);
        transport.barBeat = beat - transport.bar * 4.0;
        result = processBlock(engine, controls, transport, 64, 48000.0);
        assert(result.eventCount == 0);
        assert(engine.activeNote == note);
    }

    // A control that ends the note where the transport is (Hold to zero) does stop it.
    controls.hold = 0.0f;
    const double beat = startBeat + blockBeats * 7;
    transport.bar = std::floor(beat / 4.0);
    transport.barBeat = beat - transport.bar * 4.0;
    result = processBlock(engine, controls, transport, 64, 48000.0);
    const double local = localStepFromAbsolute(engine.pattern, beat * 4.0);
    const NoteEvent* now = findActiveEvent(engine.pattern, local);
    if (now == nullptr) {
        assert(hasNoteOffFor(result, note));
        assert(engine.activeNote == -1);
    } else {
        assert(engine.activeNote == now->note);
    }
}

// A Rhythm press arriving in the same block as a control change still draws a new generation.
void testActionPressedWithAControlChangeStillDraws() {
    Controls controls;
    controls.seed = 5u;
    EngineState engine;
    activate(engine, controls);
    const int serial = engine.pattern.generationSerial;
    controls.accent = 0.8f;
    controls.actionRhythm += 1;
    (void)refit(engine, controls);
    assert(engine.pattern.generationSerial > serial);
}

struct TimedMidi {
    long frame;
    MidiEventType type;
    int note;
};

// Plays the engine continuously from `startBeat` for `frames` frames in blocks of `block` (120 bpm, 48 kHz).
std::vector<TimedMidi> playFrom(EngineState& engine, const Controls& controls, double startBeat, long frames, std::uint32_t block) {
    std::vector<TimedMidi> out;
    for (long pos = 0; pos < frames; pos += block) {
        const double beat = startBeat + static_cast<double>(pos) / 24000.0;
        TransportSnapshot transport = playingTransport(0.0);
        transport.bar = std::floor(beat / 4.0);
        transport.barBeat = beat - transport.bar * 4.0;
        const BlockResult result = processBlock(engine, controls, transport, block, 48000.0);
        for (int i = 0; i < result.eventCount; ++i)
            out.push_back({pos + static_cast<long>(result.events[i].frame), result.events[i].type, result.events[i].data1});
    }
    return out;
}

EngineState manualEngine(const Controls& controls, std::initializer_list<NoteEvent> events, int patternSteps, int stepsPerBeat = 4) {
    EngineState engine;
    activate(engine, controls);
    engine.patternValid = true;
    engine.pattern.patternSteps = patternSteps;
    engine.pattern.stepsPerBeat = stepsPerBeat;
    engine.pattern.stepsPerBar = stepsPerBeat * 4;
    engine.pattern.meter = ::downspout::Meter {};
    engine.pattern.eventCount = 0;
    for (const NoteEvent& event : events) engine.pattern.events[engine.pattern.eventCount++] = event;
    return engine;
}

long firstNoteOnFrame(const std::vector<TimedMidi>& midi, int note) {
    for (const TimedMidi& m : midi)
        if (m.type == MidiEventType::noteOn && m.note == note) return m.frame;
    return -1;
}

int noteOnCount(const std::vector<TimedMidi>& midi, int note) {
    int count = 0;
    for (const TimedMidi& m : midi) count += m.type == MidiEventType::noteOn && m.note == note ? 1 : 0;
    return count;
}

// Swing delays odd steps by swing x half a step on the pattern grid (one 16th step is 6000 frames here).
void testSwingDelaysOddSteps() {
    Controls controls;
    for (const std::uint32_t block : {256u, 1000u, 37u}) {
        for (const float swing : {0.0f, 0.5f, 1.0f}) {
            controls.swing = swing;
            EngineState engine = manualEngine(controls, {{0, 1, 40, 100}, {1, 1, 41, 100}, {2, 1, 42, 100}, {3, 1, 43, 100}}, 16);
            const auto midi = playFrom(engine, controls, 0.0, 24000, block);
            const long delay = static_cast<long>(std::lround(swing * 0.5 * 6000.0));
            // +-2 frames: a step exactly on a block edge is sent on the last frame of the earlier block.
            assert(firstNoteOnFrame(midi, 40) == 0);
            assert(std::labs(firstNoteOnFrame(midi, 41) - (6001 + delay)) <= 2);   // odd: swung
            assert(std::labs(firstNoteOnFrame(midi, 42) - 12001) <= 2);            // even: on the grid
            assert(std::labs(firstNoteOnFrame(midi, 43) - (18001 + delay)) <= 2);
            for (int note = 40; note <= 43; ++note) assert(noteOnCount(midi, note) == 1);
        }
    }

    // Triplet grids are left alone.
    controls.subdivision = SubdivisionId::sixteenthTriplet;
    controls.swing = 0.0f;
    EngineState straight = manualEngine(controls, {{0, 1, 40, 100}, {1, 1, 41, 100}}, 24, 6);
    controls.swing = 1.0f;
    EngineState swung = manualEngine(controls, {{0, 1, 40, 100}, {1, 1, 41, 100}}, 24, 6);
    controls.swing = 0.0f;
    const auto a = playFrom(straight, controls, 0.0, 12000, 256);
    controls.swing = 1.0f;
    const auto b = playFrom(swung, controls, 0.0, 12000, 256);
    assert(firstNoteOnFrame(a, 41) == firstNoteOnFrame(b, 41));

    // A restart inside a swung step (step 1.2, before its swung start at 1.5) hears the previous step and
    // plays the swung note once, on time.
    controls = Controls {};
    controls.swing = 1.0f;
    EngineState restart = manualEngine(controls, {{0, 2, 40, 100}, {1, 1, 41, 100}}, 16);
    const auto r = playFrom(restart, controls, 1.2 / 4.0, 6000, 256);
    assert(!r.empty() && r.front().type == MidiEventType::noteOn && r.front().note == 40);
    assert(noteOnCount(r, 41) == 1);
    assert(std::labs(firstNoteOnFrame(r, 41) - static_cast<long>(0.3 * 6000.0) - 1) <= 2);

    // Turning swing down past a step that has not played yet plays it at once instead of losing it.
    EngineState reduce = manualEngine(controls, {{0, 1, 40, 100}, {1, 1, 41, 100}}, 16);
    auto first = playFrom(reduce, controls, 0.0, static_cast<long>(1.3 * 6000.0), 256);
    assert(noteOnCount(first, 41) == 0);
    controls.swing = 0.0f;
    const double resume = (static_cast<double>((static_cast<long>(1.3 * 6000.0) + 255) / 256 * 256)) / 24000.0;
    const auto second = playFrom(reduce, controls, resume, 2048, 256);
    assert(noteOnCount(second, 41) == 1);
    assert(firstNoteOnFrame(second, 41) <= 1);
}

// Returns how many note-ons arrive while another note is still sounding, and checks nothing is left on.
int overlappingNoteOns(const std::vector<TimedMidi>& midi) {
    std::vector<int> sounding;
    int overlaps = 0;
    for (const TimedMidi& m : midi) {
        if (m.type == MidiEventType::noteOn) {
            overlaps += sounding.empty() ? 0 : 1;
            sounding.push_back(m.note);
        } else {
            for (auto it = sounding.begin(); it != sounding.end(); ++it)
                if (*it == m.note) { sounding.erase(it); break; }
        }
    }
    return overlaps;
}

void testSlideHoldsIntoTheNextNote() {
    Controls controls;
    for (const float slide : {0.0f, 1.0f}) {
        controls.slide = slide;
        EngineState engine = manualEngine(controls, {{0, 1, 40, 100}, {2, 1, 43, 100}, {4, 1, 43, 100}, {6, 1, 45, 100}}, 8);
        // Two loops of 8 steps (2 beats), stopping short of the third loop's first step.
        auto midi = playFrom(engine, controls, 0.0, 4 * 24000 - 2048, 256);
        TransportSnapshot stopped = playingTransport(0.0);
        stopped.playing = false;
        const BlockResult stop = processBlock(engine, controls, stopped, 64, 48000.0);
        for (int i = 0; i < stop.eventCount; ++i) midi.push_back({4 * 24000, stop.events[i].type, stop.events[i].data1});

        // Notes balance: nothing hangs after the transport stops.
        int balance = 0;
        for (const TimedMidi& m : midi) balance += m.type == MidiEventType::noteOn ? 1 : -1;
        assert(balance == 0);
        if (slide == 0.0f) {
            assert(overlappingNoteOns(midi) == 0);   // off before on: a retrigger every note
            assert(noteOnCount(midi, 43) == 4);
        } else {
            // Every change of pitch after the first note is a legato overlap, the repeated 43 is a tie, and
            // the last note slides round the loop into the first.
            assert(overlappingNoteOns(midi) == static_cast<int>(noteOnCount(midi, 40) + noteOnCount(midi, 43) + noteOnCount(midi, 45)) - 1);
            assert(noteOnCount(midi, 43) == 2);
            assert(noteOnCount(midi, 40) == 2);
        }
    }

    // A restart in the gap of a sliding note hears the held note.
    controls.slide = 1.0f;
    EngineState gap = manualEngine(controls, {{0, 1, 40, 100}, {4, 1, 43, 100}}, 8);
    const auto g = playFrom(gap, controls, 2.0 / 4.0, 6000, 256);
    assert(!g.empty() && g.front().type == MidiEventType::noteOn && g.front().note == 40 && g.front().frame == 0);

    // On a generated line, more Slide never means fewer glides, and none at zero.
    Controls generated;
    generated.seed = 3u;
    generated.density = 0.7f;
    int previous = -1;
    for (const float slide : {0.0f, 0.3f, 0.6f, 1.0f}) {
        generated.slide = slide;
        EngineState engine;
        activate(engine, generated);
        const int overlaps = overlappingNoteOns(playFrom(engine, generated, 0.0, 4 * 24000, 256));
        if (slide == 0.0f) assert(overlaps == 0);
        assert(overlaps >= previous);
        previous = overlaps;
    }
    assert(previous > 0);
}

void testSwingAndSlideRoundTrip() {
    Controls controls;
    controls.swing = 0.42f;
    controls.slide = 0.7f;
    const auto restored = deserializeControls(serializeControls(controls));
    assert(restored.has_value());
    assert(std::fabs(restored->swing - 0.42f) < 1e-6f && std::fabs(restored->slide - 0.7f) < 1e-6f);
    // A state saved before Swing and Slide existed loads with both off.
    const auto old = deserializeControls("version=2\nrootNote=40\n");
    assert(old.has_value() && old->swing == 0.0f && old->slide == 0.0f);
    Controls wild;
    wild.swing = 3.0f;
    wild.slide = -1.0f;
    const Controls clamped = clampControls(wild);
    assert(clamped.swing == 1.0f && clamped.slide == 0.0f);
}

InputMidiEvent noteOff(std::uint32_t frame, int channel, int note) {
    InputMidiEvent event;
    event.frame = frame;
    event.size = 3;
    event.data[0] = static_cast<std::uint8_t>(0x80 | ((channel - 1) & 0x0f));
    event.data[1] = static_cast<std::uint8_t>(note);
    event.data[2] = 0;
    return event;
}

// One block at `beat` (120 bpm, 48 kHz, 256 frames) with optional input.
BlockResult blockAt(EngineState& engine, const Controls& controls, double beat, std::initializer_list<InputMidiEvent> input = {}) {
    std::vector<InputMidiEvent> events(input);
    TransportSnapshot transport = playingTransport(0.0);
    transport.bar = std::floor(beat / 4.0);
    transport.barBeat = beat - transport.bar * 4.0;
    return processBlock(engine, controls, transport, 256, 48000.0, events.empty() ? nullptr : events.data(),
                        static_cast<std::uint32_t>(events.size()));
}

int firstNoteOnPitch(const BlockResult& result) {
    for (int i = 0; i < result.eventCount; ++i)
        if (result.events[i].type == MidiEventType::noteOn) return result.events[i].data1;
    return -1;
}

// Key follow transposes the pattern so Root follows the lowest note held on the guide channel (-5..+6),
// from the next note on: a sounding note is never bent.
void testKeyFollowTransposesToTheGuideRoot() {
    Controls controls;   // root C2 (36), guide channel 1, Follow/Dodge off
    controls.keyFollow = true;
    const auto engineWith = [&](const Controls& c) {
        return manualEngine(c, {{0, 2, 36, 100}, {4, 2, 43, 100}, {8, 2, 36, 100}}, 16);
    };

    EngineState engine = engineWith(controls);
    assert(firstNoteOnPitch(blockAt(engine, controls, 0.0, {noteOn(0, 1, 52)})) == 40);   // E: +4
    assert(engine.keyTranspose == 4);
    // Lowest held wins (a chord), into -5..+6: G (7 above C) is -5.
    (void)blockAt(engine, controls, 0.1, {noteOn(0, 1, 55), noteOff(10, 1, 52)});
    assert(engine.keyTranspose == -5);
    // Released: the key stays latched.
    (void)blockAt(engine, controls, 0.2, {noteOff(0, 1, 55)});
    assert(engine.keyTranspose == -5);
    // B is one below C.
    (void)blockAt(engine, controls, 0.3, {noteOn(0, 1, 47)});
    assert(engine.keyTranspose == -1);

    // A change while a note sounds does not bend or retrigger it; the next note carries the new key.
    engine = engineWith(controls);
    assert(firstNoteOnPitch(blockAt(engine, controls, 0.0)) == 36);
    const BlockResult during = blockAt(engine, controls, 0.1, {noteOn(0, 1, 50)});   // D: +2
    assert(during.eventCount == 0);
    BlockResult next;
    for (double beat = 0.1 + 256.0 / 24000.0; beat < 1.2 && firstNoteOnPitch(next) < 0; beat += 256.0 / 24000.0)
        next = blockAt(engine, controls, beat);
    assert(firstNoteOnPitch(next) == 45);   // 43 + 2

    // A key played while the transport is stopped is the key the line starts in.
    engine = engineWith(controls);
    {
        const InputMidiEvent key = noteOn(0, 1, 53);   // F: +5
        TransportSnapshot stopped = playingTransport(0.0);
        stopped.playing = false;
        (void)processBlock(engine, controls, stopped, 256, 48000.0, &key, 1);
    }
    assert(firstNoteOnPitch(blockAt(engine, controls, 0.0)) == 41);

    // Off, another channel, or the guide channel set to Off: no transposition.
    Controls off = controls;
    off.keyFollow = false;
    engine = engineWith(off);
    assert(firstNoteOnPitch(blockAt(engine, off, 0.0, {noteOn(0, 1, 52)})) == 36);
    engine = engineWith(controls);
    assert(firstNoteOnPitch(blockAt(engine, controls, 0.0, {noteOn(0, 2, 52)})) == 36);
    Controls noGuide = controls;
    noGuide.guideChannel = 0;
    engine = engineWith(noGuide);
    assert(firstNoteOnPitch(blockAt(engine, noGuide, 0.0, {noteOn(0, 1, 52)})) == 36);
    Controls guide5 = controls;
    guide5.guideChannel = 5;
    engine = engineWith(guide5);
    assert(firstNoteOnPitch(blockAt(engine, guide5, 0.0, {noteOn(0, 5, 52)})) == 40);
}

// The guide channel is a parameter: the default 1 keeps the old behaviour, Off stops channel-1 notes
// steering Follow, and another channel takes over.
void testGuideChannelParameter() {
    const auto followEngine = [](const Controls& controls) {
        EngineState engine;
        activate(engine, controls);
        engine.patternValid = true;
        engine.pattern.patternSteps = 16;
        engine.pattern.stepsPerBeat = 4;
        engine.pattern.stepsPerBar = 16;
        engine.pattern.meter = ::downspout::Meter {};
        engine.pattern.eventCount = 1;
        engine.pattern.events[0] = NoteEvent{8, 2, 36, 92};
        engine.wasPlaying = true;
        engine.lastTransportStep = 3;
        return engine;
    };
    Controls controls;
    controls.followDodge = 1.0f;
    controls.inputSensitivity = 1.0f;
    controls.inputMatchMode = InputMatchModeId::exact;
    controls.listenChannel = 10;
    controls.listenNote = 36;
    assert(controls.guideChannel == 1);

    const auto run = [&](const Controls& c, int channel) {
        EngineState engine = followEngine(c);
        const InputMidiEvent input = noteOn(0, channel, 52, 120);
        return processBlock(engine, c, playingTransport(0.999), 1024, 48000.0, &input, 1);
    };
    assert(firstNoteOnPitch(run(controls, 1)) == 40);    // default: as before
    Controls off = controls;
    off.guideChannel = 0;
    assert(run(off, 1).eventCount == 0);                 // channel 1 no longer steers
    Controls five = controls;
    five.guideChannel = 5;
    assert(firstNoteOnPitch(run(five, 5)) == 40);
    assert(run(five, 1).eventCount == 0);

    const auto restored = deserializeControls(serializeControls(five));
    assert(restored.has_value() && restored->guideChannel == 5 && !restored->keyFollow);
    Controls keyed;
    keyed.keyFollow = true;
    assert(deserializeControls(serializeControls(keyed))->keyFollow);
    assert(deserializeControls("version=2\n")->guideChannel == 1);   // old states keep channel 1
}

// Conductor CCs set the controls and report which moved, so the wrapper can tell the host.
void testConductorCcsReportTheControlsTheyMove() {
    Controls controls;
    auto moved = applyConductorCc(controls, 21, 127, false);
    assert(moved.density && !moved.accent && controls.density == 1.0f);
    moved = applyConductorCc(controls, 21, 127, false);
    assert(!moved.any());                                   // unchanged: nothing to report
    moved = applyConductorCc(controls, 22, 0, false);
    assert(moved.accent && controls.accent == 0.0f);
    moved = applyConductorCc(controls, 23, 127, false);
    assert(moved.vary && controls.vary == 1.0f);
    const float color = controls.color;
    assert(!applyConductorCc(controls, 20, 64, false).any() && controls.color == color);   // scene opt-in
    moved = applyConductorCc(controls, 20, 64, true);
    assert(moved.color && controls.color == 1.0f);          // Break
    assert(!applyConductorCc(controls, 24, 100, false).any());
    const int before = controls.actionNew;
    moved = applyConductorCc(controls, 24, 127, false);
    assert(moved.actionNew && controls.actionNew == before + 1);
    assert(!applyConductorCc(controls, 7, 100, false).any());
}

// The strip codec survives the trip through a host's normalised parameter value, for every cell value
// in every slot, and the layout word round-trips.
void testStripCodecRoundTrips() {
    namespace st = downspout::bassgen::strip;
    for (int v = 0; v < 256; ++v) {
        st::Cells cells {};
        for (int i = 0; i < kMaxPatternSteps; ++i)
            cells[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((v + i * 37) & 0xff);
        const st::Values values = st::encodeCells(cells);
        st::Cells back {};
        for (int i = 0; i < st::kValueCount; ++i) {
            const double normalised = static_cast<double>(values[static_cast<std::size_t>(i)]) / st::kMaxPackedValue;
            assert(values[static_cast<std::size_t>(i)] <= st::kMaxPackedValue);
            st::decodeValue(back, i, static_cast<float>(normalised * st::kMaxPackedValue));
        }
        assert(back == cells);
    }
    assert(st::cellNote(st::makeCell(-1, true)) == -1 && !st::cellOnset(st::makeCell(-1, true)));
    assert(st::cellNote(st::makeCell(0, true)) == 0 && st::cellOnset(st::makeCell(0, true)));
    assert(st::cellNote(st::makeCell(126, false)) == 126 && !st::cellOnset(st::makeCell(126, false)));
    const st::Layout layout = st::decodeLayout(st::encodeLayout({192, 6, 36}));
    assert(layout.patternSteps == 192 && layout.stepsPerBeat == 6 && layout.stepsPerBar == 36);
    assert(st::encodeLayout({255, 15, 255}) <= st::kMaxLayoutValue);
}

// The strip shows what plays: onsets, held steps, gaps, slides held over a gap and the key-follow shift.
void testStripShowsWhatPlays() {
    namespace st = downspout::bassgen::strip;
    Controls controls;
    EngineState engine = manualEngine(controls, {{0, 2, 36, 100}, {4, 1, 43, 100}}, 8);
    st::Cells cells = stripCells(engine);
    assert(st::cellOnset(cells[0]) && st::cellNote(cells[0]) == 36);
    assert(!st::cellOnset(cells[1]) && st::cellNote(cells[1]) == 36);
    assert(st::cellNote(cells[2]) == -1 && st::cellNote(cells[3]) == -1);
    assert(st::cellOnset(cells[4]) && st::cellNote(cells[4]) == 43);
    assert(st::cellNote(cells[5]) == -1 && st::cellNote(cells[8]) == -1);   // past the pattern

    controls.slide = 1.0f;
    engine = manualEngine(controls, {{0, 2, 36, 100}, {4, 1, 43, 100}}, 8);
    cells = stripCells(engine);
    assert(st::cellNote(cells[3]) == 36 && !st::cellOnset(cells[3]));      // held into the next note
    assert(st::cellNote(cells[7]) == 43);                                   // and round the loop

    controls.slide = 0.0f;
    controls.keyFollow = true;
    engine = manualEngine(controls, {{0, 2, 36, 100}, {4, 1, 43, 100}}, 8);
    engine.keyTranspose = 3;
    assert(st::cellNote(stripCells(engine)[4]) == 46);

    assert(playingStep(engine) == -1);
    (void)blockAt(engine, controls, 0.0);
    (void)blockAt(engine, controls, 1.26);   // step 5 of 8 at 1/16
    assert(playingStep(engine) == 5);
    engine.patternValid = false;
    assert(stripCells(engine) == st::Cells {});
}

// A forward seek resyncs like a restart: the note sounding at the new position starts, the old one stops.
void testForwardSeekResyncs() {
    Controls controls;
    EngineState engine = manualEngine(controls, {{0, 2, 36, 100}, {4, 4, 43, 100}}, 8);
    assert(firstNoteOnPitch(blockAt(engine, controls, 0.0)) == 36);
    const BlockResult seek = blockAt(engine, controls, 1.26);   // into the middle of the 43
    bool off36 = false;
    for (int i = 0; i < seek.eventCount; ++i)
        off36 = off36 || (seek.events[i].type == MidiEventType::noteOff && seek.events[i].data1 == 36);
    assert(off36);
    assert(firstNoteOnPitch(seek) == 43 && engine.activeNote == 43);
    assert(playingStep(engine) == 5);
    // Continuous playback after the seek is not a seek.
    const BlockResult next = blockAt(engine, controls, 1.26 + 256.0 / 24000.0);
    assert(next.eventCount == 0);
}

// Onset steps of one bar of a pattern, relative to the bar.
std::vector<int> barOnsets(const PatternState& p, int bar) {
    std::vector<int> out;
    for (int i = 0; i < p.eventCount; ++i)
        if (p.events[i].startStep / p.stepsPerBar == bar) out.push_back(p.events[i].startStep % p.stepsPerBar);
    return out;
}

// Repeat makes riffs: later cells copy the first cell's rhythm and notes, the last beat is a turnaround whose
// last note leads to the root, and Off keeps every bar free. Auto repeats riff genres, not whole-pattern shapes.
void testRepeatMakesRiffs() {
    for (std::uint32_t seed = 1; seed <= 30; ++seed) {
        Controls c;   // Techno, 16 beats of 1/16 in 4/4: four bars
        c.seed = seed;
        c.repeat = RepeatId::oneBar;
        PatternState p;
        regeneratePattern(p, c, ::downspout::Meter {}, true, true);
        assert(p.patternSteps == 64 && p.stepsPerBar == 16);
        const std::vector<int> first = barOnsets(p, 0);
        assert(barOnsets(p, 1) == first && barOnsets(p, 2) == first);
        // Bar 4 matches bar 1 up to its last beat (the turnaround).
        for (int step : barOnsets(p, 3)) {
            if (step < 12) assert(std::find(first.begin(), first.end(), step) != first.end());
        }
        for (int step : first) {
            if (step < 12) {
                const auto b4 = barOnsets(p, 3);
                assert(std::find(b4.begin(), b4.end(), step) != b4.end());
            }
        }
        // Notes repeat by position, outside the turnaround.
        for (int i = 0; i < p.eventCount; ++i) {
            const NoteEvent& e = p.events[i];
            if (e.startStep < 16 || e.startStep >= 60) continue;
            for (int j = 0; j < p.eventCount; ++j)
                if (p.events[j].startStep == e.startStep % 16) assert(p.events[j].note == e.note);
        }
        // The last note leads back: a fifth below, a step above or the seventh below the root (Minor, C2).
        const int last = p.events[p.eventCount - 1].note;
        assert(last == 36 - 5 || last == 38 || last == 36 - 2);

        c.repeat = RepeatId::twoBars;
        regeneratePattern(p, c, ::downspout::Meter {}, true, true);
        assert(barOnsets(p, 2) == barOnsets(p, 0));
    }

    // Off: across 30 seeds the bars are not copies of bar 1.
    int repeatedBars = 0;
    for (std::uint32_t seed = 1; seed <= 30; ++seed) {
        Controls c;
        c.seed = seed;
        c.repeat = RepeatId::off;
        PatternState p;
        regeneratePattern(p, c, ::downspout::Meter {}, true, true);
        repeatedBars += barOnsets(p, 1) == barOnsets(p, 0) ? 1 : 0;
    }
    assert(repeatedBars < 5);

    // Auto: Techno repeats one bar; Descending keeps its whole-pattern line (no copying).
    Controls autoTechno;
    PatternState p;
    regeneratePattern(p, autoTechno, ::downspout::Meter {}, true, true);
    assert(barOnsets(p, 1) == barOnsets(p, 0));
    Controls autoDesc;
    autoDesc.genre = GenreId::descending;
    Controls offDesc = autoDesc;
    offDesc.repeat = RepeatId::off;
    PatternState a, b;
    regeneratePattern(a, autoDesc, ::downspout::Meter {}, true, true);
    regeneratePattern(b, offDesc, ::downspout::Meter {}, true, true);
    assert(!patternsDiffer(a, b));

    // A pattern no longer than the cell is unchanged by Repeat.
    Controls shortOn;
    shortOn.lengthBeats = 4;
    shortOn.repeat = RepeatId::oneBar;
    Controls shortOff = shortOn;
    shortOff.repeat = RepeatId::off;
    regeneratePattern(a, shortOn, ::downspout::Meter {}, true, true);
    regeneratePattern(b, shortOff, ::downspout::Meter {}, true, true);
    assert(!patternsDiffer(a, b));

    // New rhythm under Repeat keeps the first cell's notes in order.
    Controls dub;
    dub.genre = GenreId::dub;
    dub.seed = 77u;
    PatternState pattern;
    regeneratePattern(pattern, dub, ::downspout::Meter {}, true, true);
    const PatternState original = pattern;
    regeneratePattern(pattern, dub, ::downspout::Meter {}, true, false);
    for (int i = 0; i < pattern.eventCount && pattern.events[i].startStep < 16; ++i)
        assert(pattern.events[i].note == original.events[i % original.eventCount].note);

    const auto restored = deserializeControls(serializeControls(dub));
    assert(restored.has_value() && restored->repeat == RepeatId::autoMode);
    Controls two;
    two.repeat = RepeatId::twoBars;
    assert(deserializeControls(serializeControls(two))->repeat == RepeatId::twoBars);
}

// Strong-beat notes of the riff genres land on the root or fifth as often in a pentatonic, blues or bebop
// scale as in a seven-note one (the note tables name seven-note functions).
void testRiffScalesKeepRootAndFifth() {
    const auto rootFifthShare = [](ScaleId scale) {
        int hits = 0, total = 0;
        for (GenreId genre : {GenreId::techno, GenreId::house, GenreId::funk, GenreId::rock, GenreId::acid}) {
            for (std::uint32_t seed = 1; seed <= 40; ++seed) {
                Controls c;
                c.genre = genre;
                c.scale = scale;
                c.seed = seed;
                PatternState p;
                regeneratePattern(p, c, ::downspout::Meter {}, true, true);
                for (int i = 0; i < p.eventCount; ++i) {
                    const NoteEvent& e = p.events[i];
                    if (e.startStep % (p.stepsPerBeat * 2) != 0) continue;
                    const int pc = ((e.note - c.rootNote) % 12 + 12) % 12;
                    hits += pc == 0 || pc == 7 ? 1 : 0;
                    ++total;
                }
            }
        }
        return static_cast<double>(hits) / static_cast<double>(total);
    };
    const double minor = rootFifthShare(ScaleId::minor);
    for (ScaleId scale : {ScaleId::pentMinor, ScaleId::pentMajor, ScaleId::blues, ScaleId::bebopDominant, ScaleId::bebopMinor}) {
        assert(rootFifthShare(scale) > minor - 0.05);
    }
    // Every note stays in the scale.
    for (std::uint32_t seed = 1; seed <= 20; ++seed) {
        Controls c;
        c.scale = ScaleId::pentMinor;
        c.genre = GenreId::funk;
        c.seed = seed;
        PatternState p;
        regeneratePattern(p, c, ::downspout::Meter {}, true, true);
        for (int i = 0; i < p.eventCount; ++i) {
            const int pc = ((p.events[i].note - c.rootNote) % 12 + 12) % 12;
            assert(pc == 0 || pc == 3 || pc == 5 || pc == 7 || pc == 10);
        }
    }
}

// House and Electro jump octaves; Techno rarely does.
void testHouseAndElectroUseOctaves() {
    const auto octaveShare = [](GenreId genre) {
        int octaves = 0, moves = 0;
        for (std::uint32_t seed = 1; seed <= 60; ++seed) {
            Controls c;
            c.genre = genre;
            c.seed = seed;
            PatternState p;
            regeneratePattern(p, c, ::downspout::Meter {}, true, true);
            for (int i = 1; i < p.eventCount; ++i) {
                octaves += std::abs(p.events[i].note - p.events[i - 1].note) == 12 ? 1 : 0;
                ++moves;
            }
        }
        return static_cast<double>(octaves) / static_cast<double>(moves);
    };
    assert(octaveShare(GenreId::house) > 0.08);
    assert(octaveShare(GenreId::electro) > 0.06);
    assert(octaveShare(GenreId::techno) < 0.03);
}

// Randomise sets the sound and leaves the song's settings alone; it is deterministic and in range.
void testRandomiseChangesOnlyTheSound() {
    Controls base;
    base.rootNote = 41;
    base.lengthBeats = 24;
    base.reg = 2;
    base.subdivision = SubdivisionId::eighth;
    base.styleMode = StyleModeId::reel;
    base.offset = 0.25f;
    base.vary = 0.3f;
    base.channel = 5;
    base.followDodge = 0.5f;
    base.guideChannel = 3;
    base.keyFollow = true;
    base.repeat = RepeatId::off;
    std::set<int> genres;
    std::set<std::uint32_t> seeds;
    for (std::uint32_t s = 0; s < 200; ++s) {
        const Controls r = randomiseControls(base, s);
        assert(r.rootNote == 41 && r.lengthBeats == 24 && r.reg == 2 && r.subdivision == SubdivisionId::eighth);
        assert(r.styleMode == StyleModeId::reel && r.offset == 0.25f && r.vary == 0.3f && r.channel == 5);
        assert(r.followDodge == 0.5f && r.guideChannel == 3 && r.keyFollow);
        assert(r.repeat == RepeatId::autoMode);
        assert(r.density >= 0.30f && r.density <= 0.75f && r.hold >= 0.15f && r.hold <= 0.70f);
        assert(r.accent >= 0.25f && r.accent <= 0.80f && r.color >= 0.15f && r.color <= 0.85f);
        assert(r.swing == 0.0f || (r.swing >= 0.2f && r.swing <= 0.6f));
        assert(r.slide >= 0.0f && r.slide <= 0.45f && r.seed >= 1u && r.seed <= 65535u);
        assert(static_cast<int>(r.scale) >= 0 && r.scale < ScaleId::count);
        const Controls again = randomiseControls(base, s);
        assert(again.genre == r.genre && again.seed == r.seed && again.density == r.density);
        assert(!structuralControlsChanged(clampControls(r), r));   // already in range
        genres.insert(static_cast<int>(r.genre));
        seeds.insert(r.seed);
    }
    assert(genres.size() == static_cast<std::size_t>(GenreId::count));
    assert(seeds.size() > 190);
}

void testOffsetDelaysNoteOnset() {
    // One note on step 0 of a 4-step-per-beat pattern. Offset 0.5 beat moves its onset to step 2.
    auto firstNoteOnBeat = [](float offset) {
        Controls controls;
        controls.offset = offset;
        EngineState engine;
        activate(engine, controls);
        engine.patternValid = true;
        engine.pattern.patternSteps = 32;
        engine.pattern.stepsPerBeat = 4;
        engine.pattern.stepsPerBar = 16;
        engine.pattern.meter = ::downspout::Meter {};
        engine.pattern.eventCount = 1;
        engine.pattern.events[0] = NoteEvent{0, 1, 48, 100};

        TransportSnapshot transport;
        transport.valid = true;
        transport.playing = true;
        transport.beatsPerBar = 4.0;
        transport.beatType = 4.0;
        transport.bpm = 120.0;
        transport.meter = ::downspout::Meter {};

        const double sampleRate = 48000.0;
        const std::uint32_t nframes = 480;  // 0.01 beats at 120 bpm
        double beat = 7.99;  // just before the loop point (step 32 = beat 8)
        for (int block = 0; block < 400; ++block) {
            transport.bar = std::floor(beat / 4.0);
            transport.barBeat = beat - transport.bar * 4.0;
            const BlockResult result = processBlock(engine, controls, transport, nframes, sampleRate);
            for (int i = 0; i < result.eventCount; ++i) {
                if (result.events[i].type == MidiEventType::noteOn) {
                    return beat + (static_cast<double>(result.events[i].frame) / nframes) * 0.01 - 8.0;
                }
            }
            beat += 0.01;
        }
        return -1.0;
    };

    const double plain = firstNoteOnBeat(0.0f);
    const double delayed = firstNoteOnBeat(0.5f);
    assert(plain > -0.02 && plain < 0.05);  // onset at the loop point
    assert(std::fabs((delayed - plain) - 0.5) < 0.03);

    Controls clamped;
    clamped.offset = 7.0f;
    assert(clampControls(clamped).offset == 1.0f);
    Controls roundTrip;
    roundTrip.offset = 0.25f;
    const auto restored = deserializeControls(serializeControls(roundTrip));
    assert(restored.has_value() && std::fabs(restored->offset - 0.25f) < 0.0001f);
}

void testIncomingMidiDodgeSuppressesMatchedStep() {
    Controls controls;
    controls.followDodge = -1.0f;
    controls.listenChannel = 10;
    controls.listenNote = 36;

    EngineState engine;
    activate(engine, controls);

    engine.patternValid = true;
    engine.pattern.patternSteps = 16;
    engine.pattern.stepsPerBeat = 4;
    engine.pattern.stepsPerBar = 16;
    engine.pattern.meter = ::downspout::Meter {};
    engine.pattern.eventCount = 1;
    engine.pattern.events[0] = NoteEvent{1, 2, 43, 95};
    engine.wasPlaying = true;
    engine.lastTransportStep = 0;

    const InputMidiEvent input = noteOn(0, 10, 36, 110);
    const BlockResult result = processBlock(engine,
                                            controls,
                                            playingTransport(0.249),
                                            1024,
                                            48000.0,
                                            &input,
                                            1);

    assert(result.eventCount == 0);
    assert(engine.activeNote == -1);
}

void testIncomingMidiFollowInjectsMatchedStep() {
    Controls controls;
    controls.followDodge = 1.0f;
    controls.listenChannel = 10;
    controls.listenNote = 36;

    EngineState engine;
    activate(engine, controls);

    engine.patternValid = true;
    engine.pattern.patternSteps = 16;
    engine.pattern.stepsPerBeat = 4;
    engine.pattern.stepsPerBar = 16;
    engine.pattern.meter = ::downspout::Meter {};
    engine.pattern.eventCount = 1;
    engine.pattern.events[0] = NoteEvent{4, 2, 48, 92};
    engine.wasPlaying = true;
    engine.lastTransportStep = 0;

    const InputMidiEvent input = noteOn(0, 10, 36, 120);
    BlockResult result = processBlock(engine,
                                      controls,
                                      playingTransport(0.249),
                                      1024,
                                      48000.0,
                                      &input,
                                      1);

    assert(result.eventCount == 1);
    assert(result.events[0].type == MidiEventType::noteOn);
    assert(result.events[0].data1 == 48);
    assert(engine.activeNote == 48);

    result = processBlock(engine,
                          controls,
                          playingTransport(0.499),
                          1024,
                          48000.0,
                          nullptr,
                          0);
    assert(result.eventCount == 1);
    assert(result.events[0].type == MidiEventType::noteOff);
    assert(result.events[0].data1 == 48);
    assert(engine.activeNote == -1);
}

void testIncomingMidiVelocityScalesMatchedPatternNote() {
    const auto emittedVelocityFor = [](const int inputVelocity) {
        Controls controls;
        controls.followDodge = 1.0f;
        controls.listenChannel = 10;
        controls.listenNote = 36;

        EngineState engine;
        activate(engine, controls);

        engine.patternValid = true;
        engine.pattern.patternSteps = 16;
        engine.pattern.stepsPerBeat = 4;
        engine.pattern.stepsPerBar = 16;
        engine.pattern.meter = ::downspout::Meter {};
        engine.pattern.eventCount = 1;
        engine.pattern.events[0] = NoteEvent{4, 2, 48, 92};
        engine.wasPlaying = true;
        engine.lastTransportStep = 3;

        const InputMidiEvent input = noteOn(0, 10, 36, inputVelocity);
        const BlockResult result = processBlock(engine,
                                                controls,
                                                playingTransport(0.999),
                                                1024,
                                                48000.0,
                                                &input,
                                                1);
        assert(result.eventCount == 1);
        assert(result.events[0].type == MidiEventType::noteOn);
        assert(result.events[0].data1 == 48);
        return static_cast<int>(result.events[0].data2);
    };

    assert(emittedVelocityFor(30) == 77);
    assert(emittedVelocityFor(120) == 122);
}

void testIncomingMidiChannelGuideInjectsCompanionNote() {
    Controls controls;
    controls.followDodge = 1.0f;
    controls.inputSensitivity = 1.0f;
    controls.inputMatchMode = InputMatchModeId::channel;
    controls.listenChannel = 4;
    controls.listenNote = 36;

    EngineState engine;
    activate(engine, controls);

    engine.patternValid = true;
    engine.pattern.patternSteps = 16;
    engine.pattern.stepsPerBeat = 4;
    engine.pattern.stepsPerBar = 16;
    engine.pattern.meter = ::downspout::Meter {};
    engine.pattern.eventCount = 1;
    engine.pattern.events[0] = NoteEvent{4, 2, 48, 92};
    engine.wasPlaying = true;
    engine.lastTransportStep = 0;

    const InputMidiEvent input = noteOn(0, 4, 50, 120);
    const BlockResult result = processBlock(engine,
                                            controls,
                                            playingTransport(0.249),
                                            1024,
                                            48000.0,
                                            &input,
                                            1);

    assert(result.eventCount == 1);
    assert(result.events[0].type == MidiEventType::noteOn);
    assert(result.events[0].data1 == 57);
    assert(engine.activeNote == 57);
}

void testIncomingMidiChannelOneGuidesMusicalBassNote() {
    Controls controls;
    controls.followDodge = 1.0f;
    controls.inputSensitivity = 1.0f;
    controls.inputMatchMode = InputMatchModeId::exact;
    controls.listenChannel = 10;
    controls.listenNote = 36;

    EngineState engine;
    activate(engine, controls);

    engine.patternValid = true;
    engine.pattern.patternSteps = 16;
    engine.pattern.stepsPerBeat = 4;
    engine.pattern.stepsPerBar = 16;
    engine.pattern.meter = ::downspout::Meter {};
    engine.pattern.eventCount = 1;
    engine.pattern.events[0] = NoteEvent{8, 2, 36, 92};
    engine.wasPlaying = true;
    engine.lastTransportStep = 3;

    const InputMidiEvent input = noteOn(0, 1, 52, 120);
    const BlockResult result = processBlock(engine,
                                            controls,
                                            playingTransport(0.999),
                                            1024,
                                            48000.0,
                                            &input,
                                            1);

    assert(result.eventCount == 1);
    assert(result.events[0].type == MidiEventType::noteOn);
    assert(result.events[0].data1 == 40);
    assert(engine.activeNote == 40);
}

void testIncomingMidiChannelTenExactTriggerStaysNonPitchGuided() {
    Controls controls;
    controls.followDodge = 1.0f;
    controls.inputSensitivity = 1.0f;
    controls.inputMatchMode = InputMatchModeId::exact;
    controls.listenChannel = 10;
    controls.listenNote = 36;

    EngineState engine;
    activate(engine, controls);

    engine.patternValid = true;
    engine.pattern.patternSteps = 16;
    engine.pattern.stepsPerBeat = 4;
    engine.pattern.stepsPerBar = 16;
    engine.pattern.meter = ::downspout::Meter {};
    engine.pattern.eventCount = 1;
    engine.pattern.events[0] = NoteEvent{8, 2, 36, 92};
    engine.wasPlaying = true;
    engine.lastTransportStep = 3;

    const InputMidiEvent input = noteOn(0, 10, 36, 120);
    const BlockResult result = processBlock(engine,
                                            controls,
                                            playingTransport(0.999),
                                            1024,
                                            48000.0,
                                            &input,
                                            1);

    assert(result.eventCount == 1);
    assert(result.events[0].type == MidiEventType::noteOn);
    assert(result.events[0].data1 == 36);
    assert(engine.activeNote == 36);
}

void testIncomingMidiSensitivityZeroIgnoresGuide() {
    Controls controls;
    controls.followDodge = 1.0f;
    controls.inputSensitivity = 0.0f;
    controls.inputMatchMode = InputMatchModeId::channel;
    controls.listenChannel = 4;

    EngineState engine;
    activate(engine, controls);

    engine.patternValid = true;
    engine.pattern.patternSteps = 16;
    engine.pattern.stepsPerBeat = 4;
    engine.pattern.stepsPerBar = 16;
    engine.pattern.meter = ::downspout::Meter {};
    engine.pattern.eventCount = 1;
    engine.pattern.events[0] = NoteEvent{4, 2, 48, 92};
    engine.wasPlaying = true;
    engine.lastTransportStep = 0;

    const InputMidiEvent input = noteOn(0, 4, 50, 120);
    const BlockResult result = processBlock(engine,
                                            controls,
                                            playingTransport(0.249),
                                            1024,
                                            48000.0,
                                            &input,
                                            1);

    assert(result.eventCount == 0);
    assert(engine.activeNote == -1);
}

void testSerializationRoundTrip() {
    Controls controls;
    controls.rootNote = 41;
    controls.scale = ScaleId::mixolydian;
    controls.genre = GenreId::funk;
    controls.styleMode = StyleModeId::reel;
    controls.vary = 0.65f;
    controls.color = 0.72f;
    controls.followDodge = -0.35f;
    controls.listenChannel = 10;
    controls.listenNote = 35;
    controls.inputMatchMode = InputMatchModeId::channel;
    controls.inputSensitivity = 0.42f;
    controls.seed = 999u;
    controls.actionNotes = 3;

    PatternState pattern;
    pattern.meter = ::downspout::makeMeter(6, 8);
    regeneratePattern(pattern, controls, pattern.meter, true, true);

    VariationState variation;
    variation.completedLoops = 7;
    variation.lastMutationLoop = 5;

    const auto controlsRoundTrip = deserializeControls(serializeControls(controls));
    const auto patternRoundTrip = deserializePatternState(serializePatternState(pattern));
    const auto variationRoundTrip = deserializeVariationState(serializeVariationState(variation));

    assert(controlsRoundTrip.has_value());
    assert(patternRoundTrip.has_value());
    assert(variationRoundTrip.has_value());
    assert(controlsRoundTrip->rootNote == controls.rootNote);
    assert(controlsRoundTrip->scale == controls.scale);
    assert(controlsRoundTrip->genre == controls.genre);
    assert(controlsRoundTrip->styleMode == controls.styleMode);
    assert(std::fabs(controlsRoundTrip->color - controls.color) < 0.0001f);
    assert(std::fabs(controlsRoundTrip->followDodge - controls.followDodge) < 0.0001f);
    assert(controlsRoundTrip->listenChannel == controls.listenChannel);
    assert(controlsRoundTrip->listenNote == controls.listenNote);
    assert(controlsRoundTrip->inputMatchMode == controls.inputMatchMode);
    assert(std::fabs(controlsRoundTrip->inputSensitivity - controls.inputSensitivity) < 0.0001f);
    assert(controlsRoundTrip->actionNotes == controls.actionNotes);
    assert(patternRoundTrip->eventCount == pattern.eventCount);
    assert(patternRoundTrip->patternSteps == pattern.patternSteps);
    assert(patternRoundTrip->stepsPerBar == pattern.stepsPerBar);
    assert(patternRoundTrip->meter.numerator == 6);
    assert(patternRoundTrip->meter.denominator == 8);
    assert(patternRoundTrip->generationSerial == pattern.generationSerial);
    for (int index = 0; index < pattern.eventCount; ++index) {
        assert(patternRoundTrip->events[index].startStep == pattern.events[index].startStep);
        assert(patternRoundTrip->events[index].durationSteps == pattern.events[index].durationSteps);
        assert(patternRoundTrip->events[index].note == pattern.events[index].note);
        assert(patternRoundTrip->events[index].velocity == pattern.events[index].velocity);
    }
    assert(variationRoundTrip->completedLoops == 7);
    assert(variationRoundTrip->lastMutationLoop == 5);
}

void testCompoundMeterGenerationTracksPulseGrid() {
    Controls controls;
    controls.seed = 4242u;
    controls.genre = GenreId::dub;
    controls.lengthBeats = 12;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.58f;

    PatternState pattern;
    const ::downspout::Meter jigMeter = ::downspout::makeMeter(6, 8);
    regeneratePattern(pattern, controls, jigMeter, true, true);

    assert(pattern.meter.numerator == 6);
    assert(pattern.meter.denominator == 8);
    assert(pattern.stepsPerBar == 24);
    assert(pattern.patternSteps == 48);

    bool hasSecondaryPulse = false;
    for (int index = 0; index < pattern.eventCount; ++index) {
        if ((pattern.events[index].startStep % pattern.stepsPerBar) == 12) {
            hasSecondaryPulse = true;
            break;
        }
    }

    assert(hasSecondaryPulse);
}

void testTripleMeterGenerationTracksSecondaryBeat() {
    Controls controls;
    controls.seed = 8181u;
    controls.genre = GenreId::funk;
    controls.lengthBeats = 9;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.52f;

    PatternState pattern;
    const ::downspout::Meter waltzMeter = ::downspout::makeMeter(3, 4);
    regeneratePattern(pattern, controls, waltzMeter, true, true);

    assert(pattern.meter.numerator == 3);
    assert(pattern.meter.denominator == 4);
    assert(pattern.stepsPerBar == 12);
    assert(pattern.patternSteps == 36);

    bool hasSecondaryBeat = false;
    for (int index = 0; index < pattern.eventCount; ++index) {
        const int localStep = pattern.events[index].startStep % pattern.stepsPerBar;
        if (localStep == pattern.stepsPerBeat || localStep == (pattern.stepsPerBeat * 2)) {
            hasSecondaryBeat = true;
            break;
        }
    }

    assert(hasSecondaryBeat);
}

void testEngineRegeneratesOnMeterChange() {
    Controls controls;
    controls.seed = 202u;
    controls.lengthBeats = 12;

    EngineState engine;
    activate(engine, controls);
    const PatternState original = engine.pattern;

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.bar = 0.0;
    transport.barBeat = 0.0;
    transport.beatsPerBar = 6.0;
    transport.beatType = 8.0;
    transport.bpm = 120.0;
    transport.meter = ::downspout::makeMeter(6, 8);

    const BlockResult result = processBlock(engine, controls, transport, 128, 48000.0);
    assert(result.eventCount >= 0);
    assert(engine.pattern.meter.numerator == 6);
    assert(engine.pattern.meter.denominator == 8);
    assert(engine.pattern.stepsPerBar == 24);

    // A meter change refits the same generation rather than drawing a new line: back in 4/4 the
    // original pattern returns.
    transport.beatsPerBar = 4.0;
    transport.beatType = 4.0;
    transport.meter = ::downspout::Meter {};
    (void)processBlock(engine, controls, transport, 128, 48000.0);
    assert(engine.pattern.stepsPerBar == 16);
    assert(!patternsDiffer(engine.pattern, original));
}

void testEngineActionCountersRegenerateAndResync() {
    Controls controls;
    controls.seed = 91u;
    controls.lengthBeats = 8;
    controls.subdivision = SubdivisionId::sixteenth;

    EngineState engine;
    activate(engine, controls);
    const int initialSerial = engine.pattern.generationSerial;

    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.bar = 0.0;
    transport.barBeat = 1.0;
    transport.beatsPerBar = 4.0;
    transport.beatType = 4.0;
    transport.bpm = 120.0;
    transport.meter = ::downspout::Meter {};

    engine.wasPlaying = true;
    engine.lastTransportStep = 4;
    engine.activeNote = 70;

    controls.actionNew += 1;
    BlockResult result = processBlock(engine, controls, transport, 128, 48000.0);
    assert(engine.pattern.generationSerial > initialSerial);
    assert(hasNoteOffFor(result, 70));
    const int newSerial = engine.pattern.generationSerial;

    controls.actionNotes += 1;
    result = processBlock(engine, controls, transport, 128, 48000.0);
    assert(result.eventCount >= 0);
    assert(engine.pattern.generationSerial > newSerial);
    const int notesSerial = engine.pattern.generationSerial;

    controls.actionRhythm += 1;
    result = processBlock(engine, controls, transport, 128, 48000.0);
    assert(result.eventCount >= 0);
    assert(engine.pattern.generationSerial > notesSerial);
}

void testConductorSceneMapIsOptInAndAudible() {
    static_assert(!conductor_scene::kDefaultEnabled, "Conductor scene must stay off by default");

    // Independent copy of the protocol values and this plugin's response table.
    struct Expected {
        int cc;
        bool apply;
        float color;
    };
    constexpr Expected kExpected[] = {
        {1, false, 0.5f},    // Null: no override
        {0, true, 0.25f},    // Intro
        {16, true, 0.45f},   // Theme
        {32, true, 0.85f},   // Develop
        {64, true, 1.0f},    // Break
        {96, true, 0.65f},   // Reprise
        {127, true, 0.30f},  // Coda
    };
    for (const Expected& expected : kExpected) {
        const auto response = conductor_scene::forSceneCc(expected.cc);
        assert(response.apply == expected.apply);
        assert(std::fabs(response.color - expected.color) < 0.0001f);
    }

    const auto nullResponse = conductor_scene::forSceneCc(1);
    assert(!nullResponse.apply);

    Controls controls;
    controls.seed = 77u;
    controls.genre = GenreId::funk;
    controls.scale = ScaleId::blues;
    controls.rootNote = 36;
    controls.lengthBeats = 16;
    controls.subdivision = SubdivisionId::sixteenth;
    controls.density = 0.80f;
    controls.hold = 0.25f;

    const auto intro = conductor_scene::forSceneCc(0);
    const auto breakScene = conductor_scene::forSceneCc(64);
    assert(intro.apply);
    assert(breakScene.apply);

    Controls introControls = controls;
    introControls.color = intro.color;
    Controls breakControls = controls;
    breakControls.color = breakScene.color;
    assert(structuralControlsChanged(introControls, breakControls));

    PatternState introPattern;
    PatternState breakPattern;
    regeneratePattern(introPattern, introControls, ::downspout::Meter {}, true, true);
    regeneratePattern(breakPattern, breakControls, ::downspout::Meter {}, true, true);
    assert(patternsDiffer(introPattern, breakPattern));
}

}  // namespace

// Grid edits travel as one parameter value: every field survives the host's normalised round trip.
void testCellEditCodecRoundTrips() {
    namespace ed = downspout::bassgen::edit;
    assert(!ed::decode(0.0f).has_value());
    assert(!ed::decode(-1.0f).has_value());
    for (const int step : {0, 1, 95, 191}) {
        for (const int note : {0, 36, 127}) {
            for (const int length : {ed::kRemove, 1, 16, 192, ed::kKeepLength}) {
                const float v = ed::encode({step, note, length});
                assert(v >= 1.0f && v <= ed::kMaxEditValue);
                const double normalised = static_cast<double>(v) / ed::kMaxEditValue;
                const auto back = ed::decode(static_cast<float>(normalised * ed::kMaxEditValue));
                assert(back.has_value() && back->step == step && back->note == note && back->length == length);
            }
        }
    }
}

PatternState editPattern() {
    PatternState p;
    p.patternSteps = 16;
    p.stepsPerBeat = 4;
    p.stepsPerBar = 16;
    p.eventCount = 3;
    p.events[0] = {0, 6, 36, 100};
    p.events[1] = {8, 2, 43, 80};
    p.events[2] = {12, 4, 41, 90};
    return p;
}

// Set and remove keep a sorted monophonic line, clamp lengths to the next note, and are idempotent.
void testCellEditShapesTheLine() {
    namespace ed = downspout::bassgen::edit;
    // A new note in a gap: sorted in, average velocity, one step by default.
    PatternState p = editPattern();
    assert(applyCellEdit(p, {6, 38, ed::kKeepLength}));
    assert(p.eventCount == 4 && p.events[1].startStep == 6 && p.events[1].note == 38);
    assert(p.events[1].durationSteps == 1 && p.events[1].velocity == 90);
    assert(p.events[0].durationSteps == 6);
    // Idempotent: the same edit again changes nothing.
    const PatternState once = p;
    assert(!applyCellEdit(p, {6, 38, ed::kKeepLength}));
    assert(!patternsDiffer(p, once));

    // A note inside a held one shortens it; a length past the next onset is clamped to it.
    p = editPattern();
    assert(applyCellEdit(p, {3, 40, 10}));
    assert(p.events[0].durationSteps == 3);
    const NoteEvent* added = eventStartingAt(p, 3);
    assert(added != nullptr && added->note == 40 && added->durationSteps == 5);   // stops at step 8

    // Re-pitching keeps the length and velocity; an explicit length replaces it; the last note stops at the end.
    p = editPattern();
    assert(applyCellEdit(p, {8, 45, ed::kKeepLength}));
    assert(eventStartingAt(p, 8)->note == 45 && eventStartingAt(p, 8)->durationSteps == 2 && eventStartingAt(p, 8)->velocity == 80);
    assert(applyCellEdit(p, {12, 40, 9}));
    assert(eventStartingAt(p, 12)->durationSteps == 4);

    // Remove: only a note that starts at the step; removing it twice is a no-op.
    p = editPattern();
    assert(!applyCellEdit(p, {9, 0, ed::kRemove}));
    assert(applyCellEdit(p, {8, 0, ed::kRemove}));
    assert(p.eventCount == 2 && p.events[1].startStep == 12 && !hasEventStartingAt(p, 8));
    assert(!applyCellEdit(p, {8, 0, ed::kRemove}));
    // Outside the pattern: ignored.
    assert(!applyCellEdit(p, {16, 40, 1}));
    assert(p.eventCount == 2);
}

// An edit is heard: a re-pitched note plays its new pitch, an added note plays, and removing the note that
// is sounding stops it at once.
void testPatternEditIsPlayed() {
    namespace ed = downspout::bassgen::edit;
    Controls controls;
    EngineState engine = manualEngine(controls, {{0, 2, 36, 100}, {4, 2, 43, 100}}, 16);
    assert(applyPatternEdit(engine, {4, 48, ed::kKeepLength}));
    assert(applyPatternEdit(engine, {8, 41, 2}));
    const std::vector<TimedMidi> midi = playFrom(engine, controls, 0.0, 6 * 6000, 256);   // steps 0..5
    assert(noteOnCount(midi, 48) == 1 && noteOnCount(midi, 43) == 0);
    const std::vector<TimedMidi> later = playFrom(engine, controls, 2.0, 6000, 256);     // step 8
    assert(noteOnCount(later, 41) == 1);

    EngineState held = manualEngine(controls, {{0, 8, 36, 100}}, 16);
    assert(firstNoteOnPitch(blockAt(held, controls, 0.0)) == 36);
    assert(applyPatternEdit(held, {0, 0, ed::kRemove}));
    assert(hasNoteOffFor(blockAt(held, controls, 256.0 / 24000.0), 36));
    assert(held.activeNote == -1);
}

// Lock freezes the line: moved controls, New/Notes/Rhythm, Vary and a meter change leave it (and a grid
// edit) alone; unlocking redraws nothing until a control moves.
void testLockFreezesTheLine() {
    namespace ed = downspout::bassgen::edit;
    Controls controls;
    controls.seed = 7u;
    EngineState engine;
    activate(engine, controls);
    (void)refit(engine, controls);
    controls.lock = true;
    (void)refit(engine, controls);
    const int freeStep = engine.pattern.patternSteps - 1;
    (void)applyPatternEdit(engine, {freeStep, 60, 1});
    const PatternState edited = engine.pattern;
    assert(eventStartingAt(edited, freeStep) != nullptr && eventStartingAt(edited, freeStep)->note == 60);

    controls.density = 0.9f;
    controls.accent = 0.9f;
    controls.genre = GenreId::acid;
    assert(!patternsDiffer(refit(engine, controls), edited));
    controls.actionNew += 1;
    controls.actionNotes += 1;
    controls.actionRhythm += 1;
    assert(!patternsDiffer(refit(engine, controls), edited));

    // Vary at full strength over three loops (16 beats each at 120 bpm, 48 kHz).
    controls.vary = 1.0f;
    EngineState unlocked = engine;
    Controls unlockedControls = controls;
    unlockedControls.lock = false;
    unlocked.previousControls = unlockedControls;
    (void)playFrom(unlocked, unlockedControls, 0.0, 3L * 16L * 24000L + 1000L, 256);
    assert(patternsDiffer(unlocked.pattern, edited));   // the same play unlocked does vary the line
    (void)playFrom(engine, controls, 0.0, 3L * 16L * 24000L + 1000L, 256);
    assert(!patternsDiffer(engine.pattern, edited));

    // A meter change is ignored while locked.
    TransportSnapshot waltz = playingTransport(0.0);
    waltz.beatsPerBar = 3.0;
    waltz.meter = ::downspout::meterFromTimeSignature(3.0, 4.0);
    (void)processBlock(engine, controls, waltz, 256, 48000.0);
    assert(!patternsDiffer(engine.pattern, edited));

    // Unlock: nothing is redrawn until a control moves; then the line follows the controls again.
    controls.vary = 0.0f;
    controls.lock = false;
    assert(!patternsDiffer(refit(engine, controls), edited));
    controls.density = 0.2f;
    assert(patternsDiffer(refit(engine, controls), edited));

    // Lock round-trips through the controls state.
    controls.lock = true;
    const auto back = deserializeControls(serializeControls(controls));
    assert(back.has_value() && back->lock);
    assert(!Controls {}.lock);
}

int main() {
    testDeterministicGeneration();
    testSubdivisionStepCounts();
    testRhythmRegenerationKeepsPreviousNotes();
    testTransportHelpers();
    testVariationMutatesAfterLoopThreshold();
    testExplicitStyleModesChangePatternShape();
    testJazzGenreOutlinesTwoFiveOne();
    testJazzRoleColorsUseModalChordTones();
    testJazzDominantBarCanUseAlteredColor();
    testColorControlsJazzDominantIntensity();
    testColorInfluencesNonJazzGenres();
    testConductorSceneMapIsOptInAndAudible();
    testJazzStrongBeatsTargetChordTones();
    testJazzApproachAndEnclosureNotesTargetChordTones();
    testScaleIdsAreAppendOnly();
    testFugueGenreIsAppendedAndAnswersAtDominant();
    testRockGenrePinsBeatAnchors();
    testMoroderGenreUsesRepetitiveBrightPulse();
    testDescendingWithoutColorIsAStrictStaircase();
    testDescendingColorWandersButStillDescends();
    testDescendingColorControlChangesTheLine();
    testDescendingLineAdaptsWhenOnlyTheRhythmIsRegenerated();
    testDescendingNotesOnlyRegenerationKeepsTheRhythm();
    testDescendingGenreStaysInRangeAcrossRegisters();
    testDescendingGenreRoundTripsAndClamps();
    testDescendingPartialMutationKeepsTheDescent();
    testDescendingBarsRestartsTheDescentInEveryBar();
    testDescendingBarsDiffersFromWholePatternDescent();
    testAscendingWithoutColorIsAStrictStaircase();
    testAscendingBarsRestartsTheAscentInEveryBar();
    testBebopDominantScaleConstrainsGeneratedNotes();
    testStateSanitization();
    testEngineRewindResyncAndStopNoteOff();
    testEngineBoundaryEndThenStartScheduling();
    testIncomingMidiDodgeSuppressesMatchedStep();
    testIncomingMidiFollowInjectsMatchedStep();
    testIncomingMidiVelocityScalesMatchedPatternNote();
    testIncomingMidiChannelGuideInjectsCompanionNote();
    testIncomingMidiChannelOneGuidesMusicalBassNote();
    testIncomingMidiChannelTenExactTriggerStaysNonPitchGuided();
    testIncomingMidiSensitivityZeroIgnoresGuide();
    testSerializationRoundTrip();
    testCompoundMeterGenerationTracksPulseGrid();
    testTripleMeterGenerationTracksSecondaryBeat();
    testEngineRegeneratesOnMeterChange();
    testEngineActionCountersRegenerateAndResync();
    testBlockEdgeBoundaryIsNotPlayedTwice();
    testChannelSelectorMapsItemsToChannels();
    testControlChangesKeepTheLine();
    testControlSweepDoesNotRetriggerTheHeldNote();
    testActionPressedWithAControlChangeStillDraws();
    testSwingDelaysOddSteps();
    testSlideHoldsIntoTheNextNote();
    testSwingAndSlideRoundTrip();
    testKeyFollowTransposesToTheGuideRoot();
    testGuideChannelParameter();
    testConductorCcsReportTheControlsTheyMove();
    testStripCodecRoundTrips();
    testStripShowsWhatPlays();
    testForwardSeekResyncs();
    testRepeatMakesRiffs();
    testRiffScalesKeepRootAndFifth();
    testHouseAndElectroUseOctaves();
    testRandomiseChangesOnlyTheSound();
    testOffsetDelaysNoteOnset();
    testCellEditCodecRoundTrips();
    testCellEditShapesTheLine();
    testPatternEditIsPlayed();
    testLockFreezesTheLine();
    return 0;
}
