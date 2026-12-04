#include "genie_session.hpp"

#include "json.hpp"

#include <algorithm>

namespace genie {

namespace {

using json = nlohmann::json;

json genomeObject(const Genome& g) { return json::parse(genomeToJson(g)); }

bool genomeFrom(const json& j, Genome& out)
{
    return j.is_object() && genomeFromJson(j.dump(), out, nullptr);
}

} // namespace

void Session::setCatalog(const std::vector<ModelRef>& installed)
{
    catalog_.clear();
    auto take = [&](const std::string& name) {
        for (const ModelRef& r : installed)
            if (r.model == name && std::none_of(catalog_.begin(), catalog_.end(), [&](const ModelRef& c) { return c.model == name; }))
                catalog_.push_back(r);
    };
    for (const std::string& n : starterModels())
        take(n);
    for (const std::string& n : moreStarterModels())
        take(n);
    std::vector<ModelRef> rest;
    for (const ModelRef& r : installed)
        if (std::none_of(catalog_.begin(), catalog_.end(), [&](const ModelRef& c) { return c.model == r.model; }))
            rest.push_back(r);
    std::sort(rest.begin(), rest.end(), [](const ModelRef& a, const ModelRef& b) { return a.model < b.model; });
    catalog_.insert(catalog_.end(), rest.begin(), rest.end());
    starterOffset_ = 0;
    starters_ = starterWindow();
}

std::vector<Genome> Session::starterWindow() const
{
    std::vector<Genome> out;
    const std::size_t n = catalog_.size();
    for (std::size_t i = 0; i < std::min<std::size_t>(kSlots, n); ++i)
        out.push_back(starterGenome(catalog_[(starterOffset_ + i) % n]));
    return out;
}

const Genome* Session::slot(int i) const
{
    if (i < 0 || i >= kSlots)
        return nullptr;
    const auto k = static_cast<std::size_t>(i);
    if (view_ == View::Starters)
        return k < starters_.size() ? &starters_[k] : nullptr;
    if (k == 0)
        return &parent_;
    return k - 1 < variants_.size() ? &variants_[k - 1] : nullptr;
}

const Genome& Session::live() const
{
    static const Genome empty;
    if (hasParent_)
        return parent_;
    return starters_.empty() ? empty : starters_.front();
}

void Session::requestBreed()
{
    variants_.clear();
    breedPending_ = true;
    pendingSeed_ = nextSeed_++;
    ++requestId_;
}

void Session::choose(int i)
{
    const Genome* g = slot(i);
    if (!g)
        return;
    if (view_ == View::Starters) {
        parent_ = *g;
        crossParent_.reset();
        hasParent_ = true;
        history_.clear();
        view_ = View::Breeding;
        requestBreed();
        return;
    }
    if (i == 0)
        return;   // already the parent
    const Genome chosen = *g;
    history_.push_back({parent_, variants_});
    if (history_.size() > kMaxHistory)
        history_.erase(history_.begin());
    parent_ = chosen;
    crossParent_.reset();   // variants breed as single parents
    requestBreed();
}

void Session::choosePair(int a, int b)
{
    if (view_ != View::Starters)
        return;
    const Genome* ga = slot(a);
    const Genome* gb = slot(b);
    if (!ga || !gb || a == b)
        return;
    // Parent is a 50/50 blend of the two starters, so it plays immediately.
    parent_ = *ga;
    parent_.blend = gb->base;
    parent_.blendAmount = 0.5f;
    parent_.name = ga->name + " x " + gb->name;
    crossParent_ = *gb;
    hasParent_ = true;
    history_.clear();
    view_ = View::Breeding;
    requestBreed();
}

void Session::more()
{
    if (view_ != View::Starters || catalog_.empty())
        return;
    starterOffset_ = (starterOffset_ + kSlots) % catalog_.size();
    starters_ = starterWindow();
}

void Session::prev()
{
    if (view_ != View::Starters || catalog_.empty())
        return;
    const std::size_t n = catalog_.size();
    starterOffset_ = (starterOffset_ + n - kSlots % n) % n;
    starters_ = starterWindow();
}

void Session::shuffle()
{
    if (view_ != View::Starters || catalog_.empty())
        return;
    // LCG-style hash of the seed counter for a reproducible pseudo-random jump.
    const std::size_t hash = static_cast<std::size_t>(
        nextSeed_ * 6364136223846793005ULL + 1442695040888963407ULL);
    starterOffset_ = hash % catalog_.size();
    ++nextSeed_;
    starters_ = starterWindow();
}

void Session::regenerate()
{
    if (view_ == View::Breeding)
        requestBreed();
}

void Session::back()
{
    if (view_ != View::Breeding)
        return;
    breedPending_ = false;
    ++requestId_;   // any breed still running is now stale
    crossParent_.reset();
    if (history_.empty()) {
        view_ = View::Starters;   // the parent stays the live sound
        variants_.clear();
        return;
    }
    parent_ = history_.back().parent;
    variants_ = history_.back().variants;
    history_.pop_back();
}

void Session::load(const Genome& g)
{
    if (view_ == View::Breeding && hasParent_) {
        history_.push_back({parent_, variants_});
        if (history_.size() > kMaxHistory)
            history_.erase(history_.begin());
    }
    parent_ = g;
    crossParent_.reset();   // a loaded preset breeds as a single parent
    hasParent_ = true;
    view_ = View::Breeding;
    requestBreed();
}

std::optional<BreedRequest> Session::pendingBreed() const
{
    if (!breedPending_ || view_ != View::Breeding)
        return std::nullopt;
    return BreedRequest{requestId_, parent_, crossParent_, pendingSeed_};
}

bool Session::applyBreed(std::uint64_t id, const std::vector<Genome>& variants)
{
    if (!breedPending_ || id != requestId_ || view_ != View::Breeding)
        return false;
    variants_.assign(variants.begin(), variants.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(variants.size(), kSlots - 1)));
    breedPending_ = false;
    return true;
}

std::string Session::toJson() const
{
    json j;
    j["format"] = "downspout.genie.session";
    j["version"] = 1;
    j["view"] = view_ == View::Breeding ? "breeding" : "starters";
    j["starter_offset"] = starterOffset_;
    j["next_seed"] = nextSeed_;
    j["breed_pending"] = breedPending_;
    j["pending_seed"] = pendingSeed_;
    if (hasParent_)
        j["parent"] = genomeObject(parent_);
    if (crossParent_)
        j["cross_parent"] = genomeObject(*crossParent_);
    json vs = json::array();
    for (const Genome& g : variants_)
        vs.push_back(genomeObject(g));
    j["variants"] = vs;
    json hist = json::array();
    for (const Generation& gen : history_) {
        json h;
        h["parent"] = genomeObject(gen.parent);
        json hv = json::array();
        for (const Genome& g : gen.variants)
            hv.push_back(genomeObject(g));
        h["variants"] = hv;
        hist.push_back(h);
    }
    j["history"] = hist;
    return j.dump();
}

bool Session::fromJson(const std::string& text)
{
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object() || j.value("format", std::string()) != "downspout.genie.session"
        || !j.contains("version") || !j["version"].is_number_integer() || j["version"].get<int>() > 1)
        return false;

    Session s = *this;   // keeps the catalog
    s.view_ = j.value("view", std::string()) == "breeding" ? View::Breeding : View::Starters;
    s.starterOffset_ = 0;
    if (j.contains("starter_offset") && j["starter_offset"].is_number_unsigned() && !s.catalog_.empty())
        s.starterOffset_ = j["starter_offset"].get<std::size_t>() % s.catalog_.size();
    s.starters_ = s.starterWindow();
    s.nextSeed_ = j.contains("next_seed") && j["next_seed"].is_number_unsigned() ? j["next_seed"].get<std::uint64_t>() : 1;
    s.hasParent_ = j.contains("parent") && genomeFrom(j["parent"], s.parent_);
    if (!s.hasParent_)
        s.view_ = View::Starters;
    s.crossParent_.reset();
    if (s.hasParent_ && j.contains("cross_parent")) {
        Genome cp;
        if (genomeFrom(j["cross_parent"], cp))
            s.crossParent_ = std::move(cp);
    }
    auto readList = [](const json& arr, std::vector<Genome>& out) {
        out.clear();
        if (!arr.is_array())
            return;
        for (const json& e : arr) {
            Genome g;
            if (genomeFrom(e, g) && out.size() < kSlots - 1)
                out.push_back(g);
        }
    };
    s.variants_.clear();
    if (j.contains("variants"))
        readList(j["variants"], s.variants_);
    s.history_.clear();
    if (j.contains("history") && j["history"].is_array()) {
        for (const json& h : j["history"]) {
            Generation gen;
            if (!h.is_object() || !h.contains("parent") || !genomeFrom(h["parent"], gen.parent))
                continue;
            if (h.contains("variants"))
                readList(h["variants"], gen.variants);
            s.history_.push_back(gen);
        }
        if (s.history_.size() > kMaxHistory)
            s.history_.erase(s.history_.begin(), s.history_.end() - static_cast<std::ptrdiff_t>(kMaxHistory));
    }
    // A breed that was running when the session was saved is asked for again, with its seed.
    s.breedPending_ = s.view_ == View::Breeding && j.value("breed_pending", false);
    s.pendingSeed_ = j.contains("pending_seed") && j["pending_seed"].is_number_unsigned() ? j["pending_seed"].get<std::uint64_t>() : 0;
    ++s.requestId_;
    *this = std::move(s);
    return true;
}

} // namespace genie
