#include "drumgen_automaton.hpp"
#include "drumgen_conductor_scene.hpp"
#include "drumgen_edit.hpp"
#include "drumgen_engine.hpp"
#include "drumgen_grid.hpp"
#include "drumgen_randomise.hpp"
#include "drumgen_pattern.hpp"
#include "drumgen_serialization.hpp"
#include "drumgen_state.hpp"
#include "drumgen_template.hpp"
#include "drumgen_transport.hpp"
#include "drumgen_variation.hpp"

#include "downspout/test_assert.h"
#include <algorithm>
#include <cmath>
#include <set>
#include <utility>
#include <vector>
#include <string>

using namespace downspout::drumgen;

namespace {

bool equalStep(const DrumStepCell& a, const DrumStepCell& b) {
    return a.velocity == b.velocity && a.flags == b.flags;
}

bool patternsDiffer(const PatternState& left, const PatternState& right) {
    if (left.bars != right.bars ||
        left.stepsPerBeat != right.stepsPerBeat ||
        left.stepsPerBar != right.stepsPerBar ||
        left.totalSteps != right.totalSteps) {
        return true;
    }

    for (int lane = 0; lane < kLaneCount; ++lane) {
        if (left.lanes[lane].midiNote != right.lanes[lane].midiNote) {
            return true;
        }
        for (int step = 0; step < left.totalSteps; ++step) {
            if (!equalStep(left.lanes[lane].steps[step], right.lanes[lane].steps[step])) {
                return true;
            }
        }
    }

    return false;
}

PatternState makeSingleHitPattern(int step, int note, int velocity) {
    PatternState pattern;
    pattern.version = kPatternStateVersion;
    pattern.bars = 1;
    pattern.stepsPerBeat = 4;
    pattern.stepsPerBar = 16;
    pattern.totalSteps = 16;
    pattern.generationSerial = 1;
    pattern.meter = ::downspout::Meter {};
    pattern.lanes[static_cast<int>(LaneId::kick)].midiNote = note;
    pattern.lanes[static_cast<int>(LaneId::kick)].steps[step].velocity = static_cast<std::uint8_t>(velocity);
    return pattern;
}

TransportSnapshot makePlayingTransport(double barBeat) {
    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.bar = 0.0;
    transport.barBeat = barBeat;
    transport.beatsPerBar = 4.0;
    transport.beatType = 4.0;
    transport.bpm = 120.0;
    transport.meter = ::downspout::Meter {};
    return transport;
}

TransportSnapshot makePlayingTransportForMeter(double barBeat, double beatsPerBar, double beatType) {
    TransportSnapshot transport;
    transport.valid = true;
    transport.playing = true;
    transport.bar = 0.0;
    transport.barBeat = barBeat;
    transport.beatsPerBar = beatsPerBar;
    transport.beatType = beatType;
    transport.bpm = 120.0;
    transport.meter = ::downspout::meterFromTimeSignature(beatsPerBar, beatType);
    return transport;
}

int activePendingCount(const EngineState& state) {
    int count = 0;
    for (const PendingNoteOff& pending : state.pendingNoteOffs) {
        if (pending.active) {
            count += 1;
        }
    }
    return count;
}

bool hasHit(const PatternState& pattern, const LaneId lane, const int step) {
    return pattern.lanes[static_cast<int>(lane)].steps[step].velocity > 0;
}

int countHits(const PatternState& pattern, const LaneId lane) {
    int count = 0;
    for (int step = 0; step < pattern.totalSteps; ++step) {
        if (hasHit(pattern, lane, step)) {
            count += 1;
        }
    }
    return count;
}

int countAllHits(const PatternState& pattern) {
    int count = 0;
    for (int lane = 0; lane < kLaneCount; ++lane) {
        for (int step = 0; step < pattern.totalSteps; ++step) {
            if (pattern.lanes[lane].steps[step].velocity > 0) {
                count += 1;
            }
        }
    }
    return count;
}

// (note, velocity) in emission order. Core tests never touch the DPF wrapper,
// so assert the observable MIDI output rather than intermediate pattern fields.
using NoteEvents = std::vector<std::pair<int, int>>;

NoteEvents renderNoteOns(const Controls& rawControls,
                         int loops = 1,
                         int collectFromLoop = 0,
                         int actionIndex = -1) {
    const Controls controls = clampControls(rawControls);
    EngineState state;
    activate(state, controls);

    NoteEvents notes;
    // 120 BPM, 4/4: one bar is 2 s. A block boundary lands on a 16th-grid slot.
    const int loopFrames = static_cast<int>(std::lround(static_cast<double>(controls.bars) * 96000.0));
    const int totalFrames = loopFrames * loops;
    constexpr int kBlock = 2400;

    bool actionApplied = false;
    for (int frame = 0; frame < totalFrames; frame += kBlock) {
        const int n = std::min(kBlock, totalFrames - frame);
        Controls blockControls = controls;
        if (actionIndex >= 0 && !actionApplied) {
            switch (actionIndex) {
            case 0: ++blockControls.actionNew; break;
            case 1: ++blockControls.actionMutate; break;
            case 2: ++blockControls.actionFill; break;
            default: break;
            }
            actionApplied = true;
        }

        const double absBeats = static_cast<double>(frame) / 24000.0;
        TransportSnapshot transport = makePlayingTransport(0.0);
        transport.bar = std::floor(absBeats / 4.0);
        transport.barBeat = absBeats - transport.bar * 4.0;
        const auto result = processBlock(state, blockControls, transport, n, 48000.0);

        if (frame / loopFrames < collectFromLoop) {
            continue;
        }
        for (int i = 0; i < result.eventCount; ++i) {
            if (result.events[i].type == MidiEventType::noteOn) {
                notes.emplace_back(result.events[i].data1, result.events[i].data2);
            }
        }
    }
    return notes;
}

void testDeterministicGeneration() {
    Controls controls;
    controls.seed = 12345u;
    controls.genre = GenreId::electro;
    controls.kitMap = KitMapId::gm;
    controls.bars = 4;
    controls.resolution = ResolutionId::sixteenthTriplet;

    PatternState first;
    PatternState second;
    regeneratePattern(first, controls, ::downspout::Meter {}, false);
    regeneratePattern(second, controls, ::downspout::Meter {}, false);

    assert(first.bars == second.bars);
    assert(first.stepsPerBeat == second.stepsPerBeat);
    assert(first.stepsPerBar == second.stepsPerBar);
    assert(first.totalSteps == second.totalSteps);
    assert(first.generationSerial == second.generationSerial);

    for (int lane = 0; lane < kLaneCount; ++lane) {
        assert(first.lanes[lane].midiNote == second.lanes[lane].midiNote);
        for (int step = 0; step < first.totalSteps; ++step) {
            assert(equalStep(first.lanes[lane].steps[step], second.lanes[lane].steps[step]));
        }
    }
}

void testFillRefreshKeepsEarlierBars() {
    Controls controls;
    controls.seed = 77u;
    controls.genre = GenreId::rock;
    controls.bars = 4;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);
    const PatternState original = pattern;

    regeneratePattern(pattern, controls, ::downspout::Meter {}, true);

    assert(pattern.generationSerial > original.generationSerial);
    assert(pattern.stepsPerBar == original.stepsPerBar);
    assert(pattern.totalSteps == original.totalSteps);

    const int prefixSteps = pattern.totalSteps - pattern.stepsPerBar;
    for (int lane = 0; lane < kLaneCount; ++lane) {
        for (int step = 0; step < prefixSteps; ++step) {
            assert(equalStep(pattern.lanes[lane].steps[step], original.lanes[lane].steps[step]));
        }
    }
}

void testCompoundMeterShape() {
    Controls controls;
    controls.seed = 222u;
    controls.genre = GenreId::rock;
    controls.bars = 4;
    controls.resolution = ResolutionId::sixteenth;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::makeMeter(6, 8), false);

    assert(pattern.meter.numerator == 6);
    assert(pattern.meter.denominator == 8);
    assert(pattern.stepsPerBeat == 4);
    assert(pattern.stepsPerBar == 24);
    assert(pattern.totalSteps == 96);
}

void testCompoundMeterBackbeatLandsOnSecondPulse() {
    Controls controls;
    controls.seed = 333u;
    controls.genre = GenreId::rock;
    controls.bars = 2;
    controls.resolution = ResolutionId::sixteenth;
    controls.backbeatAmt = 1.0f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::makeMeter(6, 8), false);

    const int secondaryPulseStep = 12;
    const bool hasBackbeat =
        pattern.lanes[static_cast<int>(LaneId::snare)].steps[secondaryPulseStep].velocity > 0 ||
        pattern.lanes[static_cast<int>(LaneId::clap)].steps[secondaryPulseStep].velocity > 0;
    assert(hasBackbeat);
}

void testTripleMeterBackbeatLandsOnSecondBeat() {
    Controls controls;
    controls.seed = 444u;
    controls.genre = GenreId::rock;
    controls.bars = 2;
    controls.resolution = ResolutionId::sixteenth;
    controls.backbeatAmt = 1.0f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::makeMeter(3, 4), false);

    const int secondBeatStep = 4;
    const bool hasBackbeat =
        pattern.lanes[static_cast<int>(LaneId::snare)].steps[secondBeatStep].velocity > 0 ||
        pattern.lanes[static_cast<int>(LaneId::clap)].steps[secondBeatStep].velocity > 0;
    assert(hasBackbeat);
}

void testRockGenrePinsHardBackbeat() {
    Controls controls;
    controls.seed = 4545u;
    controls.genre = GenreId::rock;
    controls.styleMode = StyleModeId::autoMode;
    controls.bars = 1;
    controls.resolution = ResolutionId::sixteenth;
    controls.density = 0.12f;
    controls.kickAmt = 0.20f;
    controls.backbeatAmt = 0.20f;
    controls.hatAmt = 0.20f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    assert(pattern.stepsPerBar == 16);
    assert(pattern.lanes[static_cast<int>(LaneId::kick)].steps[0].velocity >= 124);
    assert(pattern.lanes[static_cast<int>(LaneId::kick)].steps[8].velocity >= 118);
    assert(pattern.lanes[static_cast<int>(LaneId::snare)].steps[4].velocity >= 122);
    assert(pattern.lanes[static_cast<int>(LaneId::snare)].steps[12].velocity >= 124);
    assert(hasHit(pattern, LaneId::closedHat, 0));
    assert(hasHit(pattern, LaneId::closedHat, 4));
}

void testQuarterResolutionUsesOneStepPerBeat() {
    Controls controls;
    controls.seed = 9090u;
    controls.genre = GenreId::rock;
    controls.bars = 2;
    controls.resolution = ResolutionId::quarter;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    assert(pattern.stepsPerBeat == 1);
    assert(pattern.stepsPerBar == 4);
    assert(pattern.totalSteps == 8);
}

void testLowestDensityIsSparse() {
    Controls sparseControls;
    sparseControls.seed = 9091u;
    sparseControls.genre = GenreId::rock;
    sparseControls.bars = 1;
    sparseControls.resolution = ResolutionId::sixteenth;
    sparseControls.density = 0.0f;

    Controls defaultControls = sparseControls;
    defaultControls.density = 0.58f;

    PatternState sparse;
    PatternState normal;
    regeneratePattern(sparse, sparseControls, ::downspout::Meter {}, false);
    regeneratePattern(normal, defaultControls, ::downspout::Meter {}, false);

    assert(countAllHits(sparse) < countAllHits(normal));
}

void testExplicitStyleModesChangePatternShape() {
    Controls controls;
    controls.seed = 515u;
    controls.genre = GenreId::rock;
    controls.bars = 2;
    controls.resolution = ResolutionId::sixteenth;
    controls.backbeatAmt = 1.0f;
    controls.hatAmt = 0.9f;

    PatternState jig;
    controls.styleMode = StyleModeId::jig;
    regeneratePattern(jig, controls, ::downspout::makeMeter(6, 8), false);

    PatternState straight;
    controls.styleMode = StyleModeId::straight;
    regeneratePattern(straight, controls, ::downspout::makeMeter(6, 8), false);

    assert(patternsDiffer(jig, straight));
}

void testDiddleyStylePinsShaveAndHaircutPattern() {
    assert(static_cast<int>(StyleModeId::slipJig) == 5);
    assert(static_cast<int>(StyleModeId::diddley) == 6);
    assert(static_cast<int>(StyleModeId::count) == 7);

    Controls controls;
    controls.seed = 6161u;
    controls.genre = GenreId::rock;
    controls.styleMode = StyleModeId::diddley;
    controls.bars = 2;
    controls.resolution = ResolutionId::sixteenth;
    controls.density = 0.0f;
    controls.variation = 0.0f;
    controls.fill = 0.0f;
    controls.backbeatAmt = 0.0f;
    controls.hatAmt = 0.0f;
    controls.auxAmt = 0.0f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    assert(pattern.stepsPerBar == 16);
    assert(hasHit(pattern, LaneId::clave, 0));
    assert(hasHit(pattern, LaneId::clave, 6));
    assert(hasHit(pattern, LaneId::clave, 12));
    assert(hasHit(pattern, LaneId::clave, 20));
    assert(hasHit(pattern, LaneId::clave, 24));
    assert(hasHit(pattern, LaneId::kick, 0));
    assert(hasHit(pattern, LaneId::kick, 12));
    assert(hasHit(pattern, LaneId::kick, 24));
    assert(hasHit(pattern, LaneId::snare, 6));
    assert(hasHit(pattern, LaneId::snare, 20));

    const auto roundTrip = deserializeControls(serializeControls(controls));
    assert(roundTrip.has_value());
    assert(roundTrip->styleMode == StyleModeId::diddley);
}

void testAmenGenrePinsBreakSignature() {
    Controls controls;
    controls.seed = 616u;
    controls.genre = GenreId::amen;
    controls.bars = 1;
    controls.resolution = ResolutionId::sixteenth;
    controls.density = 0.50f;
    controls.variation = 0.20f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    assert(pattern.stepsPerBar == 16);
    assert(hasHit(pattern, LaneId::kick, 0));
    assert(hasHit(pattern, LaneId::kick, 6));
    assert(hasHit(pattern, LaneId::kick, 10));
    assert(hasHit(pattern, LaneId::snare, 4));
    assert(hasHit(pattern, LaneId::snare, 12));
    assert(hasHit(pattern, LaneId::snare, 7));
    assert(hasHit(pattern, LaneId::closedHat, 0));
}

void testHipHopGenrePinsSparseBackbeat() {
    Controls controls;
    controls.seed = 717u;
    controls.genre = GenreId::hipHop;
    controls.bars = 1;
    controls.resolution = ResolutionId::sixteenth;
    controls.density = 0.35f;
    controls.variation = 0.20f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    assert(pattern.stepsPerBar == 16);
    assert(hasHit(pattern, LaneId::kick, 0));
    assert(hasHit(pattern, LaneId::kick, 7));
    assert(hasHit(pattern, LaneId::kick, 10));
    assert(hasHit(pattern, LaneId::snare, 4));
    assert(hasHit(pattern, LaneId::snare, 12));
    assert(hasHit(pattern, LaneId::closedHat, 0));
    assert(hasHit(pattern, LaneId::closedHat, 2));
    assert(hasHit(pattern, LaneId::openHat, 6));
}

void testJazzGenrePinsSwingRideShape() {
    Controls controls;
    controls.seed = 818u;
    controls.genre = GenreId::jazz;
    controls.bars = 1;
    controls.resolution = ResolutionId::sixteenth;
    controls.density = 0.42f;
    controls.variation = 0.25f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    assert(pattern.stepsPerBar == 16);
    assert(hasHit(pattern, LaneId::kick, 0));
    assert(hasHit(pattern, LaneId::kick, 4));
    assert(hasHit(pattern, LaneId::kick, 8));
    assert(hasHit(pattern, LaneId::kick, 12));
    assert(hasHit(pattern, LaneId::closedHat, 0));
    assert(hasHit(pattern, LaneId::closedHat, 3));
    assert(hasHit(pattern, LaneId::closedHat, 4));
    assert(hasHit(pattern, LaneId::closedHat, 7));
    assert(hasHit(pattern, LaneId::closedHat, 8));
    assert(hasHit(pattern, LaneId::closedHat, 11));
    assert(hasHit(pattern, LaneId::closedHat, 12));
    assert(hasHit(pattern, LaneId::snare, 6));
    assert(hasHit(pattern, LaneId::snare, 10));
}

void testFugueGenrePinsSparsePulse() {
    // Enum values are frozen: new genres must be appended, never inserted.
    assert(static_cast<int>(GenreId::jazz) == 12);
    assert(static_cast<int>(GenreId::fugue) == 13);
    assert(static_cast<int>(GenreId::rumba) == 14);
    assert(static_cast<int>(GenreId::samba) == 15);
    assert(static_cast<int>(GenreId::townshipJive) == 16);
    assert(static_cast<int>(GenreId::count) == 17);

    Controls controls;
    controls.seed = 933u;
    controls.genre = GenreId::fugue;
    controls.bars = 1;
    controls.resolution = ResolutionId::sixteenth;
    controls.density = 0.90f;
    controls.variation = 0.90f;
    controls.fill = 0.90f;
    controls.metalAmt = 1.0f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    assert(pattern.stepsPerBar == 16);
    assert(hasHit(pattern, LaneId::kick, 0));
    assert(hasHit(pattern, LaneId::closedHat, 0));
    assert(hasHit(pattern, LaneId::closedHat, 4));
    assert(hasHit(pattern, LaneId::closedHat, 8));
    assert(hasHit(pattern, LaneId::closedHat, 12));
    assert(!hasHit(pattern, LaneId::snare, 4));
    assert(!hasHit(pattern, LaneId::snare, 12));
    assert(countHits(pattern, LaneId::crash) == 0);
    assert(countHits(pattern, LaneId::bash) == 0);
    assert(countAllHits(pattern) <= 6);
}

void testCrashCymbalsStaySparseByDefault() {
    Controls controls;
    controls.seed = 919u;
    controls.genre = GenreId::rock;
    controls.bars = 4;
    controls.resolution = ResolutionId::sixteenth;
    controls.density = 0.74f;
    controls.variation = 0.65f;
    controls.fill = 0.35f;
    controls.metalAmt = 0.26f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    assert(countHits(pattern, LaneId::crash) <= 2);
    for (int bar = 1; bar < pattern.bars - 1; ++bar) {
        const int barStart = bar * pattern.stepsPerBar;
        for (int step = 0; step < pattern.stepsPerBar; ++step) {
            assert(!hasHit(pattern, LaneId::crash, barStart + step));
        }
    }
}

void testRefreshBarKeepsOtherBars() {
    Controls controls;
    controls.seed = 313u;
    controls.genre = GenreId::bossa;
    controls.bars = 3;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);
    const PatternState original = pattern;

    refreshBar(pattern, controls, ::downspout::Meter {}, 1);

    const int barStart = pattern.stepsPerBar;
    const int barEnd = barStart + pattern.stepsPerBar;
    for (int lane = 0; lane < kLaneCount; ++lane) {
        for (int step = 0; step < barStart; ++step) {
            assert(equalStep(pattern.lanes[lane].steps[step], original.lanes[lane].steps[step]));
        }
        for (int step = barEnd; step < pattern.totalSteps; ++step) {
            assert(equalStep(pattern.lanes[lane].steps[step], original.lanes[lane].steps[step]));
        }
    }
}

void testRefreshFillBarTargetsChosenBar() {
    Controls controls;
    controls.seed = 123u;
    controls.genre = GenreId::electro;
    controls.bars = 4;
    controls.fill = 0.10f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);
    const PatternState original = pattern;

    refreshFillBar(pattern, controls, ::downspout::Meter {}, 1);

    const int barStart = pattern.stepsPerBar;
    const int barEnd = barStart + pattern.stepsPerBar;
    bool sawFillFlag = false;

    for (int lane = 0; lane < kLaneCount; ++lane) {
        for (int step = 0; step < barStart; ++step) {
            assert(equalStep(pattern.lanes[lane].steps[step], original.lanes[lane].steps[step]));
        }
        for (int step = barEnd; step < pattern.totalSteps; ++step) {
            assert(equalStep(pattern.lanes[lane].steps[step], original.lanes[lane].steps[step]));
        }
        for (int step = barStart; step < barEnd; ++step) {
            if ((pattern.lanes[lane].steps[step].flags & kStepFlagFill) != 0) {
                sawFillFlag = true;
            }
        }
    }

    assert(pattern.generationSerial > original.generationSerial);
    assert(sawFillFlag);
}

void testTransportHelpers() {
    PatternState pattern;
    pattern.totalSteps = 16;

    assert(transportRestartDetected(false, -1, 0));
    assert(transportRestartDetected(true, 12, 4));
    assert(!transportRestartDetected(true, 4, 8));

    assert(std::fabs(localStepFromAbsolute(pattern, 18.5) - 2.5) < 1e-9);
    assert(localStepForBoundary(pattern, 17) == 1);
    assert(frameForBoundary(12.0, 16.0, 64, 14) == 32 || frameForBoundary(12.0, 16.0, 64, 14) == 31);
}

void testVariationBehavior() {
    Controls controls;
    controls.seed = 19u;
    controls.vary = 0.0f;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    VariationState variation;
    assert(!applyLoopVariation(pattern, variation, controls));
    assert(variation.completedLoops == 1);
    assert(variation.lastMutationLoop == 0);

    controls.vary = 1.0f;
    const int originalSerial = pattern.generationSerial;
    const bool changed = applyLoopVariation(pattern, variation, controls);
    assert(changed);
    assert(pattern.generationSerial > originalSerial);
    assert(variation.lastMutationLoop == variation.completedLoops);
}

void testStateSanitization() {
    PatternState raw;
    raw.bars = 999;
    raw.meter.numerator = 6;
    raw.meter.denominator = 8;
    raw.stepsPerBeat = 99;
    raw.stepsPerBar = 99;
    raw.totalSteps = 999;
    raw.lanes[0].midiNote = 999;
    raw.lanes[0].steps[0].velocity = 255;

    bool valid = false;
    const PatternState sanitized = sanitizePatternState(raw, &valid);
    assert(valid);
    assert(sanitized.version == kPatternStateVersion);
    assert(sanitized.bars == kMaxBars);
    assert(sanitized.meter.numerator == 6);
    assert(sanitized.meter.denominator == 8);
    assert(sanitized.stepsPerBeat == 4);
    assert(sanitized.stepsPerBar == 24);
    assert(sanitized.totalSteps == 96);
    assert(sanitized.lanes[0].midiNote == 127);
    assert(sanitized.lanes[0].steps[0].velocity == 127);

    VariationState variation;
    variation.version = 99;
    const VariationState sanitizedVariation = sanitizeVariationState(variation);
    assert(sanitizedVariation.version == kVariationStateVersion);
}

void testLatinGenresPinClaveFigures() {
    Controls controls;
    controls.seed = 4242u;
    controls.bars = 1;
    controls.resolution = ResolutionId::sixteenth;
    controls.styleMode = StyleModeId::autoMode;
    controls.density = 0.70f;
    controls.variation = 0.50f;
    controls.fill = 0.0f;
    controls.auxAmt = 0.90f;

    // Rumba: 3-2 clave at 0,3,7,11,13.
    controls.genre = GenreId::rumba;
    PatternState rumba;
    regeneratePattern(rumba, controls, ::downspout::Meter {}, false);
    assert(hasHit(rumba, LaneId::clave, 0));
    assert(hasHit(rumba, LaneId::clave, 3));
    assert(hasHit(rumba, LaneId::clave, 7));
    assert(hasHit(rumba, LaneId::clave, 11));
    assert(hasHit(rumba, LaneId::clave, 13));
    assert(countHits(rumba, LaneId::clave) == 5);
    assert(hasHit(rumba, LaneId::kick, 0));

    // Samba: 2-3 clave at 0,3,6,8,11,14.
    controls.genre = GenreId::samba;
    PatternState samba;
    regeneratePattern(samba, controls, ::downspout::Meter {}, false);
    assert(hasHit(samba, LaneId::clave, 0));
    assert(hasHit(samba, LaneId::clave, 3));
    assert(hasHit(samba, LaneId::clave, 6));
    assert(hasHit(samba, LaneId::clave, 8));
    assert(hasHit(samba, LaneId::clave, 11));
    assert(hasHit(samba, LaneId::clave, 14));
    assert(countHits(samba, LaneId::clave) == 6);

    // Township jive has no clave of its own but borrows the rumba figure as
    // its percussion spine.
    controls.genre = GenreId::townshipJive;
    PatternState jive;
    regeneratePattern(jive, controls, ::downspout::Meter {}, false);
    assert(hasHit(jive, LaneId::clave, 0));
    assert(countHits(jive, LaneId::clave) == 5);

    // Jive is a backbeat genre, unlike the clave genres: clap on 2 and 4.
    assert(hasHit(jive, LaneId::clap, 4));
    assert(hasHit(jive, LaneId::clap, 12));
}

void testClaveGenresSurviveEighthResolution() {
    // The written clave is authored on a 16th grid; at eighth resolution the
    // hits must still land, not vanish into the offbeat.
    Controls controls;
    controls.seed = 777u;
    controls.bars = 1;
    controls.resolution = ResolutionId::eighth;
    controls.styleMode = StyleModeId::autoMode;
    controls.density = 0.70f;
    controls.variation = 0.50f;
    controls.fill = 0.0f;
    controls.auxAmt = 0.90f;
    controls.genre = GenreId::samba;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    assert(pattern.stepsPerBar == 8);
    assert(countHits(pattern, LaneId::clave) > 0);
}

void testRefreshBarKeepsClaveFigure() {
    // refreshBar rebuilds one bar from the stochastic pass and re-applies the
    // signature. For the written-figure genres it must go through the clave
    // overlay, otherwise the refreshed bar loses its clave and gains a
    // backbeat it should not have.
    Controls controls;
    controls.seed = 31337u;
    controls.bars = 2;
    controls.resolution = ResolutionId::sixteenth;
    controls.styleMode = StyleModeId::autoMode;
    controls.density = 0.70f;
    controls.variation = 0.50f;
    controls.fill = 0.30f;
    controls.auxAmt = 0.90f;
    controls.genre = GenreId::samba;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    const int before = countHits(pattern, LaneId::clave);
    assert(before > 0);

    refreshBar(pattern, controls, ::downspout::Meter {}, 0);

    const int barStart = 0;
    for (int slot : {0, 3, 6, 8, 11, 14}) {
        assert(hasHit(pattern, LaneId::clave, barStart + slot));
    }
    // Neither bar may pick up a rock backbeat. cleanupPattern used to
    // reinforce a snare backbeat on every genre after the clave overlay ran,
    // which stamped one onto these clave grooves.
    for (int bar = 0; bar < pattern.bars; ++bar) {
        const int base = bar * pattern.stepsPerBar;
        assert(!hasHit(pattern, LaneId::snare, base + 4));
        assert(!hasHit(pattern, LaneId::snare, base + 12));
        // The clave figure must still be present in the refreshed bar too.
        for (int slot : {0, 3, 6, 8, 11, 14}) {
            assert(hasHit(pattern, LaneId::clave, base + slot));
        }
    }
}

void testSerializationRoundTrip() {
    Controls controls;
    controls.genre = GenreId::afro;
    controls.styleMode = StyleModeId::slipJig;
    controls.channel = 8;
    controls.kitMap = KitMapId::gm;
    controls.bars = 4;
    controls.resolution = ResolutionId::sixteenthTriplet;
    controls.vary = 0.65f;
    controls.seed = 999u;
    controls.actionMutate = 3;

    PatternState pattern;
    regeneratePattern(pattern, controls, ::downspout::Meter {}, false);

    VariationState variation;
    variation.completedLoops = 7;
    variation.lastMutationLoop = 5;

    const auto controlsRoundTrip = deserializeControls(serializeControls(controls));
    const auto patternRoundTrip = deserializePatternState(serializePatternState(pattern));
    const auto variationRoundTrip = deserializeVariationState(serializeVariationState(variation));

    assert(controlsRoundTrip.has_value());
    assert(patternRoundTrip.has_value());
    assert(variationRoundTrip.has_value());
    assert(controlsRoundTrip->genre == controls.genre);
    assert(controlsRoundTrip->styleMode == controls.styleMode);
    assert(controlsRoundTrip->channel == controls.channel);
    assert(controlsRoundTrip->kitMap == controls.kitMap);
    assert(controlsRoundTrip->actionMutate == controls.actionMutate);
    assert(patternRoundTrip->bars == pattern.bars);
    assert(patternRoundTrip->meter.numerator == pattern.meter.numerator);
    assert(patternRoundTrip->meter.denominator == pattern.meter.denominator);
    assert(patternRoundTrip->stepsPerBeat == pattern.stepsPerBeat);
    assert(patternRoundTrip->generationSerial == pattern.generationSerial);
    for (int lane = 0; lane < kLaneCount; ++lane) {
        assert(patternRoundTrip->lanes[lane].midiNote == pattern.lanes[lane].midiNote);
        for (int step = 0; step < kMaxPatternSteps; ++step) {
            assert(equalStep(patternRoundTrip->lanes[lane].steps[step], pattern.lanes[lane].steps[step]));
        }
    }
    assert(variationRoundTrip->completedLoops == 7);
    assert(variationRoundTrip->lastMutationLoop == 5);
}

void testEngineCarriesPendingNoteOffsAcrossBlocks() {
    Controls controls;
    controls.channel = 10;

    EngineState state;
    state.controls = clampControls(controls);
    state.previousControls = state.controls;
    state.pattern = makeSingleHitPattern(0, 36, 100);
    state.patternValid = true;

    const double sampleRate = 48000.0;
    const auto first = processBlock(state, controls, makePlayingTransport(0.0), 2048, sampleRate);
    assert(first.eventCount == 1);
    assert(first.events[0].type == MidiEventType::noteOn);
    assert(first.events[0].frame == 0);
    assert(first.events[0].channel == 9);
    assert(first.events[0].data1 == 36);
    assert(first.events[0].data2 == 100);
    assert(activePendingCount(state) == 1);
    assert(state.pendingNoteOffs[0].remainingSamples == 52);

    const double nextBarBeat = (2048.0 * 120.0) / (60.0 * sampleRate);
    const auto second = processBlock(state, controls, makePlayingTransport(nextBarBeat), 2048, sampleRate);
    assert(second.eventCount == 1);
    assert(second.events[0].type == MidiEventType::noteOff);
    assert(second.events[0].frame == 52);
    assert(second.events[0].channel == 9);
    assert(second.events[0].data1 == 36);
    assert(activePendingCount(state) == 0);
}

void testEngineStopClearsPendingNoteOffs() {
    Controls controls;
    controls.channel = 10;

    EngineState state;
    state.controls = clampControls(controls);
    state.previousControls = state.controls;
    state.pattern = makeSingleHitPattern(0, 36, 100);
    state.patternValid = true;
    state.wasPlaying = true;
    state.lastTransportStep = 3;
    state.pendingNoteOffs[0].active = true;
    state.pendingNoteOffs[0].note = 60;
    state.pendingNoteOffs[0].channel = 10;
    state.pendingNoteOffs[0].remainingSamples = 4000;

    TransportSnapshot stopped;
    stopped.valid = true;
    stopped.playing = false;
    stopped.beatsPerBar = 4.0;
    stopped.bpm = 120.0;

    const auto result = processBlock(state, controls, stopped, 2048, 48000.0);
    assert(result.eventCount == 1);
    assert(result.events[0].type == MidiEventType::noteOff);
    assert(result.events[0].frame == 0);
    assert(result.events[0].channel == 9);
    assert(result.events[0].data1 == 60);
    assert(activePendingCount(state) == 0);
    assert(!state.wasPlaying);
    assert(state.lastTransportStep == -1);
}

void testEngineRestartReplaysCurrentStep() {
    Controls controls;
    controls.channel = 10;

    EngineState state;
    state.controls = clampControls(controls);
    state.previousControls = state.controls;
    state.pattern = makeSingleHitPattern(0, 36, 100);
    state.patternValid = true;
    state.wasPlaying = true;
    state.lastTransportStep = 8;
    state.pendingNoteOffs[0].active = true;
    state.pendingNoteOffs[0].note = 72;
    state.pendingNoteOffs[0].channel = 10;
    state.pendingNoteOffs[0].remainingSamples = 5000;

    const auto result = processBlock(state, controls, makePlayingTransport(0.0), 256, 48000.0);
    assert(result.eventCount == 2);
    assert(result.events[0].type == MidiEventType::noteOff);
    assert(result.events[0].frame == 0);
    assert(result.events[0].data1 == 72);
    assert(result.events[1].type == MidiEventType::noteOn);
    assert(result.events[1].frame == 0);
    assert(result.events[1].data1 == 36);
    assert(result.events[1].data2 == 100);
    assert(activePendingCount(state) == 1);
    assert(state.pendingNoteOffs[0].active);
    assert(state.pendingNoteOffs[0].note == 36);
    assert(state.pendingNoteOffs[0].remainingSamples == 1844);
}

void testEngineSchedulesBoundaryHitsWithinBlock() {
    Controls controls;
    controls.channel = 10;

    EngineState state;
    state.controls = clampControls(controls);
    state.previousControls = state.controls;
    state.pattern = makeSingleHitPattern(1, 36, 100);
    state.patternValid = true;
    state.wasPlaying = true;
    state.lastTransportStep = 0;

    const auto result = processBlock(state, controls, makePlayingTransport(0.125), 4800, 48000.0);
    assert(result.eventCount == 1);
    assert(result.events[0].type == MidiEventType::noteOn);
    assert(result.events[0].channel == 9);
    assert(result.events[0].data1 == 36);
    assert(result.events[0].data2 == 100);
    assert(result.events[0].frame == 2999 || result.events[0].frame == 3000);
    assert(activePendingCount(state) == 1);
    assert(state.pendingNoteOffs[0].remainingSamples == 299 ||
           state.pendingNoteOffs[0].remainingSamples == 300);
}

void testEngineFillTriggerTargetsCurrentBar() {
    Controls controls;
    controls.seed = 987u;
    controls.bars = 4;
    controls.fill = 0.10f;

    EngineState state;
    activate(state, controls);
    const PatternState original = state.pattern;

    controls.actionFill = 1;
    const auto result = processBlock(state, controls, makePlayingTransport(0.0), 256, 48000.0);
    (void)result;

    const int barStart = 0;
    const int barEnd = state.pattern.stepsPerBar;
    bool sawFillFlag = false;

    for (int lane = 0; lane < kLaneCount; ++lane) {
        for (int step = barEnd; step < state.pattern.totalSteps; ++step) {
            assert(equalStep(state.pattern.lanes[lane].steps[step], original.lanes[lane].steps[step]));
        }
        for (int step = barStart; step < barEnd; ++step) {
            if ((state.pattern.lanes[lane].steps[step].flags & kStepFlagFill) != 0) {
                sawFillFlag = true;
            }
        }
    }

    assert(state.pattern.generationSerial > original.generationSerial);
    assert(sawFillFlag);
}

void testEngineFillTriggerUsesLastPulseInCompoundMeter() {
    Controls controls;
    controls.seed = 741u;
    controls.bars = 4;
    controls.fill = 0.10f;

    EngineState state;
    activate(state, controls);

    const ::downspout::Meter jigMeter = ::downspout::makeMeter(6, 8);
    regeneratePattern(state.pattern, controls, jigMeter, false);
    state.patternValid = true;
    const PatternState original = state.pattern;

    controls.actionFill = 1;
    const auto result = processBlock(state, controls, makePlayingTransportForMeter(4.0, 6.0, 8.0), 256, 48000.0);
    (void)result;

    const int firstBarStart = 0;
    const int firstBarEnd = state.pattern.stepsPerBar;
    const int secondBarEnd = firstBarEnd * 2;

    for (int lane = 0; lane < kLaneCount; ++lane) {
        for (int step = firstBarStart; step < firstBarEnd; ++step) {
            assert(equalStep(state.pattern.lanes[lane].steps[step], original.lanes[lane].steps[step]));
        }
    }

    bool sawNextBarFill = false;
    for (int lane = 0; lane < kLaneCount; ++lane) {
        for (int step = firstBarEnd; step < secondBarEnd; ++step) {
            if ((state.pattern.lanes[lane].steps[step].flags & kStepFlagFill) != 0) {
                sawNextBarFill = true;
            }
        }
    }

    assert(sawNextBarFill);
}

std::string patternLibraryDir() {
    // Same source-relative resolution the existing template test uses.
    return std::string(__FILE__).substr(0, std::string(__FILE__).rfind('/')) + "/../patterns/world";
}

void testNewGenreTemplatesCarryTheClave() {
    // The new genres ship a written figure in the generator and matching
    // .dg-pattern templates. Both paths must agree on the clave, and the
    // templates must survive the text round trip used by the Load button.
    const std::string dir = patternLibraryDir();

    struct Expect { const char* name; int lane; std::vector<int> steps; };
    const std::vector<Expect> cases = {
        {"Guaguancó Tumbao", 10, {0, 3, 7, 11, 13}},
        {"Township Jive", 10, {0, 3, 7, 11, 13}},
    };

    TemplateLibrary lib;
    lib.scan(dir);
    assert(lib.count() > 0);

    for (const Expect& c : cases) {
        const PatternTemplate* tmpl = lib.findByName(c.name);
        assert(tmpl != nullptr);
        if (tmpl == nullptr) {
            continue;
        }

        for (int step : c.steps) {
            assert(tmpl->pattern.lanes[c.lane].steps[static_cast<std::size_t>(step)].velocity > 0);
        }

        const std::string text = serializePatternState(tmpl->pattern);
        const auto reparsed = deserializePatternState(text);
        assert(reparsed.has_value());
        if (reparsed.has_value()) {
            for (int step : c.steps) {
                assert(reparsed->lanes[c.lane].steps[static_cast<std::size_t>(step)].velocity ==
                       tmpl->pattern.lanes[c.lane].steps[static_cast<std::size_t>(step)].velocity);
            }
        }
    }
}

void testBundledTemplatesAreComplete() {
    // Scan the whole bundled library, not just patterns/world: every shipped
    // template must load, round-trip and carry a usable figure (the originals
    // had as few as two hits, which is not a musically complete pattern).
    const std::string worldDir = patternLibraryDir();
    const std::string rootDir = worldDir.substr(0, worldDir.size() - std::string("/world").size());
    TemplateLibrary lib;
    lib.scan(rootDir);
    assert(lib.count() == 52);

    std::set<std::string> names;
    int withSoftStrokes = 0;
    for (int i = 0; i < lib.count(); ++i) {
        const PatternTemplate* tmpl = lib.get(i);
        assert(tmpl != nullptr);
        if (tmpl == nullptr) {
            continue;
        }
        assert(!tmpl->name.empty());
        assert(!tmpl->source.empty());
        assert(!tmpl->timeSig.empty());
        assert(names.insert(tmpl->name).second && "duplicate template name");

        int hits = 0;
        int soft = 0;
        for (const auto& lane : tmpl->pattern.lanes) {
            for (const auto& step : lane.steps) {
                if (step.velocity == 0) {
                    continue;
                }
                assert(step.velocity >= 1 && step.velocity <= 127);
                ++hits;
                if (step.velocity < 80) {
                    ++soft;
                }
            }
        }
        assert(hits >= 5 && "template is too thin");
        if (soft > 0) {
            ++withSoftStrokes;
        }

        const auto reparsed = deserializePatternState(serializePatternState(tmpl->pattern));
        assert(reparsed.has_value());
        if (reparsed.has_value()) {
            assert(equalStep(tmpl->pattern.lanes[0].steps[0], reparsed->lanes[0].steps[0]));
            assert(reparsed->totalSteps == tmpl->pattern.totalSteps);
        }
    }
    assert(withSoftStrokes >= 30);
}

// ---- Cellular-automaton layer ----------------------------------------------------------------

PatternState makeAutomatonPattern() {
    PatternState pattern;
    pattern.version = kPatternStateVersion;
    pattern.bars = 1;
    pattern.stepsPerBeat = 4;
    pattern.stepsPerBar = 16;
    pattern.totalSteps = 16;
    pattern.generationSerial = 1;
    pattern.meter = ::downspout::Meter {};
    pattern.lanes[static_cast<int>(LaneId::kick)].midiNote = 36;
    pattern.lanes[static_cast<int>(LaneId::closedHat)].midiNote = 42;
    for (const int step : {0, 8}) {
        pattern.lanes[static_cast<int>(LaneId::kick)].steps[step].velocity = 100;
    }
    for (const int step : {0, 4, 8, 12}) {
        pattern.lanes[static_cast<int>(LaneId::closedHat)].steps[step].velocity = 90;
    }
    return pattern;
}

TransportSnapshot transportAtBar(double bar) {
    TransportSnapshot transport = makePlayingTransport(0.0);
    transport.bar = bar;
    return transport;
}

// Hat note-on steps (0-15) on the pass that starts at `bar`, played from a cold start.
std::set<int> hatStepsOnPass(int caRule, int caTarget, double bar) {
    Controls controls;
    controls.channel = 10;
    controls.caRule = caRule;
    controls.caTarget = caTarget;
    EngineState state;
    state.controls = clampControls(controls);
    state.previousControls = state.controls;
    state.pattern = makeAutomatonPattern();
    state.patternValid = true;

    // 120 bpm, 16 steps a bar: a step is 6000 frames. Stop just short of the next bar line.
    const auto result = processBlock(state, controls, transportAtBar(bar), 95000, 48000.0);
    std::set<int> steps;
    for (int i = 0; i < result.eventCount; ++i) {
        const ScheduledMidiEvent& e = result.events[i];
        if (e.type == MidiEventType::noteOn && e.data1 == 42) {
            steps.insert(static_cast<int>((e.frame + 3000) / 6000));
        }
    }
    return steps;
}

void testAutomatonPureFunction() {
    const PatternState pattern = makeAutomatonPattern();
    const DrumLaneState& hats = pattern.lanes[static_cast<int>(LaneId::closedHat)];

    // Rule index 2 is rule 90. Pass 0 is the pattern as generated.
    for (int step = 0; step < 16; ++step) {
        assert(caVelocity(hats, 16, 2, 0, step) == hats.steps[step].velocity);
    }

    // Generation 1 of rule 90 from hits on 0,4,8,12: every odd step, at the lane's average velocity.
    for (int step = 0; step < 16; ++step) {
        const bool odd = step % 2 == 1;
        assert(caVelocity(hats, 16, 2, 1, step) == (odd ? 90 : 0));
    }

    // Generation 2 of rule 90 is empty again, and 64 passes later it is the pattern again.
    for (int step = 0; step < 16; ++step) {
        assert(caVelocity(hats, 16, 2, 2, step) == 0);
        assert(caVelocity(hats, 16, 2, 64, step) == hats.steps[step].velocity);
        assert(caVelocity(hats, 16, 2, 65, step) == caVelocity(hats, 16, 2, 1, step));
    }

    // Off (index 0) never changes anything, whatever the pass.
    for (int step = 0; step < 16; ++step) {
        assert(caVelocity(hats, 16, 0, 5, step) == hats.steps[step].velocity);
    }

    // A lane with no hits stays silent even under a rule that fills an empty row (105).
    const DrumLaneState& empty = pattern.lanes[static_cast<int>(LaneId::clave)];
    for (std::int64_t pass = 0; pass < 8; ++pass) {
        for (int step = 0; step < 16; ++step) {
            assert(caVelocity(empty, 16, 9, pass, step) == 0);
        }
    }

    // Against an independent reference automaton: every rule, several generations, lengths that are
    // not powers of two. Hits that survive keep their velocity; new ones take the lane's average.
    for (const int length : {8, 12, 16, 31, 32, 100, 128}) {
        DrumLaneState lane;
        int sum = 0;
        int hits = 0;
        for (int i = 0; i < length; ++i) {
            if ((i * 7 + length) % 5 == 0 || i == 0) {
                lane.steps[i].velocity = static_cast<std::uint8_t>(50 + (i * 13) % 70);
                sum += lane.steps[i].velocity;
                ++hits;
            }
        }
        for (int ruleIndex = 1; ruleIndex < kCaRuleCount; ++ruleIndex) {
            for (const int generation : {1, 2, 3, 7, 20}) {
                std::vector<int> row(static_cast<std::size_t>(length));
                for (int i = 0; i < length; ++i) row[static_cast<std::size_t>(i)] = lane.steps[i].velocity > 0 ? 1 : 0;
                for (int g = 0; g < generation; ++g) {
                    std::vector<int> next(row.size());
                    for (int i = 0; i < length; ++i) {
                        const int idx = (row[static_cast<std::size_t>((i + length - 1) % length)] << 2) |
                                        (row[static_cast<std::size_t>(i)] << 1) | row[static_cast<std::size_t>((i + 1) % length)];
                        next[static_cast<std::size_t>(i)] = (kCaRules[static_cast<std::size_t>(ruleIndex)] >> idx) & 1;
                    }
                    row = next;
                }
                for (int i = 0; i < length; ++i) {
                    const std::uint8_t got = caVelocity(lane, length, ruleIndex, generation, i);
                    if (row[static_cast<std::size_t>(i)] == 0) {
                        assert(got == 0);
                    } else if (lane.steps[i].velocity > 0) {
                        assert(got == lane.steps[i].velocity);
                    } else {
                        assert(got == sum / hits);
                    }
                }
            }
        }
    }

    // Passes of negative steps floor, and the pass number is the loop number.
    assert(caPassForStep(0, 16) == 0);
    assert(caPassForStep(15, 16) == 0);
    assert(caPassForStep(16, 16) == 1);
    assert(caPassForStep(-1, 16) == -1);
    assert(caPassForStep(-16, 16) == -1);
    assert(caPassForStep(-17, 16) == -2);
}

void testAutomatonTargets() {
    assert(caTargetsLane(0, static_cast<int>(LaneId::closedHat)));
    assert(caTargetsLane(0, static_cast<int>(LaneId::openHat)));
    assert(!caTargetsLane(0, static_cast<int>(LaneId::kick)));
    assert(!caTargetsLane(0, static_cast<int>(LaneId::snare)));
    assert(caTargetsLane(1, static_cast<int>(LaneId::cowbell)));
    assert(caTargetsLane(1, static_cast<int>(LaneId::clave)));
    assert(!caTargetsLane(1, static_cast<int>(LaneId::closedHat)));
    assert(caTargetsLane(2, static_cast<int>(LaneId::lowTom)));
    assert(caTargetsLane(3, static_cast<int>(LaneId::closedHat)) && caTargetsLane(3, static_cast<int>(LaneId::highTom)) &&
           caTargetsLane(3, static_cast<int>(LaneId::bash)));
    assert(!caTargetsLane(3, static_cast<int>(LaneId::kick)) && !caTargetsLane(3, static_cast<int>(LaneId::snare)) &&
           !caTargetsLane(3, static_cast<int>(LaneId::crash)));
    for (int lane = 0; lane < kLaneCount; ++lane) {
        assert(caTargetsLane(4, lane));
    }
}

void testAutomatonInTheEngine() {
    const std::set<int> original = {0, 4, 8, 12};

    // Off: every pass plays the pattern.
    assert(hatStepsOnPass(0, 0, 0.0) == original);
    assert(hatStepsOnPass(0, 0, 1.0) == original);

    // Rule 90 on hats: pass 0 is the pattern, pass 1 the odd steps, pass 2 silent.
    assert(hatStepsOnPass(2, 0, 0.0) == original);
    assert((hatStepsOnPass(2, 0, 1.0) == std::set<int>{1, 3, 5, 7, 9, 11, 13, 15}));
    assert(hatStepsOnPass(2, 0, 2.0).empty());

    // Playing straight into pass 1 from a cold start gives the same result as a restart there:
    // the pass comes from the position, not from how long playback has run.
    assert(hatStepsOnPass(2, 0, 1.0) == hatStepsOnPass(2, 0, 1.0));
    assert(hatStepsOnPass(2, 0, 65.0) == hatStepsOnPass(2, 0, 1.0));

    // Targeting percussion leaves the hats alone; the kick is never touched by a hats target.
    assert(hatStepsOnPass(2, 1, 1.0) == original);
    Controls controls;
    controls.channel = 10;
    controls.caRule = 2;
    controls.caTarget = 0;
    EngineState state;
    state.controls = clampControls(controls);
    state.previousControls = state.controls;
    state.pattern = makeAutomatonPattern();
    state.patternValid = true;
    const auto result = processBlock(state, controls, transportAtBar(1.0), 95000, 48000.0);
    std::set<int> kickSteps;
    for (int i = 0; i < result.eventCount; ++i) {
        const ScheduledMidiEvent& e = result.events[i];
        if (e.type == MidiEventType::noteOn && e.data1 == 36) kickSteps.insert(static_cast<int>((e.frame + 3000) / 6000));
    }
    assert((kickSteps == std::set<int>{0, 8}));

    // The layer does not touch the stored pattern.
    assert(state.pattern.lanes[static_cast<int>(LaneId::closedHat)].steps[4].velocity == 90);
    assert(state.pattern.lanes[static_cast<int>(LaneId::closedHat)].steps[1].velocity == 0);
}

void testAutomatonEveryNLoops() {
    const PatternState pattern = makeAutomatonPattern();
    const DrumLaneState& hats = pattern.lanes[static_cast<int>(LaneId::closedHat)];

    // Every 3 loops share one generation: passes 0-2 are the pattern, 3-5 generation 1, 6-8 generation 2.
    for (int step = 0; step < 16; ++step) {
        for (int pass = 0; pass < 3; ++pass) {
            assert(caVelocity(hats, 16, 2, pass, step, 3) == hats.steps[step].velocity);
            assert(caVelocity(hats, 16, 2, pass + 3, step, 3) == caVelocity(hats, 16, 2, 1, step, 1));
            assert(caVelocity(hats, 16, 2, pass + 6, step, 3) == 0);
        }
        // Every 1 (the default) and out-of-range values behave as before / clamp.
        assert(caVelocity(hats, 16, 2, 1, step) == caVelocity(hats, 16, 2, 1, step, 1));
        assert(caVelocity(hats, 16, 2, 1, step, 0) == caVelocity(hats, 16, 2, 1, step, 1));
        assert(caVelocity(hats, 16, 2, 8, step, 99) == caVelocity(hats, 16, 2, 1, step, 1));
    }

    Controls controls;
    controls.caRule = 2;
    controls.caEvery = 5;
    const auto restored = deserializeControls(serializeControls(controls));
    assert(restored.has_value() && restored->caEvery == 5);
    assert(serializeControls(Controls {}).find("caEvery") == std::string::npos);
    Controls wild;
    wild.caEvery = 99;
    assert(clampControls(wild).caEvery == 8);
    wild.caEvery = -3;
    assert(clampControls(wild).caEvery == 1);
}

void testAutomatonControlsStateAndClamp() {
    Controls controls;
    controls.caRule = 3;
    controls.caTarget = 4;
    const auto restored = deserializeControls(serializeControls(controls));
    assert(restored.has_value());
    assert(restored->caRule == 3 && restored->caTarget == 4);

    // Unused, it is not written at all: a project that never touches it saves exactly as before.
    assert(serializeControls(Controls {}).find("caRule") == std::string::npos);
    const auto legacy = deserializeControls(serializeControls(Controls {}));
    assert(legacy.has_value() && legacy->caRule == 0 && legacy->caTarget == 0);

    Controls wild;
    wild.caRule = 99;
    wild.caTarget = -4;
    const Controls clamped = clampControls(wild);
    assert(clamped.caRule == kCaRuleCount - 1);
    assert(clamped.caTarget == 0);
}

void testConductorSceneMapIsOptInAndAudible() {
    static_assert(!conductor_scene::kDefaultEnabled, "Conductor scene must stay off by default");

    // Independent copy of the protocol values and this plugin's response table.
    struct Expected {
        int cc;
        bool apply;
        float fill;
    };
    constexpr Expected kExpected[] = {
        {1, false, 0.3f},    // Null: no override
        {0, true, 0.10f},    // Intro
        {16, true, 0.30f},   // Theme
        {32, true, 0.65f},   // Develop
        {64, true, 1.0f},    // Break
        {96, true, 0.50f},   // Reprise
        {127, true, 0.20f},  // Coda
    };
    for (const Expected& expected : kExpected) {
        const auto response = conductor_scene::forSceneCc(expected.cc);
        assert(response.apply == expected.apply);
        assert(std::fabs(response.fill - expected.fill) < 0.0001f);
    }

    Controls controls;
    controls.seed = 2718u;
    controls.genre = GenreId::electro;
    controls.bars = 4;
    controls.resolution = ResolutionId::sixteenth;
    controls.density = 0.65f;
    controls.variation = 0.45f;
    controls.metalAmt = 0.8f;
    controls.auxAmt = 0.8f;
    controls.tomAmt = 0.8f;

    const auto nullResponse = conductor_scene::forSceneCc(1);
    Controls untouched = controls;
    untouched.fill = 0.42f;
    if (nullResponse.apply) {
        untouched.fill = nullResponse.fill;
    }
    assert(std::fabs(untouched.fill - 0.42f) < 0.0001f);

    const auto intro = conductor_scene::forSceneCc(0);
    const auto breakScene = conductor_scene::forSceneCc(64);
    assert(intro.apply);
    assert(breakScene.apply);

    Controls introControls = controls;
    introControls.fill = intro.fill;
    Controls breakControls = controls;
    breakControls.fill = breakScene.fill;
    assert(structuralControlsChanged(introControls, breakControls));

    PatternState introPattern;
    PatternState breakPattern;
    regeneratePattern(introPattern, introControls, ::downspout::Meter {}, false);
    regeneratePattern(breakPattern, breakControls, ::downspout::Meter {}, false);
    assert(patternsDiffer(introPattern, breakPattern));
}

void testMixControlsChangeEmittedMidiNotes() {
    struct Case {
        const char* name;
        void (*set)(Controls&, float);
        float low;
        float high;
    };

    const Case cases[] = {
        {"Density", [](Controls& c, float v) { c.density = v; }, 0.05f, 0.95f},
        {"Variation", [](Controls& c, float v) { c.variation = v; }, 0.0f, 1.0f},
        {"Fill", [](Controls& c, float v) { c.fill = v; }, 0.0f, 1.0f},
        {"Seed", [](Controls& c, float v) { c.seed = static_cast<std::uint32_t>(std::lround(v)); }, 1.0f, 2.0f},
        {"Kick", [](Controls& c, float v) { c.kickAmt = v; }, 0.05f, 1.0f},
        {"Backbeat", [](Controls& c, float v) { c.backbeatAmt = v; }, 0.0f, 1.0f},
        {"Hat", [](Controls& c, float v) { c.hatAmt = v; }, 0.0f, 1.0f},
        {"Percussion", [](Controls& c, float v) { c.auxAmt = v; }, 0.0f, 1.0f},
        {"Fill Tom", [](Controls& c, float v) { c.tomAmt = v; }, 0.0f, 1.0f},
        {"Crash/Bash", [](Controls& c, float v) { c.metalAmt = v; }, 0.0f, 1.0f},
    };

    for (const Case& test : cases) {
        Controls low = clampControls(Controls {});
        Controls high = low;
        test.set(low, test.low);
        test.set(high, test.high);

        const NoteEvents lowNotes = renderNoteOns(low);
        const NoteEvents highNotes = renderNoteOns(high);
        assert(!lowNotes.empty() && "Mix control rendered no notes");
        assert(lowNotes != highNotes && "Mix control did not change emitted MIDI notes");
    }
}

void testVaryChangesEmittedNotesAcrossLoops() {
    Controls still = clampControls(Controls {});
    still.bars = 2;
    still.vary = 0.0f;
    Controls varying = still;
    varying.vary = 1.0f;

    // Vary only acts at the loop boundary, so compare the second loop.
    const NoteEvents unchanged = renderNoteOns(still, 2, 1);
    const NoteEvents mutated = renderNoteOns(varying, 2, 1);
    assert(!unchanged.empty() && !mutated.empty());
    assert(unchanged != mutated && "Vary did not change emitted MIDI notes at the loop boundary");
}

// ---- Engine timing, re-fit and amount behaviour --------------------------------------------------------------

// Plays `beats` of continuous transport and returns (absolute frame, note) of every note-on.
std::vector<std::pair<long, int>> playContinuous(EngineState& state, const Controls& controls, double bpm, double sampleRate,
                                                 std::uint32_t block, double beats) {
    std::vector<std::pair<long, int>> ons;
    const double framesPerBeat = sampleRate * 60.0 / bpm;
    const long total = static_cast<long>(beats * framesPerBeat);
    for (long frames = 0; frames < total; frames += block) {
        const double beat = static_cast<double>(frames) / framesPerBeat;
        TransportSnapshot t = makePlayingTransport(0.0);
        t.bpm = bpm;
        t.bar = std::floor(beat / 4.0);
        t.barBeat = beat - t.bar * 4.0;
        const auto r = processBlock(state, controls, t, block, sampleRate);
        for (int i = 0; i < r.eventCount; ++i)
            if (r.events[i].type == MidiEventType::noteOn) ons.emplace_back(frames + static_cast<long>(r.events[i].frame), r.events[i].data1);
    }
    return ons;
}

// A step on a block edge plays once, at every tempo, rate and block size (174 bpm doubled some before).
void testBlockEdgeStepsPlayOnce() {
    for (const double bpm : {120.0, 141.7, 174.0})
        for (const double sr : {44100.0, 48000.0, 96000.0})
            for (const std::uint32_t block : {64u, 100u, 256u}) {
                Controls controls;
                EngineState state;
                activate(state, controls);
                const int hits = countAllHits(state.pattern);
                const double loopBeats = state.pattern.bars * 4.0;
                const auto ons = playContinuous(state, controls, bpm, sr, block, 2.0 * loopBeats - 0.125);
                assert(static_cast<int>(ons.size()) == 2 * hits);
                const double halfStep = sr * 60.0 / bpm / 8.0;
                for (std::size_t i = 0; i < ons.size(); ++i)
                    for (std::size_t j = i + 1; j < ons.size() && ons[j].first - ons[i].first < halfStep; ++j)
                        assert(ons[j].second != ons[i].second);
            }
}

// A forward seek onto a step plays that step (it used to be skipped, as playback continued from the old place).
void testForwardSeekPlaysTheStepItLandsOn() {
    Controls controls;
    EngineState state;
    state.controls = clampControls(controls);
    state.previousControls = state.controls;
    state.pattern = makeSingleHitPattern(4, 36, 100);
    state.patternValid = true;
    (void)processBlock(state, controls, makePlayingTransport(0.0), 256, 48000.0);
    const auto seek = processBlock(state, controls, makePlayingTransport(1.0), 256, 48000.0);   // step 4 exactly
    assert(seek.eventCount >= 1 && seek.events[0].type == MidiEventType::noteOn && seek.events[0].frame == 0 &&
           seek.events[0].data1 == 36);
}

// Moving a control and moving it back gives the same beat; the MIDI channel never touches the pattern.
void testControlMovesRefitTheBeat() {
    float Controls::* const fields[] = {&Controls::density, &Controls::variation, &Controls::fill, &Controls::kickAmt,
                                        &Controls::backbeatAmt, &Controls::hatAmt, &Controls::auxAmt, &Controls::tomAmt,
                                        &Controls::metalAmt};
    for (const GenreId genre : {GenreId::rock, GenreId::disco, GenreId::jazz, GenreId::samba}) {
        for (float Controls::* field : fields) {
            Controls controls;
            controls.genre = genre;
            controls.seed = 4242u;
            EngineState state;
            activate(state, controls);
            const PatternState original = state.pattern;
            Controls moved = controls;
            moved.*field = std::min(1.0f, controls.*field + 0.2f);
            (void)processBlock(state, moved, makePlayingTransport(0.0), 256, 48000.0);
            (void)processBlock(state, controls, makePlayingTransport(0.01), 256, 48000.0);
            assert(!patternsDiffer(state.pattern, original));
            assert(state.pattern.generationSerial == original.generationSerial);
        }
        Controls controls;
        controls.genre = genre;
        EngineState state;
        activate(state, controls);
        const PatternState original = state.pattern;
        Controls rerouted = controls;
        rerouted.channel = 3;
        (void)processBlock(state, rerouted, makePlayingTransport(0.0), 256, 48000.0);
        assert(!patternsDiffer(state.pattern, original));
    }
}

// Each mix amount changes only its own lanes (each lane draws from its own random stream).
void testMixAmountsOnlyTouchTheirLanes() {
    struct Case {
        float Controls::* field;
        std::vector<LaneId> lanes;
    };
    const Case cases[] = {{&Controls::kickAmt, {LaneId::kick}},
                          {&Controls::hatAmt, {LaneId::closedHat, LaneId::openHat}},
                          {&Controls::backbeatAmt, {LaneId::snare, LaneId::clap}}};
    for (const GenreId genre : {GenreId::rock, GenreId::disco, GenreId::electro, GenreId::breakbeat}) {
        for (const Case& c : cases) {
            for (std::uint32_t seed = 1; seed <= 10; ++seed) {
                Controls base;
                base.genre = genre;
                base.seed = seed;
                Controls moved = base;
                moved.*(c.field) = base.*(c.field) * 0.6f;
                PatternState a, b;
                regeneratePattern(a, base, ::downspout::Meter {}, false);
                regeneratePattern(b, moved, ::downspout::Meter {}, false);
                for (int lane = 0; lane < kLaneCount; ++lane) {
                    if (std::find(c.lanes.begin(), c.lanes.end(), static_cast<LaneId>(lane)) != c.lanes.end()) continue;
                    for (int step = 0; step < a.totalSteps; ++step)
                        assert(a.lanes[lane].steps[step].velocity == b.lanes[lane].steps[step].velocity);
                }
            }
        }
    }
}

// Below their defaults the amounts thin a lane by metrical weight down to silence at 0; Density 0 leaves a
// sparser skeleton that keeps the downbeat; written figures (Diddley, the clave genres) are left alone.
void testAmountsThinDownToSilence() {
    const auto hitsWith = [](float Controls::* field, float value, LaneId lane) {
        int hits = 0;
        for (int g = 0; g < static_cast<int>(GenreId::count); ++g) {
            if (static_cast<GenreId>(g) == GenreId::fugue || static_cast<GenreId>(g) == GenreId::rumba ||
                static_cast<GenreId>(g) == GenreId::samba || static_cast<GenreId>(g) == GenreId::townshipJive)
                continue;
            for (std::uint32_t seed = 1; seed <= 5; ++seed) {
                Controls c;
                c.genre = static_cast<GenreId>(g);
                c.seed = seed;
                c.*field = value;
                PatternState p;
                regeneratePattern(p, c, ::downspout::Meter {}, false);
                hits += countHits(p, lane);
            }
        }
        return hits;
    };
    const Controls d;
    struct Case {
        float Controls::* field;
        LaneId lane;
    };
    for (const Case& c : {Case {&Controls::kickAmt, LaneId::kick}, Case {&Controls::hatAmt, LaneId::closedHat},
                          Case {&Controls::backbeatAmt, LaneId::snare}}) {
        const float def = d.*(c.field);
        const int full = hitsWith(c.field, def, c.lane);
        const int half = hitsWith(c.field, def * 0.5f, c.lane);
        const int none = hitsWith(c.field, 0.0f, c.lane);
        assert(full > half && half > none && none == 0);
    }
    // Density: monotonic below the default, and every bar still starts with a kick at 0.
    int previous = 1 << 30;
    for (const float density : {d.density, 0.4f, 0.2f, 0.0f}) {
        int total = 0;
        for (std::uint32_t seed = 1; seed <= 10; ++seed) {
            Controls c;
            c.seed = seed;
            c.density = density;
            PatternState p;
            regeneratePattern(p, c, ::downspout::Meter {}, false);
            total += countAllHits(p);
            if (density == 0.0f)
                for (int bar = 0; bar < p.bars; ++bar) assert(hasHit(p, LaneId::kick, bar * p.stepsPerBar));
        }
        assert(total < previous);
        previous = total;
    }
    // A written clave figure survives a zero amount.
    Controls rumba;
    rumba.genre = GenreId::rumba;
    rumba.auxAmt = 0.0f;
    rumba.density = 0.0f;
    PatternState p;
    regeneratePattern(p, rumba, ::downspout::Meter {}, false);
    assert(countHits(p, LaneId::clave) >= 5);
}

// Mutate re-rolls one bar and keeps the rest; New redraws.
void testMutateRerollsOneBar() {
    for (std::uint32_t seed = 1; seed <= 8; ++seed) {
        Controls controls;
        controls.bars = 4;
        controls.seed = seed;
        EngineState state;
        activate(state, controls);
        const PatternState before = state.pattern;
        Controls press = controls;
        press.actionMutate = 1;
        (void)processBlock(state, press, makePlayingTransport(0.0), 256, 48000.0);
        int changedBars = 0;
        for (int bar = 0; bar < before.bars; ++bar) {
            bool changed = false;
            for (int lane = 0; lane < kLaneCount; ++lane)
                for (int s = bar * before.stepsPerBar; s < (bar + 1) * before.stepsPerBar; ++s)
                    changed = changed || !equalStep(before.lanes[lane].steps[s], state.pattern.lanes[lane].steps[s]);
            changedBars += changed ? 1 : 0;
        }
        assert(changedBars <= 1);
        assert(state.pattern.generationSerial != before.generationSerial);
    }
}

// The panel's grid survives the trip through 24-bit parameter values and the host's normalised double.
void testGridRoundTrip() {
    for (const GenreId genre : {GenreId::rock, GenreId::amen, GenreId::samba}) {
        Controls c;
        c.genre = genre;
        c.bars = 4;
        c.resolution = ResolutionId::sixteenthTriplet;
        PatternState p;
        regeneratePattern(p, c, ::downspout::Meter {}, false);
        const grid::Values values = grid::encodePattern(p);
        grid::Bits bits {};
        for (int i = 0; i < grid::kValueCount; ++i) {
            const double normalised = static_cast<double>(values[static_cast<std::size_t>(i)]) / grid::kMaxPackedValue;
            grid::decodeValue(bits, i, static_cast<float>(normalised * grid::kMaxPackedValue));
        }
        for (int lane = 0; lane < kLaneCount; ++lane)
            for (int step = 0; step < kMaxPatternSteps; ++step)
                assert(bits[static_cast<std::size_t>(grid::bitIndex(lane, step))] ==
                       (step < p.totalSteps && p.lanes[lane].steps[step].velocity > 0));
        const grid::Layout layout = grid::decodeLayout(grid::encodeLayout(grid::layoutOf(p)));
        assert(layout.totalSteps == p.totalSteps && layout.stepsPerBeat == p.stepsPerBeat && layout.stepsPerBar == p.stepsPerBar);
    }
    static_assert(grid::kValueCount * grid::kBitsPerValue >= grid::kBitCount, "grid values must cover every lane step");
}

// Randomise draws a new groove from usable ranges and leaves the session settings alone.
void testRandomiseKeepsSessionSettings() {
    Controls current;
    current.styleMode = StyleModeId::waltz;
    current.bars = 3;
    current.resolution = ResolutionId::eighth;
    current.channel = 4;
    current.kitMap = KitMapId::gm;
    current.vary = 0.4f;
    current.caRule = 2;
    std::set<int> genres;
    for (std::uint32_t entropy = 1; entropy <= 200; ++entropy) {
        const Controls r = randomiseControls(current, entropy);
        assert(r.styleMode == current.styleMode && r.bars == current.bars && r.resolution == current.resolution &&
               r.channel == current.channel && r.kitMap == current.kitMap && r.vary == current.vary && r.caRule == current.caRule);
        assert(r.seed >= 1u && r.seed <= 65535u && r.seed != current.seed);
        for (const float v : {r.density, r.variation, r.fill, r.kickAmt, r.backbeatAmt, r.hatAmt, r.auxAmt, r.tomAmt, r.metalAmt})
            assert(v >= 0.0f && v <= 1.0f);
        assert(r.kickAmt >= 0.6f && r.hatAmt >= 0.55f);
        genres.insert(static_cast<int>(r.genre));
        const Controls again = randomiseControls(current, entropy);
        assert(again.seed == r.seed && again.genre == r.genre && again.density == r.density);
        PatternState p;
        regeneratePattern(p, r, ::downspout::Meter {}, false);
        assert(countHits(p, LaneId::kick) > 0);
    }
    assert(static_cast<int>(genres.size()) == static_cast<int>(GenreId::count));
}

// Voice links answer the snare with a clap, fill kick gaps with a few claves (as many as Percussion asks) and
// keep the hats apart; toggling them re-fits the beat, and Mutate keeps them.
void testVoiceLinks() {
    Controls off;
    off.seed = 77u;
    off.bars = 2;
    Controls on = off;
    on.voiceLinksEnabled = true;
    PatternState a, b;
    regeneratePattern(a, off, ::downspout::Meter {}, false);
    regeneratePattern(b, on, ::downspout::Meter {}, false);
    assert(patternsDiffer(a, b));
    for (int step = 0; step + 2 < b.totalSteps; ++step)
        if (hasHit(b, LaneId::snare, step)) assert(hasHit(b, LaneId::clap, step + 2));
    const int claveFills = countHits(b, LaneId::clave) - countHits(a, LaneId::clave);
    assert(claveFills > 0 && claveFills <= b.totalSteps / 4);
    Controls noPerc = on;
    noPerc.auxAmt = 0.0f;
    PatternState c;
    regeneratePattern(c, noPerc, ::downspout::Meter {}, false);
    assert(countHits(c, LaneId::clave) == 0);

    EngineState state;
    activate(state, off);
    const PatternState before = state.pattern;
    (void)processBlock(state, on, makePlayingTransport(0.0), 256, 48000.0);
    assert(patternsDiffer(state.pattern, before) && state.pattern.generationSerial == before.generationSerial);
    (void)processBlock(state, off, makePlayingTransport(0.01), 256, 48000.0);
    assert(!patternsDiffer(state.pattern, before));

    PatternState mutated = b;
    refreshBar(mutated, on, ::downspout::Meter {}, 0);
    for (int step = 0; step + 2 < mutated.stepsPerBar; ++step)
        if (hasHit(mutated, LaneId::snare, step)) assert(hasHit(mutated, LaneId::clap, step + 2));
}

void testActionCountersRetriggerNotesAndFill() {
    Controls base = clampControls(Controls {});
    base.bars = 2;
    const NoteEvents baseline = renderNoteOns(base);
    assert(!baseline.empty());

    // The UI writes an incremented counter (New/Mutate/Fill are no longer
    // trigger parameters, which VST3 hosts suppress). Every request must be
    // observable in the emitted MIDI.
    for (int action = 0; action < 3; ++action) {
        const NoteEvents triggered = renderNoteOns(base, 1, 0, action);
        assert(!triggered.empty());
        assert(triggered != baseline && "action counter did not change emitted MIDI notes");
    }

    Controls wild = base;
    wild.actionNew = 2000000;
    assert(clampControls(wild).actionNew == 1048576);
}

void testGridEditEncoding() {
    for (int lane = 0; lane < kLaneCount; ++lane) {
        for (const int start : {0, 1, 63, kMaxPatternSteps - 1}) {
            for (const int length : {1, 2, kMaxPatternSteps}) {
                for (const bool on : {false, true}) {
                    int value = 0;
                    for (int press = 0; press < 10; ++press) {
                        const int next = edit::encode({lane, start, length, on}, value);
                        assert(next != value && "a repeated edit must still change the parameter");
                        value = next;
                        assert(value > 0 && value <= edit::kMaxValue);
                        // The trip through the host: a float, normalised to a double and back.
                        const double normalised = static_cast<double>(static_cast<float>(value)) / edit::kMaxValue;
                        const int back = static_cast<int>(std::lround(static_cast<float>(normalised * edit::kMaxValue)));
                        edit::Span span;
                        assert(back == value && edit::decode(back, span));
                        assert(span.lane == lane && span.start == start && span.length == length && span.on == on);
                    }
                }
            }
        }
    }
    edit::Span span;
    assert(!edit::decode(0, span));
    assert(!edit::decode(-1, span));
    assert(!edit::decode(edit::kMaxValue + 1, span));
    assert(!edit::decode(edit::encode({kLaneCount, 0, 1, true}, 0), span));
}

// Applies one edit the way the wrapper does: a changed slot value, then a block.
void sendGridEdit(EngineState& state, Controls& controls, const std::size_t slot, const edit::Span& span) {
    controls.gridEdits[slot] = edit::encode(span, controls.gridEdits[slot]);
    (void)processBlock(state, controls, TransportSnapshot {}, 64, 48000.0);
}

int notesOnStep(EngineState state, const Controls& controls, const int step, const int note) {
    const auto result = processBlock(state, controls, makePlayingTransport(step / 4.0), 64, 48000.0);
    int count = 0;
    for (int i = 0; i < result.eventCount; ++i)
        count += result.events[i].type == MidiEventType::noteOn && result.events[i].data1 == note ? 1 : 0;
    return count;
}

void testGridEditIsHeardAndSilenced() {
    Controls controls = clampControls(Controls {});
    EngineState state;
    activate(state, controls);
    const PatternState original = state.pattern;

    for (int lane = 0; lane < kLaneCount; ++lane) {
        for (const int step : {0, 5, 15}) {
            const int note = state.pattern.lanes[lane].midiNote;
            const bool was = original.lanes[lane].steps[step].velocity > 0;
            assert(notesOnStep(state, controls, step, note) == (was ? 1 : 0));
            sendGridEdit(state, controls, 0, {lane, step, 1, !was});
            assert(notesOnStep(state, controls, step, note) == (was ? 0 : 1));
            sendGridEdit(state, controls, 0, {lane, step, 1, was});
            assert(notesOnStep(state, controls, step, note) == (was ? 1 : 0));
        }
    }
    // Every other cell is as it was.
    for (int lane = 0; lane < kLaneCount; ++lane)
        for (int step = 0; step < original.totalSteps; ++step)
            if (step != 0 && step != 5 && step != 15)
                assert(equalStep(state.pattern.lanes[lane].steps[step], original.lanes[lane].steps[step]));

    // A run past the end stops at the last step.
    sendGridEdit(state, controls, 0, {0, state.pattern.totalSteps - 2, kMaxPatternSteps, true});
    assert(hasHit(state.pattern, LaneId::kick, state.pattern.totalSteps - 1));
    assert(state.pattern.lanes[0].steps[state.pattern.totalSteps].velocity == 0);
}

void testGridEditsInOneBlock() {
    Controls controls = clampControls(Controls {});
    EngineState state;
    activate(state, controls);
    // One edit per slot, all before the next block; made while inactive, so activate() must not swallow them.
    for (int slot = 0; slot < kGridEditSlots; ++slot)
        controls.gridEdits[static_cast<std::size_t>(slot)] = edit::encode({static_cast<int>(LaneId::cowbell), slot * 2, 2, true}, 0);
    activate(state, controls);
    (void)processBlock(state, controls, TransportSnapshot {}, 64, 48000.0);
    for (int step = 0; step < 2 * kGridEditSlots; ++step)
        assert(hasHit(state.pattern, LaneId::cowbell, step));
}

void testGridEditsSurviveRefits() {
    Controls controls = clampControls(Controls {});
    EngineState state;
    activate(state, controls);
    const int kick = static_cast<int>(LaneId::kick);
    const int cowbell = static_cast<int>(LaneId::cowbell);
    const int secondBar = state.pattern.stepsPerBar;
    assert(hasHit(state.pattern, LaneId::kick, 0));
    sendGridEdit(state, controls, 0, {kick, 0, 1, false});
    sendGridEdit(state, controls, 1, {cowbell, 3, 1, true});
    sendGridEdit(state, controls, 2, {cowbell, secondBar + 3, 1, true});
    const PatternState edited = state.pattern;
    const auto editsHold = [&] {
        return !hasHit(state.pattern, LaneId::kick, 0) && hasHit(state.pattern, LaneId::cowbell, 3) &&
            hasHit(state.pattern, LaneId::cowbell, secondBar + 3);
    };
    const auto block = [&] { (void)processBlock(state, controls, TransportSnapshot {}, 64, 48000.0); };
    assert(editsHold());

    // Moving a mix control and back keeps the edits, and gives the same beat.
    controls.auxAmt = 0.0f;
    controls.hatAmt = 0.2f;
    block();
    assert(editsHold());
    assert(patternsDiffer(state.pattern, edited));
    controls.auxAmt = Controls {}.auxAmt;
    controls.hatAmt = Controls {}.hatAmt;
    block();
    assert(!patternsDiffer(state.pattern, edited));

    // Mutate redraws one bar; the edits in the other stay, even where the amounts would thin them.
    PatternState before = state.pattern;
    refreshBar(state.pattern, controls, state.pattern.meter, 1);
    assert(!hasHit(state.pattern, LaneId::kick, 0) && hasHit(state.pattern, LaneId::cowbell, 3));
    state.pattern = before;

    // They are saved with the pattern.
    const auto restored = deserializePatternState(serializePatternState(state.pattern));
    assert(restored.has_value());
    state.pattern = *restored;
    controls.density = 0.4f;
    block();
    assert(editsHold());

    // A new beat drops them: no cell is marked as edited after New, or a genre, seed or step-grid change.
    const EngineState keep = state;
    const auto editedCells = [&] {
        int count = 0;
        for (const auto& lane : state.pattern.lanes)
            for (const auto& cell : lane.steps)
                count += (cell.flags & kStepFlagEdited) != 0 ? 1 : 0;
        return count;
    };
    assert(editedCells() == 3);
    const Controls base = controls;
    for (int change = 0; change < 4; ++change) {
        state = keep;
        controls = base;
        switch (change) {
        case 0: ++controls.actionNew; break;
        case 1: controls.genre = GenreId::electro; break;
        case 2: ++controls.seed; break;
        default: controls.resolution = ResolutionId::eighth; break;
        }
        block();
        assert(editedCells() == 0);
    }
}

void testGridEditsAreNotReplayed() {
    Controls controls = clampControls(Controls {});
    EngineState state;
    activate(state, controls);
    sendGridEdit(state, controls, 0, {static_cast<int>(LaneId::clave), 7, 1, true});
    ++controls.actionNew;
    (void)processBlock(state, controls, TransportSnapshot {}, 64, 48000.0);
    sendGridEdit(state, controls, 1, {static_cast<int>(LaneId::clave), 7, 1, false});

    // Reopening a project: the saved slots are already applied, in whichever order the host starts things.
    const auto saved = deserializeControls(serializeControls(controls));
    assert(saved.has_value() && saved->gridEdits == controls.gridEdits);
    EngineState reopened;
    reopened.controls = *saved;
    reopened.previousControls = *saved;
    reopened.pattern = state.pattern;
    reopened.patternValid = true;
    activate(reopened, *saved);
    (void)processBlock(reopened, *saved, TransportSnapshot {}, 64, 48000.0);
    assert(!patternsDiffer(reopened.pattern, state.pattern));
    assert(!hasHit(reopened.pattern, LaneId::clave, 7));

    // Projects saved before grid editing have no such line.
    assert(serializeControls(Controls {}).find("gridEdits") == std::string::npos);
    assert(deserializeControls(serializeControls(Controls {}))->gridEdits == Controls {}.gridEdits);
    assert(!deserializeControls("gridEdits=1,2").has_value());
}

}  // namespace

int main() {
    testAutomatonPureFunction();
    testAutomatonTargets();
    testAutomatonInTheEngine();
    testAutomatonControlsStateAndClamp();
    testAutomatonEveryNLoops();
    testDeterministicGeneration();
    testFillRefreshKeepsEarlierBars();
    testCompoundMeterShape();
    testCompoundMeterBackbeatLandsOnSecondPulse();
    testTripleMeterBackbeatLandsOnSecondBeat();
    testRockGenrePinsHardBackbeat();
    testQuarterResolutionUsesOneStepPerBeat();
    testLowestDensityIsSparse();
    testConductorSceneMapIsOptInAndAudible();
    testMixControlsChangeEmittedMidiNotes();
    testVaryChangesEmittedNotesAcrossLoops();
    testActionCountersRetriggerNotesAndFill();
    testExplicitStyleModesChangePatternShape();
    testDiddleyStylePinsShaveAndHaircutPattern();
    testAmenGenrePinsBreakSignature();
    testHipHopGenrePinsSparseBackbeat();
    testJazzGenrePinsSwingRideShape();
    testFugueGenrePinsSparsePulse();
    testLatinGenresPinClaveFigures();
    testClaveGenresSurviveEighthResolution();
    testRefreshBarKeepsClaveFigure();
    testNewGenreTemplatesCarryTheClave();
    testBundledTemplatesAreComplete();
    testCrashCymbalsStaySparseByDefault();
    testRefreshBarKeepsOtherBars();
    testRefreshFillBarTargetsChosenBar();
    testTransportHelpers();
    testVariationBehavior();
    testStateSanitization();
    testSerializationRoundTrip();
    testEngineCarriesPendingNoteOffsAcrossBlocks();
    testEngineStopClearsPendingNoteOffs();
    testEngineRestartReplaysCurrentStep();
    testEngineSchedulesBoundaryHitsWithinBlock();
    testEngineFillTriggerTargetsCurrentBar();
    testEngineFillTriggerUsesLastPulseInCompoundMeter();
    testBlockEdgeStepsPlayOnce();
    testForwardSeekPlaysTheStepItLandsOn();
    testControlMovesRefitTheBeat();
    testMixAmountsOnlyTouchTheirLanes();
    testAmountsThinDownToSilence();
    testMutateRerollsOneBar();
    testGridRoundTrip();
    testRandomiseKeepsSessionSettings();
    testVoiceLinks();
    testGridEditEncoding();
    testGridEditIsHeardAndSilenced();
    testGridEditsInOneBlock();
    testGridEditsSurviveRefits();
    testGridEditsAreNotReplayed();

    // Template library
    {
        const std::string patternDir = patternLibraryDir();

        TemplateLibrary lib;
        lib.scan(patternDir);
        assert(lib.count() > 0 && "template library found no patterns");

        const PatternTemplate* maqsum = lib.findByName("Maqsum");
        assert(maqsum != nullptr && "Maqsum template not found");
        assert(maqsum->timeSig == "4/4" && "Maqsum time sig wrong");
        assert(maqsum->pattern.totalSteps == 16 && "Maqsum totalSteps wrong");
        assert(maqsum->pattern.bars == 1 && "Maqsum bars wrong");

        // Kick should have a hit at step 0
        assert(maqsum->pattern.lanes[static_cast<int>(LaneId::kick)].steps[0].velocity > 0
               && "Maqsum kick step 0 missing");
        // Hat should have a hit at step 2 (first Tek)
        assert(maqsum->pattern.lanes[static_cast<int>(LaneId::closedHat)].steps[2].velocity > 0
               && "Maqsum hat step 2 missing");

        // Kit note assignment
        assert(midiNoteForLane(LaneId::kick, KitMapId::fluesDrumkit) == 36);
        assert(midiNoteForLane(LaneId::kick, KitMapId::gm) == 36);
        assert(midiNoteForLane(LaneId::snare, KitMapId::fluesDrumkit) == 40);
        assert(midiNoteForLane(LaneId::snare, KitMapId::gm) == 38);

        // applyKitNotes fills in the correct notes
        PatternState pat = maqsum->pattern;
        applyKitNotes(pat, KitMapId::fluesDrumkit);
        assert(pat.lanes[static_cast<int>(LaneId::kick)].midiNote == 36);
        applyKitNotes(pat, KitMapId::gm);
        assert(pat.lanes[static_cast<int>(LaneId::snare)].midiNote == 38);
    }

    return 0;
}
