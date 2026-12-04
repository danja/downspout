#pragma once

// Genie breeding session: what the panel shows and what Choose / More / Regenerate /
// Back / Load do (docs/design.md, "User flow"). Portable and synchronous: breeding
// itself runs elsewhere (the UI's worker thread). The session hands out a request
// (pendingBreed) and accepts the result only if it still answers the latest request,
// so a slow result can never overwrite a newer choice.
//
// Five slots are always shown:
//   Starters view: five starter genomes, a window over the installed models (the default
//                  five first; More moves the window on by five, wrapping).
//   Breeding view: slot 0 is the parent, slots 1-4 its variants (empty while breeding,
//                  or if screening let fewer through).
// The live sound is the parent; before anything is chosen, the first starter.

#include "genie_breeder.hpp"
#include "genie_genome.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace genie {

inline constexpr int kSlots = 5;
inline constexpr std::size_t kMaxHistory = 32;

struct BreedRequest {
    std::uint64_t id = 0;
    Genome parent;
    std::optional<Genome> crossParent;   // set when choosePair() was used
    std::uint64_t seed = 1;
};

class Session {
public:
    enum class View { Starters, Breeding };

    // Installed models, in starter order (starterModels() then moreStarterModels(), then any
    // others alphabetically). Resets the starter window.
    void setCatalog(const std::vector<ModelRef>& installed);

    View view() const { return view_; }
    // The genome in slot i, or nullptr for an empty slot.
    const Genome* slot(int i) const;
    const Genome& live() const;
    bool hasParent() const { return hasParent_; }
    std::size_t historyDepth() const { return history_.size(); }

    void choose(int slot);               // starter -> parent; variant -> new parent (parent kept in history)
    void choosePair(int slotA, int slotB);  // Starters view: cross two starters into one parent
    void more();                         // next five starters (Starters view)
    void prev();                         // previous five starters (Starters view)
    void shuffle();                      // jump to a pseudo-random starter window (Starters view)
    void regenerate();                   // fresh variants of the same parent
    void back();                         // previous generation, or the starters from the first one
    void load(const Genome& g);          // a preset becomes the parent

    std::size_t catalogSize() const { return catalog_.size(); }
    std::size_t starterOffset() const { return starterOffset_; }

    bool hasCrossParent() const { return crossParent_.has_value(); }
    std::optional<BreedRequest> pendingBreed() const;
    // Returns false (and changes nothing) for a stale or unknown request id.
    bool applyBreed(std::uint64_t id, const std::vector<Genome>& variants);

    std::string toJson() const;
    // Restores a saved session; genomes are validated as presets are. A pending breed is
    // re-requested (results are not saved). Returns false on malformed input (no change).
    bool fromJson(const std::string& text);

private:
    struct Generation {
        Genome parent;
        std::vector<Genome> variants;
        bool operator==(const Generation&) const = default;
    };
    void requestBreed();
    std::vector<Genome> starterWindow() const;

    std::vector<ModelRef> catalog_;
    View view_ = View::Starters;
    std::size_t starterOffset_ = 0;
    std::vector<Genome> starters_;
    bool hasParent_ = false;
    Genome parent_;
    std::optional<Genome> crossParent_;   // set while breeding from two parents
    std::vector<Genome> variants_;
    std::vector<Generation> history_;
    std::uint64_t nextSeed_ = 1;
    std::uint64_t requestId_ = 0;
    bool breedPending_ = false;
    std::uint64_t pendingSeed_ = 0;
};

} // namespace genie
