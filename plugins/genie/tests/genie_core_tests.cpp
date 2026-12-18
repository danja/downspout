// Genie portable core tests. Expected values come from the DDSP formulas and from
// constants read out of the DDSP-VST .tflite graphs (docs/design.md), not from
// the code under test.

#include "genie_adapter.hpp"
#include "genie_breeder.hpp"
#include "genie_dsp.hpp"
#include "genie_effects.hpp"
#include "genie_engine.hpp"
#include "genie_params.hpp"
#include "genie_fft.hpp"
#include "genie_genome.hpp"
#include "genie_harmonic_bank.hpp"
#include "genie_instrument.hpp"
#include "genie_library.hpp"
#include "genie_model.hpp"
#include "genie_noise_filter.hpp"
#include "genie_random.hpp"
#include "genie_session.hpp"

#include "json.hpp"

#include <downspout/test_assert.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <memory>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <iterator>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace {

bool near(double a, double b, double tol) { return std::fabs(a - b) <= tol; }

void testScaling()
{
    // f0: the graph computes 440 * 2^((s*127 - 69)/12).
    for (float midi : {21.0f, 60.0f, 69.0f, 96.5f}) {
        const float s = midi / 127.0f;
        const double expected = 440.0 * std::pow(2.0, (s * 127.0 - 69.0) / 12.0);
        assert(near(genie::unscaleF0(s), expected, expected * 1e-6));
        assert(near(genie::scaleF0Hz(genie::unscaleF0(s)), s, 1e-6));
    }
    assert(genie::scaleF0Hz(0.0f) == 0.0f);
    // power: db/80 + 1.
    assert(near(genie::scaleDb(-80.0f), 0.0, 1e-7));
    assert(near(genie::scaleDb(0.0f), 1.0, 1e-7));
    assert(near(genie::scaleDb(-20.0f), 0.75, 1e-7));
    assert(near(genie::unscaleDb(0.75f), -20.0, 1e-5));
}

void testExpSigmoid()
{
    // 2 * sigmoid(x)^ln(10) + 1e-7.
    assert(near(genie::expSigmoid(0.0f), 2.0 * std::pow(0.5, std::log(10.0)) + 1e-7, 1e-7));
    assert(near(genie::expSigmoid(-60.0f), 1e-7, 1e-12));
    assert(near(genie::expSigmoid(60.0f), 2.0, 1e-6));
    const double x = 1.3, s = 1.0 / (1.0 + std::exp(-x));
    assert(near(genie::expSigmoid(static_cast<float>(x)), 2.0 * std::pow(s, std::log(10.0)) + 1e-7, 1e-6));
}

void testNormalizeHarmonics()
{
    // f0 = 1000 Hz, cutoff 8000: harmonics 1..7 survive, 8 (= 8000, ">=") and above are zeroed.
    std::vector<float> d(60, 0.5f);
    genie::normalizeHarmonics(d.data(), d.size(), 1000.0f, 8000.0f);
    double sum = 0.0;
    for (std::size_t k = 0; k < d.size(); ++k) {
        if (k < 7) assert(near(d[k], 1.0 / 7.0, 1e-6));
        else assert(d[k] == 0.0f);
        sum += d[k];
    }
    assert(near(sum, 1.0, 1e-6));
    // f0 above the cutoff: everything is zeroed and the 1e-7 divisor leaves zeros, not NaN.
    std::vector<float> z(60, 0.5f);
    genie::normalizeHarmonics(z.data(), z.size(), 9000.0f, 8000.0f);
    for (float v : z) assert(v == 0.0f);
}

void testSinCycles()
{
    double worst = 0.0;
    for (int i = -200000; i <= 200000; ++i) {
        const double x = i * 1.0e-4 + 0.123;   // spans -20..20 cycles, off-grid
        worst = std::max(worst, std::fabs(genie::sinCycles(x) - std::sin(2.0 * genie::kPi * x)));
    }
    std::printf("  sinCycles max error %.3g\n", worst);
    assert(worst < 2e-7);
    // Large phases (long notes) must not lose the fold.
    assert(near(genie::sinCycles(1.0e6 + 0.25), 1.0, 1e-6));
}

void testFftAgainstDft()
{
    std::mt19937 rng(3);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    for (std::size_t n : {2u, 8u, 64u, 512u, 2048u}) {
        std::vector<std::complex<double>> x(n), X(n);
        for (auto& v : x) v = {u(rng), u(rng)};
        for (std::size_t k = 0; k < n; ++k) {
            std::complex<double> acc = 0.0;
            for (std::size_t t = 0; t < n; ++t) {
                const double a = -2.0 * genie::kPi * static_cast<double>(k * t % n) / static_cast<double>(n);
                acc += x[t] * std::complex<double>(std::cos(a), std::sin(a));
            }
            X[k] = acc;
        }
        genie::Fft fft;
        fft.prepare(n);
        std::vector<std::complex<double>> y = x;
        fft.forward(y.data());
        for (std::size_t k = 0; k < n; ++k) assert(std::abs(y[k] - X[k]) < 1e-9 * static_cast<double>(n));
        fft.inverse(y.data());
        for (std::size_t t = 0; t < n; ++t) assert(std::abs(y[t] - x[t]) < 1e-12 * static_cast<double>(n));
    }
    bool threw = false;
    try { genie::Fft f; f.prepare(48); } catch (const std::exception&) { threw = true; }
    assert(threw);
}

// Peak amplitude of the component at f Hz. Callers use a whole number of seconds and integer
// frequencies, so f falls exactly on a bin and the rectangular DFT is exact (no scalloping).
double toneAmplitude(const std::vector<float>& x, double sr, double f)
{
    std::complex<double> acc = 0.0;
    for (std::size_t n = 0; n < x.size(); ++n) {
        const double a = -2.0 * genie::kPi * f * static_cast<double>(n) / sr;
        acc += static_cast<double>(x[n]) * std::complex<double>(std::cos(a), std::sin(a));
    }
    return 2.0 * std::abs(acc) / static_cast<double>(x.size());
}

std::vector<float> renderBank(genie::HarmonicBank& bank, std::size_t n, std::size_t block = 4096)
{
    std::vector<float> out(n, 0.0f);
    for (std::size_t i = 0; i < n; i += block)
        bank.render(out.data() + i, std::min(block, n - i));
    return out;
}

void testHarmonicLevels()
{
    genie::HarmonicBank bank;
    bank.prepare(48000.0);
    const float amps[] = {0.5f, 0.25f, 0.1f, 0.05f, 0.02f};
    bank.setTarget(220.0f, amps, 5, 0);
    const auto out = renderBank(bank, 48000);
    for (int k = 0; k < 5; ++k)
        assert(near(toneAmplitude(out, 48000.0, 220.0 * (k + 1)), amps[k], 1e-5));
    assert(toneAmplitude(out, 48000.0, 1320.0) < 1e-5);   // partial 6 was never set
    assert(toneAmplitude(out, 48000.0, 330.0) < 1e-5);    // nothing between harmonics
}

void testHostNyquistCut()
{
    // 16 kHz host, f0 3000: partial 3 (9000 Hz) is above Nyquist and must not alias to 7000 Hz.
    genie::HarmonicBank bank;
    bank.prepare(16000.0);
    const float amps[] = {0.5f, 0.5f, 0.5f};
    bank.setTarget(3000.0f, amps, 3, 0);
    const auto out = renderBank(bank, 16000);
    assert(near(toneAmplitude(out, 16000.0, 3000.0), 0.5, 1e-5));
    assert(near(toneAmplitude(out, 16000.0, 6000.0), 0.5, 1e-5));
    assert(toneAmplitude(out, 16000.0, 7000.0) < 1e-6);
}

void testLinearRamp()
{
    // f = sr/4: the output at n = 0 mod 4 is the amplitude itself (phase (n+1)/4 cycles, sin = 1).
    genie::HarmonicBank bank;
    bank.prepare(48000.0);
    const float one = 1.0f;
    bank.setTarget(12000.0f, &one, 1, 100);
    const auto out = renderBank(bank, 200, 7);
    for (std::size_t n = 0; n < 200; n += 4) {
        const double expected = n < 100 ? static_cast<double>(n + 1) / 100.0 : 1.0;
        assert(near(out[n], expected, 2e-6));
    }
    // A ramp to zero ends exactly silent, not at a float residue.
    const float down = 0.0f;
    bank.setTarget(12000.0f, &down, 1, 37);
    renderBank(bank, 37);
    assert(bank.silent());
    const auto tail = renderBank(bank, 64);
    for (float v : tail) assert(v == 0.0f);
}

void testBankBlockSizeInvariance()
{
    // Frames every 960 samples with changing pitch and partials; any host block size gives
    // bit-identical output.
    auto run = [](std::size_t block) {
        genie::HarmonicBank bank;
        bank.prepare(48000.0);
        std::vector<float> out(960 * 20, 0.0f);
        std::size_t pos = 0;
        for (int frame = 0; frame < 20; ++frame) {
            float amps[8];
            for (int k = 0; k < 8; ++k) amps[k] = 0.1f * static_cast<float>((frame + k) % 5) / (k + 1);
            bank.setTarget(110.0f + 17.0f * static_cast<float>(frame % 7), amps, 8, 960);
            std::size_t left = 960;
            while (left > 0) {
                const std::size_t n = std::min(block, left);
                bank.render(out.data() + pos, n);
                pos += n;
                left -= n;
            }
        }
        return out;
    };
    const auto ref = run(960);
    for (std::size_t block : {1u, 7u, 64u, 4096u})
        assert(run(block) == ref);
}

void testGlideAndRatios()
{
    genie::HarmonicBank bank;
    bank.prepare(48000.0);
    const float a = 0.5f;
    bank.setTarget(200.0f, &a, 1, 0);
    renderBank(bank, 4800);
    bank.setTarget(400.0f, &a, 1, 960);
    const auto glide = renderBank(bank, 960, 13);
    // Phase stays continuous through the glide: a step can never exceed the slope bound.
    double worst = 0.0;
    for (std::size_t n = 1; n < glide.size(); ++n)
        worst = std::max(worst, std::fabs(static_cast<double>(glide[n] - glide[n - 1])));
    assert(worst <= 2.0 * genie::kPi * 400.0 / 48000.0 * 0.5 + 1e-6);
    assert(near(toneAmplitude(renderBank(bank, 48000), 48000.0, 400.0), 0.5, 1e-5));

    // Inharmonic ratios: partial 2 at 2.5 x f0.
    const float ratios[] = {1.0f, 2.5f};
    const float amps[] = {0.3f, 0.2f};
    bank.reset();
    bank.setPartialRatios(ratios, 2);
    bank.setTarget(200.0f, amps, 2, 0);
    const auto out = renderBank(bank, 48000);
    assert(near(toneAmplitude(out, 48000.0, 500.0), 0.2, 1e-5));
    assert(toneAmplitude(out, 48000.0, 400.0) < 1e-5);
}

void testNoiseImpulseMatchesDdsp()
{
    // At the model rate the FIR must be DDSP's frequency_impulse_response exactly:
    // ir[n] = hann_periodic[n] * irfft(mags)[(n - 64) mod 128], with
    // irfft(m)[j] = (m0 + m64 (-1)^j + 2 sum_{k=1}^{63} m_k cos(2 pi k j / 128)) / 128.
    genie::NoiseFilter nf;
    nf.prepare(16000.0, 16000.0, 65, 320);
    assert(nf.irLength() == 128 && nf.latency() == 64);
    std::mt19937 rng(5);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    std::vector<float> mags(65);
    for (auto& m : mags) m = u(rng);
    std::vector<double> ir(128);
    nf.designImpulse(mags.data(), ir.data());
    for (int n = 0; n < 128; ++n) {
        const int j = (n - 64 + 128) % 128;
        double z = mags[0] + mags[64] * ((j % 2) ? -1.0 : 1.0);
        for (int k = 1; k < 64; ++k) z += 2.0 * mags[k] * std::cos(2.0 * genie::kPi * k * j / 128.0);
        z /= 128.0;
        const double hann = 0.5 - 0.5 * std::cos(2.0 * genie::kPi * n / 128.0);
        assert(near(ir[n], hann * z, 1e-12));
    }
    // Flat response: a unit impulse at the latency.
    std::vector<float> flat(65, 1.0f);
    nf.designImpulse(flat.data(), ir.data());
    for (int n = 0; n < 128; ++n) assert(near(ir[n], n == 64 ? 1.0 : 0.0, 1e-12));
}

std::vector<float> renderNoise(double rate, const std::vector<float>& mags, int frames,
                               std::size_t block = 4096, std::uint64_t seed = 1)
{
    const std::size_t hop = static_cast<std::size_t>(rate / 50.0);
    genie::NoiseFilter nf;
    nf.prepare(rate, 16000.0, 65, hop);
    nf.seed(seed);
    std::vector<float> out(hop * static_cast<std::size_t>(frames), 0.0f);
    std::size_t pos = 0;
    for (int f = 0; f < frames; ++f) {
        nf.pushFrame(mags.data(), hop);
        for (std::size_t left = hop; left > 0;) {
            const std::size_t n = std::min(block, left);
            nf.render(out.data() + pos, n);
            pos += n;
            left -= n;
        }
    }
    return out;
}

void testNoiseLevelMatchesModelRate()
{
    // DDSP at 16 kHz with flat magnitude m outputs m * U(-1, 1): variance m^2 / 3. The host-rate
    // version band-limits to 8 kHz and scales by sqrt(rate/16000), so the variance must match.
    const std::vector<float> mags(65, 0.5f);
    for (double rate : {16000.0, 44100.0, 48000.0, 96000.0}) {
        const auto out = renderNoise(rate, mags, 500);   // 10 s
        double var = 0.0;
        for (std::size_t i = 2048; i < out.size(); ++i) var += static_cast<double>(out[i]) * out[i];
        var /= static_cast<double>(out.size() - 2048);
        std::printf("  noise variance at %.0f Hz: %.5f (DDSP %.5f)\n", rate, var, 0.25 / 3.0);
        assert(near(var, 0.25 / 3.0, 0.25 / 3.0 * 0.03));
    }
}

void testNoiseSpectralShape()
{
    // Bands 20..30 (2500..3750 Hz) at 1, the rest at 0.01: a 40 dB step. Nothing above 8 kHz.
    std::vector<float> mags(65, 0.01f);
    for (int b = 20; b <= 30; ++b) mags[b] = 1.0f;
    const double rate = 48000.0;
    const auto out = renderNoise(rate, mags, 500);
    const std::size_t n = 4096;
    genie::Fft fft;
    fft.prepare(n);
    std::vector<double> power(n / 2 + 1, 0.0);
    std::vector<std::complex<double>> buf(n);
    int blocks = 0;
    for (std::size_t start = 4096; start + n <= out.size(); start += n, ++blocks) {
        for (std::size_t i = 0; i < n; ++i) {
            const double w = 0.5 - 0.5 * std::cos(2.0 * genie::kPi * i / n);
            buf[i] = {out[start + i] * w, 0.0};
        }
        fft.forward(buf.data());
        for (std::size_t k = 0; k <= n / 2; ++k) power[k] += std::norm(buf[k]);
    }
    auto bandDb = [&](double lo, double hi) {
        double s = 0.0;
        int c = 0;
        for (std::size_t k = static_cast<std::size_t>(lo * n / rate); k <= static_cast<std::size_t>(hi * n / rate); ++k, ++c) s += power[k];
        return 10.0 * std::log10(s / c / blocks);
    };
    const double pass = bandDb(2900, 3300), stop = bandDb(5500, 6500), air = bandDb(9000, 20000);
    std::printf("  pass %.1f dB, stop %.1f dB, above 8 kHz %.1f dB\n", pass, stop, air);
    assert(near(pass - stop, 40.0, 1.5));
    assert(pass - air > 80.0);
}

void testNoiseStreaming()
{
    std::vector<float> mags(65);
    for (int b = 0; b < 65; ++b) mags[b] = 0.2f + 0.01f * static_cast<float>(b % 9);
    const auto ref = renderNoise(48000.0, mags, 20, 960);
    for (std::size_t block : {1u, 5u, 128u, 4096u}) assert(renderNoise(48000.0, mags, 20, block) == ref);
    assert(renderNoise(48000.0, mags, 20, 960, 1) == ref);
    assert(renderNoise(48000.0, mags, 20, 960, 2) != ref);
    // Latency: the first M/2 samples of a fresh filter are silent, then the noise arrives.
    genie::NoiseFilter nf;
    nf.prepare(48000.0, 16000.0, 65, 960);
    assert(nf.irLength() == 512 && nf.latency() == 256);
    std::vector<float> flat(65, 1.0f), out(960, 0.0f);
    nf.pushFrame(flat.data(), 960);
    nf.render(out.data(), 960);
    double early = 0.0, late = 0.0;
    for (std::size_t i = 0; i < 128; ++i) early += std::fabs(out[i]);
    for (std::size_t i = 384; i < 960; ++i) late += std::fabs(out[i]);
    assert(early < 1e-3 * late);
}

void testChirpMatchesPhaseSum()
{
    // Independent reference: DDSP's linear frequency resampling then cumulative phase.
    // Sample n (0-based) of a ramp from f0 to f1 over R samples has frequency f0 + (f1-f0)(n+1)/R,
    // and the output is a * sin(sum of 2*pi*f/sr up to and including n).
    const double sr = 48000.0, f0 = 200.0, f1 = 1300.0, a = 0.4;
    const int ramp = 960;
    genie::HarmonicBank bank;
    bank.prepare(sr);
    const float amp = static_cast<float>(a);
    bank.setTarget(static_cast<float>(f0), &amp, 1, 0);
    auto held = renderBank(bank, 1000);
    double phase = 0.0, worst = 0.0;
    for (int n = 0; n < 1000; ++n) {
        phase += 2.0 * genie::kPi * f0 / sr;
        worst = std::max(worst, std::fabs(held[n] - a * std::sin(phase)));
    }
    bank.setTarget(static_cast<float>(f1), &amp, 1, ramp);
    const auto glide = renderBank(bank, ramp + 500, 37);
    for (int n = 0; n < ramp + 500; ++n) {
        const double f = n < ramp ? f0 + (f1 - f0) * (n + 1) / ramp : f1;
        phase += 2.0 * genie::kPi * f / sr;
        worst = std::max(worst, std::fabs(glide[n] - a * std::sin(phase)));
    }
    std::printf("  chirp worst |error| vs phase sum %.3g\n", worst);
    assert(worst < 2e-5);
}

void testBankLongRunStable()
{
    // 60 s of a held chord: renormalisation keeps every partial's level exact.
    genie::HarmonicBank bank;
    bank.prepare(44100.0);
    const float amps[] = {0.3f, 0.2f, 0.1f, 0.05f};
    bank.setTarget(110.0f, amps, 4, 0);
    renderBank(bank, 44100 * 59, 333);
    const auto last = renderBank(bank, 44100, 333);
    for (int k = 0; k < 4; ++k) assert(near(toneAmplitude(last, 44100.0, 110.0 * (k + 1)), amps[k], 1e-5));
}

void testRetargetMidRamp()
{
    // A new frame arriving halfway through a glide must continue from where the pitch is,
    // and settle on the new target.
    genie::HarmonicBank bank;
    bank.prepare(48000.0);
    const float a = 0.5f;
    bank.setTarget(200.0f, &a, 1, 0);
    renderBank(bank, 960);
    bank.setTarget(400.0f, &a, 1, 960);
    const auto first = renderBank(bank, 480);
    bank.setTarget(300.0f, &a, 1, 960);
    const auto second = renderBank(bank, 960);
    // Continuity across the retarget: no step larger than the steepest slope (at <= 300 Hz).
    assert(std::fabs(second[0] - first.back()) <= 2.0 * genie::kPi * 300.0 / 48000.0 * 0.5 + 1e-5);
    assert(near(toneAmplitude(renderBank(bank, 48000), 48000.0, 300.0), 0.5, 1e-5));
}

// ---- decoder --------------------------------------------------------------------------

#ifndef GENIE_SOURCE_DIR
#error "GENIE_SOURCE_DIR must point at plugins/genie"
#endif

std::string sourcePath(const std::string& rel) { return std::string(GENIE_SOURCE_DIR) + "/" + rel; }

std::vector<std::uint8_t> readFile(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    assert(in.good());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// FIPS 180-4 SHA-256, test-only: proves a golden vector came from the model file under test.
std::string sha256Hex(const std::vector<std::uint8_t>& data)
{
    static const std::uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                          0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    std::vector<std::uint8_t> m = data;
    const std::uint64_t bits = static_cast<std::uint64_t>(data.size()) * 8;
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    for (int i = 7; i >= 0; --i) m.push_back(static_cast<std::uint8_t>(bits >> (8 * i)));
    auto rotr = [](std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    for (std::size_t off = 0; off < m.size(); off += 64) {
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = static_cast<std::uint32_t>(m[off + 4 * i]) << 24 | static_cast<std::uint32_t>(m[off + 4 * i + 1]) << 16
                 | static_cast<std::uint32_t>(m[off + 4 * i + 2]) << 8 | m[off + 4 * i + 3];
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t t1 = hh + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
            const std::uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    char out[65];
    for (int i = 0; i < 8; ++i) std::snprintf(out + 8 * i, 9, "%08x", h[i]);
    return std::string(out, 64);
}

void testSha256()
{
    assert(sha256Hex({'a', 'b', 'c'}) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    assert(sha256Hex({}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

void testHalfToFloat()
{
    assert(genie::halfToFloat(0x3c00) == 1.0f);
    assert(genie::halfToFloat(0xc000) == -2.0f);
    assert(genie::halfToFloat(0x7bff) == 65504.0f);
    assert(genie::halfToFloat(0x0001) == std::ldexp(1.0f, -24));     // smallest subnormal
    assert(genie::halfToFloat(0x03ff) == std::ldexp(1023.0f, -24));  // largest subnormal
    assert(genie::halfToFloat(0x8000) == 0.0f && std::signbit(genie::halfToFloat(0x8000)));
    assert(std::isinf(genie::halfToFloat(0x7c00)));
    assert(std::isnan(genie::halfToFloat(0x7e00)));
    assert(near(genie::halfToFloat(0x3555), 1.0 / 3.0, 1e-4));
}

const char* const kModelNames[] = {"bassoon", "clarinet", "flute", "melodica", "saxophone", "sitar",
                                   "trombone", "trumpet", "tuba", "violin", "vowels"};

void testAllModelsLoad()
{
    for (const char* name : kModelNames) {
        std::string err;
        const auto model = genie::Model::loadFile(sourcePath(std::string("models/") + name + ".gmodel"), &err);
        if (!model) std::printf("  %s: %s\n", name, err.c_str());
        assert(model);
        const auto& i = model->info();
        assert(i.sampleRate == 16000.0 && i.frameRate == 50.0);
        assert(i.harmonics == 60 && i.noiseBands == 65 && i.gruUnits == 512 && i.fcUnits == 256);
        assert(i.weightDtype == "f16" || i.weightDtype == "f32");   // either precision is valid
        assert(i.sourceFileSha256.size() == 64 && i.licence == "Apache-2.0");
    }
}

void testModelRejectsBadInput()
{
    std::string err;
    assert(!genie::Model::loadBytes({'N', 'O', 'P', 'E', 0, 0, 0, 0, 0, 0, 0, 0}, &err));
    assert(err.find("magic") != std::string::npos);
    auto bytes = readFile(sourcePath("models/violin.gmodel"));
    bytes.resize(bytes.size() / 2);
    assert(!genie::Model::loadBytes(bytes, &err));
    assert(err.find("truncated") != std::string::npos);
    assert(!genie::Model::loadFile(sourcePath("models/no-such-model.gmodel"), &err));
}

void testDecoderMatchesGolden()
{
    // Contract (docs/design.md): the C++ decoder matches the float64 NumPy reference run on the
    // same .gmodel within the golden's tolerance (1e-4).
    for (const char* name : {"violin", "sitar"}) {
        const auto modelBytes = readFile(sourcePath(std::string("models/") + name + ".gmodel"));
        const auto golden = nlohmann::json::parse(readFile(sourcePath(std::string("tests/data/") + name + ".golden.json")));
        if (golden.at("gmodel_sha256").get<std::string>() != sha256Hex(modelBytes)) {
            std::printf("  %s golden is stale: rerun plugins/genie/scripts/genie_build_models.sh\n", name);
            assert(false);
        }
        std::string err;
        const auto model = genie::Model::loadBytes(modelBytes, &err);
        assert(model);
        genie::DecoderState state(*model);
        genie::DecoderFrame frame;
        const double tol = golden.at("tolerance").get<double>();
        const auto& f0 = golden.at("f0_scaled");
        const std::size_t frames = f0.size();
        assert(frames >= 100);
        double worst = 0.0;
        for (std::size_t i = 0; i < frames; ++i) {
            const float f0s = f0[i].get<float>();
            model->step(state, f0s, golden["pw_scaled"][i].get<float>(), frame);
            genie::normalizeHarmonics(frame.harmonics.data(), model->info().harmonics, genie::unscaleF0(f0s),
                                      static_cast<float>(model->info().sampleRate * 0.5));
            worst = std::max(worst, std::fabs(frame.amplitude - golden["amps"][i].get<double>()));
            for (std::size_t k = 0; k < 60; ++k)
                worst = std::max(worst, std::fabs(frame.harmonics[k] - golden["harmonics"][i][k].get<double>()));
            for (std::size_t k = 0; k < 65; ++k)
                worst = std::max(worst, std::fabs(frame.noise[k] - golden["noise"][i][k].get<double>()));
        }
        std::printf("  %s: %zu frames, worst |error| %.3g (tolerance %.0e)\n", name, frames, worst, tol);
        assert(worst <= tol);
        // reset() really clears the recurrent state: replaying the first frame reproduces it.
        state.reset();
        model->step(state, f0[0].get<float>(), golden["pw_scaled"][0].get<float>(), frame);
        assert(near(frame.amplitude, golden["amps"][0].get<double>(), tol));
    }
}

// ---- instrument engine ----------------------------------------------------------------

std::shared_ptr<const genie::Model> violinModel()
{
    static std::shared_ptr<const genie::Model> model = [] {
        std::string err;
        auto m = genie::Model::loadFile(sourcePath("models/violin.gmodel"), &err);
        assert(m);
        return m;
    }();
    return model;
}

struct TimedEvent {
    std::size_t at;
    std::uint8_t a, b, c;
};

TimedEvent on(std::size_t at, int note, int vel = 100) { return {at, 0x90, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(vel)}; }
TimedEvent off(std::size_t at, int note) { return {at, 0x80, static_cast<std::uint8_t>(note), 0}; }
TimedEvent cc(std::size_t at, int num, int val) { return {at, 0xB0, static_cast<std::uint8_t>(num), static_cast<std::uint8_t>(val)}; }
TimedEvent bend(std::size_t at, int value14) { return {at, 0xE0, static_cast<std::uint8_t>(value14 & 0x7F), static_cast<std::uint8_t>(value14 >> 7)}; }

std::vector<float> play(genie::Instrument& inst, std::size_t total, std::vector<TimedEvent> events, std::size_t block = 512)
{
    std::stable_sort(events.begin(), events.end(), [](const TimedEvent& x, const TimedEvent& y) { return x.at < y.at; });
    std::vector<float> out(total, 0.0f);
    std::vector<genie::MidiEvent> blockEvents;
    std::size_t e = 0;
    for (std::size_t pos = 0; pos < total; pos += block) {
        const std::size_t n = std::min(block, total - pos);
        blockEvents.clear();
        while (e < events.size() && events[e].at < pos + n) {
            genie::MidiEvent m;
            m.offset = static_cast<std::uint32_t>(events[e].at - pos);
            m.data[0] = events[e].a;
            m.data[1] = events[e].b;
            m.data[2] = events[e].c;
            blockEvents.push_back(m);
            ++e;
        }
        inst.process(out.data() + pos, n, blockEvents.data(), blockEvents.size());
    }
    return out;
}

genie::Instrument makeInstrument(double sr = 48000.0, genie::InstrumentParams p = {})
{
    genie::Instrument inst;
    inst.prepare(sr);
    inst.setModel(violinModel());
    inst.setParams(p);
    return inst;
}

double rms(const std::vector<float>& x, std::size_t from, std::size_t to)
{
    double s = 0.0;
    for (std::size_t i = from; i < to; ++i) s += static_cast<double>(x[i]) * x[i];
    return std::sqrt(s / static_cast<double>(to - from));
}

double dbRatio(double a, double b) { return 20.0 * std::log10(a / b); }

// Frequency of the strongest component in [lo, hi] Hz, Hann-windowed, 0.25 Hz grid.
double peakFrequency(const std::vector<float>& x, double sr, std::size_t start, std::size_t len, double lo, double hi)
{
    double best = lo, bestMag = -1.0;
    for (double f = lo; f <= hi; f += 0.25) {
        std::complex<double> acc = 0.0;
        for (std::size_t n = 0; n < len; ++n) {
            const double w = 0.5 - 0.5 * std::cos(2.0 * genie::kPi * n / len);
            const double a = -2.0 * genie::kPi * f * static_cast<double>(n) / sr;
            acc += w * x[start + n] * std::complex<double>(std::cos(a), std::sin(a));
        }
        if (std::abs(acc) > bestMag) { bestMag = std::abs(acc); best = f; }
    }
    return best;
}

double relativeDifference(const std::vector<float>& a, const std::vector<float>& b)
{
    double d = 0.0, s = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        d += (static_cast<double>(a[i]) - b[i]) * (static_cast<double>(a[i]) - b[i]);
        s += static_cast<double>(a[i]) * a[i];
    }
    return std::sqrt(d / std::max(s, 1e-30));
}

void testInstrumentSilentWithoutNotes()
{
    auto inst = makeInstrument();
    const auto out = play(inst, 48000, {});
    for (float v : out) assert(v == 0.0f);
    assert(inst.activeVoices() == 0);
}

void testInstrumentPlaysPitchAndFrees()
{
    auto inst = makeInstrument();
    const auto out = play(inst, 48000 * 2, {on(0, 69), off(48000, 69)});
    const double f = peakFrequency(out, 48000.0, 19200, 19200, 400.0, 480.0);
    const double level = rms(out, 19200, 43200);
    std::printf("  A4: peak %.2f Hz, rms %.1f dBFS\n", f, 20.0 * std::log10(level));
    assert(near(f, 440.0, 0.5));
    assert(level > 0.01);
    // Release -80 dB over 250 ms plus two finishing frames: silent, exactly, well before 1.5 s.
    for (std::size_t i = 72000; i < out.size(); ++i) assert(out[i] == 0.0f);
    assert(inst.activeVoices() == 0);
}

void testInstrumentOnsetLatency()
{
    auto inst = makeInstrument();
    const std::size_t lat = inst.latencySamples();
    assert(lat == 256);   // 48 kHz: 512-tap noise FIR
    const auto out = play(inst, 4800, {on(123, 69)}, 4800);
    // Nothing before the note-on sample.
    for (std::size_t i = 0; i < 123; ++i) assert(out[i] == 0.0f);
    // latency is the noise FIR's group delay (its centre tap), where the harmonics also start.
    // The windowed linear-phase FIR pre-rings before it: measured at -33 dB against the
    // following frame; assert it stays at least 25 dB down.
    double ePre = 0.0, eMain = 0.0;
    for (std::size_t i = 123; i < 123 + lat; ++i) ePre += static_cast<double>(out[i]) * out[i];
    for (std::size_t i = 123 + lat; i < 123 + lat + 960; ++i) eMain += static_cast<double>(out[i]) * out[i];
    assert(eMain > 0.0);
    std::printf("  pre-ring before the group delay: %.1f dB\n", 10.0 * std::log10(ePre / eMain));
    assert(10.0 * std::log10(ePre / eMain) < -25.0);
}

std::vector<TimedEvent> busySequence()
{
    return {on(0, 60, 90), on(5000, 64, 70), on(9000, 67, 110), bend(12000, 12000), cc(15000, 64, 127),
            off(20000, 60), off(21000, 64), on(26000, 72, 60), cc(40000, 64, 0), bend(41000, 8192),
            off(50000, 67), off(52000, 72), on(60000, 55, 127), off(80000, 55)};
}

void testInstrumentBlockSizeInvariance()
{
    auto ref = [&] { auto inst = makeInstrument(); return play(inst, 100000, busySequence(), 512); }();
    for (std::size_t block : {1u, 37u, 4096u}) {
        auto inst = makeInstrument();
        assert(play(inst, 100000, busySequence(), block) == ref);
    }
}

void testInstrumentVelocityAndLoudness()
{
    auto level = [](genie::InstrumentParams p, int vel) {
        auto inst = makeInstrument(48000.0, p);
        const auto out = play(inst, 48000, {on(0, 69, vel)});
        return rms(out, 19200, 43200);
    };
    genie::InstrumentParams p;
    const double loud = level(p, 127), soft = level(p, 40);
    std::printf("  velocity 127 vs 40: %.1f dB\n", dbRatio(loud, soft));
    assert(dbRatio(loud, soft) > 6.0);
    p.velocitySens = 0.0f;
    assert(std::fabs(dbRatio(level(p, 127), level(p, 40))) < 0.5);
    genie::InstrumentParams quiet;
    quiet.loudnessDb = -30.0f;
    assert(dbRatio(level(genie::InstrumentParams{}, 100), level(quiet, 100)) > 6.0);
}

void testEveryParameterAudible()
{
    // Each parameter changed alone must change what is heard. A sequence that exercises every
    // control: two overlapping notes, a bend, a held third note and releases.
    const std::vector<TimedEvent> seq = {on(0, 62, 64), on(30000, 69, 64), bend(40000, 16383),
                                         off(50000, 62), on(55000, 66, 64), off(70000, 69), off(80000, 66)};
    auto render = [&](genie::InstrumentParams p) {
        auto inst = makeInstrument(48000.0, p);
        return play(inst, 110000, seq);
    };
    const auto base = render({});
    struct Change { const char* name; void (*apply)(genie::InstrumentParams&); };
    const Change changes[] = {
        {"voices", [](genie::InstrumentParams& p) { p.voices = 1; }},
        {"attack", [](genie::InstrumentParams& p) { p.attackMs = 600.0f; }},
        {"decay", [](genie::InstrumentParams& p) { p.decayMs = 1500.0f; p.sustain = 0.3f; }},
        {"sustain", [](genie::InstrumentParams& p) { p.sustain = 0.3f; }},
        {"release", [](genie::InstrumentParams& p) { p.releaseMs = 1500.0f; }},
        {"loudness", [](genie::InstrumentParams& p) { p.loudnessDb = -25.0f; }},
        {"velocitySens", [](genie::InstrumentParams& p) { p.velocitySens = 0.0f; }},
        {"tune", [](genie::InstrumentParams& p) { p.tuneCents = 50.0f; }},
        {"bendRange", [](genie::InstrumentParams& p) { p.bendRange = 7.0f; }},
        {"glide", [](genie::InstrumentParams& p) { p.glideMs = 400.0f; }},
        {"output", [](genie::InstrumentParams& p) { p.outputDb = 0.0f; }},
    };
    for (const Change& c : changes) {
        genie::InstrumentParams p;
        c.apply(p);
        const double d = relativeDifference(base, render(p));
        std::printf("  %-12s relative change %.3f\n", c.name, d);
        assert(d > 0.05);
    }
    // Exact checks where the effect is analytic.
    genie::InstrumentParams up;
    up.outputDb = 0.0f;
    const auto louder = render(up);
    assert(near(rms(louder, 10000, 100000) / rms(base, 10000, 100000), std::pow(10.0, 6.0 / 20.0), 1e-4));
    genie::InstrumentParams tuned;
    tuned.tuneCents = 100.0f;
    auto inst = makeInstrument(48000.0, tuned);
    const auto t = play(inst, 48000, {on(0, 69)});
    assert(near(peakFrequency(t, 48000.0, 19200, 19200, 440.0, 490.0), 466.16, 0.5));
    genie::InstrumentParams bent;
    bent.bendRange = 2.0f;
    auto inst2 = makeInstrument(48000.0, bent);
    const auto b = play(inst2, 48000, {bend(0, 16383), on(0, 69)});
    assert(near(peakFrequency(b, 48000.0, 19200, 19200, 470.0, 510.0), 440.0 * std::pow(2.0, 2.0 * 8191.0 / 8192.0 / 12.0), 0.5));
}

void testInstrumentVoiceStealing()
{
    genie::InstrumentParams p;
    p.voices = 4;
    auto inst = makeInstrument(48000.0, p);
    std::vector<TimedEvent> chord;
    for (int k = 0; k < 10; ++k) chord.push_back(on(static_cast<std::size_t>(k) * 100, 50 + 2 * k));
    const auto out = play(inst, 24000, chord);
    assert(inst.activeVoices() == 4);
    for (float v : out) assert(std::isfinite(v));
}

void testInstrumentMonoLegato()
{
    // A 600 ms attack makes a retrigger unmistakable: it would restart from silence.
    genie::InstrumentParams p;
    p.voices = 1;
    p.attackMs = 600.0f;
    auto inst = makeInstrument(48000.0, p);
    const auto out = play(inst, 120000, {on(0, 60), on(48000, 67), off(72000, 67), off(110000, 60)});
    assert(near(peakFrequency(out, 48000.0, 57600, 12000, 370.0, 410.0), 392.0, 0.6));
    assert(near(peakFrequency(out, 48000.0, 86400, 19200, 245.0, 280.0), 261.63, 0.6));
    assert(inst.activeVoices() == 1);

    // Legato keeps the envelope. The violin network itself dips on an abrupt f0 step (-64 dB for
    // one frame on a fifth; docs/design.md), so judge the envelope with the clarinet, whose
    // network barely reacts (-3.7 dB worst). Then the same change made as a retrigger (release,
    // new 600 ms attack) shows the measure discriminates.
    std::string err;
    static const auto clarinet = genie::Model::loadFile(sourcePath("models/clarinet.gmodel"), &err);
    assert(clarinet);
    auto worstDip = [&](const std::vector<TimedEvent>& seq) {
        genie::Instrument c;
        c.prepare(48000.0);
        c.setModel(clarinet);
        c.setParams(p);
        const auto o = play(c, 72000, seq);
        const double before = rms(o, 43200, 48000);
        double worst = 0.0;
        for (std::size_t w = 48000; w < 52800; w += 480) worst = std::min(worst, dbRatio(rms(o, w, w + 480), before));
        return worst;
    };
    const double legato = worstDip({on(0, 60), on(48000, 67)});
    const double retrigger = worstDip({on(0, 60), off(47999, 60), on(48000, 67)});
    std::printf("  worst 10 ms dip after the change (clarinet): legato %.1f dB, retrigger %.1f dB\n", legato, retrigger);
    assert(legato > -8.0);
    assert(retrigger < -30.0);
}

void testInstrumentSustainPedal()
{
    auto inst = makeInstrument();
    const auto out = play(inst, 48000 * 2, {cc(0, 64, 127), on(0, 69), off(14400, 69), cc(48000, 64, 0)});
    assert(rms(out, 33600, 43200) > 0.5 * rms(out, 9600, 14400));   // still held at 0.7-0.9 s
    for (std::size_t i = 48000 + 24000; i < out.size(); ++i) assert(out[i] == 0.0f);
}

void testInstrumentAllNotesOff()
{
    auto inst = makeInstrument();
    const auto soft = play(inst, 48000 * 2, {on(0, 69), on(0, 72), cc(24000, 123, 0)});
    assert(inst.activeVoices() == 0);
    for (std::size_t i = 24000 + 24000; i < soft.size(); ++i) assert(soft[i] == 0.0f);
    auto inst2 = makeInstrument();
    const auto hard = play(inst2, 48000, {on(0, 69), cc(24000, 120, 0)});
    for (std::size_t i = 24000; i < hard.size(); ++i) assert(hard[i] == 0.0f);
}

void testInstrumentResetKeepsPatch()
{
    genie::InstrumentParams p;
    p.attackMs = 5.0f;
    p.tuneCents = -20.0f;
    p.voices = 3;
    auto inst = makeInstrument(48000.0, p);
    play(inst, 24000, {on(0, 69)});
    inst.reset();
    assert(inst.activeVoices() == 0);
    assert(inst.params().attackMs == 5.0f && inst.params().tuneCents == -20.0f && inst.params().voices == 3);
    const auto after = play(inst, 4800, {});
    for (float v : after) assert(v == 0.0f);
    // After reset() the same input renders bit-identically (noise seeds restart).
    inst.reset();
    const auto first = play(inst, 24000, {on(0, 69), on(100, 72)});
    inst.reset();
    assert(play(inst, 24000, {on(0, 69), on(100, 72)}) == first);
}

void testInstrumentConditioning()
{
    auto render = [](genie::Conditioning c) {
        auto inst = makeInstrument();
        inst.setConditioning(c);
        return play(inst, 48000, {on(0, 69)});
    };
    const auto base = render({});
    genie::Conditioning shifted;
    shifted.f0ShiftSemitones = 12.0f;
    const auto s = render(shifted);
    // The network hears an octave up; the played pitch does not move, the timbre does.
    assert(near(peakFrequency(s, 48000.0, 19200, 19200, 400.0, 480.0), 440.0, 0.5));
    assert(relativeDifference(base, s) > 0.05);
    genie::Conditioning quieter;
    quieter.powerOffsetDb = -20.0f;
    assert(dbRatio(rms(base, 19200, 43200), rms(render(quieter), 19200, 43200)) > 6.0);
}

void testInstrumentFractionalHopRate()
{
    // 11025 Hz: 220.5 samples per frame, so hops alternate 220/221.
    auto inst = makeInstrument(11025.0);
    const auto out = play(inst, 11025, {on(0, 57)});
    assert(near(peakFrequency(out, 11025.0, 4410, 4410, 200.0, 240.0), 220.0, 0.5));
    auto inst2 = makeInstrument(11025.0);
    assert(play(inst2, 11025, {on(0, 57)}, 1) == out);
}

// ---- genome support -------------------------------------------------------------------

void testRngMatchesReference()
{
    // Values from an independent Python implementation; splitmix64(0)'s first output
    // 0xe220a8397b1dcdaf is also the published reference value.
    std::uint64_t sm = 0;
    assert(genie::splitmix64(sm) == 0xe220a8397b1dcdafull);
    assert(genie::splitmix64(sm) == 0x6e789e6aa1b965f4ull);
    assert(genie::splitmix64(sm) == 0x06c45d188009454full);
    auto x = genie::Rng::fromState(1, 2, 3, 4);
    assert(x.next() == 0x2d00ull);
    assert(x.next() == 0x0ull);
    assert(x.next() == 0x5a007080ull);
    assert(x.next() == 0x10e0000000009d80ull);

    genie::Rng a(42), b(42), c(43);
    for (int i = 0; i < 1000; ++i) assert(a.next() == b.next());
    assert(genie::Rng(42).next() != c.next());

    genie::Rng g(7);
    double sum = 0.0, sq = 0.0;
    const int n = 200000;
    for (int i = 0; i < n; ++i) { const double v = g.gaussian(); sum += v; sq += v * v; }
    const double mean = sum / n, var = sq / n - mean * mean;
    std::printf("  gaussian mean %.4f var %.4f\n", mean, var);
    assert(std::fabs(mean) < 0.01 && std::fabs(var - 1.0) < 0.02);

    int counts[5] = {};
    for (int i = 0; i < 50000; ++i) ++counts[g.below(5)];
    for (int k : counts) assert(k > 9500 && k < 10500);
    for (int i = 0; i < 10000; ++i) { const double u = g.uniform(); assert(u >= 0.0 && u < 1.0); }
}

genie::Genome randomGenome(std::uint64_t seed)
{
    genie::Rng r(seed);
    genie::Genome g = genie::starterGenome({"violin", "abc123"});
    g.name = "Glass \"Violin\" \u00e9";
    g.target = genie::Target::Effect;
    g.blend = {"flute", "def456"};
    g.blendAmount = 0.25f;
    for (const auto& s : genie::geneSpecs()) {
        float v = static_cast<float>(r.uniform(s.min, s.max));
        g.*s.member = s.integer ? std::round(v) : v;
    }
    g.perturbations.push_back({"out_fc", 0xfedcba9876543210ull, 2, 0.04f});
    g.perturbations.push_back({"gru", 7, 1, 0.01f});
    g.performance.voices = 3;
    g.performance.attackMs = 12.5f;
    g.performance.glideMs = 80.0f;
    g.lineage = {"0123456789abcdef", "fedcba9876543210"};
    return g;
}

void testGeneTableMatchesGenomeDefaults()
{
    const genie::Genome g;
    std::vector<std::string> keys;
    for (const auto& s : genie::geneSpecs()) {
        assert(g.*s.member == s.def);
        assert(s.min < s.max && s.def >= s.min && s.def <= s.max && s.step > 0.0f);
        keys.push_back(std::string(s.group) + "." + s.key);
    }
    std::sort(keys.begin(), keys.end());
    assert(std::adjacent_find(keys.begin(), keys.end()) == keys.end());
    // Every member of Genome's gene block is in the table (21 scalar genes).
    assert(genie::geneSpecs().size() == 21);
}

void testGenomeJsonRoundTrip()
{
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        const genie::Genome g = randomGenome(seed);
        const std::string text = genie::genomeToJson(g);
        genie::Genome back;
        std::string err;
        assert(genie::genomeFromJson(text, back, &err));
        assert(back == g);
        assert(genie::genomeId(back) == genie::genomeId(g));
        assert(genie::genomeToJson(back) == text);
    }
    // A default genome survives too, and its JSON carries the format tag.
    const genie::Genome d = genie::starterGenome({"flute", "x"});
    genie::Genome back;
    assert(genie::genomeFromJson(genie::genomeToJson(d), back, nullptr) && back == d);
    assert(d.name == "Flute");
    assert(genie::genomeToJson(d).find("\"format\": \"downspout.genie\"") != std::string::npos);
}

void testGenomeJsonValidation()
{
    std::string err;
    genie::Genome keep = randomGenome(3), out = keep;
    auto rejects = [&](const std::string& text, const char* expect) {
        out = keep;
        const bool ok = genie::genomeFromJson(text, out, &err);
        std::printf("  rejected: %s\n", err.c_str());
        assert(!ok && out == keep && err.find(expect) != std::string::npos);
    };
    rejects("not json", "JSON");
    rejects("[1,2]", "JSON");
    rejects(R"({"format":"other","version":1,"base":{"model":"violin"}})", "downspout.genie");
    rejects(R"({"format":"downspout.genie","base":{"model":"violin"}})", "version");
    rejects(R"({"format":"downspout.genie","version":2,"base":{"model":"violin"}})", "newer");
    rejects(R"({"format":"downspout.genie","version":1})", "base");
    rejects(R"({"format":"downspout.genie","version":1,"base":{"model":""}})", "base");

    // Minimal preset: defaults everywhere. Unknown keys ignored; values clamped; integer genes
    // rounded; bad perturbations dropped; numeric and hex seeds both read.
    const std::string text = R"({
      "format": "downspout.genie", "version": 1, "future_key": {"x": 1},
      "base": {"model": "violin", "source_sha256": "aa", "extra": 1},
      "blend": {"model": "flute", "amount": 7},
      "adapter": {"tilt_db_oct": 99, "harmonic_limit": 17.6, "odd_even": "loud", "warp_drive": 3},
      "conditioning": {"f0_shift_st": -1e30},
      "perturbations": [
        {"layer": "out_fc", "seed": "00000000000000ff", "rank": 9, "sigma": 0.1},
        {"layer": "dense_out", "seed": 12345, "sigma": 0.2},
        {"layer": "nonsense", "seed": 1, "sigma": 0.1},
        {"layer": "gru", "seed": "xyz", "sigma": 0.1},
        {"layer": "gru", "seed": 5, "sigma": 0}
      ],
      "performance": {"voices": 99, "attack_ms": -5, "glide_ms": 30}
    })";
    genie::Genome g;
    assert(genie::genomeFromJson(text, g, &err));
    assert(g.base.model == "violin" && g.base.sourceSha256 == "aa");
    assert(g.blend.model == "flute" && g.blendAmount == 1.0f);
    assert(g.tiltDbOct == 12.0f && g.harmonicLimit == 18.0f && g.oddEven == 0.0f);
    assert(g.f0ShiftSt == -12.0f);
    assert(g.perturbations.size() == 2);
    assert(g.perturbations[0].seed == 0xff && g.perturbations[0].rank == 4);
    assert(g.perturbations[1].layer == "dense_out" && g.perturbations[1].seed == 12345 && g.perturbations[1].rank == 1);
    assert(g.performance.voices == genie::kMaxVoices && g.performance.attackMs == 0.0f && g.performance.glideMs == 30.0f);
    assert(g.performance.releaseMs == genie::InstrumentParams{}.releaseMs);
    assert(g.name.empty() && g.target == genie::Target::Instrument);
}

void testGenomeIdCoversTheSound()
{
    const genie::Genome g = randomGenome(9);
    const std::string id = genie::genomeId(g);
    assert(id.size() == 16);
    // Name, lineage and performance do not change the sound's identity...
    genie::Genome h = g;
    h.name = "other";
    h.lineage.push_back("x");
    h.performance.attackMs = 900.0f;
    assert(genie::genomeId(h) == id);
    // ...every gene, the models, the blend amount and each perturbation field do.
    for (const auto& s : genie::geneSpecs()) {
        h = g;
        h.*s.member = h.*s.member == s.max ? s.min : s.max;
        assert(genie::genomeId(h) != id);
    }
    h = g; h.base.model = "flute"; assert(genie::genomeId(h) != id);
    h = g; h.base.sourceSha256 = "zz"; assert(genie::genomeId(h) != id);
    h = g; h.blend = {}; assert(genie::genomeId(h) != id);
    h = g; h.blendAmount = 0.5f; assert(genie::genomeId(h) != id);
    h = g; h.target = genie::Target::Instrument; assert(genie::genomeId(h) != id);
    h = g; h.perturbations[0].seed ^= 1; assert(genie::genomeId(h) != id);
    h = g; h.perturbations[0].rank = 3; assert(genie::genomeId(h) != id);
    h = g; h.perturbations[0].sigma = 0.05f; assert(genie::genomeId(h) != id);
    h = g; h.perturbations[0].layer = "pw_fc"; assert(genie::genomeId(h) != id);
}

genie::DecoderFrame flatFrame(float amplitude = 0.5f)
{
    genie::DecoderFrame f;
    f.amplitude = amplitude;
    for (auto& h : f.harmonics) h = 0.1f;
    for (auto& n : f.noise) n = 0.01f;
    return f;
}

void testAdapterIdentityIsExact()
{
    // Real decoder frames: the default adapter must reproduce the pre-adapter path bit for bit.
    auto model = violinModel();
    const auto& info = model->info();
    genie::DecoderState st(*model);
    genie::DecoderFrame fr;
    genie::Rng r(5);
    for (int i = 0; i < 200; ++i) {
        const float midi = static_cast<float>(r.uniform(30.0, 100.0));
        const float f0 = genie::midiToHz(midi);
        model->step(st, genie::scaleF0Hz(f0), static_cast<float>(r.uniform(0.2, 1.0)), fr);
        float amps[genie::kMaxPartials], noise[genie::kMaxNoiseBands];
        const std::size_t count = genie::adaptFrame({}, info, fr, f0, amps, noise);
        assert(count == info.harmonics);
        genie::DecoderFrame ref = fr;
        genie::normalizeHarmonics(ref.harmonics.data(), info.harmonics, f0, static_cast<float>(info.sampleRate / 2));
        for (std::size_t k = 0; k < genie::kMaxPartials; ++k)
            assert(amps[k] == (k < info.harmonics ? ref.amplitude * ref.harmonics[k] : 0.0f));
        for (std::size_t b = 0; b < info.noiseBands; ++b) assert(noise[b] == fr.noise[b]);
    }
    float ratios[genie::kMaxPartials];
    genie::partialRatios({}, ratios, genie::kMaxPartials);
    for (std::size_t k = 0; k < genie::kMaxPartials; ++k) assert(ratios[k] == static_cast<float>(k + 1));
}

void testAdapterGenes()
{
    const auto& info = violinModel()->info();
    const float f0 = 100.0f;   // 60 harmonics, all below 8 kHz
    float amps[genie::kMaxPartials], noise[genie::kMaxNoiseBands];
    auto run = [&](genie::Adapter a, const genie::DecoderFrame& f = flatFrame()) {
        return genie::adaptFrame(a, info, f, f0, amps, noise);
    };
    auto sum = [&] { double s = 0; for (float v : amps) s += v; return s; };
    auto db = [](double x, double y) { return 20.0 * std::log10(x / y); };

    genie::Adapter a;
    a.tiltDbOct = 6.0f;
    run(a);
    assert(near(db(amps[1], amps[0]), 6.0, 1e-3) && near(db(amps[7], amps[0]), 18.0, 1e-3));
    assert(near(sum(), 0.5, 1e-5));   // normalisation keeps the total at the amplitude

    a = {};
    a.oddEven = 1.0f;
    run(a);
    assert(near(db(amps[1], amps[2]), -12.0, 1e-3) && near(db(amps[0], amps[2]), 0.0, 1e-4));
    a.oddEven = -1.0f;
    run(a);
    assert(near(db(amps[2], amps[1]), -12.0, 1e-3) && near(db(amps[0], amps[1]), 0.0, 1e-4));

    a = {};
    a.formantWarp = 2.0f;
    genie::DecoderFrame peak = flatFrame();
    peak.harmonics.fill(0.0f);
    peak.harmonics[4] = 1.0f;   // harmonic 5
    run(a, peak);
    assert(amps[9] > 0.0f);   // moved to harmonic 10
    for (std::size_t k = 0; k < genie::kMaxPartials; ++k)
        if (k < 7 || k > 11) assert(amps[k] == 0.0f);
    a.formantWarp = 0.5f;
    peak.harmonics.fill(0.0f);
    peak.harmonics[9] = 1.0f;   // harmonic 10 -> 5
    run(a, peak);
    assert(near(amps[4], 0.5, 1e-6));

    a = {};
    a.harmonicLimit = 10.0f;
    run(a);
    for (std::size_t k = 10; k < genie::kMaxPartials; ++k) assert(amps[k] == 0.0f);
    assert(near(amps[0], 0.05, 1e-7) && near(sum(), 0.5, 1e-6));

    a = {};
    a.ampGamma = 2.0f;
    run(a);
    assert(near(sum(), 0.25, 1e-6));

    a = {};
    a.noiseGainDb = 6.0f;
    run(a);
    for (std::size_t b = 0; b < info.noiseBands; ++b) assert(near(noise[b], 0.01 * std::pow(10.0, 0.3), 1e-7));
    a = {};
    a.noiseTiltDbOct = -6.0f;
    run(a);
    // Bands are 125 Hz apart (65 bands to 8 kHz): band 8 = 1 kHz, band 16 = 2 kHz, band 32 = 4 kHz.
    assert(near(noise[8], 0.01, 1e-8) && near(db(noise[16], noise[8]), -6.0, 1e-3) && near(db(noise[32], noise[8]), -12.0, 1e-3));
    assert(noise[0] == noise[1]);   // below 125 Hz the tilt holds

    // Air: at 440 Hz harmonics 19.. lie above 8 kHz. Off by default, then 12 dB/oct down from the cutoff.
    float airAmps[genie::kMaxPartials];
    a = {};
    std::size_t n = genie::adaptFrame(a, info, flatFrame(), 440.0f, airAmps, noise);
    for (std::size_t k = 18; k < genie::kMaxPartials; ++k) assert(airAmps[k] == 0.0f);
    a.air = 1.0f;
    n = genie::adaptFrame(a, info, flatFrame(), 440.0f, airAmps, noise);
    assert(n == info.harmonics);   // the harmonic limit (default 60) also bounds the air partials
    // Flat learned spectrum: every learned partial has the same level, so the reference is that
    // level, air 1 is +6 dB at the cutoff, and partial level falls 6 dB/oct.
    const double ref = airAmps[17];
    assert(near(airAmps[18], 2.0 * ref * 8000.0 / (19 * 440.0), 1e-7));
    assert(near(db(airAmps[37], airAmps[18]), -20.0 * std::log10(38.0 / 19.0), 1e-3));
    a.air = 0.5f;
    genie::adaptFrame(a, info, flatFrame(), 440.0f, airAmps, noise);
    assert(near(airAmps[18], ref * 8000.0 / (19 * 440.0), 1e-7));

    a = {};
    a.inharmonicity = 0.001f;
    float ratios[genie::kMaxPartials];
    genie::partialRatios(a, ratios, genie::kMaxPartials);
    assert(near(ratios[0], std::sqrt(1.001), 1e-6) && near(ratios[9], 10.0 * std::sqrt(1.1), 1e-5));
}

// Every conditioning and adapter gene, moved alone to the end of its range furthest from
// its default, audibly changes a rendered phrase.
void testEveryEngineGeneAudible()
{
    const std::vector<TimedEvent> seq = {on(0, 57, 100), off(30000, 57), on(31000, 69, 70), off(70000, 69)};
    auto render = [&](const genie::Genome& g) {
        auto inst = makeInstrument();
        inst.setConditioning(genie::conditioningOf(g));
        inst.setAdapter(genie::adapterOf(g));
        return play(inst, 90000, seq);
    };
    for (const auto& s : genie::geneSpecs()) {
        if (s.layer == genie::GeneLayer::Effect)
            continue;
        genie::Genome base;
        if (std::string(s.key) == "vibrato_rate_hz")
            base.vibratoDepthSt = 0.5f;   // rate is inaudible without depth
        genie::Genome changed = base;
        changed.*s.member = (s.max - s.def) >= (s.def - s.min) ? s.max : s.min;
        const double d = relativeDifference(render(base), render(changed));
        std::printf("  %-18s relative change %.3f\n", s.key, d);
        assert(d > 0.05);
    }
}

void testPerturbationIsSeededAndLocal()
{
    auto model = violinModel();
    const std::uint64_t original = model->weightHash();
    assert(model->withPerturbations({})->weightHash() == original);
    assert(model->withPerturbations({{"nonsense", 1, 1, 0.1f}, {"gru", 1, 1, 0.0f}})->weightHash() == original);

    const genie::Perturbation p{"out_fc", 0x1234, 1, 0.1f};
    const auto a = model->withPerturbations({p});
    const auto b = model->withPerturbations({p});
    assert(a->weightHash() == b->weightHash() && a->weightHash() != original);
    assert(model->weightHash() == original);   // the shared model is untouched
    assert(model->withPerturbations({{"out_fc", 0x1235, 1, 0.1f}})->weightHash() != a->weightHash());
    assert(model->withPerturbations({{"dense_out", 0x1234, 1, 0.1f}})->weightHash() != a->weightHash());

    for (const std::string& layer : genie::perturbableLayers()) {
        for (int rank : {1, 4}) {
            const auto m = model->withPerturbations({{layer, 99, rank, 0.2f}});
            for (const std::string& other : genie::perturbableLayers())
                if (other != layer) assert(*m->layerKernel(other) == *model->layerKernel(other));
            const auto& w0 = *model->layerKernel(layer);
            const auto& w1 = *m->layerKernel(layer);
            const double rms = std::sqrt(w0.cast<double>().array().square().mean());
            const double spread = std::sqrt((w1 - w0).cast<double>().array().square().mean());
            std::printf("  %-9s rank %d: change rms / weight rms = %.3f (target 0.2)\n", layer.c_str(), rank, spread / rms);
            // Rank 1 is exact by construction; a sum of ranks is approximate (and for the 256x1
            // input layers, a sum of only `rank` scalars).
            const double tol = rank == 1 ? 1e-3 : (w0.cols() == 1 ? 0.6 : 0.15);
            assert(std::fabs(spread / rms / 0.2 - 1.0) < tol);
        }
    }

    // Pinned values: regression against this implementation. The tolerance allows a last-bit
    // difference from another compiler's sqrt or contraction choices, nothing more.
    const auto& k = *a->layerKernel("out_fc");
    std::printf("  pinned: out_fc(3,5)=%.9g out_fc(200,900)=%.9g\n", k(3, 5), k(200, 900));
    assert(near(k(3, 5), 0.0128019182, 1e-6) && near(k(200, 900), 0.104206085, 1e-6)
           && *model->layerKernel("out_fc") != k);
}

void testPerturbedModelPlays()
{
    auto model = violinModel();
    for (const auto& layer : genie::perturbableLayers()) {
        auto inst = makeInstrument();
        inst.setModel(model->withPerturbations({{layer, 7, 2, 0.1f}}));
        const auto out = play(inst, 48000, {on(0, 64), off(30000, 64)});
        auto ref = makeInstrument();
        const auto base = play(ref, 48000, {on(0, 64), off(30000, 64)});
        for (float v : out) assert(std::isfinite(v));
        const double d = relativeDifference(base, out);
        std::printf("  %-9s sigma 0.1 rank 2: relative change %.3f\n", layer.c_str(), d);
        assert(d > 0.01);
    }
}

void testBlendFrames()
{
    genie::DecoderFrame a = flatFrame(0.4f), b = flatFrame(0.1f), out;
    a.harmonics[3] = 0.9f;
    b.noise[7] = 0.04f;
    genie::blendFrames(a, b, 0.0f, 60, 65, out);
    assert(out.amplitude == a.amplitude && out.harmonics == a.harmonics && out.noise == a.noise);
    genie::blendFrames(a, b, 1.0f, 60, 65, out);
    assert(out.amplitude == b.amplitude && out.harmonics == b.harmonics && out.noise == b.noise);
    genie::blendFrames(a, b, 0.5f, 60, 65, out);
    assert(near(out.amplitude, 0.2, 1e-6));                       // sqrt(0.4 * 0.1)
    assert(near(out.harmonics[3], std::sqrt(0.9 * 0.1), 1e-6));
    assert(near(out.noise[7], 0.02, 1e-7));
    genie::DecoderFrame alias = a;
    genie::blendFrames(alias, b, 0.25f, 60, 65, alias);
    assert(near(alias.amplitude, std::pow(0.4, 0.75) * std::pow(0.1, 0.25), 1e-6));
}

void testInstrumentBlend()
{
    std::string err;
    static const auto flute = genie::Model::loadFile(sourcePath("models/flute.gmodel"), &err);
    assert(flute);
    const std::vector<TimedEvent> seq = {on(0, 69), off(30000, 69)};
    auto render = [&](std::shared_ptr<const genie::Model> base, std::shared_ptr<const genie::Model> other, float t) {
        auto inst = makeInstrument();
        inst.setModel(base);
        if (other) assert(inst.setBlend(other, t));
        return play(inst, 48000, seq);
    };
    const auto violin = render(violinModel(), nullptr, 0.0f);
    const auto fluteOnly = render(flute, nullptr, 0.0f);
    assert(render(violinModel(), flute, 0.0f) == violin);       // amount 0: exact identity
    assert(render(violinModel(), flute, 1.0f) == fluteOnly);    // amount 1: the other model
    const auto half = render(violinModel(), flute, 0.5f);
    const double dv = relativeDifference(violin, half), df = relativeDifference(fluteOnly, half);
    std::printf("  half blend: %.3f from violin, %.3f from flute\n", dv, df);
    assert(dv > 0.05 && df > 0.05);
    // The blend survives setModel() and can be removed.
    auto inst = makeInstrument();
    assert(inst.setBlend(flute, 1.0f));
    inst.setModel(violinModel());
    assert(play(inst, 48000, seq) == fluteOnly);
    assert(inst.setBlend(nullptr, 0.5f));
    assert(play(inst, 48000, seq) == violin);
}

struct Stereo { std::vector<float> l, r; };

Stereo runEffect(const genie::EffectParams& p, const std::vector<float>& in, std::size_t block = 256, double sr = 48000.0)
{
    genie::EffectStage fx;
    fx.prepare(sr);
    fx.setParams(p);
    Stereo out{std::vector<float>(in.size()), std::vector<float>(in.size())};
    for (std::size_t pos = 0; pos < in.size(); pos += block) {
        const std::size_t n = std::min(block, in.size() - pos);
        fx.process(in.data() + pos, out.l.data() + pos, out.r.data() + pos, n);
    }
    return out;
}

std::vector<float> noiseBurst(std::size_t total, std::size_t burst, std::uint64_t seed = 3)
{
    genie::Rng r(seed);
    std::vector<float> x(total, 0.0f);
    for (std::size_t i = 0; i < burst; ++i) x[i] = static_cast<float>(r.uniform(-0.5, 0.5));
    return x;
}

void testEffectBypassIsExact()
{
    const auto x = noiseBurst(20000, 20000);
    const auto y = runEffect({}, x);
    assert(y.l == x && y.r == x);
}

void testEffectTone()
{
    auto gainAt = [](float toneDb, double hz) {
        std::vector<float> x(48000);
        for (std::size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(0.5 * std::sin(2.0 * genie::kPi * hz * i / 48000.0));
        genie::EffectParams p;
        p.toneDb = toneDb;
        const auto y = runEffect(p, x);
        return dbRatio(rms(y.l, 9600, 48000), rms(x, 9600, 48000));
    };
    const double hi = gainAt(12.0f, 8000.0), lo = gainAt(12.0f, 100.0);
    std::printf("  tone +12 dB: 8 kHz %+.1f dB, 100 Hz %+.1f dB\n", hi, lo);
    assert(hi > 4.0 && lo < -4.0 && hi < 6.01 && lo > -6.01);
    const double hiCut = gainAt(-12.0f, 8000.0), loCut = gainAt(-12.0f, 100.0);
    std::printf("  tone -12 dB: 8 kHz %+.1f dB, 100 Hz %+.1f dB\n", hiCut, loCut);
    // A complementary first-order split is not symmetric: at 8 kHz the 1 kHz lowpass still
    // passes a phase-shifted residue, so the cut (measured -3.9 dB) is shallower than the boost.
    assert(hiCut < -3.5 && loCut > 4.0);
}

void testEffectModDelayTaps()
{
    // Depth 0, mix 1: half dry plus half the input 8 ms (384 samples) later, on both sides.
    std::vector<float> x(2000, 0.0f);
    x[0] = 1.0f;
    genie::EffectParams p;
    p.modMix = 1.0f;
    const auto y = runEffect(p, x);
    for (std::size_t i = 0; i < x.size(); ++i) {
        const float expect = i == 0 || i == 384 ? 0.5f : 0.0f;
        assert(near(y.l[i], expect, 1e-6) && near(y.r[i], expect, 1e-6));
    }
    // With depth the two sides differ (quadrature LFOs).
    p.modDepthMs = 5.0f;
    p.modRateHz = 2.0f;
    const auto z = runEffect(p, noiseBurst(48000, 48000));
    assert(relativeDifference(z.l, z.r) > 0.1);
}

// Schroeder backward integration of the wet impulse response; RT60 from the -5..-35 dB slope.
// The decay gene is the low-frequency RT60 (the damping filters shorten the highs by design;
// broadband, the measured RT60 is ~13 % shorter, and exact with damping removed), so the
// response is first low-passed (two one-poles at 300 Hz).
double measureRt60(const genie::EffectParams& p, double sr = 48000.0)
{
    const auto len = static_cast<std::size_t>(sr * (p.reverbDecayS * 2.0 + 0.5));
    std::vector<float> x(len, 0.0f);
    x[0] = 1.0f;
    auto y = runEffect(p, x, 256, sr);
    const double c = std::exp(-2.0 * genie::kPi * 300.0 / sr);
    for (auto* ch : {&y.l, &y.r}) {
        for (int pass = 0; pass < 2; ++pass) {
            double st = 0.0;
            for (float& v : *ch) { st = v + c * (st - v); v = static_cast<float>(st); }
        }
    }
    std::vector<double> e(len + 1, 0.0);
    for (std::size_t i = len; i-- > 0;) e[i] = e[i + 1] + static_cast<double>(y.l[i]) * y.l[i] + static_cast<double>(y.r[i]) * y.r[i];
    double t5 = -1, t35 = -1;
    for (std::size_t i = 0; i < len; ++i) {
        const double db = 10.0 * std::log10(e[i] / e[0]);
        if (t5 < 0 && db <= -5.0) t5 = i / sr;
        if (t35 < 0 && db <= -35.0) { t35 = i / sr; break; }
    }
    assert(t5 >= 0 && t35 > t5);
    return (t35 - t5) * 2.0;   // 30 dB span -> 60 dB
}

void testReverbDecayTime()
{
    for (float decay : {0.5f, 1.5f, 4.0f}) {
        for (float tone : {0.0f, 1.0f}) {
            genie::EffectParams p;
            p.reverbMix = 1.0f;
            p.reverbDecayS = decay;
            p.reverbTone = tone;
            const double rt = measureRt60(p);
            std::printf("  decay %.1f s tone %.0f: measured RT60 %.2f s\n", decay, tone, rt);
            assert(std::fabs(rt / decay - 1.0) < 0.08);
        }
    }
    // 44.1 kHz too (line lengths are rounded per rate).
    genie::EffectParams p;
    p.reverbMix = 1.0f;
    p.reverbTone = 1.0f;
    const double rt = measureRt60(p, 44100.0);
    std::printf("  44.1 kHz decay 1.5 s: measured RT60 %.2f s\n", rt);
    assert(std::fabs(rt / 1.5 - 1.0) < 0.08);
}

void testReverbTailEndsAndIsStable()
{
    // Longest decay, brightest tone: the tail decays monotonically in 1 s windows and reaches
    // exact zero (state flushed below -300 dB), so a long tail never runs in denormals.
    genie::EffectParams p;
    p.reverbMix = 1.0f;
    p.reverbDecayS = 8.0f;
    p.reverbTone = 1.0f;
    const std::size_t sr = 48000, seconds = 60;
    const auto y = runEffect(p, noiseBurst(sr * seconds, sr / 10));
    double prev = 1e30;
    for (std::size_t s = 1; s < seconds; ++s) {
        const double level = rms(y.l, s * sr, (s + 1) * sr) + rms(y.r, s * sr, (s + 1) * sr);
        for (std::size_t i = s * sr; i < (s + 1) * sr; ++i) assert(std::isfinite(y.l[i]) && std::isfinite(y.r[i]));
        assert(level <= prev);
        prev = level;
    }
    std::size_t lastNonZero = 0;
    for (std::size_t i = 0; i < y.l.size(); ++i) if (y.l[i] != 0.0f || y.r[i] != 0.0f) lastNonZero = i;
    std::printf("  RT60 8 s tail: exact zero from %.1f s\n", static_cast<double>(lastNonZero + 1) / sr);
    assert(lastNonZero + 1 < seconds * sr);
}

void testEffectBlockSizeInvariance()
{
    genie::EffectParams p;
    p.reverbMix = 0.4f;
    p.modMix = 0.6f;
    p.modDepthMs = 4.0f;
    p.toneDb = 3.0f;
    const auto x = noiseBurst(60000, 30000);
    const auto ref = runEffect(p, x, 256);
    for (std::size_t block : {1u, 77u, 4096u}) {
        const auto y = runEffect(p, x, block);
        assert(y.l == ref.l && y.r == ref.r);
    }
}

void testEveryEffectGeneAudible()
{
    const auto x = noiseBurst(48000, 12000);
    auto render = [&](const genie::Genome& g) {
        const auto y = runEffect(genie::effectOf(g), x);
        std::vector<float> both(y.l);
        both.insert(both.end(), y.r.begin(), y.r.end());
        return both;
    };
    for (const auto& s : genie::geneSpecs()) {
        if (s.layer != genie::GeneLayer::Effect)
            continue;
        genie::Genome base;
        const std::string key = s.key;
        if (key == "reverb_decay_s" || key == "reverb_tone") base.reverbMix = 0.5f;
        if (key == "mod_depth_ms" || key == "mod_rate_hz") { base.modMix = 1.0f; base.modDepthMs = 3.0f; }
        genie::Genome changed = base;
        changed.*s.member = (s.max - s.def) >= (s.def - s.min) ? s.max : s.min;
        if (key == "mod_depth_ms") changed.modDepthMs = 10.0f;
        const double d = relativeDifference(render(base), render(changed));
        std::printf("  %-15s relative change %.3f\n", s.key, d);
        assert(d > 0.05);
    }
}

genie::ModelLibrary& library()
{
    static genie::ModelLibrary lib;
    static const bool scanned = lib.addDirectory(sourcePath("models")) == 11;
    assert(scanned);
    return lib;
}

void testModelLibrary()
{
    genie::ModelLibrary lib;
    assert(lib.addDirectory(sourcePath("models")) == 11);
    const auto entries = lib.entries();
    assert(entries.size() == 11 && entries.front().ref.model == "bassoon" && entries.back().ref.model == "vowels");
    genie::LibraryEntry violin;
    assert(lib.find("violin", violin) && violin.displayName == "Violin" && violin.ref.sourceSha256.size() == 64);

    std::string err;
    const auto m = lib.load(violin.ref, &err);
    assert(m && m->info().sourceFileSha256 == violin.ref.sourceSha256);
    assert(lib.load(violin.ref, &err) == m);                      // cached
    assert(lib.load({"violin", ""}, &err) == m);                  // no recorded hash: accepted
    assert(!lib.load({"violin", std::string(64, '0')}, &err));    // a different model of that name
    std::printf("  wrong hash: %s\n", err.c_str());
    assert(!lib.load({"piano", ""}, &err));
    std::printf("  missing: %s\n", err.c_str());

    // A second directory cannot shadow an existing stem; broken files are reported, not loaded.
    const auto dir = std::filesystem::temp_directory_path() / "genie_library_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    std::filesystem::copy_file(sourcePath("models/flute.gmodel"), dir / "violin.gmodel");
    std::filesystem::copy_file(sourcePath("models/flute.gmodel"), dir / "breathy.gmodel");
    { std::ofstream bad(dir / "broken.gmodel", std::ios::binary); assert(bad.good()); bad << "not a model"; }
    assert(lib.addDirectory(dir.string()) == 1);
    assert(lib.ref("violin").sourceSha256 == violin.ref.sourceSha256);
    assert(lib.ref("breathy").sourceSha256 == lib.ref("flute").sourceSha256);
    assert(lib.problems().size() == 1);
    std::printf("  problem: %s\n", lib.problems().front().c_str());
    std::filesystem::remove_all(dir);
}

void testResolveAndApply()
{
    genie::Genome g = genie::starterGenome(library().ref("violin"));
    g.blend = library().ref("flute");
    g.blendAmount = 0.3f;
    g.perturbations.push_back({"dense_out", 11, 1, 0.05f});
    g.tiltDbOct = -2.0f;
    g.f0ShiftSt = 5.0f;
    g.performance.attackMs = 10.0f;
    g.reverbMix = 0.2f;
    genie::ResolvedSound s;
    std::string err;
    assert(genie::resolve(g, library(), s, &err));
    assert(s.base->weightHash() == violinModel()->withPerturbations(g.perturbations)->weightHash());
    assert(s.blend && s.blend->info().name == "Flute");

    // applySound() configures exactly what setting each part by hand does.
    genie::Instrument a, b;
    genie::EffectStage fa, fb;
    a.prepare(48000.0); b.prepare(48000.0); fa.prepare(48000.0); fb.prepare(48000.0);
    genie::applySound(s, a, fa);
    b.setModel(s.base);
    assert(b.setBlend(s.blend, 0.3f));
    b.setConditioning(genie::conditioningOf(g));
    b.setAdapter(genie::adapterOf(g));
    b.setParams(g.performance);
    fb.setParams(genie::effectOf(g));
    const auto ya = play(a, 30000, {on(0, 62)}), yb = play(b, 30000, {on(0, 62)});
    assert(ya == yb);
    assert(a.params() == g.performance);

    g.base = {"violin", std::string(64, 'f')};
    assert(!genie::resolve(g, library(), s, &err));
    g.base = library().ref("violin");
    g.blend = {"piano", ""};
    assert(!genie::resolve(g, library(), s, &err));
    g.blendAmount = 0.0f;   // an unused blend reference is not loaded
    assert(genie::resolve(g, library(), s, &err) && !s.blend);
}

genie::ProbeAudio synthetic(double sr, const std::function<void(std::size_t, float&, float&)>& f)
{
    genie::ProbeAudio a;
    a.sampleRate = sr;
    const auto n = static_cast<std::size_t>(genie::kProbeSeconds * sr);
    a.left.assign(n, 0.0f);
    a.right.assign(n, 0.0f);
    for (std::size_t i = 0; i < n; ++i) f(i, a.left[i], a.right[i]);
    return a;
}

void testDescriptorOnKnownSignals()
{
    const double sr = 32000.0;
    const auto notes = static_cast<std::size_t>(genie::kProbeNotesEnd * sr);
    // 1 kHz sine at 0.5, identical channels, silent after the notes.
    const auto sine = genie::describe(synthetic(sr, [&](std::size_t i, float& l, float& r) {
        l = r = i < notes ? static_cast<float>(0.5 * std::sin(2.0 * genie::kPi * 1000.0 * i / sr)) : 0.0f;
    }));
    std::printf("  sine: level %.2f dB centroid %.3f oct flatness %.1f dB width %.3f tail %.0f dB attack %.3f s\n",
                sine.levelDb, sine.centroidOct, sine.flatnessDb, sine.width, sine.tailDb, sine.attackS);
    assert(sine.finite && near(sine.levelDb, 20.0 * std::log10(0.5 / std::sqrt(2.0)), 0.01));
    assert(std::fabs(sine.centroidOct) < 0.02 && sine.flatnessDb < -30.0 && sine.width < 1e-9);
    assert(sine.tailDb < -150.0 && sine.attackS == 0.0 && near(sine.peak, 0.5, 1e-3));
    assert(sine.bandsDb[3] > -1.0);   // 1 kHz: band 3 of 8 log bands 100 Hz..12 kHz (600-1091 Hz)

    // Independent white noise per channel: flat (periodogram flatness ~ e^-gamma = 0.56), wide.
    genie::Rng rng(1);
    const auto noise = genie::describe(synthetic(sr, [&](std::size_t, float& l, float& r) {
        l = static_cast<float>(rng.uniform(-0.3, 0.3));
        r = static_cast<float>(rng.uniform(-0.3, 0.3));
    }));
    std::printf("  noise: flatness %.2f dB width %.3f centroid %.2f oct tail %.1f dB\n", noise.flatnessDb, noise.width, noise.centroidOct, noise.tailDb);
    assert(near(noise.flatnessDb, 10.0 * std::log10(0.5615), 0.6) && noise.width > 0.95);   // e^-gamma
    assert(near(noise.tailDb, 10.0 * std::log10(0.4 / 2.0), 0.2));   // equal power, 0.4 s vs 2 s
    assert(genie::descriptorDistance(sine, noise) > 3.0);

    // Linear 100 ms ramp on the first note: 70 % at 70 ms (10 ms envelope resolution).
    const auto ramp = genie::describe(synthetic(sr, [&](std::size_t i, float& l, float& r) {
        const double t = i / sr;
        const double g = std::min(1.0, t / 0.1);
        l = r = static_cast<float>(g * 0.5 * std::sin(2.0 * genie::kPi * 440.0 * t));
    }));
    std::printf("  ramp attack %.3f s\n", ramp.attackS);
    assert(ramp.attackS >= 0.06 && ramp.attackS <= 0.08);

    // Distances: identical 0; a 6 dB level step alone counts 1.
    assert(genie::descriptorDistance(sine, sine) == 0.0);
    auto louder = sine;
    louder.levelDb += 6.0;
    assert(near(genie::descriptorDistance(sine, louder), 1.0, 1e-12));

    const auto bad = genie::describe(synthetic(sr, [&](std::size_t i, float& l, float& r) {
        l = r = i == 500 ? std::numeric_limits<float>::quiet_NaN() : 0.1f;
    }));
    assert(!bad.finite);
}

void testStarterProbes()
{
    const char* names[] = {"violin", "flute", "trumpet", "saxophone", "vowels"};
    std::vector<genie::Descriptor> ds;
    for (const char* n : names) {
        genie::ResolvedSound s;
        std::string err;
        assert(genie::resolve(genie::starterGenome(library().ref(n)), library(), s, &err));
        const auto a = genie::renderProbe(s, 32000.0);
        assert(a.left.size() == static_cast<std::size_t>(genie::kProbeSeconds * 32000.0));
        const auto b = genie::renderProbe(s, 32000.0);
        assert(a.left == b.left && a.right == b.right);   // deterministic
        ds.push_back(genie::describe(a));
        const auto& d = ds.back();
        std::printf("  %-9s level %6.1f dB peak %.2f centroid %+.2f oct flat %5.1f dB attack %.3f s tail %6.1f dB\n",
                    n, d.levelDb, d.peak, d.centroidOct, d.flatnessDb, d.attackS, d.tailDb);
        assert(d.finite && d.levelDb > -40.0 && d.peak < 1.0);
        assert(d.flatnessDb > -55.0 && d.flatnessDb < -10.0);   // pitched, clear of the floor and of noise
    }
    std::printf("  distances:\n");
    double closest = 1e9;
    for (std::size_t i = 0; i < ds.size(); ++i) {
        std::printf("   ");
        for (std::size_t j = 0; j < ds.size(); ++j) {
            const double dd = genie::descriptorDistance(ds[i], ds[j]);
            std::printf(" %5.2f", dd);
            if (i != j) closest = std::min(closest, dd);
        }
        std::printf("\n");
    }
    assert(closest > 1.0);   // the five starters are clearly distinct to the descriptor
}

std::vector<genie::ModelRef> catalog()
{
    std::vector<genie::ModelRef> refs;
    for (const auto& e : library().entries()) refs.push_back(e.ref);
    return refs;
}

void testMutationIsDeterministicAndValid()
{
    const genie::Genome parent = genie::starterGenome(library().ref("violin"));
    const auto cat = catalog();
    for (float d : {0.0f, 0.5f, 1.0f}) {
        for (std::uint64_t seed = 1; seed <= 50; ++seed) {
            genie::Rng a(seed), b(seed);
            const genie::Genome x = genie::mutate(parent, d, a, cat);
            assert(x == genie::mutate(parent, d, b, cat));
            genie::Genome clamped = x;
            genie::clampGenome(clamped);
            assert(clamped == x);
            assert(x.base == parent.base && x.performance == parent.performance);
            assert(x.lineage.size() == 1 && x.lineage[0] == genie::genomeId(parent));
            assert(genie::genomeId(x) != genie::genomeId(parent));   // something always changes
            assert(x.blend.empty() || x.blend.model != "violin");
            genie::Genome back;
            assert(genie::genomeFromJson(genie::genomeToJson(x), back, nullptr) && back == x);
        }
    }
}

void testMutationScalesWithDistance()
{
    const genie::Genome parent = genie::starterGenome(library().ref("violin"));
    const auto cat = catalog();
    struct Stats { double step = 0; int blends = 0, perturbed = 0, gru = 0; };
    auto run = [&](float d) {
        Stats st;
        genie::Rng rng(99);
        const int n = 400;
        for (int i = 0; i < n; ++i) {
            const genie::Genome x = genie::mutate(parent, d, rng, cat);
            for (const auto& s : genie::geneSpecs())
                st.step += std::fabs(x.*s.member - parent.*s.member) / s.step;
            st.blends += x.blend.empty() ? 0 : 1;
            st.perturbed += x.perturbations.empty() ? 0 : 1;
            for (const auto& p : x.perturbations) st.gru += p.layer == "gru" ? 1 : 0;
        }
        st.step /= n;
        std::printf("  distance %.1f: mean summed |change|/step %.2f, blends %d, perturbed %d (gru %d) of %d\n",
                    d, st.step, st.blends, st.perturbed, st.gru, n);
        return st;
    };
    const Stats lo = run(0.1f), mid = run(0.5f), hi = run(1.0f);
    assert(lo.step < mid.step && mid.step < hi.step && hi.step > 3.0 * lo.step);
    assert(lo.blends < hi.blends && hi.blends > 100);
    assert(lo.perturbed == 0 && mid.perturbed > 0 && hi.perturbed > mid.perturbed);
    assert(mid.gru == 0 && hi.gru > 0);

    // Children of a blended, perturbed parent keep, drift or drop those layers.
    genie::Genome rich = parent;
    rich.blend = library().ref("flute");
    rich.blendAmount = 0.5f;
    rich.perturbations = {{"out_fc", 1, 1, 0.05f}};
    genie::Rng rng(5);
    int kept = 0, dropped = 0;
    for (int i = 0; i < 200; ++i) {
        const auto x = genie::mutate(rich, 1.0f, rng, cat);
        kept += !x.blend.empty() && x.blendAmount != 0.5f ? 1 : 0;
        dropped += x.perturbations.empty() || x.perturbations.front().seed != 1 ? 1 : 0;
    }
    assert(kept > 150 && dropped > 10 && dropped < 100);
}

void testBreedPicksFourDistinctVariants()
{
    const genie::Genome parent = genie::starterGenome(library().ref("violin"));
    genie::BreedOptions o;
    o.distance = 0.5f;
    o.seed = 17;
    o.candidates = 16;
    const auto t0 = std::chrono::steady_clock::now();
    const auto r = genie::breed(parent, library(), o);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    assert(r.ok && r.chosen.size() == 4);
    int rejected = 0;
    for (const auto& c : r.candidates) {
        if (!c.rejected.empty()) { ++rejected; std::printf("  rejected %s: %s\n", c.genome.name.c_str(), c.rejected.c_str()); }
    }
    std::printf("  %zu candidates (%d rejected) in %.1f s; target %.2f\n", r.candidates.size(), rejected, secs, r.target);
    const auto vs = r.variants();
    for (std::size_t i = 0; i < 4; ++i) {
        const auto& c = r.candidates[r.chosen[i]];
        std::printf("  pick %s: distance %.2f, blend %s, %zu perturbation(s)\n", c.genome.name.c_str(), c.distance,
                    c.genome.blend.empty() ? "-" : c.genome.blend.model.c_str(), c.genome.perturbations.size());
        assert(c.rejected.empty() && c.distance >= genie::kMinParentDistance);
        assert(vs[i] == c.genome && c.genome.name.rfind("Violin #", 0) == 0);
        for (std::size_t j = 0; j < i; ++j) {
            const double dd = genie::descriptorDistance(c.descriptor, r.candidates[r.chosen[j]].descriptor);
            assert(dd > genie::kMinParentDistance);
        }
    }
    // Deterministic: same parent, options and seed give the same picks; a new seed new ones.
    const auto again = genie::breed(parent, library(), o);
    assert(again.chosen == r.chosen && again.variants() == vs);
    o.seed = 18;
    assert(genie::breed(parent, library(), o).variants() != vs);
}

// Regenerate moves to the next seed, so neighbouring seeds must give unrelated candidates. Each
// candidate's stream once started at seed + index, so seed s + 1 repeated 31 of seed s's 32.
void testNeighbouringSeedsShareNoCandidates()
{
    const genie::Genome parent = genie::starterGenome(library().ref("flute"));
    auto ids = [&](std::uint64_t seed) {
        genie::BreedOptions o;
        o.seed = seed;
        o.candidates = 8;
        const auto r = genie::breed(parent, library(), o);
        assert(r.ok);
        std::set<std::string> out;
        for (const auto& c : r.candidates)
            out.insert(genie::genomeId(c.genome));
        return out;
    };
    const auto a = ids(3), b = ids(4), c = ids(1003);
    std::size_t shared = 0;
    for (const auto& id : a)
        shared += b.count(id) + c.count(id);
    std::printf("  seeds 3, 4 and 1003: %zu, %zu, %zu candidates, %zu shared\n", a.size(), b.size(), c.size(), shared);
    assert(a.size() >= 8 && b.size() >= 8 && shared == 0);
}

void testBreedDistanceAndScreening()
{
    const genie::Genome parent = genie::starterGenome(library().ref("flute"));
    // One seed's picks at Distance 0.1 range from about 0.5 to 2.6 (farthest-point picking spreads
    // them), so the claim is about the mean over seeds: 0.1 about 1.7, 0.9 about 3.4.
    auto meanPick = [&](float d) {
        double m = 0.0;
        std::size_t n = 0;
        for (std::uint64_t seed = 1; seed <= 8; ++seed) {
            genie::BreedOptions o;
            o.distance = d;
            o.seed = seed;
            o.candidates = 12;
            const auto r = genie::breed(parent, library(), o);
            assert(r.ok && !r.chosen.empty());
            for (std::size_t i : r.chosen) m += r.candidates[i].distance;
            n += r.chosen.size();
        }
        return m / static_cast<double>(n);
    };
    const double near0 = meanPick(0.1f), far = meanPick(0.9f);
    std::printf("  mean pick distance: Distance 0.1 -> %.2f, 0.9 -> %.2f\n", near0, far);
    assert(far > 1.5 * near0);

    // A parent too quiet to hear: every child is rejected as silent, none is offered.
    genie::Genome quiet = parent;
    quiet.performance.outputDb = -60.0f;
    quiet.performance.loudnessDb = -40.0f;
    quiet.powerOffsetDb = -24.0f;
    genie::BreedOptions o;
    o.candidates = 6;
    auto r = genie::breed(quiet, library(), o);
    assert(r.ok && r.chosen.empty() && r.candidates.size() == 12);   // retried up to twice as many
    for (const auto& c : r.candidates) assert(c.rejected == "silent");
    // A parent driven far too hot: clipping children are rejected.
    genie::Genome hot = parent;
    hot.performance.outputDb = 12.0f;
    hot.performance.loudnessDb = 0.0f;
    r = genie::breed(hot, library(), o);
    int clips = 0;
    for (const auto& c : r.candidates) clips += c.rejected == "clips" ? 1 : 0;
    std::printf("  hot parent: %d of %zu candidates clip\n", clips, r.candidates.size());
    assert(clips > 0);
    for (std::size_t i : r.chosen) assert(r.candidates[i].descriptor.peak <= 1.0);

    // A missing base model fails cleanly; cancellation stops early.
    genie::Genome missing = parent;
    missing.base = {"piano", ""};
    r = genie::breed(missing, library(), o);
    assert(!r.ok && r.error.find("piano") != std::string::npos);
    std::atomic<bool> stop{true};
    o.cancel = &stop;
    r = genie::breed(parent, library(), o);
    assert(!r.ok && r.error == "cancelled" && r.candidates.empty());
}

void testPresetFiles()
{
    const auto dir = std::filesystem::temp_directory_path() / "genie_preset_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const std::string path = (dir / "glass.genie").string();
    const genie::Genome g = randomGenome(4);
    std::string err;
    assert(genie::saveGenomeFile(path, g, &err));
    assert(!std::filesystem::exists(path + ".tmp"));
    genie::Genome back;
    assert(genie::loadGenomeFile(path, back, &err) && back == g);
    // Overwrite in place.
    const genie::Genome h = randomGenome(5);
    assert(genie::saveGenomeFile(path, h, &err) && genie::loadGenomeFile(path, back, &err) && back == h);
    // Failures leave out untouched.
    genie::Genome keep = back;
    assert(!genie::loadGenomeFile((dir / "missing.genie").string(), back, &err) && back == keep);
    { std::ofstream f(dir / "bad.genie"); assert(f.good()); f << "{\"format\": \"downspout.genie\", \"version\": 9}"; }
    assert(!genie::loadGenomeFile((dir / "bad.genie").string(), back, &err) && back == keep);
    assert(!genie::saveGenomeFile((dir / "no" / "such" / "dir.genie").string(), g, &err));
    std::filesystem::remove_all(dir);

    // The starter lists name every installed model exactly once.
    std::vector<std::string> all = genie::starterModels();
    all.insert(all.end(), genie::moreStarterModels().begin(), genie::moreStarterModels().end());
    std::sort(all.begin(), all.end());
    std::vector<std::string> installed;
    for (const auto& e : library().entries()) installed.push_back(e.ref.model);
    assert(genie::starterModels().size() == 5 && all == installed);
}

Stereo runEngine(genie::Engine& eng, std::size_t total, std::vector<TimedEvent> events, std::size_t block = 512,
                 std::function<void(std::size_t)> before = nullptr)
{
    std::stable_sort(events.begin(), events.end(), [](const TimedEvent& x, const TimedEvent& y) { return x.at < y.at; });
    Stereo out{std::vector<float>(total), std::vector<float>(total)};
    std::vector<genie::MidiEvent> blockEvents;
    std::size_t e = 0;
    for (std::size_t pos = 0; pos < total; pos += block) {
        const std::size_t n = std::min(block, total - pos);
        if (before) before(pos);
        blockEvents.clear();
        while (e < events.size() && events[e].at < pos + n) {
            genie::MidiEvent m;
            m.offset = static_cast<std::uint32_t>(events[e].at - pos);
            m.data[0] = events[e].a; m.data[1] = events[e].b; m.data[2] = events[e].c;
            blockEvents.push_back(m);
            ++e;
        }
        eng.process(out.l.data() + pos, out.r.data() + pos, n, blockEvents.data(), blockEvents.size());
    }
    return out;
}

void testEngineMatchesDirectRender()
{
    genie::Genome g = genie::starterGenome(library().ref("violin"));
    g.reverbMix = 0.3f;
    std::string err;
    auto rig = genie::buildRig(g, library(), 48000.0, &err);
    assert(rig);
    genie::Engine eng;
    eng.prepare(48000.0, 256);
    {
        // Nothing to play yet: silence.
        const auto s = runEngine(eng, 4800, {on(0, 60)});
        for (float v : s.l) assert(v == 0.0f);
        assert(eng.activeVoices() == 0);
    }
    eng.setPerformance(g.performance);
    eng.setRig(rig);
    // Host blocks of 1000 are split into 256-sample chunks with rebased events; the result is
    // the same as rendering the rig directly in small blocks.
    const std::vector<TimedEvent> seq = {on(10, 64), on(700, 67), off(20000, 64), off(30000, 67)};
    const auto viaEngine = runEngine(eng, 48000, seq, 1000);
    auto ref = genie::buildRig(g, library(), 48000.0, &err);
    ref->instrument.setParams(g.performance);
    auto mono = play(ref->instrument, 48000, seq, 128);
    Stereo direct{std::vector<float>(48000), std::vector<float>(48000)};
    for (std::size_t pos = 0; pos < 48000; pos += 128)
        ref->effects.process(mono.data() + pos, direct.l.data() + pos, direct.r.data() + pos, std::min<std::size_t>(128, 48000 - pos));
    assert(viaEngine.l == direct.l && viaEngine.r == direct.r);
    assert(eng.peakDb() < 0.0f);
}

void testEngineRigSwitchFades()
{
    std::string err;
    auto violin = genie::buildRig(genie::starterGenome(library().ref("violin")), library(), 48000.0, &err);
    auto flute = genie::buildRig(genie::starterGenome(library().ref("flute")), library(), 48000.0, &err);
    genie::Engine eng;
    eng.prepare(48000.0, 512);
    eng.setRig(violin);
    const std::size_t switchAt = 24064;   // a block boundary while the note sounds
    const auto out = runEngine(eng, 48000, {on(0, 62)}, 128, [&](std::size_t pos) {
        if (pos == switchAt) eng.setRig(flute);
    });
    // The violin note fades over 15 ms (720 samples); the flute has no note, so after the fade:
    // silence. Before the switch the violin plays; the fade is gradual (no step to zero).
    assert(rms(out.l, 19200, switchAt) > 0.01);
    for (std::size_t i = switchAt + 720; i < out.l.size(); ++i) assert(out.l[i] == 0.0f);
    const double first = rms(out.l, switchAt, switchAt + 180), last = rms(out.l, switchAt + 540, switchAt + 720);
    std::printf("  fade: first quarter %.1f dB, last quarter %.1f dB re the note\n",
                dbRatio(first, rms(out.l, 19200, switchAt)), dbRatio(last, rms(out.l, 19200, switchAt)));
    assert(first > 2.0 * last);
    assert(eng.fadingRig() == nullptr && eng.currentRig() == flute.get());
    // The new rig takes the engine's performance settings.
    genie::InstrumentParams p;
    p.voices = 2;
    eng.setPerformance(p);
    eng.setRig(violin);
    assert(violin->instrument.params().voices == 2);
}

void testEnginePreviewPlaysOnce()
{
    std::string err;
    const genie::Genome g = genie::starterGenome(library().ref("trumpet"));
    auto clip = genie::buildPreview(g, library(), 48000.0, &err);
    assert(clip && clip->left.size() == static_cast<std::size_t>(genie::kProbeSeconds * 48000.0));
    genie::Engine eng;
    eng.prepare(48000.0, 512);
    eng.setPreview(clip);
    assert(eng.previewPlaying());
    const std::size_t total = clip->left.size() + 9600;
    const auto out = runEngine(eng, total, {});
    for (std::size_t i = 0; i < clip->left.size(); ++i) assert(out.l[i] == std::clamp(clip->left[i], -4.0f, 4.0f) && out.r[i] == clip->right[i]);
    for (std::size_t i = clip->left.size(); i < total; ++i) assert(out.l[i] == 0.0f);
    assert(!eng.previewPlaying());
    // A preview mixes over live playing and reset() stops it.
    auto rig = genie::buildRig(g, library(), 48000.0, &err);
    eng.setRig(rig);
    eng.setPreview(clip);
    runEngine(eng, 4800, {on(0, 60)});
    assert(eng.previewPlaying() && eng.activeVoices() == 1);
    eng.reset();
    assert(!eng.previewPlaying() && eng.activeVoices() == 0);
}

void testParamSpecsMatchDefaults()
{
    // The performance parameters' defaults are InstrumentParams' defaults, and round-trip.
    float v[genie::kParamCount];
    for (std::uint32_t i = 0; i < genie::kParamCount; ++i) {
        const auto& s = genie::kParamSpecs[i];
        assert(s.minimum < s.maximum && s.defaultValue >= s.minimum && s.defaultValue <= s.maximum);
        assert(!s.logarithmic || s.minimum > 0.0f);
        v[i] = s.defaultValue;
    }
    assert(genie::performanceFromParams(v) == genie::InstrumentParams{});
    genie::InstrumentParams p;
    p.attackMs = 12.0f; p.voices = 3; p.glideMs = 90.0f; p.outputDb = -3.0f;
    genie::paramsFromPerformance(p, v);
    assert(genie::performanceFromParams(v) == p);
    // Every performance parameter's range covers what a preset may hold, except the 1 ms log
    // floor of attack/decay (InstrumentParams allows 0).
    assert(genie::kParamSpecs[genie::kParamVoices].maximum == genie::kMaxVoices);
}

std::vector<genie::Genome> fakeVariants(const genie::Genome& parent, int n, const char* tag)
{
    std::vector<genie::Genome> v;
    for (int i = 0; i < n; ++i) {
        genie::Genome g = parent;
        g.name = std::string(tag) + std::to_string(i);
        g.tiltDbOct = static_cast<float>(i + 1);
        v.push_back(g);
    }
    return v;
}

void testSessionFlow()
{
    genie::Session s;
    s.setCatalog(catalog());
    assert(s.view() == genie::Session::View::Starters && !s.hasParent());
    const char* first[] = {"violin", "flute", "trumpet", "saxophone", "vowels"};
    for (int i = 0; i < 5; ++i) assert(s.slot(i) && s.slot(i)->base.model == first[i]);
    assert(!s.slot(5) && !s.slot(-1));
    assert(s.live().base.model == "violin");
    assert(!s.pendingBreed());

    // More: the next five, then wrapping round the eleven.
    s.more();
    const char* second[] = {"bassoon", "clarinet", "trombone", "tuba", "melodica"};
    for (int i = 0; i < 5; ++i) assert(s.slot(i)->base.model == second[i]);
    s.more();
    assert(s.slot(0)->base.model == "sitar" && s.slot(1)->base.model == "violin" && s.slot(4)->base.model == "saxophone");
    {
        genie::Session w;   // the window keeps moving by five round the eleven: offset 15 mod 11 = 4
        w.setCatalog(catalog());
        w.more(); w.more(); w.more();
        assert(w.slot(0)->base.model == "vowels" && w.slot(1)->base.model == "bassoon");
    }

    // Choose a starter: it becomes the parent and a breed is requested.
    s.choose(4);   // saxophone in this window
    assert(s.view() == genie::Session::View::Breeding && s.hasParent());
    assert(s.live().base.model == "saxophone" && s.slot(0)->base.model == "saxophone");
    for (int i = 1; i < 5; ++i) assert(!s.slot(i));
    auto req = s.pendingBreed();
    assert(req && req->parent == s.live());
    const auto firstReq = *req;

    // Regenerate before the result arrives: the first result is stale and ignored.
    s.regenerate();
    req = s.pendingBreed();
    assert(req && req->id != firstReq.id && req->seed != firstReq.seed);
    assert(!s.applyBreed(firstReq.id, fakeVariants(firstReq.parent, 4, "old")));
    assert(s.applyBreed(req->id, fakeVariants(req->parent, 4, "a")));
    assert(!s.pendingBreed() && !s.applyBreed(req->id, fakeVariants(req->parent, 4, "again")));
    assert(s.slot(1)->name == "a0" && s.slot(4)->name == "a3");

    // Choose variant 2: it becomes the parent; the old generation goes on the history.
    s.choose(2);
    assert(s.live().name == "a1" && s.historyDepth() == 1 && !s.slot(1));
    req = s.pendingBreed();
    assert(s.applyBreed(req->id, fakeVariants(req->parent, 3, "b")));   // screening let three through
    assert(s.slot(3) && !s.slot(4));
    s.choose(0);   // the parent: nothing happens
    assert(s.historyDepth() == 1 && !s.pendingBreed());

    // Back restores the previous generation exactly (no new breed); then back to the starters
    // with the parent still the live sound.
    s.back();
    assert(s.live().base.model == "saxophone" && s.slot(2)->name == "a1" && !s.pendingBreed() && s.historyDepth() == 0);
    s.back();
    assert(s.view() == genie::Session::View::Starters && s.live().base.model == "saxophone");
    s.regenerate();   // no effect in the starters view
    assert(!s.pendingBreed());

    // Back while a breed runs makes its result stale.
    s.choose(0);
    req = s.pendingBreed();
    s.back();
    assert(!s.applyBreed(req->id, fakeVariants(req->parent, 4, "late")));

    // Loading a preset makes it the parent (pushing the current generation when breeding).
    genie::Genome preset = randomGenome(8);
    preset.base = library().ref("tuba");
    s.load(preset);
    assert(s.view() == genie::Session::View::Breeding && s.live() == preset && s.pendingBreed());
    s.load(randomGenome(9));
    assert(s.historyDepth() == 1);
}

void testSessionJsonRoundTrip()
{
    genie::Session s;
    s.setCatalog(catalog());
    s.more();
    s.choose(1);
    auto req = s.pendingBreed();
    s.applyBreed(req->id, fakeVariants(req->parent, 4, "x"));
    s.choose(4);
    req = s.pendingBreed();   // left pending: a reopened session asks again with the same seed

    genie::Session t;
    t.setCatalog(catalog());
    assert(t.fromJson(s.toJson()));
    assert(t.view() == s.view() && t.live() == s.live() && t.historyDepth() == 1);
    for (int i = 0; i < 5; ++i) assert((t.slot(i) == nullptr) == (s.slot(i) == nullptr) && (!t.slot(i) || *t.slot(i) == *s.slot(i)));
    auto again = t.pendingBreed();
    assert(again && again->seed == req->seed && again->parent == req->parent);
    assert(t.toJson() == s.toJson());
    t.back();
    assert(t.slot(4)->name == "x3" && t.live().base.model == "clarinet");

    // Malformed input changes nothing.
    const std::string before = t.toJson();
    assert(!t.fromJson("nope") && !t.fromJson("{\"format\":\"other\"}")
           && !t.fromJson("{\"format\":\"downspout.genie.session\",\"version\":2}"));
    assert(t.toJson() == before);
    // A starters-view session without a parent.
    genie::Session u;
    u.setCatalog(catalog());
    u.more();
    genie::Session v;
    v.setCatalog(catalog());
    assert(v.fromJson(u.toJson()) && v.slot(0)->base.model == "bassoon" && !v.hasParent() && !v.pendingBreed());
}

struct Case { const char* name; void (*fn)(); };

} // namespace

int main()
{
    const Case cases[] = {
        {"scaling", testScaling},
        {"expSigmoid", testExpSigmoid},
        {"normalizeHarmonics", testNormalizeHarmonics},
        {"sinCycles", testSinCycles},
        {"fftAgainstDft", testFftAgainstDft},
        {"harmonicLevels", testHarmonicLevels},
        {"hostNyquistCut", testHostNyquistCut},
        {"linearRamp", testLinearRamp},
        {"bankBlockSizeInvariance", testBankBlockSizeInvariance},
        {"glideAndRatios", testGlideAndRatios},
        {"chirpMatchesPhaseSum", testChirpMatchesPhaseSum},
        {"bankLongRunStable", testBankLongRunStable},
        {"retargetMidRamp", testRetargetMidRamp},
        {"noiseImpulseMatchesDdsp", testNoiseImpulseMatchesDdsp},
        {"noiseLevelMatchesModelRate", testNoiseLevelMatchesModelRate},
        {"noiseSpectralShape", testNoiseSpectralShape},
        {"noiseStreaming", testNoiseStreaming},
        {"sha256", testSha256},
        {"halfToFloat", testHalfToFloat},
        {"allModelsLoad", testAllModelsLoad},
        {"modelRejectsBadInput", testModelRejectsBadInput},
        {"decoderMatchesGolden", testDecoderMatchesGolden},
        {"instrumentSilentWithoutNotes", testInstrumentSilentWithoutNotes},
        {"instrumentPlaysPitchAndFrees", testInstrumentPlaysPitchAndFrees},
        {"instrumentOnsetLatency", testInstrumentOnsetLatency},
        {"instrumentBlockSizeInvariance", testInstrumentBlockSizeInvariance},
        {"instrumentVelocityAndLoudness", testInstrumentVelocityAndLoudness},
        {"everyParameterAudible", testEveryParameterAudible},
        {"instrumentVoiceStealing", testInstrumentVoiceStealing},
        {"instrumentMonoLegato", testInstrumentMonoLegato},
        {"instrumentSustainPedal", testInstrumentSustainPedal},
        {"instrumentAllNotesOff", testInstrumentAllNotesOff},
        {"instrumentResetKeepsPatch", testInstrumentResetKeepsPatch},
        {"instrumentConditioning", testInstrumentConditioning},
        {"instrumentFractionalHopRate", testInstrumentFractionalHopRate},
        {"rngMatchesReference", testRngMatchesReference},
        {"geneTableMatchesGenomeDefaults", testGeneTableMatchesGenomeDefaults},
        {"genomeJsonRoundTrip", testGenomeJsonRoundTrip},
        {"genomeJsonValidation", testGenomeJsonValidation},
        {"genomeIdCoversTheSound", testGenomeIdCoversTheSound},
        {"adapterIdentityIsExact", testAdapterIdentityIsExact},
        {"adapterGenes", testAdapterGenes},
        {"everyEngineGeneAudible", testEveryEngineGeneAudible},
        {"perturbationIsSeededAndLocal", testPerturbationIsSeededAndLocal},
        {"perturbedModelPlays", testPerturbedModelPlays},
        {"blendFrames", testBlendFrames},
        {"instrumentBlend", testInstrumentBlend},
        {"effectBypassIsExact", testEffectBypassIsExact},
        {"effectTone", testEffectTone},
        {"effectModDelayTaps", testEffectModDelayTaps},
        {"reverbDecayTime", testReverbDecayTime},
        {"reverbTailEndsAndIsStable", testReverbTailEndsAndIsStable},
        {"effectBlockSizeInvariance", testEffectBlockSizeInvariance},
        {"everyEffectGeneAudible", testEveryEffectGeneAudible},
        {"modelLibrary", testModelLibrary},
        {"resolveAndApply", testResolveAndApply},
        {"descriptorOnKnownSignals", testDescriptorOnKnownSignals},
        {"starterProbes", testStarterProbes},
        {"mutationIsDeterministicAndValid", testMutationIsDeterministicAndValid},
        {"mutationScalesWithDistance", testMutationScalesWithDistance},
        {"breedPicksFourDistinctVariants", testBreedPicksFourDistinctVariants},
        {"neighbouringSeedsShareNoCandidates", testNeighbouringSeedsShareNoCandidates},
        {"breedDistanceAndScreening", testBreedDistanceAndScreening},
        {"presetFiles", testPresetFiles},
        {"paramSpecsMatchDefaults", testParamSpecsMatchDefaults},
        {"engineMatchesDirectRender", testEngineMatchesDirectRender},
        {"engineRigSwitchFades", testEngineRigSwitchFades},
        {"enginePreviewPlaysOnce", testEnginePreviewPlaysOnce},
        {"sessionFlow", testSessionFlow},
        {"sessionJsonRoundTrip", testSessionJsonRoundTrip},
    };
    for (const Case& c : cases) {
        std::printf("%s\n", c.name);
        c.fn();
    }
    std::printf("genie core tests: %zu cases passed\n", std::size(cases));
    return 0;
}
