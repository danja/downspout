#pragma once

// Request counters: one-shot actions (Randomise, Clear, Panic, Speak, Write...)
// exposed as ordinary automatable integer parameters.
//
// Why not kParameterIsTrigger: DPF's VST3 bridge never passes a trigger
// parameter's value to the plugin (DistrhoPluginVST3.cpp skips
// isParameterOutputOrTrigger() on every input path), and a 1-then-0 pulse on an
// ordinary parameter can be merged by the host into its last value.
//
// Contract:
//   - the panel writes the next count for each press (RequestCounter::next());
//   - the plugin stores every host value with set() and calls take() once per
//     processed block, firing the action when it returns true;
//   - the first value take() sees is only adopted as the baseline, so a host
//     restoring a saved project (whatever count it saved) fires nothing.
//     A value restored into an instance that is already running counts as a press.

#include <algorithm>
#include <atomic>
#include <cmath>

namespace downspout {

inline constexpr int kMaxRequestCount = 1048576;

class RequestCounter {
public:
    // A host or panel value (any float; rounded and clamped to the counter range).
    void set(const float value) noexcept
    {
        const float finite = std::isfinite(value) ? value : 0.0f;
        value_.store(std::clamp(static_cast<int>(std::lround(finite)), 0, kMaxRequestCount), std::memory_order_relaxed);
    }

    [[nodiscard]] float value() const noexcept { return static_cast<float>(value_.load(std::memory_order_relaxed)); }

    // True once for each change since the last call; the first call only adopts the baseline.
    [[nodiscard]] bool take() noexcept
    {
        const int current = value_.load(std::memory_order_relaxed);
        if (handled_ < 0) {
            handled_ = current;
            return false;
        }
        if (current == handled_)
            return false;
        handled_ = current;
        return true;
    }

    // The value a panel sends for one more press, given the current one (wraps to 1).
    [[nodiscard]] static float next(const float current) noexcept
    {
        const int now = std::isfinite(current) ? std::clamp(static_cast<int>(std::lround(current)), 0, kMaxRequestCount) : 0;
        return static_cast<float>(now % kMaxRequestCount + 1);
    }

private:
    std::atomic<int> value_ {0};
    int handled_ = -1;  // -1: no block processed yet
};

}  // namespace downspout
