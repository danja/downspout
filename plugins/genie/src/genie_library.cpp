#include "genie_library.hpp"

#include <algorithm>
#include <filesystem>

namespace genie {

namespace fs = std::filesystem;

std::size_t ModelLibrary::addDirectory(const std::string& dir)
{
    std::vector<fs::path> files;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && it->path().extension() == ".gmodel")
            files.push_back(it->path());
    std::sort(files.begin(), files.end());

    std::lock_guard<std::mutex> lock(mutex_);
    std::size_t added = 0;
    for (const fs::path& f : files) {
        const std::string stem = f.stem().string();
        if (std::any_of(entries_.begin(), entries_.end(), [&](const LibraryEntry& e) { return e.ref.model == stem; }))
            continue;   // an earlier directory already provides it
        ModelInfo info;
        std::string err;
        if (!Model::readInfoFile(f.string(), info, &err)) {
            problems_.push_back(err);
            continue;
        }
        entries_.push_back({{stem, info.sourceFileSha256}, info.name.empty() ? stem : info.name, f.string()});
        ++added;
    }
    return added;
}

std::vector<LibraryEntry> ModelLibrary::entries() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return entries_;
}

std::vector<std::string> ModelLibrary::problems() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return problems_;
}

bool ModelLibrary::find(const std::string& model, LibraryEntry& out) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (const LibraryEntry& e : entries_) {
        if (e.ref.model == model) {
            out = e;
            return true;
        }
    }
    return false;
}

ModelRef ModelLibrary::ref(const std::string& model) const
{
    LibraryEntry e;
    return find(model, e) ? e.ref : ModelRef{};
}

std::shared_ptr<const Model> ModelLibrary::load(const ModelRef& ref, std::string* error)
{
    LibraryEntry e;
    if (!find(ref.model, e)) {
        if (error)
            *error = "model '" + ref.model + "' is not installed";
        return nullptr;
    }
    if (!ref.sourceSha256.empty() && ref.sourceSha256 != e.ref.sourceSha256) {
        if (error)
            *error = "model '" + ref.model + "' differs from the one this sound was made with";
        return nullptr;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = cache_.find(ref.model);
        if (it != cache_.end())
            return it->second;
    }
    auto model = Model::loadFile(e.path, error);
    if (!model)
        return nullptr;
    std::lock_guard<std::mutex> lock(mutex_);
    return cache_.emplace(ref.model, model).first->second;
}

bool resolve(const Genome& g, ModelLibrary& library, ResolvedSound& out, std::string* error)
{
    ResolvedSound r;
    r.genome = g;
    auto base = library.load(g.base, error);
    if (!base)
        return false;
    r.base = g.perturbations.empty() ? base : base->withPerturbations(g.perturbations);
    if (!g.blend.empty() && g.blendAmount > 0.0f) {
        r.blend = library.load(g.blend, error);
        if (!r.blend)
            return false;
        const ModelInfo& a = r.base->info();
        const ModelInfo& b = r.blend->info();
        if (a.harmonics != b.harmonics || a.noiseBands != b.noiseBands || a.sampleRate != b.sampleRate
            || a.frameRate != b.frameRate) {
            if (error)
                *error = "models '" + g.base.model + "' and '" + g.blend.model + "' cannot be blended";
            return false;
        }
    }
    out = std::move(r);
    return true;
}

void applySound(const ResolvedSound& s, Instrument& instrument, EffectStage& effects)
{
    instrument.setModel(s.base);
    instrument.setBlend(s.blend, s.blend ? s.genome.blendAmount : 0.0f);
    instrument.setConditioning(conditioningOf(s.genome));
    instrument.setAdapter(adapterOf(s.genome));
    instrument.setParams(s.genome.performance);
    effects.setParams(effectOf(s.genome));
}

} // namespace genie
