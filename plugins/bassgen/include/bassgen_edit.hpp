#pragma once

#include "bassgen_core_types.hpp"

#include <cmath>
#include <cstdint>
#include <optional>

// Editing the pattern from the panel's strip. DPF's VST3 bridge has no reliable UI-to-DSP state path, so an
// edit travels as one value of an ordinary parameter (Grid Edit). Every edit is idempotent ("the note that
// starts at step s is now n, l steps long", or "no note starts at s"), so a host replaying the value, or
// the same value arriving twice, changes nothing more. The processor resets the parameter to 0 (no edit)
// once it has applied one.
//
// Packing (23 bits plus one, exact in a float and in the host's normalised double):
//   value = 1 + (step | note << 8 | length << 15), 0 = no edit
//   length 0 = remove the note starting at step; kKeepLength = keep its length (1 for a new note).
namespace downspout::bassgen::edit {

inline constexpr int kRemove = 0;
inline constexpr int kKeepLength = 255;
inline constexpr float kMaxEditValue = 8388608.0f;   // 2^23: 1 + the largest packed edit

struct CellEdit {
    int step = 0;
    int note = 0;
    int length = kRemove;
};

[[nodiscard]] constexpr float encode(const CellEdit& e) noexcept
{
    const auto clampTo = [](const int v, const int hi) { return v < 0 ? 0 : (v > hi ? hi : v); };
    const std::uint32_t packed = static_cast<std::uint32_t>(clampTo(e.step, 255)) |
        (static_cast<std::uint32_t>(clampTo(e.note, 127)) << 8) |
        (static_cast<std::uint32_t>(clampTo(e.length, 255)) << 15);
    return static_cast<float>(packed + 1u);
}

[[nodiscard]] inline std::optional<CellEdit> decode(const float value) noexcept
{
    if (!(value >= 1.0f) || value > kMaxEditValue) {
        return std::nullopt;
    }
    const auto packed = static_cast<std::uint32_t>(std::lround(value)) - 1u;
    return CellEdit {static_cast<int>(packed & 0xffu), static_cast<int>((packed >> 8) & 0x7fu),
                     static_cast<int>((packed >> 15) & 0xffu)};
}

}  // namespace downspout::bassgen::edit

namespace downspout::bassgen {

// Applies one edit to a monophonic pattern, keeping events sorted by start step. Setting a note at a step
// replaces any note starting there, shortens an earlier note that would still be sounding, and is clamped
// so it ends at or before the next note and the pattern's end. A new note takes the pattern's average
// velocity. Returns whether the pattern changed.
bool applyCellEdit(PatternState& pattern, const edit::CellEdit& edit);

}  // namespace downspout::bassgen
