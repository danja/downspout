#pragma once

#include "gaspipe_params.hpp"

#include <string>

// Words for the panel and the manual: a value with its unit, and what each button does right now.

namespace downspout::gaspipe {

[[nodiscard]] std::string valueText(int index, const Values& v);

// Column headings above the knobs.
[[nodiscard]] std::string columnName(Page page, int column);
// Captions for the MUTE and REC buttons, with SOLO held or not.
[[nodiscard]] const char* muteName(int column, bool solo) noexcept;
[[nodiscard]] std::string recName(Page page, int column, bool solo);
[[nodiscard]] const char* faderName(int fader) noexcept;   // 8 = master

}  // namespace downspout::gaspipe
