#pragma once

// Genie breeder (worker thread only): probe renders, descriptors, mutation,
// screening and the choice of four variants (docs/design.md, "Selecting four").
//
//   renderProbe   a fixed 2.4 s phrase (four notes across MIDI 55-72 at four
//                 velocities, then a tail) through the genome's instrument and
//                 effect stage
//   describe      a small timbre descriptor of a probe render
//   mutate        a child genome; Distance (0..1) scales every step and opens the
//                 deeper layers progressively (blend, then weight perturbation)
//   breed         about 32 mutants, screened (non-finite, clipping, silent, too
//                 close to the parent), then four picked by farthest-point
//                 sampling around a Distance-dependent target

#include "genie_genome.hpp"
#include "genie_library.hpp"
#include "genie_random.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace genie {

struct ProbeAudio {
    double sampleRate = 32000.0;
    std::vector<float> left, right;
};

inline constexpr double kProbeSeconds = 2.4;
inline constexpr double kProbeNotesEnd = 2.0;   // last note-off; the rest is tail

ProbeAudio renderProbe(const ResolvedSound& sound, double sampleRate);

struct Descriptor {
    static constexpr int kBands = 8;      // log-spaced 100 Hz .. 12 kHz
    bool finite = true;
    double peak = 0.0;                    // absolute sample peak, either channel
    double levelDb = -200.0;              // RMS over the notes, dBFS
    double centroidOct = 0.0;             // log2(centroid / 1 kHz), energy-weighted
    double flatnessDb = -60.0;            // spectral flatness in dB: about -2.5 for white noise,
                                          // far lower for pitched sounds; bins floored 60 dB
                                          // below the frame's peak (the floor bounds it at -60)
    std::array<double, kBands> bandsDb{}; // band energy relative to the frame total
    double attackS = 0.0;                 // first note: note-on to 70 % of its peak envelope
    double tailDb = -200.0;               // energy after the notes relative to during
    double width = 0.0;                   // 1 - |correlation(L, R)|
};

Descriptor describe(const ProbeAudio& audio);

// Weighted distance; 1 is a clear but modest difference (e.g. 6 dB of level, half an
// octave of centroid, 0.1 of flatness).
double descriptorDistance(const Descriptor& a, const Descriptor& b);

// A child of parent. distance 0..1:
//  - each conditioning/adapter gene mutates with probability 0.25 + 0.35 d, effect genes with
//    0.15 + 0.2 d, by a Gaussian of step x (0.3 + 1.7 d), reflected into range; at least one
//    conditioning/adapter gene always changes;
//  - L3: with probability 0.1 + 0.3 d a blend with another catalog model starts (amount
//    0.15 .. 0.3 + 0.4 d); an existing blend amount drifts, is dropped below 0.05, and its
//    model is swapped with probability 0.1 d;
//  - L4 above d = 0.3: with probability 0.8 (d - 0.3) a perturbation is added (rank 1-2,
//    sigma 0.02 .. 0.02 + 0.1 d; the GRU only above d = 0.7), and an existing one is dropped
//    with probability 0.2 d.
// The base model and performance are inherited; lineage gains the parent's id.
Genome mutate(const Genome& parent, float distance, Rng& rng, const std::vector<ModelRef>& catalog);

// A hybrid of two parents. distance 0..1:
//  - base/blend are assigned randomly (50/50) from a and b; blendAmount ~ Uniform(0.25, 0.75);
//  - each scalar gene is a Uniform(0,1)-weighted average of a and b's value;
//  - light per-gene mutation on top (probability 0.15 + 0.2 d, sigma 0.3 + 0.7 d);
//  - L4 above d = 0.3: with probability 0.4 (d - 0.3) one perturbation is added.
// Lineage carries both parent ids; performance comes from the primary parent.
Genome crossbreed(const Genome& a, const Genome& b, float distance, Rng& rng,
                  const std::vector<ModelRef>& catalog);

struct BreedOptions {
    float distance = 0.5f;          // 0..1, the panel's Distance knob
    std::uint64_t seed = 1;         // Regenerate = a new seed
    int candidates = 32;
    int pick = 4;
    double probeRate = 32000.0;
    const std::atomic<bool>* cancel = nullptr;   // checked between candidates
    std::atomic<int>* progress = nullptr;        // candidates finished so far (for the panel)
    const Genome* secondParent = nullptr;        // if set, use crossbreed() instead of mutate()
};

struct Candidate {
    Genome genome;
    Descriptor descriptor;
    double distance = 0.0;          // descriptorDistance to the parent
    std::string rejected;           // empty: passed screening
};

struct BreedResult {
    bool ok = false;                // false: the parent itself could not be resolved/rendered, or cancelled
    std::string error;
    Descriptor parent;
    double target = 0.0;            // the distance the picks aim for
    std::vector<Candidate> candidates;
    std::vector<std::size_t> chosen;   // indices into candidates, at most pick (fewer if too few pass)
    std::vector<Genome> variants() const;
};

// Screening: non-finite, peak above 1.0 (clips), level below -60 dBFS (silent), or closer than
// kMinParentDistance to the parent. If fewer than pick pass, up to as many candidates again are
// generated. Picks: the target is 0.75 + 3.25 * distance; candidates within [target/2, 2*target]
// are preferred; the first pick is the one nearest the target, each next one the farthest (by
// its nearest chosen neighbour) from those already chosen.
inline constexpr double kMinParentDistance = 0.3;
BreedResult breed(const Genome& parent, ModelLibrary& library, const BreedOptions& options);

} // namespace genie
