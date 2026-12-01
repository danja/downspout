#pragma once

// Genie genome: a small description of a sound, never a copy of the weights
// (docs/design.md, "Genome and variation"), and its .genie JSON form.
//
// Scalar genes live in one table (geneSpecs()) that drives clamping, JSON,
// mutation and the tests, so a gene cannot be added to one and missed in another.
// Layers: L1 adapter (decoder outputs), L2 conditioning (what the network hears),
// L3 blend (second model), L4 perturbations (seeded low-rank weight changes),
// FX effect stage.

#include "genie_effects.hpp"
#include "genie_instrument.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace genie {

enum class Target { Instrument, Effect };

struct ModelRef {
    std::string model;          // file stem, e.g. "violin"
    std::string sourceSha256;   // ModelInfo::sourceFileSha256 (precision-independent identity)
    bool empty() const { return model.empty(); }
    bool operator==(const ModelRef&) const = default;
};

struct Genome {
    std::string name;
    Target target = Target::Instrument;
    ModelRef base;
    ModelRef blend;             // empty: no blend
    float blendAmount = 0.0f;   // 0..1, share of the blend model

    // L2 conditioning
    float f0ShiftSt = 0.0f;
    float vibratoDepthSt = 0.0f;
    float vibratoRateHz = 5.0f;
    float powerOffsetDb = 0.0f;
    float powerGamma = 1.0f;

    // L1 adapter
    float tiltDbOct = 0.0f;
    float oddEven = 0.0f;
    float formantWarp = 1.0f;
    float inharmonicity = 0.0f;
    float harmonicLimit = 60.0f;
    float air = 0.0f;
    float noiseGainDb = 0.0f;
    float noiseTiltDbOct = 0.0f;
    float ampGamma = 1.0f;

    // Effect stage
    float reverbMix = 0.0f;
    float reverbDecayS = 1.5f;
    float reverbTone = 0.5f;
    float modDepthMs = 0.0f;
    float modRateHz = 0.5f;
    float modMix = 0.0f;
    float toneDb = 0.0f;

    std::vector<Perturbation> perturbations;   // L4, at most kMaxPerturbations
    InstrumentParams performance;
    std::vector<std::string> lineage;          // genomeId()s of ancestors, newest last

    bool operator==(const Genome&) const = default;
};

inline constexpr std::size_t kMaxPerturbations = 8;
inline constexpr std::size_t kMaxLineage = 32;
inline constexpr int kGenieFormatVersion = 1;

enum class GeneLayer { Conditioning, Adapter, Effect };

struct GeneSpec {
    const char* group;          // JSON object: "conditioning", "adapter", "effect"
    const char* key;            // JSON key
    float Genome::*member;
    float min, max, def;
    float step;                 // mutation standard deviation at Distance 1
    GeneLayer layer;
    bool integer;               // rounded after mutation and on load
};

const std::vector<GeneSpec>& geneSpecs();
const std::vector<std::string>& perturbableLayers();

Genome starterGenome(const ModelRef& base);

// Clamp every gene and performance value into range; non-finite values take the default.
void clampGenome(Genome& g);

// The sound's identity: a 16-hex-digit FNV-1a-64 of the canonical JSON without
// name, lineage and performance (those do not change the timbre).
std::string genomeId(const Genome& g);

// The engine-facing parts of a genome (L2 and L1).
Conditioning conditioningOf(const Genome& g);
Adapter adapterOf(const Genome& g);
EffectParams effectOf(const Genome& g);

std::string genomeToJson(const Genome& g);
// Clamps values, ignores unknown keys, refuses other formats and newer versions.
// On failure returns false, fills error and leaves out untouched.
bool genomeFromJson(const std::string& text, Genome& out, std::string* error);

// .genie files. save writes a temporary file beside the target and renames it over, so a
// failed save never leaves a half-written preset. load reads and validates (genomeFromJson).
bool saveGenomeFile(const std::string& path, const Genome& g, std::string* error);
bool loadGenomeFile(const std::string& path, Genome& out, std::string* error);

// Starter slots (design.md, "User flow"): the default five, then the six that More cycles in.
const std::vector<std::string>& starterModels();
const std::vector<std::string>& moreStarterModels();

} // namespace genie
