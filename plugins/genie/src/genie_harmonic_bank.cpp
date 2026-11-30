#include "genie_harmonic_bank.hpp"

#include "genie_dsp.hpp"

#include <algorithm>
#include <cmath>

namespace genie {

namespace {
constexpr std::uint64_t kRenormalisePeriod = 256;   // power of two
}

void HarmonicBank::prepare(double sampleRate)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    nyquist_ = sampleRate_ * 0.5;
    setHarmonicRatios();
    reset();
}

void HarmonicBank::reset()
{
    f0_ = 0.0;
    rampLeft_ = 0;
    clock_ = 0;
    active_ = 0;
    zr_.setOnes();
    zi_.setZero();
    rr_.setOnes();
    ri_.setZero();
    cr_.setOnes();
    ci_.setZero();
    rEndR_.setOnes();
    rEndI_.setZero();
    amp_.setZero();
    ampStep_.setZero();
    ampTarget_.setZero();
    on_.setZero();
}

void HarmonicBank::setHarmonicRatios()
{
    for (std::size_t k = 0; k < kMaxPartials; ++k)
        ratio_[static_cast<Eigen::Index>(k)] = static_cast<double>(k + 1);
}

void HarmonicBank::setPartialRatios(const float* ratios, std::size_t count)
{
    setHarmonicRatios();
    count = std::min(count, kMaxPartials);
    for (std::size_t k = 0; k < count; ++k)
        ratio_[static_cast<Eigen::Index>(k)] = ratios[k];
}

void HarmonicBank::setTarget(float f0Hz, const float* amps, std::size_t count, int rampSamples)
{
    count = std::min(count, kMaxPartials);
    const double target = std::max(0.0, static_cast<double>(f0Hz));
    // The frequency right now: mid-ramp it lies between the ramp's start and end. r holds the
    // current per-sample rotation, so read the fundamental's angle back from it; a partial's
    // ratio scales it. Before anything has sounded there is no pitch to glide from.
    double start = f0_;
    if (rampLeft_ > 0 && ratio_[0] > 0.0)
        start = std::atan2(static_cast<double>(ri_[0]), static_cast<double>(rr_[0]))
              * sampleRate_ / (2.0 * kPi * ratio_[0]);
    if (start <= 0.0)
        start = target;

    const bool ramp = rampSamples > 0;
    const double inv = ramp ? 1.0 / static_cast<double>(rampSamples) : 0.0;
    const double w = 2.0 * kPi / sampleRate_;
    Eigen::Index highest = -1;
    for (Eigen::Index k = 0; k < static_cast<Eigen::Index>(kMaxPartials); ++k) {
        const double ratio = ratio_[k];
        const double w0 = w * start * ratio;
        const double w1 = w * target * ratio;
        const double dw = ramp ? (w1 - w0) * inv : 0.0;
        const double wFirst = ramp ? w0 + dw : w1;
        rr_[k] = std::cos(wFirst);
        ri_[k] = std::sin(wFirst);
        cr_[k] = std::cos(dw);
        ci_[k] = std::sin(dw);
        rEndR_[k] = std::cos(w1);
        rEndI_[k] = std::sin(w1);
        on_[k] = std::max(start, target) * ratio < nyquist_ ? 1.0 : 0.0;

        const double t = static_cast<std::size_t>(k) < count ? static_cast<double>(amps[k]) : 0.0;
        ampTarget_[k] = t;
        if (ramp) {
            ampStep_[k] = (t - amp_[k]) * inv;
        } else {
            amp_[k] = t;
            ampStep_[k] = 0.0;
        }
        if (amp_[k] != 0.0 || t != 0.0)
            highest = k;
    }
    f0_ = target;
    rampLeft_ = ramp ? rampSamples : 0;
    if (!ramp) {
        rr_ = rEndR_;
        ri_ = rEndI_;
    }
    // Round the active span up to a SIMD-friendly multiple of 8.
    active_ = std::min<Eigen::Index>(((highest + 1) + 7) / 8 * 8, static_cast<Eigen::Index>(kMaxPartials));
}

bool HarmonicBank::silent() const
{
    return (amp_ == 0.0).all() && (ampStep_ == 0.0).all();
}

void HarmonicBank::renormalise()
{
    const Eigen::Index n = active_;
    const auto zInv = (zr_.head(n).square() + zi_.head(n).square()).rsqrt().eval();
    zr_.head(n) *= zInv;
    zi_.head(n) *= zInv;
    const auto rInv = (rr_.head(n).square() + ri_.head(n).square()).rsqrt().eval();
    rr_.head(n) *= rInv;
    ri_.head(n) *= rInv;
}

void HarmonicBank::render(float* out, std::size_t n)
{
    const Eigen::Index m = active_;
    Lanes tmp;
    for (std::size_t i = 0; i < n; ++i) {
        if (m > 0) {
            auto zr = zr_.head(m), zi = zi_.head(m), rr = rr_.head(m), ri = ri_.head(m);
            auto t = tmp.head(m);
            if (rampLeft_ > 0)
                amp_.head(m) += ampStep_.head(m);
            t = zr * rr - zi * ri;
            zi = zr * ri + zi * rr;
            zr = t;
            out[i] += static_cast<float>((amp_.head(m) * on_.head(m) * zi).sum());
            if (rampLeft_ > 0) {
                t = rr * cr_.head(m) - ri * ci_.head(m);
                ri = rr * ci_.head(m) + ri * cr_.head(m);
                rr = t;
            }
        }
        if (rampLeft_ > 0 && --rampLeft_ == 0) {
            amp_ = ampTarget_;
            ampStep_.setZero();
            rr_ = rEndR_;
            ri_ = rEndI_;
        }
        if ((++clock_ & (kRenormalisePeriod - 1)) == 0)
            renormalise();
    }
}

} // namespace genie
