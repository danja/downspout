#pragma once

#include "bassgen_core_types.hpp"

namespace downspout::bassgen {

[[nodiscard]] Controls clampControls(const Controls& raw);
[[nodiscard]] bool structuralControlsChanged(const Controls& a, const Controls& b);
[[nodiscard]] int stepsPerBeatForSubdivision(SubdivisionId subdivision);
[[nodiscard]] int registerOffset(int reg);

// Regenerates from the controls and the pattern's generation serial. `advanceSerial` draws a new pattern
// (New / Notes / Rhythm actions, Vary). Without it the serial is kept, so the result is a pure function of
// (controls, serial): a control moved and moved back gives the same line again, and controls that do not
// touch a part of the generation leave that part alone (Accent only re-voices velocities, Hold keeps the
// onsets and notes). A pattern that has never been generated (serial 0) always advances to serial 1.
void regeneratePattern(PatternState& pattern,
                       const Controls& controls,
                       const ::downspout::Meter& meter,
                       bool regenRhythm,
                       bool regenNotes,
                       bool advanceSerial = true);

void partialNoteMutation(PatternState& pattern,
                         const Controls& controls,
                         float strength);

}  // namespace downspout::bassgen
