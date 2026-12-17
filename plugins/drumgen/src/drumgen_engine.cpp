#include "drumgen_engine.hpp"
#include "drumgen_automaton.hpp"
#include "drumgen_edit.hpp"

#include "drumgen_pattern.hpp"
#include "drumgen_transport.hpp"
#include "drumgen_variation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace downspout::drumgen {
namespace {

constexpr int kLaneCrash   = static_cast<int>(LaneId::crash);
constexpr int kLaneOpenHat = static_cast<int>(LaneId::openHat);


[[nodiscard]] int clampi(int value, int minValue, int maxValue) {
    if (value < minValue) {
        return minValue;
    }
    if (value > maxValue) {
        return maxValue;
    }
    return value;
}

[[nodiscard]] float clampf(float value, float minValue, float maxValue) {
    if (value < minValue) {
        return minValue;
    }
    if (value > maxValue) {
        return maxValue;
    }
    return value;
}

[[nodiscard]] Controls controlsForManualFill(const Controls& rawControls) {
    Controls controls = clampControls(rawControls);
    controls.fill = clampf(std::max(controls.fill, 0.72f), 0.0f, 1.0f);
    return controls;
}

[[nodiscard]] int preferredFillBeats(const ::downspout::Meter& meter, const float fillAmount) {
    const ::downspout::Meter normalized = ::downspout::sanitizeMeter(meter);
    if (::downspout::meterHasCompoundFeel(normalized)) {
        return ::downspout::meterGroupSize(normalized, std::max(0, ::downspout::meterPulseCount(normalized) - 1));
    }
    if (normalized.numerator == 3) {
        return fillAmount > 0.62f ? 2 : 1;
    }
    return fillAmount > 0.62f ? 2 : 1;
}

void appendMidi(BlockResult& result,
                MidiEventType type,
                std::uint32_t frame,
                int channel,
                int data1,
                int data2) {
    if (result.eventCount >= kMaxScheduledMidiEvents) {
        return;
    }

    ScheduledMidiEvent& event = result.events[result.eventCount++];
    event.type = type;
    event.frame = frame;
    event.channel = static_cast<std::uint8_t>(clampi(channel - 1, 0, 15));
    event.data1 = static_cast<std::uint8_t>(clampi(data1, 0, 127));
    event.data2 = static_cast<std::uint8_t>(clampi(data2, 0, 127));
}

void emitNoteOn(BlockResult& result, const EngineState& state, std::uint32_t frame, int note, int velocity) {
    appendMidi(result, MidiEventType::noteOn, frame, state.controls.channel, note, velocity);
}

void emitNoteOff(BlockResult& result, const EngineState& /*state*/, std::uint32_t frame, int note, int channel) {
    appendMidi(result, MidiEventType::noteOff, frame, channel, note, 0);
}

void resetTransportState(EngineState& state) {
    state.wasPlaying = false;
    state.lastTransportStep = -1;
    state.hasProcessedBoundary = false;
    state.expectedTransportBeat = -1.0;
}

void enqueueNoteOff(EngineState& state, int note, int channel, int remainingSamples) {
    const int safeRemaining = remainingSamples < 0 ? 0 : remainingSamples;
    for (PendingNoteOff& pending : state.pendingNoteOffs) {
        if (pending.active) {
            continue;
        }
        pending.active = true;
        pending.note = note;
        pending.channel = channel;
        pending.remainingSamples = safeRemaining;
        return;
    }
}

void processPendingNoteOffs(EngineState& state, BlockResult& result, std::uint32_t nframes) {
    for (PendingNoteOff& pending : state.pendingNoteOffs) {
        if (!pending.active) {
            continue;
        }
        if (pending.remainingSamples < static_cast<int>(nframes)) {
            emitNoteOff(result,
                        state,
                        static_cast<std::uint32_t>(
                            clampi(pending.remainingSamples, 0, static_cast<int>(nframes) - 1)),
                        pending.note,
                        pending.channel);
            pending.active = false;
        } else {
            pending.remainingSamples -= static_cast<int>(nframes);
        }
    }
}

void clearPendingNoteOffs(EngineState& state, BlockResult& result, std::uint32_t frame) {
    for (PendingNoteOff& pending : state.pendingNoteOffs) {
        if (!pending.active) {
            continue;
        }
        emitNoteOff(result, state, frame, pending.note, pending.channel);
        pending.active = false;
    }
}

struct UpdateDecision {
    bool fillTriggered = false;
};

[[nodiscard]] ::downspout::Meter targetMeterForTransport(const EngineState& state, const TransportSnapshot& transport) {
    // Only pull the transport meter while playing; when stopped, keep the current pattern's
    // meter so that a loaded template with an odd time signature isn't immediately overwritten
    // by the host's project time signature before the user has a chance to hear it.
    if (transport.valid && transport.playing && transport.beatsPerBar > 0.0 && transport.beatType > 0.0) {
        return ::downspout::sanitizeMeter(transport.meter);
    }
    if (state.patternValid) {
        return ::downspout::sanitizeMeter(state.pattern.meter);
    }
    return ::downspout::Meter {};
}

UpdateDecision updatePatternIfNeeded(EngineState& state,
                                     const Controls& current,
                                     const ::downspout::Meter& targetMeter) {
    UpdateDecision decision;
    const bool controlsChanged = structuralControlsChanged(current, state.previousControls);
    const bool newChanged = current.actionNew != state.previousControls.actionNew;
    const bool mutateChanged = current.actionMutate != state.previousControls.actionMutate;
    const bool fillChanged = current.actionFill != state.previousControls.actionFill;
    const bool varyChanged = std::fabs(current.vary - state.previousControls.vary) >= 0.0001f;
    const bool meterChanged = !state.patternValid || !::downspout::metersEqual(state.pattern.meter, targetMeter);

    if (!state.patternValid || newChanged) {
        regeneratePattern(state.pattern, current, targetMeter, false);
        state.patternValid = true;
        resetVariationProgress(state.variation);
    } else if (controlsChanged || meterChanged) {
        // Re-fit the same generation: moving a control and moving it back restores the beat.
        // Hand edits stay, unless the change asks for a different beat (genre, style, seed) or step grid.
        const PatternState before = state.pattern;
        regeneratePattern(state.pattern, current, targetMeter, false, false);
        if (current.genre == state.previousControls.genre && current.styleMode == state.previousControls.styleMode &&
            current.seed == state.previousControls.seed) {
            edit::restoreEdited(state.pattern, before, -1);
        }
        resetVariationProgress(state.variation);
    }
    if (state.patternValid && mutateChanged && !newChanged) {
        // Mutate re-rolls one bar (any bar of a multi-bar pattern, chosen from the serial and the press) and
        // keeps the rest; New redraws everything.
        const int bars = std::max(1, state.pattern.bars);
        const std::uint32_t pick = static_cast<std::uint32_t>(state.pattern.generationSerial) * 2654435761u ^
                                   static_cast<std::uint32_t>(current.actionMutate) * 2246822519u;
        refreshBar(state.pattern, current, targetMeter, static_cast<int>((pick >> 7) % static_cast<std::uint32_t>(bars)));
    }
    if (varyChanged && !newChanged && !controlsChanged && !meterChanged) {
        resetVariationProgress(state.variation);
    }

    for (std::size_t slot = 0; slot < current.gridEdits.size(); ++slot) {
        edit::Span span;
        if (current.gridEdits[slot] != state.previousControls.gridEdits[slot] && edit::decode(current.gridEdits[slot], span)) {
            edit::apply(state.pattern, span);
        }
    }

    decision.fillTriggered = fillChanged;

    state.controls = current;
    state.previousControls = current;
    return decision;
}

int targetBarForFillTrigger(const PatternState& pattern, const Controls& controls, double absStepsStart) {
    if (pattern.bars <= 1 || pattern.stepsPerBar <= 0 || pattern.totalSteps <= 0) {
        return 0;
    }

    const Controls fillControls = controlsForManualFill(controls);
    const double localStep = localStepFromAbsolute(pattern, absStepsStart);
    const int currentStep = clampi(static_cast<int>(std::floor(localStep + 1e-9)), 0, pattern.totalSteps - 1);
    const int currentBar = clampi(currentStep / pattern.stepsPerBar, 0, pattern.bars - 1);
    const int stepInBar = currentStep % pattern.stepsPerBar;
    const int fillBeats = preferredFillBeats(pattern.meter, fillControls.fill);
    const int fillSteps = clampi(fillBeats * pattern.stepsPerBeat, pattern.stepsPerBeat, pattern.stepsPerBar);
    const int zoneStart = pattern.stepsPerBar - fillSteps;

    if (stepInBar < zoneStart) {
        return currentBar;
    }
    return (currentBar + 1) % pattern.bars;
}

void handleStoppedTransport(EngineState& state, BlockResult& result) {
    clearPendingNoteOffs(state, result, 0);
    resetTransportState(state);
}

void emitStepHits(EngineState& state,
                  BlockResult& result,
                  std::uint32_t frame,
                  int localStep,
                  std::int64_t pass,
                  double samplesPerStep,
                  std::uint32_t nframes,
                  double sampleRate) {
    if (!state.patternValid || localStep < 0 || localStep >= state.pattern.totalSteps) {
        return;
    }

    for (int lane = 0; lane < kLaneCount; ++lane) {
        const DrumStepCell& cell = state.pattern.lanes[lane].steps[localStep];
        // The automaton layer replaces what a targeted lane plays on this pass.
        const bool evolving = state.controls.caRule > 0 && caTargetsLane(state.controls.caTarget, lane);
        const std::uint8_t velocity = evolving ? caVelocity(state.pattern.lanes[lane], state.pattern.totalSteps,
                                                            state.controls.caRule, pass, localStep,
                                                            state.controls.caEvery)
                                               : cell.velocity;
        if (velocity == 0) {
            continue;
        }

        const int note = state.pattern.lanes[lane].midiNote;
        const int onFrame = clampi(static_cast<int>(frame) + (lane == kLaneOpenHat ? kSafetyGapSamples : 0),
                                   0,
                                   static_cast<int>(nframes) - 1);
        const std::uint8_t emitVel = velocity;
        emitNoteOn(result, state, static_cast<std::uint32_t>(onFrame), note, emitVel);

        const int gateSamples = clampi(static_cast<int>(std::lround(samplesPerStep * (lane == kLaneCrash ? 0.60 : 0.35))),
                                       24,
                                       static_cast<int>(sampleRate * 0.05));
        const int offAt = onFrame + gateSamples;
        if (offAt < static_cast<int>(nframes)) {
            emitNoteOff(result, state, static_cast<std::uint32_t>(offAt), note, state.controls.channel);
        } else if (offAt >= 0) {
            enqueueNoteOff(state, note, state.controls.channel, offAt - static_cast<int>(nframes));
        }
    }
}

void handleTransportRestart(EngineState& state,
                            BlockResult& result,
                            double absStepsStart,
                            double samplesPerStep,
                            std::uint32_t nframes,
                            double sampleRate) {
    clearPendingNoteOffs(state, result, 0);

    const double wrapped = localStepFromAbsolute(state.pattern, absStepsStart);
    const double frac = wrapped - std::floor(wrapped);
    if (frac < 1e-6 || frac > 1.0 - 1e-6) {
        const auto absoluteStep = static_cast<std::int64_t>(std::floor(absStepsStart + 1e-6));
        emitStepHits(state,
                     result,
                     0,
                     static_cast<int>(std::floor(wrapped + 1e-6)) % state.pattern.totalSteps,
                     caPassForStep(absoluteStep, state.pattern.totalSteps),
                     samplesPerStep,
                     nframes,
                     sampleRate);
    }
}

void processBoundary(EngineState& state,
                     BlockResult& result,
                     std::uint32_t nframes,
                     double absStepsStart,
                     double absStepsEnd,
                     std::int64_t boundary,
                     double samplesPerStep,
                     double sampleRate) {
    const std::uint32_t frame = frameForBoundary(absStepsStart, absStepsEnd, nframes, boundary);
    const int localStep = localStepForBoundary(state.pattern, boundary);

    if (localStep == 0 && applyLoopVariation(state.pattern, state.variation, state.controls)) {
        clearPendingNoteOffs(state, result, frame);
    }

    emitStepHits(state, result, frame, localStep, caPassForStep(boundary, state.pattern.totalSteps), samplesPerStep,
                 nframes, sampleRate);
}

}  // namespace

void activate(EngineState& state, const Controls& controls) {
    state.pendingNoteOffs.fill({});
    resetTransportState(state);
    state.controls = clampControls(controls);
    const auto appliedEdits = state.previousControls.gridEdits;
    state.previousControls = state.controls;
    state.previousControls.gridEdits = appliedEdits;  // an edit made while inactive is applied by the next block
    if (!state.patternValid) {
        regeneratePattern(state.pattern, state.controls, ::downspout::Meter {}, false);
        state.patternValid = true;
        resetVariationProgress(state.variation);
    }
}

void deactivate(EngineState& state) {
    resetTransportState(state);
    state.pendingNoteOffs.fill({});
}

BlockResult processBlock(EngineState& state,
                         const Controls& controls,
                         const TransportSnapshot& transport,
                         std::uint32_t nframes,
                         double sampleRate) {
    BlockResult result;
    if (nframes == 0 || sampleRate <= 0.0) {
        return result;
    }

    const Controls clampedControls = clampControls(controls);
    const ::downspout::Meter targetMeter = targetMeterForTransport(state, transport);
    const UpdateDecision updateDecision = updatePatternIfNeeded(state, clampedControls, targetMeter);
    processPendingNoteOffs(state, result, nframes);

    const bool playing = transport.valid && transport.playing && transport.bpm > 0.0 && transport.beatsPerBar > 0.0;
    if (updateDecision.fillTriggered && state.patternValid) {
        if (playing) {
            const int stepsPerBeat = state.pattern.stepsPerBeat;
            const double absBeatsStart = transport.bar * transport.beatsPerBar + transport.barBeat;
            const double absStepsStart = absBeatsStart * static_cast<double>(stepsPerBeat);
            refreshFillBar(state.pattern,
                           state.controls,
                           targetMeter,
                           targetBarForFillTrigger(state.pattern, state.controls, absStepsStart));
        } else {
            refreshFillBar(state.pattern, state.controls, state.pattern.meter, state.pattern.bars - 1);
        }
    }

    if (!playing || !state.patternValid) {
        handleStoppedTransport(state, result);
        return result;
    }

    const int stepsPerBeat = state.pattern.stepsPerBeat;
    const double absBeatsStart = transport.bar * transport.beatsPerBar + transport.barBeat;
    const double absBeatsStep = (static_cast<double>(nframes) * transport.bpm) / (60.0 * sampleRate);
    const double absStepsStart = absBeatsStart * static_cast<double>(stepsPerBeat);
    const double absStepsEnd = (absBeatsStart + absBeatsStep) * static_cast<double>(stepsPerBeat);
    const double samplesPerStep = sampleRate * 60.0 / (transport.bpm * static_cast<double>(stepsPerBeat));
    const std::int64_t startStepFloor = static_cast<std::int64_t>(std::floor(absStepsStart + 1e-9));

    // A seek (forward or back) breaks the transport's continuity by more than half a step: treat it as a
    // restart, so the new position plays from where it lands.
    const bool seeked = state.expectedTransportBeat >= 0.0 &&
        std::fabs(absBeatsStart - state.expectedTransportBeat) > 0.5 / static_cast<double>(stepsPerBeat);
    state.expectedTransportBeat = absBeatsStart + absBeatsStep;
    if (seeked || transportRestartDetected(state.wasPlaying, state.lastTransportStep, startStepFloor)) {
        handleTransportRestart(state, result, absStepsStart, samplesPerStep, nframes, sampleRate);
        // The restart played the step it landed on, if it landed on one.
        state.lastProcessedBoundary = static_cast<std::int64_t>(std::floor(absStepsStart + 1e-6));
        state.hasProcessedBoundary = true;
    }

    state.wasPlaying = true;
    state.lastTransportStep = startStepFloor;

    std::int64_t boundary = static_cast<std::int64_t>(std::floor(absStepsStart)) + 1;
    // Continue after the last boundary played when it is at most a step behind (a block-edge boundary is
    // reached by both blocks after rounding); further back is a seek, handled above.
    if (state.hasProcessedBoundary && state.lastProcessedBoundary >= boundary - 2) {
        boundary = state.lastProcessedBoundary + 1;
    }
    const std::int64_t boundaryEnd = static_cast<std::int64_t>(std::floor(absStepsEnd + 1e-9));

    while (boundary <= boundaryEnd) {
        processBoundary(state, result, nframes, absStepsStart, absStepsEnd, boundary, samplesPerStep, sampleRate);
        state.lastProcessedBoundary = boundary;
        state.hasProcessedBoundary = true;
        boundary += 1;
    }

    return result;
}

}  // namespace downspout::drumgen
