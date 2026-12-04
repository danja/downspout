#include "genie_pitch.hpp"

#include <algorithm>
#include <cmath>

namespace genie {

// ---- Decimator -------------------------------------------------------------

static void butterworth2ndLP(double fc, double fs,
                              double& b0, double& b1, double& b2,
                              double& a1, double& a2)
{
    // Bilinear transform of a 2nd-order analogue Butterworth LP at fc Hz.
    const double wc = 2.0 * 3.14159265358979323846 * fc / fs;
    const double k  = 1.0 / std::tan(wc * 0.5);
    const double k2 = k * k;
    const double sq2k = 1.41421356237309504880 * k;
    const double norm = 1.0 / (k2 + sq2k + 1.0);
    b0 =  norm;
    b1 =  2.0 * norm;
    b2 =  norm;
    a1 =  2.0 * (1.0 - k2) * norm;
    a2 = (k2 - sq2k + 1.0) * norm;
}

void Decimator::prepare(double hostRate)
{
    ratio_ = (hostRate > 0.0 ? hostRate : 48000.0) / kTargetRate;
    // Anti-alias LP slightly below the target Nyquist for safety.
    butterworth2ndLP(7000.0, hostRate > 0.0 ? hostRate : 48000.0,
                     b0_, b1_, b2_, a1_, a2_);
    reset();
}

void Decimator::reset()
{
    phase_ = 0.0;
    x1_ = x2_ = y1_ = y2_ = 0.0;
}

void Decimator::process(const float* in, std::size_t n, std::vector<float>& out16)
{
    for (std::size_t i = 0; i < n; ++i) {
        // IIR filter (direct form II transposed is numerically cleaner,
        // but direct form I is fine at 7 kHz / 48 kHz).
        const double x0 = in[i];
        const double y0 = b0_ * x0 + b1_ * x1_ + b2_ * x2_
                        - a1_ * y1_ - a2_ * y2_;
        x2_ = x1_; x1_ = x0;
        y2_ = y1_; y1_ = y0;

        // Emit a 16 kHz sample whenever the phase counter crosses the ratio.
        phase_ += 1.0;
        while (phase_ >= ratio_) {
            out16.push_back(static_cast<float>(y0));
            phase_ -= ratio_;
        }
    }
}

// ---- YinDetector -----------------------------------------------------------

void YinDetector::reset()
{
    std::fill(std::begin(ring_), std::end(ring_), 0.0f);
    write_    = 0;
    fill_     = 0;
    hopCount_ = 0;
}

PitchFrame YinDetector::runYin() const
{
    // Copy the ring buffer in linear (time-ordered) order.
    float buf[kWindow];
    const int start = (write_ - fill_ + kWindow) % kWindow;
    for (int i = 0; i < kWindow; ++i)
        buf[i] = ring_[(start + i) % kWindow];

    // Power over the whole window.
    double power = 0.0;
    for (int i = 0; i < kWindow; ++i)
        power += static_cast<double>(buf[i]) * buf[i];
    power /= kWindow;

    PitchFrame frame;
    frame.powerDb = power > 1e-10 ? static_cast<float>(10.0 * std::log10(power)) : -100.0f;

    if (frame.powerDb < -60.0f) {
        // Too quiet: treat as unvoiced without running the full algorithm.
        frame.f0Hz = 0.0f;
        frame.aperiodicity = 1.0f;
        return frame;
    }

    static constexpr int halfN = kWindow / 2;

    // --- Step 1: difference function d[tau] ---
    // d[tau] = sum_{j=0}^{halfN-1} (x[j] - x[j+tau])^2, tau = 1..halfN
    // Stack array: halfN+1 = 513 floats = 2 kB, fine for the audio thread.
    float d[halfN + 1] = {};
    for (int tau = 1; tau <= halfN; ++tau) {
        for (int j = 0; j < halfN; ++j) {
            const float diff = buf[j] - buf[j + tau];
            d[tau] += diff * diff;
        }
    }

    // --- Step 2: cumulative mean normalized difference function ---
    d[0] = 1.0f;
    float cumsum = 0.0f;
    for (int tau = 1; tau <= halfN; ++tau) {
        cumsum += d[tau];
        d[tau] = (cumsum > 0.0f) ? (d[tau] * static_cast<float>(tau) / cumsum) : 1.0f;
    }

    // --- Step 3: absolute threshold ---
    // Find the first local minimum of d below the threshold.
    int tauMin = -1;
    for (int tau = 2; tau <= halfN; ++tau) {
        if (d[tau] < kThreshold) {
            // Walk to the bottom of this valley.
            while (tau + 1 <= halfN && d[tau + 1] < d[tau])
                ++tau;
            tauMin = tau;
            break;
        }
    }

    if (tauMin < 0) {
        // No sub-threshold dip: find the global minimum over a practical range
        // (minimum period ~2 ms at 16 kHz = tau 32; maximum ~40 ms = tau 640).
        tauMin = 32;
        for (int tau = 33; tau <= std::min(halfN, 640); ++tau)
            if (d[tau] < d[tauMin])
                tauMin = tau;
        // If the minimum is still above 0.35 there is no clear periodicity.
        if (d[tauMin] > 0.35f) {
            frame.f0Hz = 0.0f;
            frame.aperiodicity = d[tauMin];
            return frame;
        }
    }

    // --- Step 4: parabolic interpolation around tauMin ---
    float betterTau = static_cast<float>(tauMin);
    if (tauMin > 1 && tauMin < halfN) {
        const float s0 = d[tauMin - 1], s1 = d[tauMin], s2 = d[tauMin + 1];
        const float denom = 2.0f * (2.0f * s1 - s0 - s2);
        if (std::fabs(denom) > 1e-6f)
            betterTau = static_cast<float>(tauMin) + (s2 - s0) / denom;
    }
    betterTau = std::max(betterTau, 1.0f);

    frame.f0Hz = 16000.0f / betterTau;
    frame.aperiodicity = d[tauMin];
    return frame;
}

void YinDetector::process(const float* buf, std::size_t n, std::vector<PitchFrame>& frames)
{
    for (std::size_t i = 0; i < n; ++i) {
        ring_[write_] = buf[i];
        write_ = (write_ + 1) % kWindow;
        if (fill_ < kWindow)
            ++fill_;
        ++hopCount_;
        if (fill_ == kWindow && hopCount_ >= kHop) {
            hopCount_ = 0;
            frames.push_back(runYin());
        }
    }
}

} // namespace genie
