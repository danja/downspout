// plugins/gremlin/include/GremlinMechanism.hpp
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace flues::gremlin {

// A struck body with three independently damped, inharmonic modes.
class GremlinMechanism {
    struct Partial {
        float x = 0, y = 0, cosine = 0, sine = 0;

        void strike(float hz, float seconds, float rate, float strength) {
            const float angle = 6.2831853f * std::min(hz / rate, 0.43f);
            const float decay = std::exp(-1.0f / (seconds * rate));
            cosine = decay * std::cos(angle);
            sine = decay * std::sin(angle);
            x = x * 0.25f + strength;
            y *= 0.25f;
        }

        float tick() {
            const float next = cosine * x - sine * y;
            y = sine * x + cosine * y;
            x = next;
            return y;
        }
    };

    struct Profile {
        float hz, middle, high, decay, speed;
        std::array<float, 4> accents;
    };

    // Shard, Servo, Spray, Collapse, Ring, Vapor.
    static constexpr std::array<Profile, 6> profiles {{
        {530, 2.71f, 5.37f, 0.055f,  7, {1, 0.25f, 0.64f, 0.12f}},
        {126, 3.13f, 6.47f, 0.034f, 13, {1, 0.48f, 0.78f, 0.44f}},
        {980, 1.47f, 3.81f, 0.018f, 19, {1, 0.38f, 0.12f, 0.72f}},
        { 74, 2.34f, 7.19f, 0.125f,  3, {1, 0.08f, 0.18f, 0.62f}},
        {360, 2.09f, 4.83f, 0.230f,  4, {1, 0.15f, 0.59f, 0.28f}},
        {710, 1.04f, 2.57f, 0.160f,  2, {1, 0.52f, 0.22f, 0.74f}}
    }};

    // Keep the delay and glitch random sequence independent of the strikes.
    float random() {
        seed_ = seed_ * 1664525u + 1013904223u;
        return static_cast<float>(seed_ >> 8) / 8388608.0f - 1.0f;
    }

public:
    explicit GremlinMechanism(float rate) : rate_(rate) {}

    void reseed(std::uint32_t seed) { seed_ = seed; }
    void trigger() { phase_ = 1; step_ = 0; }

    float process(int mode, bool gate, float frequency, float velocity, float speed,
                  float chaos, float spread, float damping, float noise) {
        const auto& p = profiles[static_cast<std::size_t>(mode)];
        if (gate && phase_ >= 1) {
            phase_ -= 1;
            const float variation = 0.20f + 0.50f * chaos;
            const float hit = p.accents[step_] * (1 + variation * random());
            step_ = (step_ + 1) % p.accents.size();
            jitter_ = 1 + variation * random();
            const float body = p.hz * std::clamp(std::sqrt(frequency / 260.0f), 0.6f, 2.0f);
            const float decay = p.decay * (1.45f - damping);
            // Moving the strike point changes the balance of the upper modes.
            const float position = random() * (0.42f + 0.46f * spread);
            const float edge = 0.22f + 0.88f * velocity;
            body_.strike(body, decay, rate_, hit);
            middle_.strike(body * p.middle, decay * 0.67f, rate_, hit * edge * (0.79f + position));
            high_.strike(body * p.high, decay * 0.32f, rate_, hit * edge * (0.62f - position));
            accent_ = hit;
            release_ = std::exp(-1.0f / (rate_ * decay * 0.6f));
        }
        if (gate)
            phase_ += p.speed * (0.45f + 1.75f * speed) * jitter_ / rate_;
        if (accent_ < 1.0e-12f) {
            body_ = middle_ = high_ = {};
            accent_ = 0;
            return 0;
        }
        accent_ *= release_;
        const float metal = body_.tick() + middle_.tick() + high_.tick();
        return std::tanh(metal + accent_ * noise);
    }

    float accent() const { return std::min(1.0f, accent_); }

private:
    Partial body_, middle_, high_;
    float rate_, phase_ = 0, jitter_ = 1, accent_ = 0, release_ = 0;
    std::size_t step_ = 0;
    std::uint32_t seed_ = 0x931c7e21u;
};

} // namespace flues::gremlin
