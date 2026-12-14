#pragma once

#include "drumgen_core_types.hpp"
#include "drumgen_rng.hpp"

#include <cstdint>

// Randomise: a new genre, mix and seed drawn from ranges that keep a usable groove (a kick and backbeat that
// are always there, hats that are not swamped). Style, bars, resolution, kit, channel, Vary, the Conductor and
// the Automaton are left alone: they describe the session, not the groove.
namespace downspout::drumgen {

[[nodiscard]] inline Controls randomiseControls(const Controls& current, const std::uint32_t entropy) noexcept
{
    Rng rng;
    rng.seed(entropy ^ 0xA5A5F00Du);
    const auto between = [&rng](const float lo, const float hi) {
        const float v = lo + (hi - lo) * rng.nextFloat();
        return static_cast<float>(static_cast<int>(v * 100.0f + 0.5f)) / 100.0f;   // whole percent, as the panel shows
    };
    Controls next = current;
    int genre = rng.nextInt(0, static_cast<int>(GenreId::count) - 1);
    if (genre == static_cast<int>(current.genre) && rng.nextFloat() < 0.7f) {
        genre = (genre + rng.nextInt(1, static_cast<int>(GenreId::count) - 1)) % static_cast<int>(GenreId::count);
    }
    next.genre = static_cast<GenreId>(genre);
    next.density = between(0.38f, 0.82f);
    next.variation = between(0.15f, 0.60f);
    next.fill = between(0.15f, 0.60f);
    next.kickAmt = between(0.60f, 0.95f);
    next.backbeatAmt = between(0.22f, 0.70f);
    next.hatAmt = between(0.55f, 0.95f);
    next.auxAmt = between(0.10f, 0.60f);
    next.tomAmt = between(0.15f, 0.55f);
    next.metalAmt = between(0.15f, 0.45f);
    next.seed = 1u + rng.nextU32() % 65535u;
    if (next.seed == current.seed) {
        next.seed = next.seed % 65535u + 1u;
    }
    return next;
}

}  // namespace downspout::drumgen
