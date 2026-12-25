#include "dapple_pattern.hpp"

#include "dapple_fft.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::dapple {

namespace {

using Complex = std::complex<double>;
constexpr double kTwoPi = 6.28318530717958647692;

const RealFft<kRing>& fft()
{
    static const RealFft<kRing> instance;
    return instance;
}

const Ring& cosine()
{
    static const Ring table = [] {
        Ring t {};
        for (std::size_t i = 0; i < kRing; ++i) t[i] = std::cos(kTwoPi * static_cast<double>(i) / static_cast<double>(kRing));
        return t;
    }();
    return table;
}

Complex mul(const Complex a, const Complex b) noexcept
{
    return {a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real()};
}

// splitmix64, as in the prototype, so both start from the same pattern.
double uniform(const std::uint64_t seed, const std::uint64_t i) noexcept
{
    std::uint64_t z = seed * 0xD1342543DE82EF95ull + (i + 1) * 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return static_cast<double>((z ^ (z >> 31)) >> 11) / 9007199254740992.0;
}

}  // namespace

Complex growth(const Settings& s, const std::size_t harmonic) noexcept
{
    const double h = static_cast<double>(harmonic);
    const double ratio = h / s.harmonic;
    const double edge = (1.0 - ratio * ratio) / s.width;
    double damping = edge * edge;
    if (s.edge > 0.0) damping /= 1.0 + damping / (std::max(s.drive, 0.0) + 1.0 / s.edge);
    double turn = s.drift * h * h * h;
    turn /= 1.0 + std::fabs(turn) / kDriftLimit;
    return {s.drive - damping, turn};
}

int substepsFor(const Settings& s, const double seconds) noexcept
{
    const double speed = s.rate * (std::fabs(s.drive) + s.focus + s.asymmetry * s.asymmetry + s.unrest + 1.0);
    return std::max(1, static_cast<int>(std::ceil(speed * seconds / 0.25)));
}

void ringOf(const Spectrum& u, Ring& out) noexcept
{
    fft().inverse(u.data(), u.size(), out.data());
}

void Pattern::clear() noexcept
{
    u_.fill({});
    v_.fill({});
}

void Pattern::start(const std::uint64_t seed, const double level) noexcept
{
    clear();
    for (std::size_t h = 1; h <= kHarmonics; ++h)
        u_[h] = std::polar(1.0 / static_cast<double>(h), kTwoPi * uniform(seed, h));
    Ring ring;
    ringOf(u_, ring);
    double peak = 1e-12;
    for (const double x : ring) peak = std::max(peak, std::fabs(x));
    for (auto& c : u_) c *= level / peak;
}

double Pattern::level() const noexcept
{
    double sum = 0.0;
    for (const auto& c : u_) sum += std::norm(c);
    return std::sqrt(2.0 * sum);
}

void Pattern::prepare(const Settings& s, const double dt) noexcept
{
    if (dt == preparedDt_ && s == prepared_) return;
    prepared_ = s;
    preparedDt_ = dt;
    for (std::size_t h = 0; h <= kHarmonics; ++h) {
        const Complex z = growth(s, h) * s.rate * dt;
        const Complex e = std::exp(z);
        exp_[h] = e;
        if (std::abs(z) < 1e-3) {
            a1_[h] = dt * (1.0 + z / 2.0 + z * z / 6.0);
            a2_[h] = dt * (0.5 + z / 6.0 + z * z / 24.0);
        } else {
            a1_[h] = dt * (e - 1.0) / z;
            a2_[h] = dt * (e - 1.0 - z) / (z * z);
        }
    }
}

void Pattern::rest(const Spectrum& u, const Spectrum& v, Spectrum& out) const noexcept
{
    Ring ring;
    ringOf(u, ring);
    const Ring& bias = cosine();
    const double focus = prepared_.focus, asymmetry = prepared_.asymmetry;
    for (std::size_t i = 0; i < kRing; ++i) {
        const double x = ring[i];
        ring[i] = x * (focus * bias[i] + x * (asymmetry - x));
    }
    fft().forward(ring.data(), out.data(), out.size());
    out[0] = 0.0;
    for (std::size_t h = 1; h <= kHarmonics; ++h) out[h] = prepared_.rate * (out[h] - prepared_.unrest * v[h]);
}

void Pattern::advance(const Settings& s, const double seconds, const int substeps) noexcept
{
    const double dt = seconds / substeps;
    prepare(s, dt);
    const double keep = std::exp(-s.rate * kRecovery * dt);
    Spectrum first, second, mid, after;
    for (int step = 0; step < substeps; ++step) {
        rest(u_, v_, first);
        for (std::size_t h = 0; h <= kHarmonics; ++h) {
            mid[h] = mul(exp_[h], u_[h]) + mul(a1_[h], first[h]);
            after[h] = keep * v_[h] + (1.0 - keep) * 0.5 * (u_[h] + mid[h]);
        }
        rest(mid, after, second);
        double sum = 0.0;
        for (std::size_t h = 0; h <= kHarmonics; ++h) {
            const Complex next = mid[h] + mul(a2_[h], second[h] - first[h]);
            v_[h] = keep * v_[h] + (1.0 - keep) * 0.5 * (u_[h] + next);
            u_[h] = next;
            sum += std::norm(next) + std::norm(v_[h]);
        }
        // A pattern this small is silent; clearing it keeps denormals out. The other side catches a blow-up.
        if (!(sum > 1e-30) || !(sum < 1e6)) {
            clear();
            return;
        }
    }
}

}  // namespace downspout::dapple
