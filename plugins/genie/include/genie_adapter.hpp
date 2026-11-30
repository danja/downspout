#pragma once

// Genome layer L1: reshape one decoder frame before synthesis. Pure DSP on the
// network's outputs, so it can never make the network unstable.
//
// Order: amplitude gamma; formant warp (resample the harmonic distribution along
// frequency); spectral tilt; odd/even balance; harmonic limit; normalise below
// the model Nyquist (the graph's own postprocessing); air (partials above the
// model Nyquist, which the network never learned); noise gain and tilt.
// Inharmonicity changes partial frequencies, not levels: partialRatios().
// The default Adapter is an exact identity: adaptFrame() then equals
// normalizeHarmonics() x amplitude, bit for bit (asserted in the tests).

#include "genie_model.hpp"

#include <cstddef>

namespace genie {

inline constexpr std::size_t kMaxPartials = 64;   // == HarmonicBank::kMaxPartials

struct Adapter {
    float tiltDbOct = 0.0f;       // dB per octave of harmonic number
    float oddEven = 0.0f;         // -1..1: +1 cuts even harmonics 12 dB, -1 cuts odd ones
    float formantWarp = 1.0f;     // 0.5..2: >1 moves the spectral envelope up
    float inharmonicity = 0.0f;   // B in k*sqrt(1 + B*k^2)
    float harmonicLimit = 60.0f;  // highest partial number kept
    float air = 0.0f;             // 0..1: partials above the model Nyquist; 0.5 continues the
                                  // top learned octave's level, 1.0 is +6 dB
    float noiseGainDb = 0.0f;
    float noiseTiltDbOct = 0.0f;  // relative to 1 kHz
    float ampGamma = 1.0f;        // overall amplitude a -> a^gamma
};

// in: decoder output. f0Hz: the played fundamental. Writes kMaxPartials absolute
// partial amplitudes (zeros past the last one) and info.noiseBands noise
// magnitudes. Returns the number of partials in use. No allocation.
std::size_t adaptFrame(const Adapter& a, const ModelInfo& info, const DecoderFrame& in, float f0Hz,
                       float* amps, float* noise);

// Genome layer L3: blend two decoders' outputs for the same input. Geometric
// (log-domain) interpolation of amplitude, each harmonic and each noise band:
// x = a^(1-t) * b^t. Outputs, not weights, are blended: the eleven models share
// an architecture but were trained separately, so their weights do not align.
// t = 0 returns a and t = 1 returns b exactly. out may alias a.
void blendFrames(const DecoderFrame& a, const DecoderFrame& b, float t, std::size_t harmonics,
                 std::size_t noiseBands, DecoderFrame& out);

// Partial frequency ratios for the oscillator bank (k*sqrt(1 + B*k^2), k from 1).
void partialRatios(const Adapter& a, float* ratios, std::size_t count);

} // namespace genie
