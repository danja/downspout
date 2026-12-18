#pragma once

// The scale names, in the order of the core's ScaleId (docs/scales.md). The panel shows them and the
// DPF wrapper gives them to the host as the Scale parameter's values, so the host's list and the
// panel cannot disagree.

#include <iterator>
#include <string_view>

#include "bassgen_core_types.hpp"

namespace downspout::bassgen {

inline constexpr const char* kScaleNames[] = {
    "Major", "Ionian #5", "Minor", "Harm Minor", "Mel Minor",
    "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian",
    "Phryg Dom", "Neo Major", "Neo Minor",
    "Pent Major", "Pent Minor", "Blues",
    "Whole Tone", "Altered", "Half-Whole Dim",
    "Whole-Half Dim", "Bebop Dom", "Bebop Major", "Bebop Minor"
};

static_assert(std::size(kScaleNames) == static_cast<std::size_t>(ScaleId::count));
static_assert(std::string_view(kScaleNames[static_cast<int>(ScaleId::major)]) == "Major");
static_assert(std::string_view(kScaleNames[static_cast<int>(ScaleId::minor)]) == "Minor");
static_assert(std::string_view(kScaleNames[static_cast<int>(ScaleId::dorian)]) == "Dorian");
static_assert(std::string_view(kScaleNames[static_cast<int>(ScaleId::blues)]) == "Blues");
static_assert(std::string_view(kScaleNames[static_cast<int>(ScaleId::bebopMinor)]) == "Bebop Minor");

}  // namespace downspout::bassgen
