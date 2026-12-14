#pragma once

#include "bassgen_core_types.hpp"

#include <cstdint>

// Randomise: a new sound for the line from one seed. It sets the generation's character (Genre, Scale,
// Density, Hold, Accent, Color, Seed, Swing, Slide; Repeat back to Auto) within musical ranges and leaves
// what belongs to the song alone: Root (the key), Length, Register, Step grid, Style, Offset, Vary, the
// output channel and every MIDI-input setting.
namespace downspout::bassgen {

namespace randomise_detail {

struct Hash {
    std::uint32_t state;
    std::uint32_t next() noexcept
    {
        state += 0x9e3779b9u;
        std::uint32_t z = state;
        z = (z ^ (z >> 16)) * 0x85ebca6bu;
        z = (z ^ (z >> 13)) * 0xc2b2ae35u;
        return z ^ (z >> 16);
    }
    float unit() noexcept { return static_cast<float>(next() >> 8) / 16777216.0f; }
    float range(const float lo, const float hi) noexcept { return lo + (hi - lo) * unit(); }
};

// Quantised to whole percent, as the panel and the host show them.
[[nodiscard]] inline float percent(const float v) noexcept
{
    return static_cast<float>(static_cast<int>(v * 100.0f + 0.5f)) / 100.0f;
}

}  // namespace randomise_detail

[[nodiscard]] inline Controls randomiseControls(const Controls& current, const std::uint32_t seed) noexcept
{
    using randomise_detail::percent;
    randomise_detail::Hash h {seed * 2654435761u + 0x1234567u};
    Controls c = current;

    c.genre = static_cast<GenreId>(h.next() % static_cast<std::uint32_t>(GenreId::count));
    // Common bass scales most of the time, any scale now and then.
    static constexpr ScaleId kCommon[] = {ScaleId::minor, ScaleId::minor, ScaleId::dorian, ScaleId::phrygian,
                                          ScaleId::pentMinor, ScaleId::blues, ScaleId::major, ScaleId::mixolydian,
                                          ScaleId::harmonicMinor};
    c.scale = h.unit() < 0.8f ? kCommon[h.next() % (sizeof(kCommon) / sizeof(kCommon[0]))]
                              : static_cast<ScaleId>(h.next() % static_cast<std::uint32_t>(ScaleId::count));
    c.density = percent(h.range(0.30f, 0.75f));
    c.hold = percent(h.range(0.15f, 0.70f));
    c.accent = percent(h.range(0.25f, 0.80f));
    c.color = percent(h.range(0.15f, 0.85f));
    c.seed = 1u + h.next() % 65535u;
    c.repeat = RepeatId::autoMode;
    c.swing = h.unit() < 0.6f ? 0.0f : percent(h.range(0.20f, 0.60f));
    if (c.genre == GenreId::acid) {
        c.slide = percent(h.range(0.15f, 0.45f));
    } else {
        c.slide = h.unit() < 0.7f ? 0.0f : percent(h.range(0.05f, 0.25f));
    }
    return c;
}

}  // namespace downspout::bassgen
