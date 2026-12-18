#pragma once

// The scale names, in the order of the core's ScaleId (docs/scales.md). The panel shows them and the
// DPF wrapper gives them to the host as the Scale parameter's values, so the host's list and the
// panel cannot disagree.

#include <iterator>
#include <string_view>

#include "cadence_core_types.hpp"

namespace downspout::cadence {

inline constexpr const char* kScaleNames[] = {
    "Chrom", "Major", "Ionian #5", "Nat Min", "Harm Min", "Mel Min",
    "Dorian", "Phrygian", "Lydian", "Mixolyd", "Locrian", "Phryg Dom",
    "Neo Maj", "Neo Min",
    "Pent Maj", "Pent Min", "Blues",
    "Whole", "Altered", "H-W Dim", "W-H Dim",
    "Bebop Dom", "Bebop Maj", "Bebop Min"
};

static_assert(std::size(kScaleNames) == static_cast<std::size_t>(SCALE_COUNT));
static_assert(std::string_view(kScaleNames[static_cast<int>(SCALE_CHROMATIC)]) == "Chrom");
static_assert(std::string_view(kScaleNames[static_cast<int>(SCALE_MAJOR)]) == "Major");
static_assert(std::string_view(kScaleNames[static_cast<int>(SCALE_NAT_MINOR)]) == "Nat Min");
static_assert(std::string_view(kScaleNames[static_cast<int>(SCALE_DORIAN)]) == "Dorian");
static_assert(std::string_view(kScaleNames[static_cast<int>(SCALE_BLUES)]) == "Blues");
static_assert(std::string_view(kScaleNames[static_cast<int>(SCALE_BEBOP_MINOR)]) == "Bebop Min");

}  // namespace downspout::cadence
