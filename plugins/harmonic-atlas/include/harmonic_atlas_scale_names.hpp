#pragma once

// The scale names, in the order of the core's scales (docs/scales.md). The panel shows them and the
// DPF wrapper gives them to the host as the Scale parameter's values, so the host's list and the
// panel cannot disagree.

#include <iterator>
#include <string_view>

#include "harmonic_atlas_core.hpp"

namespace downspout::harmonic_atlas {

inline constexpr const char* kScaleNames[] = {
    "Major", "Ionian #5", "Minor", "Harm Minor", "Mel Minor",
    "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian",
    "Phryg Dom", "Neo Major", "Neo Minor",
    "Pent Major", "Pent Minor", "Blues",
    "Whole Tone", "Altered", "Half-Whole Dim",
    "Whole-Half Dim", "Bebop Dom", "Bebop Major", "Bebop Minor"
};

static_assert(std::size(kScaleNames) == static_cast<std::size_t>(kParameterSpecs[kScale].maximum + 1));
static_assert(std::string_view(kScaleNames[2]) == "Minor" && std::string_view(kScaleNames[22]) == "Bebop Minor");


}  // namespace downspout::harmonic_atlas
