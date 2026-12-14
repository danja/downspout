#pragma once

#include "bassgen_conductor_scene.hpp"
#include "bassgen_core_types.hpp"

#include <cstdint>

// Conductor CC input (on the Conductor channel): CC 20 scene -> Color (opt-in), 21 Density, 22 Accent,
// 23 Vary, 24 = 127 New. The mapping is applied to the controls the plugin holds, and the result says which
// controls moved so the wrapper can report them to the host as ordinary parameter changes: the host,
// a saved project and the panel then agree with what is playing.
namespace downspout::bassgen {

struct ConductorChanges {
    bool color = false;
    bool density = false;
    bool accent = false;
    bool vary = false;
    bool actionNew = false;

    [[nodiscard]] bool any() const noexcept { return color || density || accent || vary || actionNew; }
};

inline ConductorChanges applyConductorCc(Controls& controls, const int cc, const int value, const bool sceneEnabled) noexcept
{
    ConductorChanges changes;
    const float level = static_cast<float>(value < 0 ? 0 : (value > 127 ? 127 : value)) / 127.0f;
    const auto set = [](float& field, const float to, bool& moved) {
        if (field != to) {
            field = to;
            moved = true;
        }
    };
    switch (cc) {
    case 20:
        if (sceneEnabled) {
            const auto response = conductor_scene::forSceneCc(value);
            if (response.apply) {
                set(controls.color, response.color, changes.color);
            }
        }
        break;
    case 21: set(controls.density, level, changes.density); break;
    case 22: set(controls.accent, level, changes.accent); break;
    case 23: set(controls.vary, level, changes.vary); break;
    case 24:
        if (value == 127) {
            controls.actionNew = controls.actionNew >= 1048576 ? 0 : controls.actionNew + 1;
            changes.actionNew = true;
        }
        break;
    default:
        break;
    }
    return changes;
}

}  // namespace downspout::bassgen
