#pragma once

#include "drumgen_core_types.hpp"

#include <array>
#include <cmath>
#include <cstdint>

// The live pattern grid: which steps of each lane hit, sent from the processor to the panel through read-only
// parameters, because DPF's VST3 bridge has no DSP-to-UI state path.
//
// One bit per lane step, lane-major over kMaxPatternSteps, 24 bits per parameter value (exact in a float and in
// the host's normalised double): 11 lanes x 128 steps need 59 values. A layout value carries the length and grid.
namespace downspout::drumgen::grid {

inline constexpr int kBitsPerValue = 24;
inline constexpr int kBitCount = kLaneCount * kMaxPatternSteps;
inline constexpr int kValueCount = (kBitCount + kBitsPerValue - 1) / kBitsPerValue;
inline constexpr float kMaxPackedValue = 16777215.0f;

using Bits = std::array<bool, kBitCount>;
using Values = std::array<float, kValueCount>;

[[nodiscard]] constexpr int bitIndex(const int lane, const int step) noexcept { return lane * kMaxPatternSteps + step; }

[[nodiscard]] inline Values encodePattern(const PatternState& pattern) noexcept
{
    Values values {};
    std::array<std::uint32_t, kValueCount> packed {};
    const int steps = pattern.totalSteps < 0 ? 0 : (pattern.totalSteps > kMaxPatternSteps ? kMaxPatternSteps : pattern.totalSteps);
    for (int lane = 0; lane < kLaneCount; ++lane) {
        for (int step = 0; step < steps; ++step) {
            if (pattern.lanes[static_cast<std::size_t>(lane)].steps[static_cast<std::size_t>(step)].velocity > 0) {
                const int bit = bitIndex(lane, step);
                packed[static_cast<std::size_t>(bit / kBitsPerValue)] |= 1u << (bit % kBitsPerValue);
            }
        }
    }
    for (int i = 0; i < kValueCount; ++i) {
        values[static_cast<std::size_t>(i)] = static_cast<float>(packed[static_cast<std::size_t>(i)]);
    }
    return values;
}

// One packed value back into the 24 bits it covers.
inline void decodeValue(Bits& bits, const int i, const float value) noexcept
{
    if (i < 0 || i >= kValueCount || !(value >= 0.0f)) {
        return;
    }
    const auto packed = static_cast<std::uint32_t>(std::lround(value));
    for (int k = 0; k < kBitsPerValue; ++k) {
        const int bit = i * kBitsPerValue + k;
        if (bit < kBitCount) {
            bits[static_cast<std::size_t>(bit)] = ((packed >> k) & 1u) != 0;
        }
    }
}

struct Layout {
    int totalSteps = 0;   // 0 = no pattern yet
    int stepsPerBeat = 4;
    int stepsPerBar = 16;
};

[[nodiscard]] constexpr float encodeLayout(const Layout& layout) noexcept
{
    const auto clampTo = [](const int v, const int hi) { return v < 0 ? 0 : (v > hi ? hi : v); };
    const std::uint32_t packed = static_cast<std::uint32_t>(clampTo(layout.totalSteps, 255)) |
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

[[nodiscard]] inline Layout layoutOf(const PatternState& pattern) noexcept
{
    return {pattern.totalSteps, pattern.stepsPerBeat, pattern.stepsPerBar};
}

}  // namespace downspout::drumgen::grid
