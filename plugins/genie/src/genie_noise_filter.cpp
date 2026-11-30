#include "genie_noise_filter.hpp"

#include "genie_dsp.hpp"

#include <algorithm>
#include <cmath>

namespace genie {

namespace {

std::size_t nextPow2(std::size_t n)
{
    std::size_t p = 1;
    while (p < n)
        p <<= 1;
    return p;
}

} // namespace

void NoiseFilter::prepare(double hostRate, double modelRate, std::size_t bands, std::size_t maxHop)
{
    hostRate_ = hostRate > 0.0 ? hostRate : 48000.0;
    modelRate_ = modelRate > 0.0 ? modelRate : 16000.0;
    bands_ = std::max<std::size_t>(bands, 2);
    maxHop_ = std::max<std::size_t>(maxHop, 1);

    const double nativeIr = 2.0 * static_cast<double>(bands_ - 1);   // 128 for 65 bands
    irLength_ = std::max<std::size_t>(nextPow2(static_cast<std::size_t>(
                    std::ceil(nativeIr * hostRate_ / modelRate_ - 1e-9))), 4);
    noiseGain_ = std::sqrt(hostRate_ / modelRate_);

    irFft_.prepare(irLength_);
    convFft_.prepare(nextPow2(maxHop_ + irLength_ - 1));

    // tf.signal.hann_window (periodic), rotated like apply_window_to_impulse_response
    // (window_size == ir_size): the causal IR is fftshift(window * fftshift... ) which is
    // equivalent to ir_causal[n] = zero_phase[(n - M/2) mod M] * hann[n].
    window_.resize(irLength_);
    for (std::size_t n = 0; n < irLength_; ++n)
        window_[n] = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(n) / static_cast<double>(irLength_));
    ir_.assign(irLength_, 0.0);
    irWork_.assign(irLength_, {});
    irSpec_.assign(convFft_.size(), {});
    sigSpec_.assign(convFft_.size(), {});

    ring_.assign(nextPow2(2 * maxHop_ + irLength_), 0.0f);
    mask_ = ring_.size() - 1;
    reset();
}

void NoiseFilter::reset()
{
    std::fill(ring_.begin(), ring_.end(), 0.0f);
    readPos_ = 0;
    ready_ = 0;
}

void NoiseFilter::seed(std::uint64_t s) { rng_ = s ? s : 0x9E3779B97F4A7C15ull; }

float NoiseFilter::nextNoise()
{
    // xorshift64*, top 24 bits -> uniform in [-1, 1).
    rng_ ^= rng_ >> 12;
    rng_ ^= rng_ << 25;
    rng_ ^= rng_ >> 27;
    const std::uint64_t r = rng_ * 0x2545F4914F6CDD1Dull;
    return static_cast<float>(static_cast<double>(r >> 40) * (2.0 / 16777216.0) - 1.0);
}

void NoiseFilter::designImpulse(const float* mags, double* ir)
{
    const std::size_t m = irLength_;
    const double binHz = hostRate_ / static_cast<double>(m);
    const double bandHz = 0.5 * modelRate_ / static_cast<double>(bands_ - 1);
    // Real, even zero-phase response on all m bins.
    for (std::size_t k = 0; k <= m / 2; ++k) {
        const double pos = static_cast<double>(k) * binHz / bandHz;
        double h = 0.0;
        if (pos <= static_cast<double>(bands_ - 1)) {
            const std::size_t i = static_cast<std::size_t>(pos);
            const double frac = pos - static_cast<double>(i);
            const double a = mags[i];
            const double b = i + 1 < bands_ ? mags[i + 1] : a;
            h = a + (b - a) * frac;
        }
        irWork_[k] = {h, 0.0};
        if (k > 0 && k < m / 2)
            irWork_[m - k] = {h, 0.0};
    }
    irFft_.inverse(irWork_.data());
    for (std::size_t n = 0; n < m; ++n)
        ir[n] = irWork_[(n + m - m / 2) % m].real() * window_[n];
}

void NoiseFilter::pushFrame(const float* mags, std::size_t hop)
{
    hop = std::min(hop, maxHop_);
    if (hop == 0)
        return;
    designImpulse(mags, ir_.data());

    const std::size_t n = convFft_.size();
    for (std::size_t i = 0; i < n; ++i) {
        irSpec_[i] = {i < irLength_ ? ir_[i] : 0.0, 0.0};
        sigSpec_[i] = {i < hop ? static_cast<double>(nextNoise()) * noiseGain_ : 0.0, 0.0};
    }
    convFft_.forward(irSpec_.data());
    convFft_.forward(sigSpec_.data());
    for (std::size_t i = 0; i < n; ++i)
        sigSpec_[i] *= irSpec_[i];
    convFft_.inverse(sigSpec_.data());

    // Overlap-add the full convolution (hop + M - 1 samples) after what is already pending.
    const std::size_t len = hop + irLength_ - 1;
    const std::size_t start = readPos_ + ready_;
    for (std::size_t i = 0; i < len; ++i)
        ring_[(start + i) & mask_] += static_cast<float>(sigSpec_[i].real());
    ready_ += hop;
    // Guard the ring: if a caller pushes without rendering, older output is the casualty, not memory.
    ready_ = std::min(ready_, ring_.size() - irLength_);
}

void NoiseFilter::render(float* out, std::size_t n)
{
    for (std::size_t i = 0; i < n; ++i) {
        float& slot = ring_[readPos_ & mask_];
        out[i] += slot;
        slot = 0.0f;
        ++readPos_;
    }
    ready_ = ready_ > n ? ready_ - n : 0;
}

} // namespace genie
