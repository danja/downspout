#pragma once

#include "melgen_core_types.hpp"
#include "melgen_edit.hpp"

#include <array>
#include <cstdint>

namespace downspout::melgen {

struct EngineState {
    Controls controls {};
    Controls previousControls {};
    PatternState pattern {};
    VariationState variation {};
    bool patternValid = false;
    int activeNote = -1;
    int followNote = -1;
    std::int64_t lastTransportStep = -1;
    bool wasPlaying = false;
    // The last step boundary played, so a boundary reached by the end of one block and (after rounding) the
    // start of the next is played once.
    std::int64_t lastProcessedBoundary = 0;
    bool hasProcessedBoundary = false;
    double expectedTransportBeat = -1.0;   // where the next block starts if the host did not seek
    bool patternEdited = false;   // an edit from the panel since the last block: resync the sounding note
};

struct BlockResult {
    std::array<ScheduledMidiEvent, kMaxScheduledMidiEvents> events {};
    int eventCount = 0;
};

void activate(EngineState& state, const Controls& controls);
void deactivate(EngineState& state);
// Applies a panel edit to the melody (melgen_edit.hpp). The next block resyncs the sounding note. Returns whether
// the pattern changed.
bool applyPatternEdit(EngineState& state, const edit::CellEdit& edit);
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

}  // namespace downspout::melgen
