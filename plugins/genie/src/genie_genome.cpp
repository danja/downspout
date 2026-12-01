#include "genie_genome.hpp"

#include "json.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace genie {

namespace {

using json = nlohmann::json;

struct PerfSpec {
    const char* key;
    float InstrumentParams::*member;
    float min, max;
};

// Ranges as documented on InstrumentParams.
const PerfSpec kPerf[] = {
    {"attack_ms", &InstrumentParams::attackMs, 0.0f, 2000.0f},
    {"decay_ms", &InstrumentParams::decayMs, 0.0f, 4000.0f},
    {"sustain", &InstrumentParams::sustain, 0.0f, 1.0f},
    {"release_ms", &InstrumentParams::releaseMs, 5.0f, 5000.0f},
    {"loudness_db", &InstrumentParams::loudnessDb, -40.0f, 0.0f},
    {"velocity_sens", &InstrumentParams::velocitySens, 0.0f, 1.0f},
    {"tune_cents", &InstrumentParams::tuneCents, -100.0f, 100.0f},
    {"bend_range", &InstrumentParams::bendRange, 0.0f, 24.0f},
    {"glide_ms", &InstrumentParams::glideMs, 0.0f, 2000.0f},
    {"output_db", &InstrumentParams::outputDb, -60.0f, 12.0f},
};

float clampValue(float v, float lo, float hi, float def)
{
    return std::isfinite(v) ? std::clamp(v, lo, hi) : def;
}

std::string hex64(std::uint64_t v)
{
    char buf[19];
    std::snprintf(buf, sizeof buf, "%016llx", static_cast<unsigned long long>(v));
    return buf;
}

bool parseHex64(const std::string& s, std::uint64_t& out)
{
    if (s.empty() || s.size() > 16)
        return false;
    std::uint64_t v = 0;
    for (char c : s) {
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return false;
        v = v << 4 | static_cast<std::uint64_t>(d);
    }
    out = v;
    return true;
}

json modelRefJson(const ModelRef& r) { return {{"model", r.model}, {"source_sha256", r.sourceSha256}}; }

// Everything that defines the sound: the part genomeId() hashes.
json soundJson(const Genome& g)
{
    json j;
    j["mode"] = g.target == Target::Effect ? "effect" : "instrument";
    j["base"] = modelRefJson(g.base);
    if (!g.blend.empty()) {
        j["blend"] = modelRefJson(g.blend);
        j["blend"]["amount"] = g.blendAmount;
    }
    for (const GeneSpec& s : geneSpecs())
        j[s.group][s.key] = g.*s.member;
    json p = json::array();
    for (const Perturbation& q : g.perturbations)
        p.push_back({{"layer", q.layer}, {"seed", hex64(q.seed)}, {"rank", q.rank}, {"sigma", q.sigma}});
    j["perturbations"] = p;
    return j;
}

float readFloat(const json& obj, const char* key, float current)
{
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number())
        return current;
    return it->get<float>();
}

} // namespace

const std::vector<GeneSpec>& geneSpecs()
{
    using L = GeneLayer;
    static const std::vector<GeneSpec> specs = {
        {"conditioning", "f0_shift_st", &Genome::f0ShiftSt, -12.0f, 12.0f, 0.0f, 3.0f, L::Conditioning, false},
        {"conditioning", "vibrato_depth_st", &Genome::vibratoDepthSt, 0.0f, 1.0f, 0.0f, 0.15f, L::Conditioning, false},
        {"conditioning", "vibrato_rate_hz", &Genome::vibratoRateHz, 0.5f, 10.0f, 5.0f, 1.5f, L::Conditioning, false},
        {"conditioning", "power_offset_db", &Genome::powerOffsetDb, -24.0f, 12.0f, 0.0f, 5.0f, L::Conditioning, false},
        {"conditioning", "power_gamma", &Genome::powerGamma, 0.5f, 2.0f, 1.0f, 0.2f, L::Conditioning, false},
        {"adapter", "tilt_db_oct", &Genome::tiltDbOct, -12.0f, 12.0f, 0.0f, 2.0f, L::Adapter, false},
        {"adapter", "odd_even", &Genome::oddEven, -1.0f, 1.0f, 0.0f, 0.3f, L::Adapter, false},
        {"adapter", "formant_warp", &Genome::formantWarp, 0.5f, 2.0f, 1.0f, 0.15f, L::Adapter, false},
        {"adapter", "inharmonicity", &Genome::inharmonicity, 0.0f, 0.002f, 0.0f, 0.0003f, L::Adapter, false},
        {"adapter", "harmonic_limit", &Genome::harmonicLimit, 4.0f, 60.0f, 60.0f, 8.0f, L::Adapter, true},
        {"adapter", "air", &Genome::air, 0.0f, 1.0f, 0.0f, 0.15f, L::Adapter, false},
        {"adapter", "noise_gain_db", &Genome::noiseGainDb, -30.0f, 12.0f, 0.0f, 4.0f, L::Adapter, false},
        {"adapter", "noise_tilt_db_oct", &Genome::noiseTiltDbOct, -12.0f, 12.0f, 0.0f, 2.0f, L::Adapter, false},
        {"adapter", "amp_gamma", &Genome::ampGamma, 0.5f, 2.0f, 1.0f, 0.15f, L::Adapter, false},
        {"effect", "reverb_mix", &Genome::reverbMix, 0.0f, 1.0f, 0.0f, 0.15f, L::Effect, false},
        {"effect", "reverb_decay_s", &Genome::reverbDecayS, 0.2f, 8.0f, 1.5f, 0.8f, L::Effect, false},
        {"effect", "reverb_tone", &Genome::reverbTone, 0.0f, 1.0f, 0.5f, 0.15f, L::Effect, false},
        {"effect", "mod_depth_ms", &Genome::modDepthMs, 0.0f, 10.0f, 0.0f, 1.5f, L::Effect, false},
        {"effect", "mod_rate_hz", &Genome::modRateHz, 0.05f, 8.0f, 0.5f, 0.6f, L::Effect, false},
        {"effect", "mod_mix", &Genome::modMix, 0.0f, 1.0f, 0.0f, 0.15f, L::Effect, false},
        {"effect", "tone_db", &Genome::toneDb, -12.0f, 12.0f, 0.0f, 2.0f, L::Effect, false},
    };
    return specs;
}

const std::vector<std::string>& perturbableLayers()
{
    // Kernel tensors of the .gmodel, least to most risky (design.md, L4).
    static const std::vector<std::string> layers = {"dense_out", "out_fc", "pw_fc", "f0_fc", "gru"};
    return layers;
}

Genome starterGenome(const ModelRef& base)
{
    Genome g;
    g.base = base;
    g.name = base.model;
    if (!g.name.empty())
        g.name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(g.name[0])));
    return g;
}

void clampGenome(Genome& g)
{
    for (const GeneSpec& s : geneSpecs()) {
        float v = clampValue(g.*s.member, s.min, s.max, s.def);
        if (s.integer)
            v = std::round(v);
        g.*s.member = v;
    }
    g.blendAmount = g.blend.empty() ? 0.0f : clampValue(g.blendAmount, 0.0f, 1.0f, 0.0f);

    const auto& layers = perturbableLayers();
    std::vector<Perturbation> kept;
    for (Perturbation p : g.perturbations) {
        if (std::find(layers.begin(), layers.end(), p.layer) == layers.end())
            continue;
        p.rank = std::clamp(p.rank, 1, 4);
        p.sigma = clampValue(p.sigma, 0.0f, 0.5f, 0.0f);
        if (p.sigma > 0.0f && kept.size() < kMaxPerturbations)
            kept.push_back(p);
    }
    g.perturbations = std::move(kept);

    InstrumentParams& perf = g.performance;
    const InstrumentParams defaults;
    for (const PerfSpec& s : kPerf)
        perf.*s.member = clampValue(perf.*s.member, s.min, s.max, defaults.*s.member);
    perf.voices = std::clamp(perf.voices, 1, kMaxVoices);

    if (g.lineage.size() > kMaxLineage)
        g.lineage.erase(g.lineage.begin(), g.lineage.end() - static_cast<std::ptrdiff_t>(kMaxLineage));
}

std::string genomeId(const Genome& g)
{
    // nlohmann::json objects are std::map-ordered, so dump() is canonical.
    const std::string text = soundJson(g).dump();
    std::uint64_t h = 0xcbf29ce484222325ull;
    for (unsigned char c : text) {
        h ^= c;
        h *= 0x100000001b3ull;
    }
    return hex64(h);
}

Conditioning conditioningOf(const Genome& g)
{
    Conditioning c;
    c.f0ShiftSemitones = g.f0ShiftSt;
    c.vibratoDepthSt = g.vibratoDepthSt;
    c.vibratoRateHz = g.vibratoRateHz;
    c.powerOffsetDb = g.powerOffsetDb;
    c.powerGamma = g.powerGamma;
    return c;
}

Adapter adapterOf(const Genome& g)
{
    Adapter a;
    a.tiltDbOct = g.tiltDbOct;
    a.oddEven = g.oddEven;
    a.formantWarp = g.formantWarp;
    a.inharmonicity = g.inharmonicity;
    a.harmonicLimit = g.harmonicLimit;
    a.air = g.air;
    a.noiseGainDb = g.noiseGainDb;
    a.noiseTiltDbOct = g.noiseTiltDbOct;
    a.ampGamma = g.ampGamma;
    return a;
}

EffectParams effectOf(const Genome& g)
{
    EffectParams e;
    e.reverbMix = g.reverbMix;
    e.reverbDecayS = g.reverbDecayS;
    e.reverbTone = g.reverbTone;
    e.modDepthMs = g.modDepthMs;
    e.modRateHz = g.modRateHz;
    e.modMix = g.modMix;
    e.toneDb = g.toneDb;
    return e;
}

std::string genomeToJson(const Genome& g)
{
    json j = soundJson(g);
    j["format"] = "downspout.genie";
    j["version"] = kGenieFormatVersion;
    j["name"] = g.name;
    json perf;
    perf["voices"] = g.performance.voices;
    for (const PerfSpec& s : kPerf)
        perf[s.key] = g.performance.*s.member;
    j["performance"] = perf;
    j["lineage"] = g.lineage;
    return j.dump(2) + "\n";
}

bool genomeFromJson(const std::string& text, Genome& out, std::string* error)
{
    auto fail = [&](const std::string& why) {
        if (error)
            *error = why;
        return false;
    };
    const json j = json::parse(text, nullptr, false);
    if (j.is_discarded() || !j.is_object())
        return fail("not a JSON object");
    if (j.value("format", std::string()) != "downspout.genie")
        return fail("not a downspout.genie preset");
    const auto version = j.find("version");
    if (version == j.end() || !version->is_number_integer())
        return fail("missing version");
    if (version->get<long long>() > kGenieFormatVersion)
        return fail("preset version " + std::to_string(version->get<long long>()) + " is newer than this Genie (" +
                    std::to_string(kGenieFormatVersion) + ")");

    auto readRef = [](const json& o, ModelRef& r) {
        if (!o.is_object())
            return false;
        const auto m = o.find("model");
        const auto h = o.find("source_sha256");
        if (m == o.end() || !m->is_string() || m->get<std::string>().empty())
            return false;
        r.model = m->get<std::string>();
        r.sourceSha256 = h != o.end() && h->is_string() ? h->get<std::string>() : std::string();
        return true;
    };

    Genome g;
    if (!j.contains("base") || !readRef(j["base"], g.base))
        return fail("missing base model");
    if (j.contains("blend") && readRef(j["blend"], g.blend))
        g.blendAmount = readFloat(j["blend"], "amount", 0.0f);
    g.name = j.value("name", std::string());
    g.target = j.value("mode", std::string()) == "effect" ? Target::Effect : Target::Instrument;

    for (const GeneSpec& s : geneSpecs()) {
        const auto grp = j.find(s.group);
        if (grp != j.end() && grp->is_object())
            g.*s.member = readFloat(*grp, s.key, s.def);
    }

    if (const auto p = j.find("perturbations"); p != j.end() && p->is_array()) {
        for (const json& e : *p) {
            if (!e.is_object())
                continue;
            Perturbation q;
            q.layer = e.value("layer", std::string());
            const auto seed = e.find("seed");
            if (seed == e.end())
                continue;
            if (seed->is_string()) {
                if (!parseHex64(seed->get<std::string>(), q.seed))
                    continue;
            } else if (seed->is_number_unsigned()) {
                q.seed = seed->get<std::uint64_t>();
            } else {
                continue;
            }
            const auto rank = e.find("rank");
            q.rank = rank != e.end() && rank->is_number_integer() ? rank->get<int>() : 1;
            q.sigma = readFloat(e, "sigma", 0.0f);
            g.perturbations.push_back(q);
        }
    }

    if (const auto perf = j.find("performance"); perf != j.end() && perf->is_object()) {
        for (const PerfSpec& s : kPerf)
            g.performance.*s.member = readFloat(*perf, s.key, g.performance.*s.member);
        const auto voices = perf->find("voices");
        if (voices != perf->end() && voices->is_number_integer())
            g.performance.voices = static_cast<int>(std::clamp<long long>(voices->get<long long>(), 1, kMaxVoices));
    }

    if (const auto lin = j.find("lineage"); lin != j.end() && lin->is_array())
        for (const json& e : *lin)
            if (e.is_string())
                g.lineage.push_back(e.get<std::string>());

    clampGenome(g);
    out = std::move(g);
    return true;
}

bool saveGenomeFile(const std::string& path, const Genome& g, std::string* error)
{
    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (error)
                *error = "cannot write " + tmp;
            return false;
        }
        out << genomeToJson(g);
        out.flush();
        if (!out) {
            if (error)
                *error = "write failed for " + tmp;
            std::remove(tmp.c_str());
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec) {
        if (error)
            *error = "cannot replace " + path + ": " + ec.message();
        std::remove(tmp.c_str());
        return false;
    }
    return true;
}

bool loadGenomeFile(const std::string& path, Genome& out, std::string* error)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error)
            *error = "cannot open " + path;
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (text.size() > (1u << 20)) {
        if (error)
            *error = path + " is too large for a preset";
        return false;
    }
    return genomeFromJson(text, out, error);
}

const std::vector<std::string>& starterModels()
{
    static const std::vector<std::string> m = {"violin", "flute", "trumpet", "saxophone", "vowels"};
    return m;
}

const std::vector<std::string>& moreStarterModels()
{
    static const std::vector<std::string> m = {"bassoon", "clarinet", "trombone", "tuba", "melodica", "sitar"};
    return m;
}

} // namespace genie
