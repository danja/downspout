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
    std::vector<ModelRef> catalog;
    auto take = [&](const std::string& name) {
        for (const ModelRef& r : installed)
            if (r.model == name && std::none_of(catalog.begin(), catalog.end(), [&](const ModelRef& c) { return c.model == name; }))
                catalog.push_back(r);
    };
    for (const std::string& n : starterModels())
        take(n);
    for (const std::string& n : moreStarterModels())
        take(n);
    std::vector<ModelRef> rest;
    for (const ModelRef& r : installed)
        if (std::none_of(catalog.begin(), catalog.end(), [&](const ModelRef& c) { return c.model == r.model; }))
            rest.push_back(r);
    std::sort(rest.begin(), rest.end(), [](const ModelRef& a, const ModelRef& b) { return a.model < b.model; });
    catalog.insert(catalog.end(), rest.begin(), rest.end());
    starters_ = {};
    for (const auto& model : catalog)
        starters_.pool.push_back({starterGenome(model)});
    current_ = starters_;
    history_.clear();
    pending_.reset();
    live_ = initial_ = slot(0) ? *slot(0) : Genome{};
}

const Genome* Session::slot(int i) const
{
    if (i < 0 || i >= kSlots || offset() + i >= size())
        return nullptr;
    return &current_.pool[offset() + i].sound;
}

int Session::vote(int i) const
{
    return slot(i) ? current_.pool[offset() + i].vote : 0;
}

void Session::rate(int i, int vote)
{
    if (!busy() && slot(i))
        current_.pool[offset() + i].vote = std::clamp(vote, -1, 1);
}

void Session::page(int direction)
{
    if (!size())
        return;
    if (direction > 0)
        current_.offset = offset() + kSlots < size() ? offset() + kSlots : 0;
    else
        current_.offset = offset() ? offset() - kSlots : (size() - 1) / kSlots * kSlots;
}

void Session::select(int i)
{
    if (const Genome* g = slot(i))
        live_ = *g;
}

bool Session::breed(float distance)
{
    if (busy() || std::count_if(current_.pool.begin(), current_.pool.end(),
                                [](const Member& m) { return m.vote >= 0; }) < 2)
        return false;
    pending_ = BreedRequest{++requestId_, nextSeed_++, distance, current_.pool};
    return true;
}

bool Session::applyBreed(std::uint64_t id, const std::vector<Genome>& children)
{
    if (!busy() || pending_->id != id)
        return false;
    pending_.reset();
    if (children.size() < 2)
        return true; // Screening failed. Keep the votes for a retry.
    Generation next;
    next.number = generation() + 1;
    for (const Genome& g : children)
        next.pool.push_back({g});
    history_.push_back(std::move(current_));
    if (history_.size() > kMaxHistory)
        history_.erase(history_.begin());
    current_ = std::move(next);
    return true;
}

void Session::back()
{
    if (busy())
        pending_.reset();
    else if (!history_.empty()) {
        current_ = std::move(history_.back());
        history_.pop_back();
    }
}

std::string Session::toJson() const
{
    auto encode = [](const Generation& gen) {
        json pool = json::array();
        for (const Member& m : gen.pool)
            pool.push_back({{"sound", genomeObject(m.sound)}, {"vote", m.vote}});
        return json{{"pool", pool}, {"offset", gen.offset}, {"number", gen.number}};
    };
    json j = {{"format", "downspout.genie.session"}, {"version", 2},
              {"current", encode(current_)}, {"next_seed", nextSeed_},
              {"history", json::array()}};
    for (const Generation& gen : history_)
        j["history"].push_back(encode(gen));
    if (pending_)
        j["distance"] = pending_->distance;
    return j.dump();
}

bool Session::fromJson(const std::string& text)
try {
    const json j = json::parse(text);
    if (j.at("format") != "downspout.genie.session")
        return false;
    const bool legacy = j.at("version") == 1;
    if (!legacy && j.at("version") != 2)
        return false;
    Session s;
    s.starters_ = starters_;
    s.initial_ = initial_;
    s.live_ = live_;
    s.requestId_ = requestId_;
    s.nextSeed_ = j.value("next_seed", std::uint64_t{1});
    auto decode = [&](const json& item, Generation& gen) {
        if (legacy) {
            gen = starters_;
            if (item.value("view", "breeding") == "breeding") {
                std::vector<Member> old;
                Genome g;
                if (!genomeFrom(item.at("parent"), g))
                    return false;
                old.push_back({g});
                for (const auto& v : item.at("variants"))
                    if (genomeFrom(v, g))
                        old.push_back({g});
                gen.pool.insert(gen.pool.begin(), old.begin(), old.end());
            } else if (!gen.pool.empty()) {
                gen.offset = item.value("starter_offset", std::size_t{0}) % gen.pool.size() / kSlots * kSlots;
            }
            return true;
        }
        if (!item.at("pool").is_array())
            return false;
        for (const auto& row : item.at("pool")) {
            Member m;
            if (!genomeFrom(row.at("sound"), m.sound))
                return false;
            m.vote = std::clamp(row.at("vote").get<int>(), -1, 1);
            gen.pool.push_back(std::move(m));
        }
        gen.number = item.at("number").get<unsigned>();
        gen.offset = item.at("offset").get<std::size_t>();
        return gen.offset % kSlots == 0 && (gen.offset == 0 || gen.offset < gen.pool.size());
    };
    if (!decode(legacy ? j : j.at("current"), s.current_))
        return false;
    if (!j.at("history").is_array())
        return false;
    for (const auto& h : j.at("history")) {
        Generation gen;
        if (!decode(h, gen) || s.history_.size() >= kMaxHistory)
            return false;
        s.history_.push_back(std::move(gen));
    }
    if (!legacy && j.contains("distance")) {
        --s.nextSeed_;
        if (!s.breed(j.at("distance").get<float>()))
            return false;
    }
    *this = std::move(s);
    return true;
} catch (const json::exception&) {
    return false;
}

} // namespace genie
