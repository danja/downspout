#pragma once

// 16 kHz decimator and YIN pitch detector for Genie effect mode.
//
// Decimator: takes host-rate samples, outputs 16 kHz samples via a 2nd-order
//   Butterworth IIR anti-alias filter + nearest-neighbour decimation.
//   Sufficient quality for pitch tracking.
//
// YinDetector: running 1024-sample window at 16 kHz, 320-sample hop (50 Hz).
//   On each completed hop, fires a PitchFrame with f0 (0 = unvoiced) and power.
//   Latency: one window = 1024 / 16000 s = 64 ms (host samples: windowSamples()).

#include <cmath>
#include <cstddef>
#include <vector>

namespace genie {

class Decimator {
public:
    static constexpr double kTargetRate = 16000.0;

    void prepare(double hostRate);
    void reset();

    // Push n samples from in; appends decimated samples to out16.
    void process(const float* in, std::size_t n, std::vector<float>& out16);

private:
    double ratio_ = 3.0;   // hostRate / kTargetRate
    double phase_ = 0.0;   // fractional input position for the next output sample

    // 2nd-order Butterworth IIR LP at 7000 Hz
    double b0_ = 1.0, b1_ = 0.0, b2_ = 0.0;
    double a1_ = 0.0, a2_ = 0.0;
    double x1_ = 0.0, x2_ = 0.0, y1_ = 0.0, y2_ = 0.0;
};

struct PitchFrame {
    float f0Hz    = 0.0f;     // 0 = unvoiced
    float powerDb = -100.0f;
    float aperiodicity = 1.0f;  // CMNDF at the detected period (lower = more confident)
};

class YinDetector {
public:
    static constexpr int kWindow    = 1024;
    static constexpr int kHop       = 320;
    static constexpr float kThreshold = 0.12f;

    void reset();

    // Push 16 kHz samples; appends a PitchFrame for each completed hop.
    void process(const float* buf, std::size_t n, std::vector<PitchFrame>& frames);

    // Latency at a given host sample rate: one YIN window in host samples.
    static std::size_t windowSamples(double hostRate)
    {
        return static_cast<std::size_t>(
            std::ceil(static_cast<double>(kWindow) * hostRate / Decimator::kTargetRate));
    }

private:
    PitchFrame runYin() const;

    float ring_[kWindow] {};   // circular buffer
    int   write_    = 0;       // next write position
    int   fill_     = 0;       // samples buffered (up to kWindow)
    int   hopCount_ = 0;       // samples since the last emitted frame
};

} // namespace genie
