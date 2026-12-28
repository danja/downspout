#pragma once

#include "gaspipe_params.hpp"

namespace downspout::gaspipe {

inline constexpr int kPatchCount = 16;
[[nodiscard]] const char* patchName(int patch) noexcept;
[[nodiscard]] const char* patchHint(int patch) noexcept;   // one line on what to try
// Fills the sound (everything a scene holds) and leaves the rest of `v` alone.
void applyPatch(int patch, Values& v) noexcept;
// The four patches a new instance starts with as its scenes.
inline constexpr std::array<int, kScenes> kStartScenes {{0, 5, 9, 14}};

}  // namespace downspout::gaspipe
