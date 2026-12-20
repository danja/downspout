#pragma once

#include "bassgen_core_types.hpp"
#include "bassgen_edit.hpp"
#include "bassgen_strip.hpp"

#include <array>
#include <cstdint>

namespace downspout::bassgen {

struct EngineState {
    Controls controls {};
    Controls previousControls {};
    PatternState pattern {};
    VariationState variation {};
    bool patternValid = false;
    int activeNote = -1;
    int activeEventStep = -1;   // start step of the pattern event sounding, -1 for none or an injected note
    double expectedTransportBeat = -1.0;   // where the next block should start if the host did not seek
    int keyTranspose = 0;       // key follow: semitones added to pattern notes, -5..+6
    std::array<bool, 128> guideHeld {};   // notes held on the guide channel (key follow)
    bool inputTriggerPending = false;
    int inputTriggerVelocity = 0;
    int inputTriggerNote = -1;
    bool inputTriggerMusicalGuide = false;
    std::int64_t injectedNoteEndBoundary = -1;
    std::int64_t lastTransportStep = -1;
    // The last step boundary already handled while playing. A boundary exactly on a block edge is handled by
    // the block that ends on it; this stops the next block handling it again when the host's position for
    // that block rounds a hair below the step (a duplicate note-on, and at step 0 a loop counted twice).
    std::int64_t lastProcessedBoundary = 0;
    bool hasProcessedBoundary = false;
    bool wasPlaying = false;
    bool patternEdited = false;   // an edit from the panel since the last block: resync the sounding note
};

struct BlockResult {
    std::array<ScheduledMidiEvent, kMaxScheduledMidiEvents> events {};
    int eventCount = 0;
};

void activate(EngineState& state, const Controls& controls);
void deactivate(EngineState& state);
// Applies a panel edit to the pattern (bassgen_edit.hpp). The next block resyncs the sounding note like a
// moved control. Returns whether the pattern changed.
bool applyPatternEdit(EngineState& state, const edit::CellEdit& edit);
// What each step plays now (the pattern with slides and key follow applied), for the panel's strip.
[[nodiscard]] strip::Cells stripCells(const EngineState& state);
// The pattern step last played, or -1 while stopped.
[[nodiscard]] int playingStep(const EngineState& state);
[[nodiscard]] BlockResult processBlock(EngineState& state,
                                       const Controls& controls,
                                       const TransportSnapshot& transport,
                                       std::uint32_t nframes,
                                       double sampleRate);
[[nodiscard]] BlockResult processBlock(EngineState& state,
                                       const Controls& controls,
                                       const TransportSnapshot& transport,
                                       std::uint32_t nframes,
                                       double sampleRate,
                                       const InputMidiEvent* midiEvents,
                                       std::uint32_t midiEventCount);

}  // namespace downspout::bassgen
