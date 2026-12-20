#pragma once

#include "melgen_core_types.hpp"

#include <cmath>
#include <cstdint>
#include <optional>

// Editing the melody from the panel's strip (as BassGen does). DPF's VST3 bridge has no reliable UI-to-DSP
// state path, so an edit travels as one value of an ordinary parameter (Grid Edit). Edits address strip cells,
// not steps: a loop longer than 192 steps shows one cell per 2 or 3 steps (melgen_strip.hpp), and a cell index
// fits in 8 bits where a step (up to 383) would not. Every edit is idempotent ("the note starting in cell c is
// now n, l cells long", or "no note starts in cell c"), so a replayed value changes nothing more. The
// processor resets the parameter to 0 (no edit) once it has applied one.
//
// Packing (23 bits plus one, exact in a float and in the host's normalised double):
//   value = 1 + (cell | note << 8 | length << 15), 0 = no edit
//   length (in cells) 0 = remove the note(s) starting in the cell; kKeepLength = keep the length (1 cell new).
namespace downspout::melgen::edit {

inline constexpr int kRemove = 0;
inline constexpr int kKeepLength = 255;
inline constexpr float kMaxEditValue = 8388608.0f;   // 2^23: 1 + the largest packed edit

struct CellEdit {
    int cell = 0;
    int note = 0;
    int length = kRemove;
};

[[nodiscard]] constexpr float encode(const CellEdit& e) noexcept
{
    const auto clampTo = [](const int v, const int hi) { return v < 0 ? 0 : (v > hi ? hi : v); };
    const std::uint32_t packed = static_cast<std::uint32_t>(clampTo(e.cell, 255)) |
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

}  // namespace downspout::melgen::edit

namespace downspout::melgen {

// Applies one edit to the monophonic melody, keeping events sorted by start step. A cell covers
// strip::strideFor(patternSteps) steps. Setting a note in a cell changes the first note starting there (or adds
// one at the cell's first step), ends it on a cell boundary, shortens an earlier note still sounding at its
// start, and clamps it to end at or before the next note and the loop's end. A new note takes the melody's
// average velocity. Removing drops every note starting in the cell. Returns whether the pattern changed.
bool applyCellEdit(PatternState& pattern, const edit::CellEdit& edit);

}  // namespace downspout::melgen
