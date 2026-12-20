#include "bassgen_engine.hpp"

#include "bassgen_pattern.hpp"
#include "bassgen_transport.hpp"
#include "bassgen_variation.hpp"

#include <cmath>
#include <cstdint>

namespace downspout::bassgen {
namespace {

[[nodiscard]] int clampi(int value, int minValue, int maxValue) {
    if (value < minValue) {
        return minValue;
    }
    if (value > maxValue) {
        return maxValue;
    }
    return value;
}

[[nodiscard]] float clampf(const float value, const float minValue, const float maxValue) {
    if (value < minValue) {
        return minValue;
    }
    if (value > maxValue) {
        return maxValue;
    }
    return value;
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

void emitNoteOff(BlockResult& result, const EngineState& state, std::uint32_t frame, int note) {
    if (note < 0) {
        return;
    }
    appendMidi(result, MidiEventType::noteOff, frame, state.controls.channel, note, 0);
}

void emitNoteOn(BlockResult& result, const EngineState& state, std::uint32_t frame, int note, int velocity) {
    appendMidi(result, MidiEventType::noteOn, frame, state.controls.channel, note, velocity);
}

void clearActiveNote(EngineState& state, BlockResult& result, std::uint32_t frame) {
    if (state.activeNote >= 0) {
        emitNoteOff(result, state, frame, state.activeNote);
        state.activeNote = -1;
    }
    state.activeEventStep = -1;
    state.injectedNoteEndBoundary = -1;
}

// Slide: a deterministic share of the pattern's notes (by seed, generation and start step, so a larger
// Slide keeps every slide of a smaller one) is held past its end into the next note, which then starts
// before this one stops, so a mono synth glides (legato) instead of retriggering. A slide into the same
// pitch is a tie. Applied at playback: the saved pattern is unchanged.
[[nodiscard]] bool eventSlides(const EngineState& state, const NoteEvent& event) {
    if (state.controls.slide <= 0.0005f || state.pattern.eventCount < 2) {
        return false;
    }
    if (state.controls.slide >= 0.9995f) {
        return true;
    }
    std::uint32_t value = state.controls.seed;
    value ^= static_cast<std::uint32_t>(state.pattern.generationSerial + 17) * 2654435761u;
    value ^= static_cast<std::uint32_t>(event.startStep + 101) * 2246822519u;
    value ^= value >> 15;
    value *= 2246822519u;
    value ^= value >> 13;
    value *= 3266489917u;
    value ^= value >> 16;
    return (value % 10000u) < static_cast<std::uint32_t>(state.controls.slide * 10000.0f);
}

// A pattern note as played: shifted by key follow.
[[nodiscard]] int playedNote(const EngineState& state, const int patternNote) {
    return clampi(patternNote + (state.controls.keyFollow ? state.keyTranspose : 0), 0, 127);
}

[[nodiscard]] bool activeNoteSlides(const EngineState& state) {
    if (state.activeNote < 0 || state.activeEventStep < 0) {
        return false;
    }
    const NoteEvent* event = findEventStartingAt(state.pattern, state.activeEventStep);
    return event != nullptr && eventSlides(state, *event);
}

// The pattern event that should be sounding at a position: the event covering it, or a sliding event held
// over the gap to the next note (the latest event started, wrapping to the previous loop's last event).
[[nodiscard]] const NoteEvent* soundingEventAt(const EngineState& state, const double localStep) {
    if (!state.patternValid) {
        return nullptr;
    }
    const NoteEvent* covering = findActiveEvent(state.pattern, localStep);
    if (covering != nullptr || state.controls.slide <= 0.0005f || state.pattern.eventCount < 2) {
        return covering;
    }
    const NoteEvent* latest = &state.pattern.events[state.pattern.eventCount - 1];
    for (int index = 0; index < state.pattern.eventCount; ++index) {
        if (static_cast<double>(state.pattern.events[index].startStep) <= localStep) {
            latest = &state.pattern.events[index];
        }
    }
    return eventSlides(state, *latest) ? latest : nullptr;
}

void syncNoteStateToPosition(EngineState& state, BlockResult& result, double localStepPos) {
    const NoteEvent* event = soundingEventAt(state, localStepPos);
    const int shouldNote = event ? playedNote(state, event->note) : -1;
    if (state.activeNote >= 0 && state.activeNote != shouldNote) {
        emitNoteOff(result, state, 0, state.activeNote);
        state.activeNote = -1;
    }
    if (shouldNote >= 0 && state.activeNote < 0) {
        emitNoteOn(result, state, 0, shouldNote, event->velocity);
        state.activeNote = shouldNote;
    }
    state.activeEventStep = event != nullptr && state.activeNote >= 0 ? event->startStep : -1;
}

// Swing delays every odd step boundary by `delay` steps (0 to half a step). These map a transport position
// in steps to the pattern grid and back, so a restart inside a swung step sees the step it is really in.
[[nodiscard]] double swungBoundary(const std::int64_t boundary, const double delay) {
    return static_cast<double>(boundary) + ((boundary & 1) != 0 ? delay : 0.0);
}

[[nodiscard]] double gridPositionFromSwung(const double position, const double delay) {
    if (delay <= 0.0) {
        return position;
    }
    const double pairStart = std::floor(position * 0.5) * 2.0;
    const double inPair = position - pairStart;
    return inPair < 1.0 + delay ? pairStart + inPair / (1.0 + delay)
                                : pairStart + 1.0 + (inPair - 1.0 - delay) / (1.0 - delay);
}

void resetTransportState(EngineState& state) {
    state.wasPlaying = false;
    state.lastTransportStep = -1;
    state.hasProcessedBoundary = false;
    state.expectedTransportBeat = -1.0;
    state.inputTriggerPending = false;
    state.inputTriggerVelocity = 0;
    state.injectedNoteEndBoundary = -1;
    state.inputTriggerMusicalGuide = false;
}

void handleStoppedTransport(EngineState& state, BlockResult& result) {
    clearActiveNote(state, result, 0);
    resetTransportState(state);
}

void handleTransportRestart(EngineState& state, BlockResult& result, double absStepsStart) {
    clearActiveNote(state, result, 0);
    const double localStep = localStepFromAbsolute(state.pattern, absStepsStart);
    syncNoteStateToPosition(state, result, localStep);
}

[[nodiscard]] ::downspout::Meter resolvedMeterFor(const EngineState& state, const TransportSnapshot& transport) {
    if (transport.valid && transport.beatsPerBar > 0.0) {
        return ::downspout::sanitizeMeter(transport.meter);
    }
    if (state.pattern.stepsPerBar > 0) {
        return ::downspout::sanitizeMeter(state.pattern.meter);
    }
    return ::downspout::Meter {};
}

struct PatternUpdateResult {
    bool regenerated = false;
    bool controlDriven = false;   // refit from moved controls (same generation), not a new pattern
};

PatternUpdateResult updatePatternIfNeeded(EngineState& state,
                                          const Controls& fresh,
                                          const ::downspout::Meter& targetMeter) {
    PatternUpdateResult result;
    const bool paramsChanged = structuralControlsChanged(fresh, state.previousControls);
    const bool triggerNew = fresh.actionNew != state.previousControls.actionNew;
    const bool triggerNotes = fresh.actionNotes != state.previousControls.actionNotes;
    const bool triggerRhythm = fresh.actionRhythm != state.previousControls.actionRhythm;
    const bool varyJustEnabled = state.previousControls.vary <= 0.0001f && fresh.vary > 0.0001f;
    const bool meterChanged = state.patternValid && !::downspout::metersEqual(state.pattern.meter, targetMeter);

    state.controls = fresh;

    if (fresh.lock && state.patternValid) {
        // Frozen: controls and action counters are taken as seen, so unlocking does not redraw on its own.
        state.previousControls = fresh;
        return result;
    }

    if (!state.patternValid || triggerNew) {
        regeneratePattern(state.pattern, state.controls, targetMeter, true, true);
        state.patternValid = true;
        resetVariationProgress(state.variation);
        result.regenerated = true;
    } else if (paramsChanged || meterChanged) {
        // Same generation, new controls: deterministic, so turning a control back restores the line. A Notes or
        // Rhythm press in the same block still draws a new generation.
        const bool actionPressed = triggerRhythm || triggerNotes;
        regeneratePattern(state.pattern, state.controls, targetMeter, true, true, actionPressed);
        state.patternValid = true;
        resetVariationProgress(state.variation);
        result.regenerated = true;
        result.controlDriven = !actionPressed;
    } else if (triggerRhythm) {
        regeneratePattern(state.pattern, state.controls, targetMeter, true, false);
        resetVariationProgress(state.variation);
        result.regenerated = true;
    } else if (triggerNotes) {
        regeneratePattern(state.pattern, state.controls, targetMeter, false, true);
        resetVariationProgress(state.variation);
        result.regenerated = true;
    } else if (varyJustEnabled) {
        resetVariationProgress(state.variation);
    }

    state.previousControls = fresh;
    return result;
}

[[nodiscard]] bool isNoteOn(const InputMidiEvent& event) {
    return event.size >= 3 && (event.data[0] & 0xf0u) == 0x90u && event.data[2] > 0;
}

[[nodiscard]] bool isNoteOff(const InputMidiEvent& event) {
    return event.size >= 3 &&
        ((event.data[0] & 0xf0u) == 0x80u || ((event.data[0] & 0xf0u) == 0x90u && event.data[2] == 0));
}

[[nodiscard]] int midiChannel(const InputMidiEvent& event) {
    return static_cast<int>(event.data[0] & 0x0fu) + 1;
}

[[nodiscard]] int midiNote(const InputMidiEvent& event) {
    return static_cast<int>(event.data[1]);
}

[[nodiscard]] bool inputMatchesListenTarget(const Controls& controls, const InputMidiEvent& event) {
    if (!isNoteOn(event)) {
        return false;
    }
    const int channel = midiChannel(event);
    const int note = midiNote(event);
    switch (controls.inputMatchMode) {
    case InputMatchModeId::exact:
        return channel == controls.listenChannel && note == controls.listenNote;
    case InputMatchModeId::channel:
        return channel == controls.listenChannel;
    case InputMatchModeId::any:
        return true;
    case InputMatchModeId::count:
        break;
    }
    return false;
}

[[nodiscard]] int nearestPitchClassNote(const int pitchClass, const int referenceNote) {
    int best = clampi((referenceNote / 12) * 12 + pitchClass, 0, 127);
    int bestDistance = std::abs(best - referenceNote);
    for (int octave = -2; octave <= 2; ++octave) {
        const int candidate = clampi(best + octave * 12, 0, 127);
        const int distance = std::abs(candidate - referenceNote);
        if (distance < bestDistance || (distance == bestDistance && candidate < best)) {
            best = candidate;
            bestDistance = distance;
        }
    }
    return best;
}

[[nodiscard]] int musicalGuideTargetNote(const EngineState& state, const int generatedNote, const int localStep) {
    const int guideNote = clampi(state.inputTriggerNote, 0, 127);
    const int guidePitchClass = guideNote % 12;
    const int direct = nearestPitchClassNote(guidePitchClass, generatedNote);

    const bool strongStep = state.pattern.stepsPerBeat > 0 && (localStep % state.pattern.stepsPerBeat) == 0;
    if (strongStep) {
        return direct;
    }

    const int fifth = nearestPitchClassNote((guidePitchClass + 7) % 12, generatedNote);
    const int octaveBelow = clampi(direct > generatedNote + 5 ? direct - 12 : direct, 0, 127);
    const std::uint32_t choice =
        (state.controls.seed ^
         (static_cast<std::uint32_t>(localStep + 257) * 3266489917u) ^
         (static_cast<std::uint32_t>(guideNote + 129) * 668265263u)) %
        4u;
    if (choice == 0u) {
        return fifth;
    }
    if (choice == 1u) {
        return octaveBelow;
    }
    return direct;
}

// Key follow: the pattern is transposed so Root follows the lowest note held on the guide channel, into
// -5..+6 semitones so the line stays in its register. Released notes leave the last key latched.
void updateKeyFollow(EngineState& state, const InputMidiEvent& event) {
    const int note = clampi(midiNote(event), 0, 127);
    if (isNoteOn(event)) {
        state.guideHeld[static_cast<std::size_t>(note)] = true;
    } else if (isNoteOff(event)) {
        state.guideHeld[static_cast<std::size_t>(note)] = false;
    } else {
        return;
    }
    for (int lowest = 0; lowest < 128; ++lowest) {
        if (state.guideHeld[static_cast<std::size_t>(lowest)]) {
            int shift = ((lowest - state.controls.rootNote) % 12 + 12) % 12;
            state.keyTranspose = shift > 6 ? shift - 12 : shift;
            return;
        }
    }
}

void consumeInputMidi(EngineState& state, const InputMidiEvent& event) {
    const bool onGuideChannel = state.controls.guideChannel > 0 && event.size >= 1 &&
        midiChannel(event) == state.controls.guideChannel;
    if (onGuideChannel && state.controls.keyFollow) {
        updateKeyFollow(state, event);
    }
    if (std::fabs(state.controls.followDodge) <= 0.001f) {
        return;   // Follow/Dodge off: input only steers key follow
    }
    if (isNoteOn(event) && onGuideChannel) {
        state.inputTriggerPending = true;
        state.inputTriggerVelocity = clampi(static_cast<int>(event.data[2]), 1, 127);
        state.inputTriggerNote = clampi(midiNote(event), 0, 127);
        state.inputTriggerMusicalGuide = true;
        return;
    }

    if (!inputMatchesListenTarget(state.controls, event)) {
        return;
    }
    state.inputTriggerPending = true;
    state.inputTriggerVelocity = clampi(static_cast<int>(event.data[2]), 1, 127);
    state.inputTriggerNote = clampi(midiNote(event), 0, 127);
    state.inputTriggerMusicalGuide = false;
}

void consumeInputUntil(EngineState& state,
                       const InputMidiEvent* midiEvents,
                       std::uint32_t midiEventCount,
                       std::uint32_t& inputIndex,
                       std::uint32_t frame) {
    if (midiEvents == nullptr) {
        return;
    }
    while (inputIndex < midiEventCount && midiEvents[inputIndex].frame <= frame) {
        consumeInputMidi(state, midiEvents[inputIndex]);
        ++inputIndex;
    }
}

[[nodiscard]] std::uint32_t responseHash(const EngineState& state, const int localStep) {
    std::uint32_t value = state.controls.seed;
    value ^= static_cast<std::uint32_t>(state.pattern.generationSerial + 31) * 2246822519u;
    value ^= static_cast<std::uint32_t>(localStep + 257) * 3266489917u;
    value ^= static_cast<std::uint32_t>(state.controls.listenNote + 129) * 668265263u;
    value ^= value >> 15;
    value *= 2246822519u;
    value ^= value >> 13;
    return value;
}

[[nodiscard]] bool chancePasses(const EngineState& state, const int localStep, const float probability) {
    if (probability >= 0.999f) {
        return true;
    }
    if (probability <= 0.001f) {
        return false;
    }
    return (responseHash(state, localStep) % 10000u) < static_cast<std::uint32_t>(probability * 10000.0f);
}

[[nodiscard]] NoteEvent noteForFollowStep(const EngineState& state, const int localStep) {
    const NoteEvent* closest = nullptr;
    int bestDistance = kMaxPatternSteps + 1;
    for (int index = 0; index < state.pattern.eventCount; ++index) {
        const NoteEvent& event = state.pattern.events[index];
        int distance = std::abs(event.startStep - localStep);
        if (state.pattern.patternSteps > 0) {
            distance = std::min(distance, state.pattern.patternSteps - distance);
        }
        if (distance < bestDistance) {
            bestDistance = distance;
            closest = &event;
        }
    }

    NoteEvent generated;
    generated.startStep = localStep;
    generated.durationSteps = std::max(1, static_cast<int>(std::lround(
        static_cast<float>(std::max(1, state.pattern.stepsPerBeat)) * std::max(0.1f, state.controls.hold))));
    if (closest) {
        generated.note = playedNote(state, closest->note);
        generated.velocity = closest->velocity;
    } else {
        generated.note = clampi(state.controls.rootNote + registerOffset(state.controls.reg), 0, 127);
        generated.velocity = 96;
    }
    if (state.inputTriggerNote >= 0 && state.controls.inputMatchMode != InputMatchModeId::exact) {
        const int guideTarget = state.inputTriggerMusicalGuide
            ? musicalGuideTargetNote(state, generated.note, localStep)
            : (std::abs(generated.note - clampi(state.inputTriggerNote + 12, 0, 127)) <=
                       std::abs(generated.note - clampi(state.inputTriggerNote + 7, 0, 127))
                   ? clampi(state.inputTriggerNote + 12, 0, 127)
                   : clampi(state.inputTriggerNote + 7, 0, 127));
        const float sensitivity = clampf(state.controls.inputSensitivity, 0.0f, 1.0f);
        generated.note = clampi(static_cast<int>(std::lround(static_cast<float>(generated.note) * (1.0f - sensitivity) +
                                                             static_cast<float>(guideTarget) * sensitivity)),
                                0,
                                127);
    } else if (state.inputTriggerMusicalGuide && state.inputTriggerNote >= 0) {
        const int guideTarget = musicalGuideTargetNote(state, generated.note, localStep);
        const float sensitivity = clampf(state.controls.inputSensitivity, 0.0f, 1.0f);
        generated.note = clampi(static_cast<int>(std::lround(static_cast<float>(generated.note) * (1.0f - sensitivity) +
                                                             static_cast<float>(guideTarget) * sensitivity)),
                                0,
                                127);
    }
    if (state.inputTriggerVelocity > 0) {
        generated.velocity = clampi((generated.velocity + state.inputTriggerVelocity) / 2, 1, 127);
    }
    return generated;
}

void processBoundary(EngineState& state,
                     BlockResult& result,
                     std::uint32_t nframes,
                     std::uint32_t frame,
                     std::int64_t boundary,
                     const ::downspout::Meter& meter,
                     double beatsPerBar) {
    const int localStep = localStepForBoundary(state.pattern, boundary);
    const bool matchedInput = state.inputTriggerPending;
    state.inputTriggerPending = false;

    if (state.injectedNoteEndBoundary >= 0 && boundary >= state.injectedNoteEndBoundary) {
        clearActiveNote(state, result, frame);
    }

    if (localStep == 0 && !state.controls.lock && applyLoopVariation(state.pattern, state.variation, state.controls, meter, beatsPerBar)) {
        clearActiveNote(state, result, frame);
    }

    if (anyEventEndsAt(state.pattern, localStep) && !activeNoteSlides(state)) {
        clearActiveNote(state, result, frame);
    }

    const NoteEvent* startEvent = findEventStartingAt(state.pattern, localStep);
    const float responseAmount = std::fabs(state.controls.followDodge) * clampf(state.controls.inputSensitivity, 0.0f, 1.0f);
    if (startEvent) {
        const std::uint32_t onFrame = static_cast<std::uint32_t>(
            clampi(static_cast<int>(frame) + kSafetyGapSamples, 0, static_cast<int>(nframes) - 1));
        const bool dodge = matchedInput && state.controls.followDodge < -0.001f &&
            chancePasses(state, localStep, responseAmount);
        if (dodge) {
            clearActiveNote(state, result, frame);
            return;
        }
        int velocity = startEvent->velocity;
        if (matchedInput && state.controls.followDodge > 0.001f) {
            velocity = clampi((velocity + state.inputTriggerVelocity) / 2 +
                                  static_cast<int>(std::lround(responseAmount * 16.0f)),
                              1, 127);
        }
        const int note = playedNote(state, startEvent->note);
        if (activeNoteSlides(state)) {
            state.injectedNoteEndBoundary = -1;
            if (state.activeNote != note) {
                // Legato: the new note starts before the held one stops.
                const int previous = state.activeNote;
                emitNoteOn(result, state, onFrame, note, velocity);
                emitNoteOff(result, state,
                            static_cast<std::uint32_t>(clampi(static_cast<int>(onFrame) + 1, 0, static_cast<int>(nframes) - 1)),
                            previous);
                state.activeNote = note;
            }
            state.activeEventStep = startEvent->startStep;   // a slide into the same pitch is a tie
            return;
        }
        clearActiveNote(state, result, frame);
        emitNoteOn(result, state, onFrame, note, velocity);
        state.activeNote = note;
        state.activeEventStep = startEvent->startStep;
    } else if (matchedInput && state.controls.followDodge > 0.001f &&
               chancePasses(state, localStep, responseAmount)) {
        const NoteEvent followEvent = noteForFollowStep(state, localStep);
        const std::uint32_t onFrame = static_cast<std::uint32_t>(
            clampi(static_cast<int>(frame) + kSafetyGapSamples, 0, static_cast<int>(nframes) - 1));
        clearActiveNote(state, result, frame);
        emitNoteOn(result, state, onFrame, followEvent.note, followEvent.velocity);
        state.activeNote = followEvent.note;
        state.injectedNoteEndBoundary = boundary + std::max<std::int64_t>(1, followEvent.durationSteps);
    }
}

}  // namespace

void activate(EngineState& state, const Controls& controls) {
    state.activeNote = -1;
    state.activeEventStep = -1;
    state.keyTranspose = 0;
    state.guideHeld.fill(false);
    resetTransportState(state);
    state.controls = clampControls(controls);
    state.previousControls = state.controls;
    if (!state.patternValid) {
        regeneratePattern(state.pattern, state.controls, ::downspout::Meter {}, true, true);
        state.patternValid = true;
        resetVariationProgress(state.variation);
    }
}

bool applyPatternEdit(EngineState& state, const edit::CellEdit& edit) {
    if (!state.patternValid || !applyCellEdit(state.pattern, edit)) {
        return false;
    }
    state.patternEdited = true;
    return true;
}

strip::Cells stripCells(const EngineState& state) {
    strip::Cells cells {};
    if (!state.patternValid) {
        return cells;
    }
    const int steps = clampi(state.pattern.patternSteps, 0, kMaxPatternSteps);
    for (int step = 0; step < steps; ++step) {
        const NoteEvent* event = soundingEventAt(state, static_cast<double>(step) + 0.5);
        if (event != nullptr) {
            cells[static_cast<std::size_t>(step)] = strip::makeCell(playedNote(state, event->note), event->startStep == step);
        }
    }
    return cells;
}

int playingStep(const EngineState& state) {
    if (!state.wasPlaying || !state.hasProcessedBoundary || state.pattern.patternSteps <= 0) {
        return -1;
    }
    const std::int64_t steps = state.pattern.patternSteps;
    return static_cast<int>(((state.lastProcessedBoundary % steps) + steps) % steps);
}

void deactivate(EngineState& state) {
    state.activeNote = -1;
    state.activeEventStep = -1;
    resetTransportState(state);
}

BlockResult processBlock(EngineState& state,
                         const Controls& controls,
                         const TransportSnapshot& transport,
                         std::uint32_t nframes,
                         double sampleRate) {
    return processBlock(state, controls, transport, nframes, sampleRate, nullptr, 0);
}

BlockResult processBlock(EngineState& state,
                         const Controls& controls,
                         const TransportSnapshot& transport,
                         std::uint32_t nframes,
                         double sampleRate,
                         const InputMidiEvent* midiEvents,
                         std::uint32_t midiEventCount) {
    BlockResult result;
    if (nframes == 0) {
        return result;
    }

    const Controls freshControls = clampControls(controls);
    const ::downspout::Meter targetMeter = resolvedMeterFor(state, transport);
    const PatternUpdateResult patternUpdate = updatePatternIfNeeded(state, freshControls, targetMeter);
    const bool edited = state.patternEdited;
    state.patternEdited = false;
    if (std::fabs(state.controls.followDodge) <= 0.001f) {
        state.inputTriggerPending = false;
        state.inputTriggerVelocity = 0;
        state.inputTriggerNote = -1;
        state.inputTriggerMusicalGuide = false;
    }
    if (!state.controls.keyFollow) {
        state.guideHeld.fill(false);
    }

    const bool playing = transport.valid && transport.playing && transport.bpm > 0.0 && transport.beatsPerBar > 0.0;
    if (!playing || !state.patternValid) {
        // Key follow listens while stopped, so a key set before Play is the key the line starts in.
        for (std::uint32_t i = 0; midiEvents != nullptr && state.controls.keyFollow && i < midiEventCount; ++i) {
            if (state.controls.guideChannel > 0 && midiEvents[i].size >= 1 &&
                midiChannel(midiEvents[i]) == state.controls.guideChannel) {
                updateKeyFollow(state, midiEvents[i]);
            }
        }
        handleStoppedTransport(state, result);
        return result;
    }

    const int stepsPerBeat = state.pattern.stepsPerBeat;
    // Offset delays the pattern against the transport; it is not structural, so no regeneration.
    const double absBeatsStart =
        transport.bar * transport.beatsPerBar + transport.barBeat - static_cast<double>(state.controls.offset);
    const double absBeatsStep = (static_cast<double>(nframes) * transport.bpm) / (60.0 * sampleRate);
    const double absStepsStart = absBeatsStart * static_cast<double>(stepsPerBeat);
    const double absStepsEnd = (absBeatsStart + absBeatsStep) * static_cast<double>(stepsPerBeat);
    const std::int64_t startStepFloor = static_cast<std::int64_t>(std::floor(absStepsStart + 1e-9));
    std::uint32_t inputIndex = 0;
    // Swing pairs the steps of a straight grid (1/8: 2 steps a beat, 1/16: 4). Quarters have no off-step
    // inside the beat, and the triplet grids (3 and 6 a beat) already swing.
    const bool straightGrid = stepsPerBeat == 2 || stepsPerBeat == 4;
    const double swingDelay =
        state.controls.swing > 0.0005f && straightGrid ? 0.5 * static_cast<double>(state.controls.swing) : 0.0;
    const double gridStart = gridPositionFromSwung(absStepsStart, swingDelay);

    // A seek (forward as well as back) breaks the transport's continuity by more than half a step: resync
    // as on a restart, so the note at the new position sounds and the one before it stops.
    const double transportBeat = transport.bar * transport.beatsPerBar + transport.barBeat;
    const bool seeked = state.expectedTransportBeat >= 0.0 &&
        std::fabs(transportBeat - state.expectedTransportBeat) > 0.5 / static_cast<double>(stepsPerBeat);
    state.expectedTransportBeat = transportBeat + absBeatsStep;
    const bool restart = seeked || transportRestartDetected(state.wasPlaying, state.lastTransportStep, startStepFloor);
    if (restart) {
        consumeInputUntil(state, midiEvents, midiEventCount, inputIndex, 0);
        handleTransportRestart(state, result, gridStart);
        // The resync covers the grid step the transport is in; the next boundary to play is the one after.
        state.lastProcessedBoundary = static_cast<std::int64_t>(std::floor(gridStart + 1e-9));
        state.hasProcessedBoundary = true;
    } else if (patternUpdate.controlDriven || (edited && !patternUpdate.regenerated)) {
        // A moved control (an Accent or Hold sweep, a conductor CC) or a panel edit leaves a note that should still be
        // sounding alone; only a different pitch, or a note that should have ended, is resynced.
        const double localStep = localStepFromAbsolute(state.pattern, gridStart);
        syncNoteStateToPosition(state, result, localStep);
    } else if (patternUpdate.regenerated) {
        clearActiveNote(state, result, 0);
        const double localStep = localStepFromAbsolute(state.pattern, gridStart);
        syncNoteStateToPosition(state, result, localStep);
    }

    state.wasPlaying = true;
    state.lastTransportStep = startStepFloor;

    // The first boundary not yet reached: under swing an odd step can still be ahead of the block start.
    std::int64_t boundary = static_cast<std::int64_t>(std::floor(absStepsStart)) + 1;
    if (swungBoundary(boundary - 1, swingDelay) > absStepsStart) {
        boundary -= 1;
    }
    // Continue from the last boundary handled: never play one twice (a block edge on a step, see
    // lastProcessedBoundary), and play one that was skipped (a position that rounded across a step, or a
    // swing that was reduced past it) late rather than lose it. A larger jump forward starts afresh.
    if (state.hasProcessedBoundary && state.lastProcessedBoundary >= boundary - 2) {
        boundary = state.lastProcessedBoundary + 1;
    }

    while (swungBoundary(boundary, swingDelay) <= absStepsEnd + 1e-9) {
        const std::uint32_t frame =
            frameForPosition(absStepsStart, absStepsEnd, nframes, swungBoundary(boundary, swingDelay));
        consumeInputUntil(state, midiEvents, midiEventCount, inputIndex, frame);
        processBoundary(state, result, nframes, frame, boundary, targetMeter, transport.beatsPerBar);
        state.lastProcessedBoundary = boundary;
        state.hasProcessedBoundary = true;
        boundary += 1;
    }
    consumeInputUntil(state, midiEvents, midiEventCount, inputIndex, nframes - 1);

    return result;
}

}  // namespace downspout::bassgen
