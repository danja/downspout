#pragma once

// Streaming filtered-noise synthesiser: the real-time form of DDSP's
// synths.FilteredNoise + core.frequency_filter at the host sample rate.
//
// DDSP (at the model rate, 16 kHz): uniform noise in [-1, 1]; per frame, the
// band magnitudes (linear in Hz from 0 to the model Nyquist) are taken as a
// zero-phase response, inverse-FFT'd, Hann-windowed and rotated into a causal
// linear-phase FIR (apply_window_to_impulse_response); each frame's block of
// noise is convolved with its own FIR and the tails overlap-add (fft_convolve).
//
// Here the same is done at the host rate:
//  * FIR length M = next power of two >= bands' native IR length (2*(bands-1)) scaled by
//    hostRate/modelRate; the response is sampled from the bands by linear
//    interpolation in Hz and is zero above the model Nyquist;
//  * the noise is scaled by sqrt(hostRate/modelRate) so the in-band power
//    spectral density equals DDSP's at the model rate;
//  * the output is delayed by latency() = M/2 samples (DDSP crops this group
//    delay offline; a streaming filter cannot, so the caller aligns other paths).
//
// Protocol: pushFrame() once per decoder frame with that frame's hop length,
// then render() up to that many samples before the next push. prepare() allocates;
// nothing else does.

#include "genie_fft.hpp"

#include <complex>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace genie {

class NoiseFilter {
public:
    void prepare(double hostRate, double modelRate, std::size_t bands, std::size_t maxHop);
    void reset();
    void seed(std::uint64_t s);

    // mags has `bands` entries (the prepared count). Filters hop fresh noise samples.
    void pushFrame(const float* mags, std::size_t hop);
    // Adds n samples to out.
    void render(float* out, std::size_t n);

    std::size_t latency() const { return irLength_ / 2; }
    std::size_t irLength() const { return irLength_; }

    // The causal linear-phase FIR for one frame (irLength() taps), exposed for tests.
    void designImpulse(const float* mags, double* ir);

private:
    float nextNoise();

    double hostRate_ = 48000.0;
    double modelRate_ = 16000.0;
    std::size_t bands_ = 65;
    std::size_t maxHop_ = 0;
    std::size_t irLength_ = 128;
    double noiseGain_ = 1.0;
    std::uint64_t rng_ = 0x9E3779B97F4A7C15ull;

    Fft irFft_;      // size irLength_
    Fft convFft_;    // size >= maxHop + irLength - 1
    std::vector<double> window_;
    std::vector<double> ir_;
    std::vector<std::complex<double>> irWork_;
    std::vector<std::complex<double>> irSpec_;
    std::vector<std::complex<double>> sigSpec_;

    std::vector<float> ring_;   // power-of-two size
    std::size_t mask_ = 0;
    std::size_t readPos_ = 0;
    std::size_t ready_ = 0;     // samples pushed but not yet rendered
};

} // namespace genie
