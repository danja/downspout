#pragma once

#include "drumgen_core_types.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

// Hand edits of the pattern grid. The panel sends each edit as the value of an ordinary parameter (DPF's VST3
// bridge carries those reliably): a run of steps in one lane, switched on or off.
//
// An edit is applied when its slot's value changes, so each carries a sequence number that makes it differ from
// the one before it in that slot. A host passes on one value per parameter and block, so the panel rotates
// through kGridEditSlots slots, and a fast drag loses nothing.
namespace downspout::drumgen::edit {

struct Span {
    int lane = 0;
    int start = 0;
    int length = 1;
    bool on = false;
};

// Bits: lane 0-3, start 4-10, length-1 11-17, on 18, sequence 19-21 (1-7; 0 = no edit). 22 bits stay exact in a
// float and in the host's normalised double.
inline constexpr int kMaxValue = (1 << 22) - 1;

[[nodiscard]] constexpr int sequenceOf(const int value) noexcept { return (value >> 19) & 7; }

// `previous` is the slot's current value.
[[nodiscard]] constexpr int encode(const Span& span, const int previous) noexcept
{
    const int sequence = sequenceOf(previous) % 7 + 1;
    return (span.lane & 15) | ((span.start & 127) << 4) | (((span.length - 1) & 127) << 11) | ((span.on ? 1 : 0) << 18) |
        (sequence << 19);
}

// False for "no edit" (0, the default) and for a lane that does not exist.
[[nodiscard]] constexpr bool decode(const int value, Span& span) noexcept
{
    if (value <= 0 || value > kMaxValue || sequenceOf(value) == 0 || (value & 15) >= kLaneCount)
        return false;
    span = {value & 15, (value >> 4) & 127, ((value >> 11) & 127) + 1, ((value >> 18) & 1) != 0};
    return true;
}

// A new hit takes its lane's average velocity, so it sits with its neighbours; an empty lane uses 100. A hit that
// is already there keeps its own.
inline void apply(PatternState& pattern, const Span& span) noexcept
{
    if (span.lane < 0 || span.lane >= kLaneCount || span.start < 0)
        return;
    const int total = std::min<int>(pattern.totalSteps, kMaxPatternSteps);
    auto& steps = pattern.lanes[static_cast<std::size_t>(span.lane)].steps;
    int sum = 0, hits = 0;
    for (int s = 0; s < total; ++s) {
        const int velocity = steps[static_cast<std::size_t>(s)].velocity;
        sum += velocity;
        hits += velocity > 0 ? 1 : 0;
    }
    const int fresh = hits > 0 ? std::clamp((sum + hits / 2) / hits, 1, 127) : 100;
    for (int s = span.start; s < std::min(span.start + span.length, total); ++s) {
        DrumStepCell& cell = steps[static_cast<std::size_t>(s)];
        if (span.on == (cell.velocity > 0))
            continue;
        cell.velocity = static_cast<std::uint8_t>(span.on ? fresh : 0);
        cell.flags = kStepFlagEdited;
    }
}

// Puts the hand-edited cells of `from` back into a redrawn pattern on the same step grid, except in bar
// `exceptBar` (-1 = none), which was redrawn on purpose.
inline void restoreEdited(PatternState& pattern, const PatternState& from, const int exceptBar) noexcept
{
    if (pattern.stepsPerBeat != from.stepsPerBeat || pattern.stepsPerBar != from.stepsPerBar || pattern.stepsPerBar <= 0 ||
        !::downspout::metersEqual(pattern.meter, from.meter))
        return;
    const int total = std::min<int>({pattern.totalSteps, from.totalSteps, kMaxPatternSteps});
    for (std::size_t lane = 0; lane < static_cast<std::size_t>(kLaneCount); ++lane) {
        for (int s = 0; s < total; ++s) {
            const DrumStepCell& cell = from.lanes[lane].steps[static_cast<std::size_t>(s)];
            if ((cell.flags & kStepFlagEdited) != 0 && s / pattern.stepsPerBar != exceptBar)
                pattern.lanes[lane].steps[static_cast<std::size_t>(s)] = cell;
        }
    }
}

}  // namespace downspout::drumgen::edit
