#pragma once

#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>

namespace downspout::dapple {

// One cycle of a waveform as a ring of cells evolved by reaction-diffusion: a Swift-Hohenberg equation with a cap on
// the damping of high harmonics (edge), a position-dependent drive (focus) and a slow recovery field v (unrest).
//
//     du/dt = rate (L u + focus cos(x) u + asymmetry u^2 - u^3 - unrest v)
//     dv/dt = rate kRecovery (u - v)
//
// L acts on each harmonic h of the ring:
//
//     d(h) = ((1 - (h/harmonic)^2) / width)^2
//     L(h) = drive - d / (1 + d / cap) + i turn(h),   cap = max(drive, 0) + 1/edge
//     turn(h) = drift h^3 / (1 + drift h^3 / kDriftLimit)
//
// The prototype is scripts/turing-wave-prototype.py; docs/design.md explains the choices.

inline constexpr std::size_t kRing = 256;        // cells; more than 4 x kHarmonics, so the cubic term cannot alias
inline constexpr std::size_t kHarmonics = 63;
inline constexpr double kRecovery = 0.2;
inline constexpr double kDriftLimit = 5.0;

using Spectrum = std::array<std::complex<double>, kHarmonics + 1>;   // [0] is the mean, held at 0
using Ring = std::array<double, kRing>;

struct Settings {
    double harmonic  = 5.0;
    double drive     = 0.5;
    double width     = 1.0;
    double asymmetry = 0.5;
    double rate      = 20.0;   // per second
    double drift     = 0.0;
    double focus     = 0.5;
    double edge      = 0.0;
    double unrest    = 0.0;

    bool operator==(const Settings&) const = default;
};

// L(h), before the rate.
[[nodiscard]] std::complex<double> growth(const Settings& s, std::size_t harmonic) noexcept;

// Steps needed to cross `seconds` without losing accuracy (see docs/design.md for the measurement behind it).
[[nodiscard]] int substepsFor(const Settings& s, double seconds) noexcept;

// The ring's values for a spectrum.
void ringOf(const Spectrum& u, Ring& out) noexcept;

class Pattern {
public:
    // A random mixture of harmonics falling as 1/h, scaled so its largest value is `level`.
    void start(std::uint64_t seed, double level) noexcept;
    void clear() noexcept;

    // Advances by `seconds` in `substeps` second-order exponential Runge-Kutta steps (ETD2RK).
    void advance(const Settings& s, double seconds, int substeps) noexcept;

    [[nodiscard]] const Spectrum& spectrum() const noexcept { return u_; }
    [[nodiscard]] double level() const noexcept;   // RMS of the ring

private:
    void prepare(const Settings& s, double dt) noexcept;
    void rest(const Spectrum& u, const Spectrum& v, Spectrum& out) const noexcept;

    Spectrum u_ {};
    Spectrum v_ {};
    Spectrum exp_ {}, a1_ {}, a2_ {};
    Settings prepared_ {};
    double preparedDt_ = 0.0;
};

}  // namespace downspout::dapple
