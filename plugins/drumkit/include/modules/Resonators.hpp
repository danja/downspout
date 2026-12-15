// Resonators.hpp
// Shared extra resonators and shapers for the drumkit voices (v0.2): a six-mode modal bank, a tuned feedback comb,
// a wavefolder, a decimator and a ring modulator. Every voice only runs these when its control is above zero, so
// the defaults leave the original voices untouched.

#ifndef DRUMKIT_RESONATORS_HPP
#define DRUMKIT_RESONATORS_HPP

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace downspout::drumkit {

// Mode frequency ratios (to the fundamental).
//  Membrane: ideal circular membrane (zeros of the Bessel functions, 01 11 21 02 31 12).
//  Bar: free-free uniform bar (wood/metal bars: marimba, xylophone before tuning).
//  Bell: hum, prime, minor third, fifth, nominal, upper partial of a church bell.
//  Gong and Cymbal: dense inharmonic sets for plates.
enum class Material : std::uint8_t { Membrane, Bar, Bell, Gong, Cymbal };

inline const std::array<float, 6>& materialRatios(const Material material)
{
    static constexpr std::array<float, 6> membrane {1.0f, 1.594f, 2.136f, 2.296f, 2.653f, 2.918f};
    static constexpr std::array<float, 6> bar {1.0f, 2.756f, 5.404f, 8.933f, 13.344f, 18.637f};
    static constexpr std::array<float, 6> bell {0.5f, 1.0f, 1.183f, 1.506f, 2.0f, 2.514f};
    static constexpr std::array<float, 6> gong {1.0f, 1.52f, 2.27f, 2.91f, 3.73f, 4.47f};
    static constexpr std::array<float, 6> cymbal {1.0f, 1.47f, 2.09f, 2.56f, 3.34f, 4.19f};
    switch (material) {
    case Material::Membrane: return membrane;
    case Material::Bar: return bar;
    case Material::Bell: return bell;
    case Material::Gong: return gong;
    case Material::Cymbal: return cymbal;
    }
    return membrane;
}

// Counts quiet samples so a ringing tail can stop (and zero its state) instead of decaying into denormals.
class QuietGate {
public:
    void wake() { quiet_ = 0; active_ = true; }
    // Returns false once the signal has stayed below the floor for `hold` samples.
    bool update(const float level, const std::uint32_t hold = 2048)
    {
        if (!active_)
            return false;
        if (std::fabs(level) > 1.0e-5f) {
            quiet_ = 0;
            return true;
        }
        if (++quiet_ >= hold)
            active_ = false;
        return active_;
    }
    void reset() { quiet_ = 0; active_ = false; }
    [[nodiscard]] bool active() const { return active_; }

private:
    std::uint32_t quiet_ = 0;
    bool active_ = false;
};

// Six decaying-sine resonators. A strike rings every mode at unit amplitude (impulse-invariant form, input scaled by
// sin w); a continuous drive is scaled by 2(1 - r) per mode so it rings at about unity gain at resonance. Higher
// modes decay faster with `damping`; `tilt` weights the upper modes down.
class ModalBank {
public:
    explicit ModalBank(const float sampleRate = 48000.0f) : sampleRate_(sampleRate) {}

    void configure(const float fundamental, const Material material, const float decaySeconds,
                   const float damping, const float tilt)
    {
        const auto& ratios = materialRatios(material);
        float weightSum = 0.0f;
        for (std::size_t k = 0; k < kModes; ++k) {
            Mode& mode = modes_[k];
            const float freq = fundamental * ratios[k];
            mode.enabled = freq > 20.0f && freq < sampleRate_ * 0.45f;
            if (!mode.enabled)
                continue;
            const float w = 6.28318530718f * freq / sampleRate_;
            const float decay = std::max(0.005f, decaySeconds / (1.0f + damping * static_cast<float>(k) * 1.5f));
            const float r = std::exp(-6.9077553f / (decay * sampleRate_));  // -60 dB after `decay`
            mode.c1 = 2.0f * r * std::cos(w);
            mode.c2 = r * r;
            mode.strike = std::sin(w);
            mode.couple = 2.0f * (1.0f - r);
            mode.weight = 1.0f / (1.0f + tilt * static_cast<float>(k) * 0.9f);
            weightSum += mode.weight;
        }
        const float norm = weightSum > 0.0f ? 1.6f / weightSum : 0.0f;
        for (Mode& mode : modes_)
            mode.weight *= norm;
    }

    void strike(const float amount)
    {
        impulse_ += amount;
        gate_.wake();
    }

    float process(const float drive)
    {
        if (!gate_.active() && std::fabs(drive) < 1.0e-6f)
            return 0.0f;
        if (std::fabs(drive) >= 1.0e-6f)
            gate_.wake();
        float out = 0.0f;
        for (Mode& mode : modes_) {
            if (!mode.enabled)
                continue;
            const float in = impulse_ * mode.strike + drive * mode.couple;
            const float y = in + mode.c1 * mode.y1 - mode.c2 * mode.y2;
            mode.y2 = mode.y1;
            mode.y1 = y;
            out += y * mode.weight;
        }
        impulse_ = 0.0f;
        if (!std::isfinite(out)) {
            reset();
            return 0.0f;
        }
        if (!gate_.update(out))
            reset();
        return out;
    }

    [[nodiscard]] bool active() const { return gate_.active(); }

    void reset()
    {
        for (Mode& mode : modes_)
            mode.y1 = mode.y2 = 0.0f;
        impulse_ = 0.0f;
        gate_.reset();
    }

private:
    static constexpr std::size_t kModes = 6;
    struct Mode {
        bool enabled = false;
        float c1 = 0.0f, c2 = 0.0f, strike = 0.0f, couple = 0.0f, weight = 0.0f;
        float y1 = 0.0f, y2 = 0.0f;
    };
    float sampleRate_;
    std::array<Mode, kModes> modes_ {};
    float impulse_ = 0.0f;
    QuietGate gate_;
};

// A tuned feedback comb (a tube, a pipe, a spring tank): feedback is set from a ring time (-60 dB) so the tail lasts
// as long at any pitch, with a one-pole lowpass in the loop. The buffer is sized at construction (outside the audio
// thread) for 20 Hz.
class CombResonator {
public:
    explicit CombResonator(const float sampleRate = 48000.0f)
        : sampleRate_(sampleRate)
        , buffer_(static_cast<std::size_t>(sampleRate / 20.0f) + 4, 0.0f)
    {
    }

    void configure(const float freq, const float ringSeconds, const float damping)
    {
        const float maxDelay = static_cast<float>(buffer_.size() - 3);
        delay_ = std::clamp(sampleRate_ / std::max(20.0f, freq), 2.0f, maxDelay);
        feedback_ = std::pow(10.0f, -3.0f * delay_ / (std::max(0.02f, ringSeconds) * sampleRate_));
        damping_ = std::clamp(damping, 0.0f, 0.95f);
    }

    float process(const float input)
    {
        if (!gate_.active() && std::fabs(input) < 1.0e-6f)
            return 0.0f;
        if (std::fabs(input) >= 1.0e-6f)
            gate_.wake();
        const std::size_t size = buffer_.size();
        float readPos = static_cast<float>(write_) - delay_;
        while (readPos < 0.0f)
            readPos += static_cast<float>(size);
        const std::size_t i0 = static_cast<std::size_t>(readPos) % size;
        const std::size_t i1 = (i0 + 1) % size;
        const float frac = readPos - std::floor(readPos);
        const float delayed = buffer_[i0] + (buffer_[i1] - buffer_[i0]) * frac;
        lowpass_ += (1.0f - damping_) * (delayed - lowpass_);
        float y = input + feedback_ * lowpass_;
        if (!std::isfinite(y)) {
            reset();
            return 0.0f;
        }
        buffer_[write_] = y;
        write_ = (write_ + 1) % size;
        if (!gate_.update(delayed, static_cast<std::uint32_t>(delay_) + 2048u))
            reset();
        return delayed;
    }

    [[nodiscard]] bool active() const { return gate_.active(); }

    void reset()
    {
        std::fill(buffer_.begin(), buffer_.end(), 0.0f);
        lowpass_ = 0.0f;
        write_ = 0;
        gate_.reset();
    }

private:
    float sampleRate_;
    std::vector<float> buffer_;
    std::size_t write_ = 0;
    float delay_ = 100.0f;
    float feedback_ = 0.0f;
    float damping_ = 0.2f;
    float lowpass_ = 0.0f;
    QuietGate gate_;
};

// Sine wavefolder: drives the signal round a sine so loud peaks fold back into new harmonics. Blends in with amount.
inline float waveFold(const float x, const float amount)
{
    const float gain = 1.0f + amount * 7.0f;
    const float folded = std::sin(x * gain * 1.5707963f);
    const float mix = std::min(1.0f, amount * 2.5f);
    return x + (folded - x) * mix;
}

// Sample-and-hold decimation plus bit reduction.
class Decimator {
public:
    float process(const float x, const float amount)
    {
        const float step = 1.0f + amount * amount * 48.0f;
        counter_ += 1.0f;
        if (counter_ >= step) {
            counter_ = counter_ > 1.0e8f ? 0.0f : counter_ - step;  // after reset: take this sample, then hold
            const float levels = std::pow(2.0f, 14.0f - amount * 11.0f);
            held_ = std::round(x * levels) / levels;
        }
        return held_;
    }
    void reset() { counter_ = 1.0e9f; held_ = 0.0f; }

private:
    float counter_ = 1.0e9f;
    float held_ = 0.0f;
};

// Sine ring modulator.
class RingModulator {
public:
    explicit RingModulator(const float sampleRate = 48000.0f) : sampleRate_(sampleRate) {}
    float process(const float x, const float freq, const float depth)
    {
        phase_ += freq / sampleRate_;
        phase_ -= std::floor(phase_);
        const float carrier = std::sin(6.28318530718f * phase_);
        return x * (1.0f - depth) + x * carrier * depth;
    }
    void reset() { phase_ = 0.0f; }

private:
    float sampleRate_;
    float phase_ = 0.0f;
};

}  // namespace downspout::drumkit

#endif  // DRUMKIT_RESONATORS_HPP
