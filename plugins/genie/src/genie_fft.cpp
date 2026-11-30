#include "genie_fft.hpp"

#include "genie_dsp.hpp"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace genie {

void Fft::prepare(std::size_t size)
{
    if (size < 2 || (size & (size - 1)) != 0)
        throw std::invalid_argument("Fft size must be a power of two >= 2");
    size_ = size;
    bitrev_.assign(size, 0);
    std::size_t bits = 0;
    while ((std::size_t{1} << bits) < size)
        ++bits;
    for (std::size_t i = 0; i < size; ++i) {
        std::size_t r = 0;
        for (std::size_t b = 0; b < bits; ++b)
            if (i & (std::size_t{1} << b))
                r |= std::size_t{1} << (bits - 1 - b);
        bitrev_[i] = r;
    }
    twiddles_.resize(size / 2);
    for (std::size_t k = 0; k < size / 2; ++k) {
        const double a = -2.0 * kPi * static_cast<double>(k) / static_cast<double>(size);
        twiddles_[k] = {std::cos(a), std::sin(a)};
    }
}

void Fft::transform(std::complex<double>* data, bool inverse) const
{
    for (std::size_t i = 0; i < size_; ++i)
        if (i < bitrev_[i])
            std::swap(data[i], data[bitrev_[i]]);
    for (std::size_t len = 2; len <= size_; len <<= 1) {
        const std::size_t half = len / 2;
        const std::size_t step = size_ / len;
        for (std::size_t start = 0; start < size_; start += len) {
            for (std::size_t k = 0; k < half; ++k) {
                std::complex<double> w = twiddles_[k * step];
                if (inverse)
                    w = std::conj(w);
                const std::complex<double> u = data[start + k];
                const std::complex<double> v = data[start + k + half] * w;
                data[start + k] = u + v;
                data[start + k + half] = u - v;
            }
        }
    }
}

void Fft::forward(std::complex<double>* data) const { transform(data, false); }

void Fft::inverse(std::complex<double>* data) const
{
    transform(data, true);
    const double scale = 1.0 / static_cast<double>(size_);
    for (std::size_t i = 0; i < size_; ++i)
        data[i] *= scale;
}

} // namespace genie
