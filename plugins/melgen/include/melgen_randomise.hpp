#pragma once

#include "melgen_core_types.hpp"
#include "melgen_rng.hpp"

#include <cstdint>

// Randomise: a new phrase design (period, contour, answer) and line shape, drawn from ranges that keep a singable
// line, plus a new seed. Root, scale, register, loop and phrase length, step grid, channel, Follow, Vary and the
// Conductor are left alone: they describe the session, not the tune.
namespace downspout::melgen {

[[nodiscard]] inline Controls randomiseControls(const Controls& current, const std::uint32_t entropy) noexcept
{
    Rng rng;
    rng.seed(entropy ^ 0x3C6EF372u);
    const auto between = [&rng](const float lo, const float hi) {
        const float v = lo + (hi - lo) * rng.nextFloat();
        return static_cast<float>(static_cast<int>(v * 100.0f + 0.5f)) / 100.0f;   // whole percent, as the panel shows
    };
    Controls next = current;
    next.period = static_cast<PeriodId>(rng.nextInt(0, static_cast<int>(PeriodId::count) - 1));
    next.contour = static_cast<ContourId>(rng.nextInt(0, static_cast<int>(ContourId::count) - 1));
    next.answer = static_cast<AnswerId>(rng.nextInt(0, static_cast<int>(AnswerId::count) - 1));
    next.density = between(0.30f, 0.75f);
    next.rest = between(0.05f, 0.40f);
    next.hold = between(0.20f, 0.80f);
    next.accent = between(0.25f, 0.70f);
    next.structure = between(0.35f, 0.90f);
    next.range = between(0.20f, 0.70f);
    next.leap = between(0.10f, 0.50f);
    next.inertia = between(0.0f, 0.70f);
    next.cadence = between(0.35f, 0.95f);
    next.color = between(0.10f, 0.70f);
    next.seed = 1u + rng.nextU32() % 65535u;
    if (next.seed == current.seed) {
        next.seed = next.seed % 65535u + 1u;
    }
    return next;
}

}  // namespace downspout::melgen
