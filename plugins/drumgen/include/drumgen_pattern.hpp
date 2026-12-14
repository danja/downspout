#pragma once

#include "drumgen_core_types.hpp"

namespace downspout::drumgen {

[[nodiscard]] Controls clampControls(const Controls& raw);
[[nodiscard]] bool structuralControlsChanged(const Controls& a, const Controls& b);
[[nodiscard]] int stepsPerBeatForResolution(ResolutionId resolution);

// Regenerates from the controls and the pattern's generation serial. `advanceSerial` draws a new pattern
// (New, Vary); without it the serial is kept, so the result is a function of (controls, serial) and a
// control moved and moved back gives the same beat. A never-generated pattern (serial 0) always advances.
void regeneratePattern(PatternState& pattern,
                       const Controls& controls,
                       const ::downspout::Meter& meter,
                       bool fillOnlyRefresh,
                       bool advanceSerial = true);

void refreshBar(PatternState& pattern,
                const Controls& controls,
                const ::downspout::Meter& meter,
                int barIndex);

void refreshFillBar(PatternState& pattern,
                    const Controls& controls,
                    const ::downspout::Meter& meter,
                    int barIndex);

// Voice links (auricle-style Relations): deterministic post-pass over the
// generated lanes. No-op unless controls.voiceLinksEnabled is set.
void applyVoiceLinks(PatternState& pattern, const Controls& controls);

}  // namespace downspout::drumgen
