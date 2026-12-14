#pragma once

#include <cmath>

namespace downspout::bassgen {

// Panel selectors list their items from index 0, but not every parameter starts at 0: the MIDI output
// channel is 1-16. Each selector names the parameter value of its first item, and these two functions
// convert between the shown item and the parameter value (framework-free so the core tests cover them).
inline constexpr int kMidiChannelSelectorFirstValue = 1;

[[nodiscard]] inline int selectorItemForValue(const int firstValue, const int count, const float value)
{
    const int item = static_cast<int>(std::lround(value)) - firstValue;
    return item < 0 ? 0 : (item > count - 1 ? count - 1 : item);
}

[[nodiscard]] inline float selectorValueForItem(const int firstValue, const int count, const int item)
{
    const int clamped = item < 0 ? 0 : (item > count - 1 ? count - 1 : item);
    return static_cast<float>(clamped + firstValue);
}

}  // namespace downspout::bassgen
