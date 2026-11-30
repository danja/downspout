#pragma once

// Streaming additive oscillator bank: the real-time form of DDSP's
// core.harmonic_synthesis + oscillator_bank (angular_cumsum path).
//
// Controls arrive once per decoder frame. setTarget() ramps f0 and every partial
// amplitude linearly from their current values to the new ones over
// rampSamples (DDSP's 'linear' resampling of frame controls); after the ramp
// they hold, snapped exactly to the targets. Partial k's frequency is
// f0 * ratio[k]; ratios default to k + 1 (harmonic).
//
// Implementation: each partial is a unit phasor z rotated once per sample by
// r = exp(i*omega). A linear frequency ramp is exact in this form: r itself is
// rotated by the constant c = exp(i*delta_omega) each sample (a discrete chirp).
// sin/cos are evaluated only in setTarget(). The per-sample work is complex
// multiplies over the active partials, vectorised with Eigen. Phasors are
// renormalised every 256 samples of a global counter, so float drift is
// bounded and the output is bit-identical for any host block size.
//
// Nyquist (DDSP remove_above_nyquist): decided per frame. A partial whose
// frequency at the start or end of a ramp is at or above the host Nyquist is
// silent for that whole ramp. DDSP decides per sample; the difference matters
// only for a partial gliding across Nyquist within one frame.
//
// No allocation after prepare().

#include <Eigen/Core>

#include <cstddef>
#include <cstdint>

namespace genie {

class HarmonicBank {
public:
    static constexpr std::size_t kMaxPartials = 64;

    void prepare(double sampleRate);
    // Silence: zero amplitudes, phases and any ramp in progress. Keeps ratios.
    void reset();

    // amps[k] is the peak amplitude of partial k (DDSP amplitudes * distribution).
    // Partials at index >= count ramp to zero. rampSamples <= 0 jumps immediately.
    void setTarget(float f0Hz, const float* amps, std::size_t count, int rampSamples);

    // Frequency ratio of each partial to f0; ratios beyond count reset to harmonic.
    // Takes effect at the next setTarget().
    void setPartialRatios(const float* ratios, std::size_t count);
    void setHarmonicRatios();

    // Adds n samples to out.
    void render(float* out, std::size_t n);

    double sampleRate() const { return sampleRate_; }
    bool silent() const;

private:
    // Double lanes: in float, rounding in the per-sample chirp r *= c accumulated to a
    // 3.5e-4 rad phase error over one 960-sample glide (chirpMatchesPhaseSum).
    using Lanes = Eigen::Array<double, kMaxPartials, 1>;

    void renormalise();

    double sampleRate_ = 48000.0;
    double nyquist_ = 24000.0;
    double f0_ = 0.0;        // frequency at the end of the current ramp (or held)
    int rampLeft_ = 0;
    std::uint64_t clock_ = 0;
    Eigen::Index active_ = 0;   // partials [0, active_) are processed

    Lanes zr_, zi_;          // phasor
    Lanes rr_, ri_;          // per-sample rotation
    Lanes cr_, ci_;          // chirp: rotation of r per sample while ramping
    Lanes rEndR_, rEndI_;    // exact rotation at the ramp's end frequency
    Lanes amp_, ampStep_, ampTarget_;
    Lanes on_;               // 1 below Nyquist for this ramp, else 0
    Lanes ratio_;
};

} // namespace genie
