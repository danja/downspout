#pragma once

#include "drumgen_grid.hpp"

#include <cstdint>

namespace downspout::drumgen::status_params {

// Appended read-only parameters. Both the DPF wrapper and the UI anchor their
// ParameterIndex enums to these values, so saved project indices stay stable.
enum : std::uint32_t {
    kDensity = 25,
    kVariation = 26,
    kVary = 27,
    // v0.2: an ordinary input (appended, so saved indices keep their meaning), then the panel's live grid.
    kVoiceLinks = 28,
    kPlayStep = 29,      // output: the step playing, -1 when stopped
    kGridLayout = 30,    // output: grid::encodeLayout
    kGrid0 = 31,         // outputs: grid::kValueCount packed lane bits
    kGridLast = kGrid0 + downspout::drumgen::grid::kValueCount - 1,
    // v0.3: ordinary inputs, the panel's grid edits (edit::encode).
    kGridEdit0 = kGridLast + 1,
    kGridEditLast = kGridEdit0 + downspout::drumgen::kGridEditSlots - 1,
    kParameterCount = kGridEditLast + 1,
};

// The Pattern Mix sliders that show the effective (post-Conductor) values.
enum : std::uint32_t {
    kDensityControl = 6,
    kVariationControl = 7,
    kVaryControl = 19,
};

[[nodiscard]] inline std::uint32_t displayControlFor(const std::uint32_t statusIndex) noexcept
{
    switch (statusIndex) {
    case kDensity:   return kDensityControl;
    case kVariation: return kVariationControl;
    case kVary:      return kVaryControl;
    default:         return statusIndex;
    }
}

}  // namespace downspout::drumgen::status_params
