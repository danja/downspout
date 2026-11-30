#include "energise_quantise.hpp"

#include "energise_rng.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::energise {
namespace {

// A target on the loop boundary is the next pass's downbeat, not a hit in the
// discarded tail. Keep sourceTime untouched so the editor still shows where the
// hit came from.
[[nodiscard]] double wrapToLoop(const double time, const double length, const double step) noexcept
{
    if (!(length > 0.0))
        return std::max(0.0, time);
    double wrapped = std::fmod(std::max(0.0, time), length);
    if (wrapped < 0.0)
        wrapped += length;
    const double snap = std::min(0.002, step * 0.25);
    if (wrapped < snap || length - wrapped < snap)
        return 0.0;
    return std::min(wrapped, length - 1e-6);
}

}  // namespace

void quantiseEvents(std::vector<DrumEvent>& events,
                    const GrooveMap& groove,
                    const RenderSettings& settings,
                    const std::uint32_t seed,
                    const double captureSeconds)
{
    const double step = gridStepSeconds(groove);
    const double swingShift = settings.swing * step * 0.5;
    Rng rng {};
    rng.seed(hashSeed(seed, 0x5A17u));

    for (DrumEvent& event : events) {
        const double index = std::round((event.sourceTime - groove.phaseSec) / step);
        double target = groove.phaseSec + index * step;
        if (settings.swing > 0.0f && static_cast<long long>(index) % 2 != 0)
            target += swingShift;
        const auto cls = static_cast<std::size_t>(event.primary);
        target += static_cast<double>(settings.classOffsetsMs[cls]) * 0.001;

        const double strength = event.ghost ? settings.ghostStrength : settings.quantiseStrength;
        double quantised = event.sourceTime + strength * (target - event.sourceTime);
        if (settings.humanise > 0.0f)
            quantised += static_cast<double>(rng.nextSigned()) * settings.humanise * step * 0.25;
        event.quantisedTime = wrapToLoop(quantised, captureSeconds, step);
    }
}

}  // namespace downspout::energise
