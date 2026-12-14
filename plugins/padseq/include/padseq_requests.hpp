#pragma once

// PadSeq's one-shots (Randomise, Clear/Panic and the eight trigger-note
// columns) as request counters. The processor keeps its 0->1 edge semantics,
// which the Launchpad buttons also use; the bridge turns each counter change
// into one 1-then-0 pulse inside the plugin, once per block. See
// downspout/request_counter.hpp for why these are not kParameterIsTrigger.

#include "downspout/request_counter.hpp"
#include "padseq_core.hpp"
#include "padseq_params.hpp"

#include <array>
#include <cstdint>

namespace downspout::padseq {

inline constexpr std::size_t kRequestCount = 2 + kGridWidth;

// The request slot of a parameter, or -1 for an ordinary parameter.
[[nodiscard]] constexpr int requestSlotFor(const std::uint32_t index) noexcept
{
    if (index == static_cast<std::uint32_t>(ParamId::randomise))
        return 0;
    if (index == static_cast<std::uint32_t>(ParamId::clear))
        return 1;
    const auto triggerBase = static_cast<std::uint32_t>(ParamId::triggerStart);
    if (index >= triggerBase && index < triggerBase + static_cast<std::uint32_t>(kGridWidth))
        return 2 + static_cast<int>(index - triggerBase);
    return -1;
}

[[nodiscard]] constexpr std::uint32_t requestParameterFor(const std::size_t slot) noexcept
{
    if (slot == 0)
        return static_cast<std::uint32_t>(ParamId::randomise);
    if (slot == 1)
        return static_cast<std::uint32_t>(ParamId::clear);
    return static_cast<std::uint32_t>(ParamId::triggerStart) + static_cast<std::uint32_t>(slot - 2);
}

class RequestBridge {
public:
    // Stores a host value; false when `index` is not a request parameter.
    bool set(const std::uint32_t index, const float value) noexcept
    {
        const int slot = requestSlotFor(index);
        if (slot < 0)
            return false;
        counters_[static_cast<std::size_t>(slot)].set(value);
        return true;
    }

    [[nodiscard]] float value(const std::uint32_t index) const noexcept
    {
        const int slot = requestSlotFor(index);
        return slot < 0 ? 0.0f : counters_[static_cast<std::size_t>(slot)].value();
    }

    // Call once per block before processing: every changed counter is one press.
    void apply(Processor& processor) noexcept
    {
        for (std::size_t slot = 0; slot < counters_.size(); ++slot) {
            if (!counters_[slot].take())
                continue;
            const std::uint32_t index = requestParameterFor(slot);
            processor.setParameter(index, 1.0f);
            processor.setParameter(index, 0.0f);
        }
    }

private:
    std::array<RequestCounter, kRequestCount> counters_ {};
};

} // namespace downspout::padseq
