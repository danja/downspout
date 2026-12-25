#pragma once

#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace downspout::dapple {

// Real FFT of a power-of-two length N, done as a complex FFT of N/2. No allocation.
// inverse() is unnormalised: out[n] = sum over all N bins of X[k] exp(+2 pi i k n / N), so a bin X[h] = c gives
// 2 |c| cos(...). forward() divides by N, so forward(inverse(X)) == X.
template <std::size_t N>
class RealFft {
public:
    static constexpr std::size_t kHalf = N / 2;
    using Complex = std::complex<double>;

    RealFft()
    {
        std::size_t bits = 0;
        while ((std::size_t{1} << bits) < kHalf) ++bits;
        for (std::size_t i = 0; i < kHalf; ++i) {
            std::size_t r = 0;
            for (std::size_t b = 0; b < bits; ++b)
                if (i & (std::size_t{1} << b)) r |= std::size_t{1} << (bits - 1 - b);
            reversed_[i] = static_cast<std::uint16_t>(r);
        }
        for (std::size_t i = 0; i < kHalf; ++i)
            twiddle_[i] = std::polar(1.0, -2.0 * kPi * static_cast<double>(i) / static_cast<double>(N));
    }

    // bins: X[0..count-1], the rest taken as zero; count <= N/2. X[0] must be real.
    void inverse(const Complex* bins, const std::size_t count, double* out) const noexcept
    {
        std::array<Complex, kHalf> z;
        const auto at = [&](const std::size_t k) { return k < count ? bins[k] : Complex{}; };
        for (std::size_t k = 0; k < kHalf; ++k) {
            const Complex a = at(k);
            const Complex b = std::conj(at(kHalf - k));
            const Complex even = a + b;
            const Complex odd = mul(a - b, std::conj(twiddle_[k]));
            z[k] = {even.real() - odd.imag(), even.imag() + odd.real()};
        }
        transform<true>(z);
        for (std::size_t i = 0; i < kHalf; ++i) {
            out[2 * i] = z[i].real();
            out[2 * i + 1] = z[i].imag();
        }
    }

    // Writes X[0..count-1], count <= N/2.
    void forward(const double* in, Complex* bins, const std::size_t count) const noexcept
    {
        std::array<Complex, kHalf> z;
        for (std::size_t i = 0; i < kHalf; ++i) z[i] = {in[2 * i], in[2 * i + 1]};
        transform<false>(z);
        const double scale = 0.5 / static_cast<double>(N);
        for (std::size_t k = 0; k < count; ++k) {
            const Complex a = z[k];
            const Complex b = std::conj(z[(kHalf - k) % kHalf]);
            const Complex odd = mul(a - b, twiddle_[k]);
            const Complex even = a + b;
            bins[k] = {scale * (even.real() + odd.imag()), scale * (even.imag() - odd.real())};
        }
    }

private:
    static constexpr double kPi = 3.14159265358979323846;

    // std::complex's operator* checks for NaN, which is slow here.
    static Complex mul(const Complex a, const Complex b) noexcept
    {
        return {a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real()};
    }

    template <bool Inverse>
    void transform(std::array<Complex, kHalf>& z) const noexcept
    {
        for (std::size_t i = 0; i < kHalf; ++i)
            if (reversed_[i] > i) std::swap(z[i], z[reversed_[i]]);
        for (std::size_t size = 2; size <= kHalf; size *= 2) {
            const std::size_t half = size / 2;
            const std::size_t stride = N / size;
            for (std::size_t j = 0; j < half; ++j) {
                const Complex w = Inverse ? std::conj(twiddle_[j * stride]) : twiddle_[j * stride];
                for (std::size_t i = j; i < kHalf; i += size) {
                    const Complex t = mul(z[i + half], w);
                    z[i + half] = z[i] - t;
                    z[i] += t;
                }
            }
        }
    }

    std::array<std::uint16_t, kHalf> reversed_ {};
    std::array<Complex, kHalf> twiddle_ {};
};

}  // namespace downspout::dapple
