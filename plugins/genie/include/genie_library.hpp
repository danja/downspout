#pragma once

// Genie model library and genome resolution (worker thread only).
//
// A library lists the .gmodel files of one or more directories (the bundle's
// Resources/models first, then a user directory; the first file with a given
// stem wins) from their headers alone, and loads models on demand, caching
// them. A ModelRef resolves only if the file's source hash matches the one
// the preset recorded (an empty recorded hash matches anything).
//
// resolve() turns a genome into the models a voice needs: the base model with
// the genome's perturbations applied, and the blend model. applySound() then
// configures an Instrument and EffectStage from it.

#include "genie_effects.hpp"
#include "genie_genome.hpp"
#include "genie_instrument.hpp"
#include "genie_model.hpp"

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace genie {

struct LibraryEntry {
    ModelRef ref;               // ref.model is the file stem ("violin")
    std::string displayName;    // from the header ("Violin")
    std::string path;
};

class ModelLibrary {
public:
    // Scans dir for *.gmodel (sorted by name). Files that fail to parse are skipped and
    // reported in problems(). Returns the number of models added.
    std::size_t addDirectory(const std::string& dir);

    std::vector<LibraryEntry> entries() const;
    std::vector<std::string> problems() const;
    bool find(const std::string& model, LibraryEntry& out) const;
    ModelRef ref(const std::string& model) const;   // empty if unknown

    // Loads (or returns the cached) model; verifies the source hash.
    std::shared_ptr<const Model> load(const ModelRef& ref, std::string* error);

private:
    mutable std::mutex mutex_;
    std::vector<LibraryEntry> entries_;
    std::vector<std::string> problems_;
    std::map<std::string, std::shared_ptr<const Model>> cache_;
};

struct ResolvedSound {
    Genome genome;
    std::shared_ptr<const Model> base;    // perturbations applied
    std::shared_ptr<const Model> blend;   // nullptr: no blend
};

bool resolve(const Genome& g, ModelLibrary& library, ResolvedSound& out, std::string* error);

// Allocates (setModel/setBlend); not on the audio thread.
void applySound(const ResolvedSound& s, Instrument& instrument, EffectStage& effects);

} // namespace genie
