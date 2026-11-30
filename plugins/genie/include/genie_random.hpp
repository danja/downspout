#pragma once

// Portable deterministic randomness for Genie's genome operators.
//
// Mutation and weight perturbation must regenerate bit-identically from a seed on
// every platform (a preset stores seeds, not weights), so nothing here uses
// <random>'s distributions, whose outputs differ between standard libraries.
//   splitmix64    seeding / hashing a seed into a stream (Vigna)
//   xoshiro256**  the generator (Blackman & Vigna)
//   gaussian()    Box-Muller on two 53-bit uniforms, both outputs used
// std::log/sqrt/cos are correctly rounded enough on all targets for the tests'
// tolerance; perturbation hashes are pinned in the tests to catch drift.

#include <cmath>
#include <cstdint>

namespace genie {

inline std::uint64_t splitmix64(std::uint64_t& state)
{
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

class Rng {
public:
    explicit Rng(std::uint64_t seed = 0) { reseed(seed); }

    // Raw state, for checking against the reference implementation.
    static Rng fromState(std::uint64_t a, std::uint64_t b, std::uint64_t c, std::uint64_t d)
    {
        Rng r;
        r.s_[0] = a; r.s_[1] = b; r.s_[2] = c; r.s_[3] = d;
        return r;
    }

    void reseed(std::uint64_t seed)
    {
        std::uint64_t sm = seed;
        for (auto& w : s_)
            w = splitmix64(sm);
        haveSpare_ = false;
    }

    std::uint64_t next()
    {
        const std::uint64_t result = rotl(s_[1] * 5, 7) * 9;
        const std::uint64_t t = s_[1] << 17;
        s_[2] ^= s_[0];
        s_[3] ^= s_[1];
        s_[1] ^= s_[2];
        s_[0] ^= s_[3];
        s_[2] ^= t;
        s_[3] = rotl(s_[3], 45);
        return result;
    }

    // [0, 1), 53 bits.
    double uniform() { return static_cast<double>(next() >> 11) * 0x1.0p-53; }
    double uniform(double lo, double hi) { return lo + (hi - lo) * uniform(); }

    // [0, n) for n > 0; rejection sampling avoids modulo bias.
    std::uint64_t below(std::uint64_t n)
    {
        const std::uint64_t limit = UINT64_MAX - UINT64_MAX % n;
        std::uint64_t x;
        do
            x = next();
        while (x >= limit);
        return x % n;
    }

    double gaussian()
    {
        if (haveSpare_) {
            haveSpare_ = false;
            return spare_;
        }
        double u1;
        do
            u1 = uniform();
        while (u1 <= 0.0);
        const double u2 = uniform();
        const double r = std::sqrt(-2.0 * std::log(u1));
        const double a = 2.0 * 3.14159265358979323846 * u2;
        spare_ = r * std::sin(a);
        haveSpare_ = true;
        return r * std::cos(a);
    }

private:
    static std::uint64_t rotl(std::uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
    std::uint64_t s_[4] = {};
    double spare_ = 0.0;
    bool haveSpare_ = false;
};

} // namespace genie
