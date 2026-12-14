#pragma once

#include "melgen_core_types.hpp"

#include <array>
#include <cmath>
#include <cstdint>

// The panel's piano-roll strip: the note sounding in each cell of the loop, sent from the processor to the panel
// through read-only parameters, because DPF's VST3 bridge has no DSP-to-UI state path.
//
// A cell is one byte: bit 7 = a note starts in this cell, bits 0-6 = MIDI note + 1 (0 = silence; 127 shows as
// 126). Three cells per parameter value (24 bits, exact in a float and in the host's normalised double), 192 cells
// in 64 values. Loops longer than 192 steps (up to 384) show one cell per 2 or 3 steps; the layout says which.
namespace downspout::melgen::strip {

inline constexpr int kCellCount = 192;
inline constexpr int kCellsPerValue = 3;
inline constexpr int kValueCount = kCellCount / kCellsPerValue;
inline constexpr float kMaxPackedValue = 16777215.0f;   // 2^24 - 1
inline constexpr float kMaxLayoutValue = 4194303.0f;    // 2^22 - 1

using Cells = std::array<std::uint8_t, kCellCount>;
using Values = std::array<float, kValueCount>;

[[nodiscard]] constexpr std::uint8_t makeCell(const int note, const bool onset) noexcept
{
    if (note < 0) {
        return 0;
    }
    return static_cast<std::uint8_t>(((note > 126 ? 126 : note) + 1) | (onset ? 0x80 : 0));
}
[[nodiscard]] constexpr int cellNote(const std::uint8_t cell) noexcept { return static_cast<int>(cell & 0x7f) - 1; }
[[nodiscard]] constexpr bool cellOnset(const std::uint8_t cell) noexcept { return (cell & 0x80) != 0 && (cell & 0x7f) != 0; }

struct Layout {
    int patternSteps = 0;   // 0 = no pattern yet
    int stepsPerBeat = 4;
    int stepsPerBar = 16;
    int stride = 1;         // steps per cell
};

[[nodiscard]] constexpr int strideFor(const int patternSteps) noexcept
{
    return patternSteps <= kCellCount ? 1 : (patternSteps <= 2 * kCellCount ? 2 : 3);
}

[[nodiscard]] inline Cells cellsFor(const PatternState& pattern) noexcept
{
    Cells cells {};
    const int steps = pattern.patternSteps < 0 ? 0 : (pattern.patternSteps > kMaxPatternSteps ? kMaxPatternSteps : pattern.patternSteps);
    std::array<int, kMaxPatternSteps> sounding {};
    std::array<bool, kMaxPatternSteps> starts {};
    sounding.fill(-1);
    for (int i = 0; i < pattern.eventCount && i < kMaxEvents; ++i) {
        const NoteEvent& e = pattern.events[static_cast<std::size_t>(i)];
        if (e.startStep < 0 || e.startStep >= steps) {
            continue;
        }
        starts[static_cast<std::size_t>(e.startStep)] = true;
        for (int s = e.startStep; s < e.startStep + e.durationSteps && s < steps; ++s) {
            sounding[static_cast<std::size_t>(s)] = e.note;
        }
    }
    const int stride = strideFor(steps);
    for (int c = 0; c < kCellCount && c * stride < steps; ++c) {
        int note = sounding[static_cast<std::size_t>(c * stride)];
        bool onset = false;
        for (int s = c * stride; s < (c + 1) * stride && s < steps; ++s) {
            if (starts[static_cast<std::size_t>(s)]) {
                onset = true;
                note = sounding[static_cast<std::size_t>(s)];
                break;
            }
        }
        cells[static_cast<std::size_t>(c)] = makeCell(note, onset);
    }
    return cells;
}

[[nodiscard]] inline Values encodeCells(const Cells& cells) noexcept
{
    Values values {};
    for (int i = 0; i < kValueCount; ++i) {
        std::uint32_t packed = 0;
        for (int k = 0; k < kCellsPerValue; ++k) {
            packed |= static_cast<std::uint32_t>(cells[static_cast<std::size_t>(i * kCellsPerValue + k)]) << (8 * k);
        }
        values[static_cast<std::size_t>(i)] = static_cast<float>(packed);
    }
    return values;
}

// One packed value back into its three cells (value i covers cells 3i..3i+2).
inline void decodeValue(Cells& cells, const int i, const float value) noexcept
{
    if (i < 0 || i >= kValueCount || !(value >= 0.0f)) {
        return;
    }
    const auto packed = static_cast<std::uint32_t>(std::lround(value));
    for (int k = 0; k < kCellsPerValue; ++k) {
        cells[static_cast<std::size_t>(i * kCellsPerValue + k)] = static_cast<std::uint8_t>((packed >> (8 * k)) & 0xffu);
    }
}

[[nodiscard]] constexpr float encodeLayout(const Layout& layout) noexcept
{
    const auto clampTo = [](const int v, const int lo, const int hi) { return v < lo ? lo : (v > hi ? hi : v); };
    const std::uint32_t packed = static_cast<std::uint32_t>(clampTo(layout.patternSteps, 0, 511)) |
        (static_cast<std::uint32_t>(clampTo(layout.stepsPerBeat, 0, 7)) << 9) |
        (static_cast<std::uint32_t>(clampTo(layout.stride, 1, 3)) << 12) |
        (static_cast<std::uint32_t>(clampTo(layout.stepsPerBar, 0, 255)) << 14);
    return static_cast<float>(packed);
}

[[nodiscard]] inline Layout decodeLayout(const float value) noexcept
{
    if (!(value >= 0.0f)) {
        return {};
    }
    const auto packed = static_cast<std::uint32_t>(std::lround(value));
    return {static_cast<int>(packed & 0x1ffu), static_cast<int>((packed >> 9) & 0x7u), static_cast<int>((packed >> 14) & 0xffu),
            static_cast<int>((packed >> 12) & 0x3u)};
}

[[nodiscard]] inline Layout layoutOf(const PatternState& pattern) noexcept
{
    return {pattern.patternSteps, pattern.stepsPerBeat, pattern.stepsPerBar, strideFor(pattern.patternSteps)};
}

}  // namespace downspout::melgen::strip
