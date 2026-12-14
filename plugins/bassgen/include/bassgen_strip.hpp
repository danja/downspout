#pragma once

#include "bassgen_core_types.hpp"

#include <array>
#include <cmath>
#include <cstdint>

// The pattern strip: what the line plays at each step, sent from the processor to the panel through
// read-only parameters, because DPF's VST3 bridge has no DSP-to-UI state path.
//
// A cell is one byte: bit 7 = a note starts here, bits 0-6 = MIDI note + 1 (0 = silence; note 127 shows
// as 126). Three cells are packed into each parameter value (24 bits, exact in a float and in the host's
// normalised double), so 192 steps need 64 values. A layout value carries the pattern length and grid.
namespace downspout::bassgen::strip {

inline constexpr int kCellsPerValue = 3;
inline constexpr int kValueCount = kMaxPatternSteps / kCellsPerValue;
static_assert(kValueCount * kCellsPerValue == kMaxPatternSteps, "strip values must cover every step");

using Cells = std::array<std::uint8_t, kMaxPatternSteps>;
using Values = std::array<float, kValueCount>;

[[nodiscard]] constexpr std::uint8_t makeCell(const int note, const bool onset) noexcept
{
    if (note < 0) {
        return 0;
    }
    const int stored = (note > 126 ? 126 : note) + 1;
    return static_cast<std::uint8_t>(stored | (onset ? 0x80 : 0));
}

[[nodiscard]] constexpr int cellNote(const std::uint8_t cell) noexcept { return static_cast<int>(cell & 0x7f) - 1; }
[[nodiscard]] constexpr bool cellOnset(const std::uint8_t cell) noexcept { return (cell & 0x80) != 0 && (cell & 0x7f) != 0; }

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

// One packed value back into its three cells (value i covers steps 3i..3i+2).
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

struct Layout {
    int patternSteps = 0;   // 0 = no pattern yet
    int stepsPerBeat = 4;
    int stepsPerBar = 16;
};

[[nodiscard]] constexpr float encodeLayout(const Layout& layout) noexcept
{
    const auto clampTo = [](const int v, const int hi) { return v < 0 ? 0 : (v > hi ? hi : v); };
    const std::uint32_t packed = static_cast<std::uint32_t>(clampTo(layout.patternSteps, 255)) |
        (static_cast<std::uint32_t>(clampTo(layout.stepsPerBeat, 15)) << 8) |
        (static_cast<std::uint32_t>(clampTo(layout.stepsPerBar, 255)) << 12);
    return static_cast<float>(packed);
}

[[nodiscard]] inline Layout decodeLayout(const float value) noexcept
{
    if (!(value >= 0.0f)) {
        return {};
    }
    const auto packed = static_cast<std::uint32_t>(std::lround(value));
    return {static_cast<int>(packed & 0xffu), static_cast<int>((packed >> 8) & 0xfu), static_cast<int>((packed >> 12) & 0xffu)};
}

inline constexpr float kMaxPackedValue = 16777215.0f;   // 2^24 - 1
inline constexpr float kMaxLayoutValue = 1048575.0f;    // 2^20 - 1

}  // namespace downspout::bassgen::strip
