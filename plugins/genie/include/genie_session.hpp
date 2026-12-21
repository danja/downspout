#pragma once

// The population and its votes belong to the session. The live instrument
// is an independent snapshot persisted by the host's sound key.
#include "genie_breeder.hpp"
#include "genie_genome.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace genie {

inline constexpr int kSlots = 5;
inline constexpr std::size_t kMaxHistory = 32;

inline constexpr int kPopulation = 20;

struct Member {
    Genome sound;
    int vote = 0;
};

struct BreedRequest {
    std::uint64_t id;
    std::uint64_t seed;
    float distance;
    std::vector<Member> pool;
    Genome child(Rng& rng) const;
};

class Session {
public:
    void setCatalog(const std::vector<ModelRef>& installed);
    const Genome* slot(int i) const;
    int vote(int i) const;
    void rate(int i, int vote);
    void page(int direction);
    std::size_t offset() const { return current_.offset; }
    std::size_t size() const { return current_.pool.size(); }
    unsigned generation() const { return current_.number; }

    const Genome& live() const { return live_; }
    void select(int i);
    void load(const Genome& g) { live_ = g; }
    const Genome& initial() const { return initial_; }

    bool breed(float distance);
    bool busy() const { return pending_.has_value(); }
    const std::optional<BreedRequest>& pendingBreed() const { return pending_; }
    bool applyBreed(std::uint64_t id, const std::vector<Genome>& children);
    bool canGoBack() const { return busy() || !history_.empty(); }
    void back();

    std::string toJson() const;
    bool fromJson(const std::string& text);

private:
    struct Generation {
        std::vector<Member> pool;
        std::size_t offset = 0;
        unsigned number = 1;
    };
    Generation starters_, current_;
    std::vector<Generation> history_;
    Genome initial_, live_;
    std::uint64_t nextSeed_ = 1;
    std::uint64_t requestId_ = 0;
    std::optional<BreedRequest> pending_;
};

} // namespace genie
