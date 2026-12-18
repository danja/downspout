// genie_breed: Genie's breeding from the command line, for agents and scripts that pick a
// sound for a song part without the plugin's panel (docs/design.md, "Breeding from the
// command line").
//
//   genie_breed models
//   genie_breed starter MODEL --out DIR
//   genie_breed breed PARENT.genie --out DIR [--seed N] [--distance D] [--with OTHER.genie]
//                                   [--pick N] [--candidates N]
//   genie_breed render PRESET.genie --out FILE.wav
//
// Every command can take --models DIR (repeatable) to look for models somewhere other than
// the default places (genie_paths.hpp, then this source tree's models/).
//
// Each sound written is a .genie preset with a WAV of the breeder's probe phrase beside it
// (four notes across MIDI 55-72 at four velocities, then a tail; 48 kHz float) and a JSON
// report on stdout: files, the timbre descriptor, its distance from the parent and the
// genes that moved most. The same parent, seed, distance and counts give the same variants.

#include "genie_breeder.hpp"
#include "genie_genome.hpp"
#include "genie_library.hpp"
#include "genie_paths.hpp"

#include "json.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace {

constexpr double kRate = 48000.0;

struct Args {
    std::string command;
    std::vector<std::string> positional;
    std::vector<std::string> models;
    std::string out;
    std::string with;
    std::uint64_t seed = 1;
    double distance = 0.5;
    int pick = 4;
    int candidates = 32;
};

[[noreturn]] void fail(const std::string& why)
{
    std::fprintf(stderr, "genie_breed: %s\n", why.c_str());
    std::exit(1);
}

void usage()
{
    std::fprintf(stderr,
                 "usage:\n"
                 "  genie_breed models\n"
                 "  genie_breed starter MODEL --out DIR\n"
                 "  genie_breed breed PARENT.genie --out DIR [--seed N] [--distance 0..1] [--with OTHER.genie]\n"
                 "                    [--pick N] [--candidates N]\n"
                 "  genie_breed render PRESET.genie --out FILE.wav\n"
                 "  any command: --models DIR (repeatable)\n");
    std::exit(2);
}

double number(const std::string& text, const char* what)
{
    char* end = nullptr;
    const double v = std::strtod(text.c_str(), &end);
    if (text.empty() || *end != '\0' || !std::isfinite(v))
        fail(std::string(what) + " is not a number: " + text);
    return v;
}

Args parse(int argc, char** argv)
{
    Args a;
    if (argc < 2)
        usage();
    a.command = argv[1];
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        auto value = [&]() -> std::string {
            if (i + 1 >= argc)
                fail(arg + " needs a value");
            return argv[++i];
        };
        if (arg == "--models") a.models.push_back(value());
        else if (arg == "--out") a.out = value();
        else if (arg == "--with") a.with = value();
        else if (arg == "--seed") {
            const double s = number(value(), "--seed");
            if (s < 0 || s != std::floor(s) || s > 9.0e15)
                fail("--seed must be a whole number from 0");
            a.seed = static_cast<std::uint64_t>(s);
        }
        else if (arg == "--distance") a.distance = number(value(), "--distance");
        else if (arg == "--pick") a.pick = static_cast<int>(number(value(), "--pick"));
        else if (arg == "--candidates") a.candidates = static_cast<int>(number(value(), "--candidates"));
        else if (arg == "-h" || arg == "--help") usage();
        else if (!arg.empty() && arg[0] == '-') fail("unknown option " + arg);
        else a.positional.push_back(arg);
    }
    if (a.distance < 0.0 || a.distance > 1.0)
        fail("--distance must be from 0 to 1");
    if (a.pick < 1 || a.pick > 16)
        fail("--pick must be from 1 to 16");
    if (a.candidates < a.pick || a.candidates > 256)
        fail("--candidates must be from --pick to 256");
    return a;
}

genie::ModelLibrary& library(const Args& a)
{
    static genie::ModelLibrary lib;
    std::vector<std::string> dirs = a.models;
    if (dirs.empty()) {
        const std::string bundle = genie::homeDirectory() + "/.vst3/genie.vst3";
        dirs = genie::modelDirectories(fs::exists(bundle) ? bundle.c_str() : nullptr);
#ifdef GENIE_SOURCE_MODEL_DIR
        if (std::find(dirs.begin(), dirs.end(), GENIE_SOURCE_MODEL_DIR) == dirs.end())
            dirs.push_back(GENIE_SOURCE_MODEL_DIR);
#endif
    }
    for (const auto& d : dirs) {
        std::error_code ec;
        if (fs::is_directory(d, ec))
            lib.addDirectory(d);
    }
    if (lib.entries().empty())
        fail("no Genie models found (give --models DIR)");
    return lib;
}

// 32-bit float WAV, plain WAVE_FORMAT_IEEE_FLOAT (not EXTENSIBLE), interleaved stereo.
void writeWav(const std::string& path, const genie::ProbeAudio& audio)
{
    const std::uint32_t frames = static_cast<std::uint32_t>(std::min(audio.left.size(), audio.right.size()));
    const std::uint16_t channels = 2, bits = 32, format = 3;
    const std::uint32_t rate = static_cast<std::uint32_t>(audio.sampleRate);
    const std::uint32_t dataBytes = frames * channels * (bits / 8);
    const std::string tmp = path + ".part";
    {
        std::ofstream f(tmp, std::ios::binary);
        if (!f)
            fail("cannot write " + path);
        auto u32 = [&](std::uint32_t v) { f.write(reinterpret_cast<const char*>(&v), 4); };
        auto u16 = [&](std::uint16_t v) { f.write(reinterpret_cast<const char*>(&v), 2); };
        f.write("RIFF", 4); u32(36 + dataBytes); f.write("WAVE", 4);
        f.write("fmt ", 4); u32(16); u16(format); u16(channels); u32(rate);
        u32(rate * channels * (bits / 8)); u16(static_cast<std::uint16_t>(channels * (bits / 8))); u16(bits);
        f.write("data", 4); u32(dataBytes);
        for (std::uint32_t i = 0; i < frames; ++i) {
            const float lr[2] = {audio.left[i], audio.right[i]};
            f.write(reinterpret_cast<const char*>(lr), sizeof lr);
        }
        if (!f)
            fail("cannot write " + path);
    }
    fs::rename(tmp, path);
}

json descriptorJson(const genie::Descriptor& d)
{
    auto round = [](double v, double q) { return std::round(v / q) * q; };
    json bands = json::array();
    for (double b : d.bandsDb)
        bands.push_back(round(b, 0.1));
    return {{"finite", d.finite},
            {"peak", round(d.peak, 0.001)},
            {"level_db", round(d.levelDb, 0.1)},
            {"centroid_hz", round(1000.0 * std::pow(2.0, d.centroidOct), 1.0)},
            {"flatness_db", round(d.flatnessDb, 0.1)},
            {"bands_db", bands},
            {"attack_ms", round(1000.0 * d.attackS, 0.1)},
            {"tail_db", round(d.tailDb, 0.1)},
            {"width", round(d.width, 0.001)}};
}

// Genes that moved from parent to child, most-moved first (in mutation steps), as the panel shows them.
json changes(const genie::Genome& parent, const genie::Genome& child)
{
    std::vector<std::pair<float, std::string>> moved;
    for (const auto& s : genie::geneSpecs()) {
        const float d = std::fabs(child.*s.member - parent.*s.member) / s.step;
        if (d > 0.05f)
            moved.push_back({d, std::string(s.group) + "." + s.key});
    }
    std::stable_sort(moved.begin(), moved.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    json out = json::array();
    if (child.blend.model != parent.blend.model && !child.blend.empty())
        out.push_back("blend " + child.blend.model);
    if (child.perturbations.size() > parent.perturbations.size())
        out.push_back("new weights");
    for (const auto& m : moved)
        out.push_back(m.second);
    return out;
}

std::string slug(const std::string& text)
{
    std::string s;
    for (char c : text) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) s.push_back(static_cast<char>(std::tolower(u)));
        else if (!s.empty() && s.back() != '-') s.push_back('-');
    }
    while (!s.empty() && s.back() == '-')
        s.pop_back();
    return s.empty() ? "sound" : s;
}

genie::Genome loadPreset(const std::string& path)
{
    genie::Genome g;
    std::string error;
    if (!genie::loadGenomeFile(path, g, &error))
        fail(path + ": " + error);
    return g;
}

genie::ProbeAudio probe(const genie::Genome& g, genie::ModelLibrary& lib)
{
    genie::ResolvedSound sound;
    std::string error;
    if (!genie::resolve(g, lib, sound, &error))
        fail("cannot resolve " + (g.name.empty() ? std::string("the sound") : g.name) + ": " + error);
    return genie::renderProbe(sound, kRate);
}

// Writes STEM.genie and STEM.wav into dir; returns the report entry.
json writeSound(const fs::path& dir, const std::string& stem, const genie::Genome& g, genie::ModelLibrary& lib)
{
    const fs::path preset = dir / (stem + ".genie");
    const fs::path wav = dir / (stem + ".wav");
    std::string error;
    if (!genie::saveGenomeFile(preset.string(), g, &error))
        fail("cannot save " + preset.string() + ": " + error);
    const auto audio = probe(g, lib);
    writeWav(wav.string(), audio);
    return {{"name", g.name},
            {"id", genie::genomeId(g)},
            {"preset", fs::absolute(preset).string()},
            {"wav", fs::absolute(wav).string()},
            {"base", g.base.model},
            {"blend", g.blend.empty() ? json(nullptr) : json{{"model", g.blend.model}, {"amount", g.blendAmount}}},
            {"perturbations", g.perturbations.size()},
            {"descriptor", descriptorJson(genie::describe(audio))}};
}

fs::path outDirectory(const Args& a)
{
    if (a.out.empty())
        fail("--out DIR is required");
    std::error_code ec;
    fs::create_directories(a.out, ec);
    if (!fs::is_directory(a.out))
        fail("cannot create " + a.out);
    return a.out;
}

int models(const Args& a)
{
    auto& lib = library(a);
    json out = json::array();
    for (const auto& e : lib.entries())
        out.push_back({{"model", e.ref.model}, {"name", e.displayName}, {"path", e.path}});
    std::cout << out.dump(2) << "\n";
    return 0;
}

int starter(const Args& a)
{
    if (a.positional.size() != 1)
        usage();
    auto& lib = library(a);
    const genie::ModelRef ref = lib.ref(a.positional[0]);
    if (ref.empty())
        fail("no model called " + a.positional[0] + " (see genie_breed models)");
    const fs::path dir = outDirectory(a);
    const genie::Genome g = genie::starterGenome(ref);
    json out = writeSound(dir, slug(ref.model), g, lib);
    std::cout << out.dump(2) << "\n";
    return 0;
}

int breedCommand(const Args& a)
{
    if (a.positional.size() != 1)
        usage();
    auto& lib = library(a);
    const genie::Genome parent = loadPreset(a.positional[0]);
    genie::Genome other;
    genie::BreedOptions o;
    o.distance = static_cast<float>(a.distance);
    o.seed = a.seed;
    o.pick = a.pick;
    o.candidates = a.candidates;
    if (!a.with.empty()) {
        other = loadPreset(a.with);
        o.secondParent = &other;
    }
    const fs::path dir = outDirectory(a);
    const auto result = genie::breed(parent, lib, o);
    if (!result.ok)
        fail("breeding failed: " + result.error);

    int rejected = 0;
    for (const auto& c : result.candidates)
        rejected += c.rejected.empty() ? 0 : 1;
    json variants = json::array();
    const std::string base = slug(parent.name.empty() ? parent.base.model : parent.name);
    for (std::size_t k = 0; k < result.chosen.size(); ++k) {
        const auto& c = result.candidates[result.chosen[k]];
        const std::string stem = base + "-s" + std::to_string(a.seed) + "-" + std::to_string(k + 1);
        json entry = writeSound(dir, stem, c.genome, lib);
        entry["distance_from_parent"] = std::round(c.distance * 100.0) / 100.0;
        entry["changes"] = changes(parent, c.genome);
        variants.push_back(entry);
    }
    json out = {{"parent", {{"name", parent.name}, {"id", genie::genomeId(parent)},
                            {"descriptor", descriptorJson(result.parent)}}},
                {"seed", a.seed},
                {"distance", a.distance},
                {"target_distance", std::round(result.target * 100.0) / 100.0},
                {"candidates", result.candidates.size()},
                {"rejected", rejected},
                {"variants", variants}};
    if (!a.with.empty())
        out["second_parent"] = {{"name", other.name}, {"id", genie::genomeId(other)}};
    if (result.chosen.size() < static_cast<std::size_t>(a.pick))
        out["note"] = "fewer candidates passed screening than were asked for";
    std::cout << out.dump(2) << "\n";
    return 0;
}

int render(const Args& a)
{
    if (a.positional.size() != 1 || a.out.empty())
        usage();
    auto& lib = library(a);
    const genie::Genome g = loadPreset(a.positional[0]);
    const auto audio = probe(g, lib);
    const fs::path wav = a.out;
    if (wav.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(wav.parent_path(), ec);
    }
    writeWav(wav.string(), audio);
    json out = {{"name", g.name}, {"id", genie::genomeId(g)}, {"wav", fs::absolute(wav).string()},
                {"descriptor", descriptorJson(genie::describe(audio))}};
    std::cout << out.dump(2) << "\n";
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    const Args a = parse(argc, argv);
    if (a.command == "models") return models(a);
    if (a.command == "starter") return starter(a);
    if (a.command == "breed") return breedCommand(a);
    if (a.command == "render") return render(a);
    usage();
}
