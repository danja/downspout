#pragma once

#include "nodal_params.hpp"

namespace downspout::nodal {

// Factory kits. A kit sets every piece and the room; notes, volume and playing controls stay as they are.
[[nodiscard]] int kitCount();
[[nodiscard]] const char* kitName(int kit);
[[nodiscard]] const char* kitHint(int kit);
void applyKit(int kit, Values& values);

}  // namespace downspout::nodal
