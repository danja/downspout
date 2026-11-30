#pragma once

// Minimal radix-2 complex FFT for Genie's per-frame noise filters. Sizes are
// powers of two up to a few thousand, run 50 times a second per voice, so a
// plain iterative implementation with precomputed twiddles is enough.
// prepare() allocates; forward()/inverse() do not.

#include <complex>
#include <cstddef>
#include <vector>

namespace genie {

class Fft {
public:
    // size must be a power of two >= 2.
    void prepare(std::size_t size);
    std::size_t size() const { return size_; }

    // In place. inverse() includes the 1/N scale.
    void forward(std::complex<double>* data) const;
    void inverse(std::complex<double>* data) const;

private:
    void transform(std::complex<double>* data, bool inverse) const;

    std::size_t size_ = 0;
    std::vector<std::size_t> bitrev_;
    std::vector<std::complex<double>> twiddles_;  // exp(-2*pi*i*k/N), k < N/2
};

} // namespace genie
