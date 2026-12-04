#include "downspout/dpf/MagnetoKit.hpp"

#include "genie_breeder.hpp"
#include "genie_params.hpp"
#include "genie_paths.hpp"
#include "genie_session.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

START_NAMESPACE_DISTRHO

namespace {

constexpr kit::Accent kTargetAccent {120, 98, 160};   // violet
constexpr kit::Accent kBreedAccent {176, 120, 52};    // amber
constexpr kit::Accent kMutateAccent {80, 148, 164};   // steel blue
constexpr kit::Accent kSlotAccent {72, 126, 150};     // teal
constexpr kit::Accent kParentAccent {168, 82, 70};    // red: the live sound
constexpr kit::Accent kPlayAccent {82, 132, 100};     // green

constexpr int kCandidates = 32;

struct Tables {
    std::array<kit::Range, genie::kParamCount> ranges {};
    std::array<float, genie::kParamCount> defaults {};
    Tables()
    {
        for (std::uint32_t i = 0; i < genie::kParamCount; ++i) {
            const auto& s = genie::kParamSpecs[i];
            ranges[i] = {s.minimum, s.maximum, s.integer, s.logarithmic};
            defaults[i] = s.defaultValue;
        }
    }
};

const Tables& tables()
{
    static const Tables t;
    return t;
}

std::string fmt(const char* format, double v)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), format, v);
    return buf;
}

// What each starter is, for the card's second line.
const char* character(const std::string& model)
{
    static const std::map<std::string, const char*> kinds = {
        {"violin", "bowed string"}, {"flute", "breathy woodwind"}, {"trumpet", "bright brass"},
        {"saxophone", "reed, voice-like"}, {"vowels", "sung vowels"}, {"bassoon", "double reed, low"},
        {"clarinet", "single reed, hollow"}, {"trombone", "brass, slide"}, {"tuba", "brass, bass"},
        {"melodica", "free reed"}, {"sitar", "plucked, buzzing string"},
    };
    const auto it = kinds.find(model);
    return it != kinds.end() ? it->second : "neural instrument";
}

// A gene's JSON key as a short label: "noise_tilt_db_oct" -> "noise tilt".
std::string geneLabel(const char* key)
{
    std::string k = key;
    for (const char* unit : {"_db_oct", "_db", "_st", "_hz", "_ms", "_s"}) {
        const std::string u = unit;
        if (k.size() > u.size() && k.compare(k.size() - u.size(), u.size(), u) == 0) {
            k.erase(k.size() - u.size());
            break;
        }
    }
    std::replace(k.begin(), k.end(), '_', ' ');
    return k;
}

// Genes that moved from parent to child, most-moved first (in mutation steps), as labels.
std::vector<std::string> changes(const genie::Genome& parent, const genie::Genome& child)
{
    std::vector<std::pair<float, const char*>> moved;
    for (const auto& s : genie::geneSpecs()) {
        const float d = std::fabs(child.*s.member - parent.*s.member) / s.step;
        if (d > 0.05f)
            moved.push_back({d, s.key});
    }
    std::sort(moved.begin(), moved.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<std::string> out;
    for (const auto& m : moved)
        out.push_back(geneLabel(m.second));
    if (child.perturbations.size() > parent.perturbations.size())
        out.insert(out.begin(), "new weights");
    return out;
}

std::string ms(float v) { return v >= 1000.0f ? fmt("%.2f s", v / 1000.0) : fmt("%.0f ms", v); }

}  // namespace

// The UI owns breeding: a Session (what the five slots show), a worker thread that breeds and
// describes sounds, and its own model library. The chosen sound and previews go to the DSP as
// state; the session is saved in the "session" state key so a reopened editor or project
// resumes where it was.
class GenieUI : public MagnetoUI {
public:
    GenieUI()
        : MagnetoUI(tables().ranges.data(), genie::kParamCount, tables().defaults.data())
    {
        for (const std::string& dir : genie::modelDirectories(getBundlePath()))
            library_.addDirectory(dir);
        std::vector<genie::ModelRef> refs;
        for (const auto& e : library_.entries()) {
            refs.push_back(e.ref);
            displayNames_[e.ref.model] = e.displayName;
        }
        session_.setCatalog(refs);
        worker_ = std::thread([this] { workerLoop(); });
    }

    ~GenieUI() override
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            quit_ = true;
            cancel_.store(true);
        }
        cv_.notify_all();
        if (worker_.joinable())
            worker_.join();
    }

protected:
    enum Action {
        kMore = 1, kRegenerate, kBack, kSave, kLoad, kShuffle, kPrev, kMutate,
        kChoose0 = 10,
        kPreview0 = 20,
    };

    void stateChanged(const char* key, const char* value) override
    {
        const std::string v = value != nullptr ? value : "";
        if (std::strcmp(key, genie::kStateSession) == 0) {
            if (!v.empty() && v != lastSessionJson_ && session_.fromJson(v))
                lastSessionJson_ = v;
        } else if (std::strcmp(key, genie::kStateSound) == 0) {
            lastSoundJson_ = v;
        }
        repaint();
    }

    void sendValue(const std::uint32_t parameter, const float v) override
    {
        setParameterValue(parameter, v);
    }

    void onAction(const int id) override
    {
        message_.clear();
        if (id >= kChoose0 && id < kChoose0 + genie::kSlots) {
            const int slot = id - kChoose0;
            if (session_.view() == genie::Session::View::Starters) {
                if (crossFirstSlot_ < 0) {
                    // First click: select as primary; wait for confirmation or cross-partner.
                    crossFirstSlot_ = slot;
                } else if (crossFirstSlot_ == slot) {
                    // Second click on the same slot: single-parent breed.
                    session_.choose(slot);
                    crossFirstSlot_ = -1;
                } else {
                    // Second click on a different slot: cross-breed.
                    session_.choosePair(crossFirstSlot_, slot);
                    crossFirstSlot_ = -1;
                }
            } else {
                session_.choose(slot);
            }
        } else if (id >= kPreview0 && id < kPreview0 + genie::kSlots) {
            preview(id - kPreview0);
        } else {
            switch (id) {
            case kMore: session_.more(); crossFirstSlot_ = -1; break;
            case kPrev: session_.prev(); crossFirstSlot_ = -1; break;
            case kShuffle: session_.shuffle(); crossFirstSlot_ = -1; break;
            case kRegenerate: session_.regenerate(); break;
            case kBack: session_.back(); crossFirstSlot_ = -1; break;
            case kSave: browse(true); break;
            case kLoad: browse(false); break;
            case kMutate: {
                if (session_.hasParent()) {
                    std::vector<genie::ModelRef> catalog;
                    for (const genie::LibraryEntry& e : library_.entries())
                        catalog.push_back(e.ref);
                    genie::Rng rng(nextMutateSeed_++);
                    genie::Genome mutated = genie::mutate(session_.live(),
                                                          value(genie::kParamDistance),
                                                          rng, catalog);
                    session_.load(mutated);
                }
                break;
            }
            default: break;
            }
        }
        sync();
        repaint();
    }

    void uiIdle() override
    {
        bool changed = false;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (auto& r : breedDone_) {
                for (const auto& [gid, d] : r.descriptors)
                    descriptors_[gid] = d;
                if (!r.error.empty())
                    message_ = "Cannot breed: " + r.error;
                session_.applyBreed(r.id, r.variants);
            }
            for (auto& [gid, d] : described_)
                descriptors_[gid] = d;
            changed = !breedDone_.empty() || !described_.empty();
            breedDone_.clear();
            described_.clear();
        }
        if (changed)
            sync();
        submitJobs();
        // Progress and the preview light come from the worker and output parameters.
        const int p = progress_.load();
        const bool playing = value(genie::kParamPreviewPlaying) > 0.5f;
        if (changed || p != shownProgress_ || playing != shownPlaying_) {
            shownProgress_ = p;
            shownPlaying_ = playing;
            repaint();
        }
    }

    void uiFileBrowserSelected(const char* filename) override
    {
        if (filename == nullptr)
            return;
        std::string path = filename;
        std::string error;
        if (savingPreset_) {
            if (std::filesystem::path(path).extension() != ".genie")
                path += ".genie";
            genie::Genome g = session_.live();
            g.name = std::filesystem::path(path).stem().string();
            g.performance = currentPerformance();
            message_ = genie::saveGenomeFile(path, g, &error) ? "Saved " + path : "Cannot save: " + error;
        } else {
            genie::Genome g;
            if (genie::loadGenomeFile(path, g, &error)) {
                session_.load(g);
                float v[genie::kParamCount];
                for (std::uint32_t i = 0; i < genie::kParamCount; ++i)
                    v[i] = value(i);
                genie::paramsFromPerformance(g.performance, v);
                for (std::uint32_t i = genie::kParamOutput; i <= genie::kParamVoices; ++i)
                    commit(i, v[i]);
                message_ = "Loaded " + g.name;
                sync();
            } else {
                message_ = "Cannot load: " + error;
            }
        }
        repaint();
    }

    void onNanoDisplay() override
    {
        const float width = static_cast<float>(getWidth());
        beginFrame();
        drawHeader("Genie", "DDSP instrument breeder",
                   "Pick a neural instrument, then breed it: each round offers four variants of the sound you choose.");
        const float x = 24.0f, w = width - 48.0f;
        constexpr float kMutateW = 192.0f;
        const float breedW = w - 312.0f - 12.0f - kMutateW;
        drawTargetPanel({x, 108.0f, 300.0f, 116.0f});
        drawBreedPanel({x + 312.0f, 108.0f, breedW, 116.0f});
        drawMutatePanel({x + 312.0f + breedW + 12.0f, 108.0f, kMutateW, 116.0f});
        const float gap = 12.0f;
        const float cw = (w - gap * (genie::kSlots - 1)) / genie::kSlots;
        for (int i = 0; i < genie::kSlots; ++i)
            drawSlot(i, {x + static_cast<float>(i) * (cw + gap), 236.0f, cw, 300.0f});
        drawPerformancePanel({x, 548.0f, w, 184.0f});
    }

private:
    struct BreedOutcome {
        std::uint64_t id = 0;
        std::vector<genie::Genome> variants;
        std::vector<std::pair<std::string, genie::Descriptor>> descriptors;
        std::string error;
    };

    // ---- state sync -------------------------------------------------------------------------

    genie::InstrumentParams currentPerformance() const
    {
        float v[genie::kParamCount];
        for (std::uint32_t i = 0; i < genie::kParamCount; ++i)
            v[i] = value(i);
        return genie::performanceFromParams(v);
    }

    // Sends the live sound when it changed, and saves the session.
    void sync()
    {
        if (session_.hasParent()) {
            const std::string sound = genie::genomeToJson(session_.live());
            if (sound != lastSoundJson_) {
                lastSoundJson_ = sound;
                setState(genie::kStateSound, sound.c_str());
            }
        }
        const std::string s = session_.toJson();
        if (s != lastSessionJson_) {
            lastSessionJson_ = s;
            setState(genie::kStateSession, s.c_str());
        }
    }

    void preview(int slot)
    {
        const genie::Genome* g = session_.slot(slot);
        if (!g)
            return;
        genie::Genome p = *g;
        p.performance = currentPerformance();
        const std::string request = std::to_string(++previewNonce_) + "\n" + genie::genomeToJson(p);
        previewSlot_ = slot;
        previewGenomeId_ = genie::genomeId(*g);
        setState(genie::kStatePreview, request.c_str());
    }

    void browse(bool saving)
    {
        savingPreset_ = saving;
        presetDir_ = genie::presetDirectory();
        defaultName_ = session_.live().name.empty() ? "genie" : session_.live().name;
        for (char& c : defaultName_)
            if (c == '/' || c == '\\' || c == '#' || c == ':')
                c = '_';
        defaultName_ += ".genie";
        FileBrowserOptions o;
        o.saving = saving;
        o.title = saving ? "Save Genie preset" : "Load Genie preset";
        o.startDir = presetDir_.empty() ? nullptr : presetDir_.c_str();
        o.defaultName = saving ? defaultName_.c_str() : nullptr;
        if (!openFileBrowser(o))
            message_ = "No file browser is available here";
    }

    // ---- worker -----------------------------------------------------------------------------

    void submitJobs()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (auto req = session_.pendingBreed(); req && req->id != submittedBreed_) {
            submittedBreed_ = req->id;
            breedJob_ = *req;
            breedDistance_ = value(genie::kParamDistance);
            cancel_.store(true);   // stops a breed that is still running; the worker resets it
        }
        for (int i = 0; i < genie::kSlots; ++i) {
            const genie::Genome* g = session_.slot(i);
            if (!g)
                continue;
            const std::string gid = genie::genomeId(*g);
            if (descriptors_.count(gid) || queued_.count(gid))
                continue;
            queued_.insert({gid, true});
            describeJobs_.push_back(*g);
        }
        cv_.notify_all();
    }

    void workerLoop()
    {
        for (;;) {
            std::optional<genie::BreedRequest> breed;
            std::optional<genie::Genome> describe;
            float distance = 0.5f;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this] { return quit_ || breedJob_ || !describeJobs_.empty(); });
                if (quit_)
                    return;
                if (breedJob_) {
                    breed = std::move(breedJob_);
                    breedJob_.reset();
                    distance = breedDistance_;
                    cancel_.store(false);
                    progress_.store(0);
                    breeding_.store(true);
                } else {
                    describe = describeJobs_.front();
                    describeJobs_.pop_front();
                }
            }
            if (breed) {
                genie::BreedOptions o;
                o.distance = distance;
                o.seed = breed->seed;
                o.candidates = kCandidates;
                o.cancel = &cancel_;
                o.progress = &progress_;
                // crossParent must outlive the breed() call; store it here on the stack.
                std::optional<genie::Genome> crossParentCopy = breed->crossParent;
                o.secondParent = crossParentCopy ? &(*crossParentCopy) : nullptr;
                const genie::BreedResult r = genie::breed(breed->parent, library_, o);
                breeding_.store(false);
                if (!r.ok && r.error == "cancelled")
                    continue;
                BreedOutcome out;
                out.id = breed->id;
                out.error = r.error;
                if (r.ok) {
                    out.variants = r.variants();
                    out.descriptors.push_back({genie::genomeId(breed->parent), r.parent});
                    for (std::size_t i : r.chosen)
                        out.descriptors.push_back({genie::genomeId(r.candidates[i].genome), r.candidates[i].descriptor});
                }
                std::lock_guard<std::mutex> lock(mutex_);
                breedDone_.push_back(std::move(out));
            } else if (describe) {
                genie::ResolvedSound s;
                std::string err;
                genie::Descriptor d;
                d.finite = false;
                if (genie::resolve(*describe, library_, s, &err))
                    d = genie::describe(genie::renderProbe(s, 32000.0));
                std::lock_guard<std::mutex> lock(mutex_);
                described_.push_back({genie::genomeId(*describe), d});
            }
        }
    }

    // ---- drawing ----------------------------------------------------------------------------

    std::string modelName(const std::string& model) const
    {
        const auto it = displayNames_.find(model);
        return it != displayNames_.end() ? it->second : model;
    }

    void drawTargetPanel(const Rect b)
    {
        drawPanel(b, "TARGET", kTargetAccent);
        const float x = b.x + 14.0f, w = b.w - 28.0f;
        static constexpr const char* kTargets[] = {"Instrument", "Effect"};
        drawSegments(genie::kParamTarget, kTargets, 2, {x, b.y + 44.0f, w, 28.0f}, kTargetAccent);
        const bool effectMode = value(genie::kParamTarget) >= 0.5f;
        if (effectMode) {
            const float dw = value(genie::kParamDryWet);
            drawSlider(genie::kParamDryWet, "Dry / Wet",
                       fmt("%.0f %%", dw * 100.0).c_str(),
                       {x, b.y + 80.0f, w, 28.0f}, kTargetAccent);
        } else {
            label(x, b.y + 82.0f, "MIDI plays the live sound.", true, 11.0f);
            label(x, b.y + 96.0f, "Effect (audio in): route audio through Genie.", true, 11.0f);
        }
    }

    void drawBreedPanel(const Rect b)
    {
        const bool starters = session_.view() == genie::Session::View::Starters;
        const bool effectMode = value(genie::kParamTarget) >= 0.5f;
        drawPanel(b, "BREED", kBreedAccent, starters ? "choose a starting instrument" : "choose a variant to breed from it");
        const float x = b.x + 14.0f, y = b.y + 42.0f;
        const float d = value(genie::kParamDistance);
        const char* feel = d < 0.25f ? "subtle" : d < 0.6f ? "moderate" : d < 0.85f ? "bold" : "wild";
        drawSlider(genie::kParamDistance, "Distance", fmt("%.2f  ", d).append(feel).c_str(), {x, y, 160.0f, 34.0f}, kBreedAccent);

        float bx = x + 180.0f;
        const float by = y + 2.0f, bh = 28.0f;
        if (starters) {
            drawButton(kPrev, "< Prev", {bx, by, 68.0f, bh}, kBreedAccent);
            bx += 76.0f;
            drawButton(kMore, "More >", {bx, by, 68.0f, bh}, kBreedAccent);
            bx += 76.0f;
            drawButton(kShuffle, "Shuffle", {bx, by, 76.0f, bh}, kBreedAccent);
        } else {
            drawButton(kRegenerate, "Regenerate", {bx, by, 104.0f, bh}, kBreedAccent);
            bx += 112.0f;
            drawButton(kBack, session_.historyDepth() > 0 ? "Back" : "Starters", {bx, by, 86.0f, bh}, kBreedAccent, false);
        }
        const float right = b.x + b.w - 14.0f;
        drawButton(kLoad, "Load", {right - 72.0f, by, 72.0f, bh}, kBreedAccent, false);
        drawButton(kSave, "Save", {right - 152.0f, by, 72.0f, bh}, kBreedAccent, false);

        std::string status;
        if (!message_.empty())
            status = message_;
        else if (session_.pendingBreed())
            status = fmt("Breeding: %.0f of ", progress_.load()) + std::to_string(kCandidates) + " candidates rendered and screened...";
        else if (starters) {
            if (crossFirstSlot_ >= 0 && session_.slot(crossFirstSlot_)) {
                const std::string first = session_.slot(crossFirstSlot_)->name;
                status = first + " selected. Click it again to breed from it alone, or click another to cross-breed.";
            } else {
                if (library_.entries().empty()) {
                    status = "No models found: install Genie's models with the plugin.";
                } else {
                    const std::size_t total = session_.catalogSize();
                    const std::size_t first = session_.starterOffset() + 1;
                    const std::size_t last = std::min(session_.starterOffset() + genie::kSlots, total);
                    status = std::to_string(first) + "–" + std::to_string(last) + " of "
                           + std::to_string(total) + " models.  Click to select; click again or click two to cross-breed.";
                }
            }
        }
        else if (effectMode)
            status = "Effect mode: audio in is re-synthesised as " + session_.live().name + ". Adjust Dry/Wet in the Target panel.";
        else
            status = "Live sound: " + session_.live().name + ". Regenerate for four others; Back undoes a choice.";
        label(x, b.y + b.h - 26.0f, status.c_str(), message_.empty(), 12.0f);
        if (value(genie::kParamSoundStatus) > 1.5f)
            label(right, b.y + b.h - 26.0f, "the live sound could not be loaded", false, 11.0f, ALIGN_RIGHT | ALIGN_TOP);
    }

    void drawMutatePanel(const Rect b)
    {
        drawPanel(b, "MUTATE", kMutateAccent, "one-step variation");
        const float x = b.x + 14.0f, w = b.w - 28.0f;
        const bool canMutate = session_.hasParent();
        if (canMutate) {
            const std::string name = session_.live().name;
            label(x, b.y + 50.0f, ("From: " + name).c_str(), true, 11.0f);
            label(x, b.y + 63.0f, "Uses the Distance setting.", true, 11.0f);
        } else {
            label(x, b.y + 56.0f, "Choose a sound to", false, 11.0f);
            label(x, b.y + 69.0f, "enable mutation.", false, 11.0f);
        }
        if (canMutate)
            drawButton(kMutate, "Mutate", {x, b.y + 80.0f, w, 28.0f}, kMutateAccent);
    }

    void drawSlot(int i, const Rect b)
    {
        const auto& t = theme();
        const bool starters = session_.view() == genie::Session::View::Starters;
        const bool parent = !starters && i == 0;
        const bool crossFirst = starters && i == crossFirstSlot_;
        const genie::Genome* g = session_.slot(i);
        const std::string title = starters ? "STARTER " + std::to_string(i + 1) : parent ? "PARENT (LIVE)" : "VARIANT " + std::to_string(i);
        const kit::Accent accent = (parent || crossFirst) ? kParentAccent : kSlotAccent;
        drawPanel(b, title.c_str(), accent);
        const float x = b.x + 12.0f, w = b.w - 24.0f;
        if (!g) {
            const char* why = session_.pendingBreed() ? "breeding..." : "no variant passed screening";
            label(b.x + b.w * 0.5f, b.y + b.h * 0.5f, why, true, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
            return;
        }
        fc(t.textPrimary);
        fontSize(15.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        text(x, b.y + 42.0f, g->name.c_str(), nullptr);
        std::string lineage = starters ? character(g->base.model) : modelName(g->base.model);
        if (!g->blend.empty())
            lineage += fmt(" + %.0f%% ", g->blendAmount * 100.0) + modelName(g->blend.model);
        label(x, b.y + 62.0f, lineage.c_str(), true, 11.0f);
        if (!starters && !parent) {
            // As many changed genes as fit the card, most-moved first.
            const auto moved = changes(*session_.slot(0), *g);
            std::string detail;
            fontSize(10.0f);
            for (const std::string& m : moved) {
                const std::string next = (detail.empty() ? "changed: " : detail + ", ") + m;
                Rectangle<float> bounds;
                textBounds(0.0f, 0.0f, next.c_str(), nullptr, bounds);
                if (bounds.getWidth() > w)
                    break;
                detail = next;
            }
            if (!detail.empty())
                label(x, b.y + 76.0f, detail.c_str(), true, 10.0f);
        }

        const Rect plot {x, b.y + 94.0f, w, 150.0f};
        drawFingerprint(*g, plot, accent);

        const float by = b.y + b.h - 40.0f;
        const float bw = (w - 8.0f) * 0.5f;
        const bool playing = shownPlaying_ && previewSlot_ == i && previewGenomeId_ == genie::genomeId(*g);
        drawButton(kPreview0 + i, playing ? "Playing" : "Preview", {x, by, bw, 28.0f}, kPlayAccent, playing);
        if (!parent) {
            const char* chooseLabel = crossFirst ? "Choose" : (crossFirstSlot_ >= 0 && starters ? "Cross with" : "Choose");
            drawButton(kChoose0 + i, chooseLabel, {x + bw + 8.0f, by, bw, 28.0f}, accent);
        } else {
            label(x + bw + 8.0f + bw * 0.5f, by + 14.0f, session_.hasCrossParent() ? "cross-breeding" : "breeding from this",
                  true, 11.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        }
    }

    // Eight log bands (100 Hz - 12 kHz) of the probe render, plus brightness, noise and attack.
    void drawFingerprint(const genie::Genome& g, const Rect plot, const kit::Accent accent)
    {
        drawPlotFrame(plot);
        const auto it = descriptors_.find(genie::genomeId(g));
        if (it == descriptors_.end()) {
            label(plot.x + plot.w * 0.5f, plot.y + plot.h * 0.5f, "listening...", true, 11.0f, ALIGN_CENTER | ALIGN_MIDDLE);
            return;
        }
        const genie::Descriptor& d = it->second;
        if (!d.finite) {
            label(plot.x + plot.w * 0.5f, plot.y + plot.h * 0.5f, "cannot render", false, 11.0f, ALIGN_CENTER | ALIGN_MIDDLE);
            return;
        }
        const float inner = plot.h - 62.0f;
        const float bw = (plot.w - 16.0f) / genie::Descriptor::kBands;
        for (int k = 0; k < genie::Descriptor::kBands; ++k) {
            const double db = d.bandsDb[static_cast<std::size_t>(k)];
            const float n = static_cast<float>(std::clamp((db + 50.0) / 50.0, 0.0, 1.0));
            beginPath();
            fillColor(accent.r, accent.g, accent.b, 220);
            rect(plot.x + 8.0f + static_cast<float>(k) * bw + 1.0f, plot.y + 20.0f + inner * (1.0f - n), bw - 2.0f, inner * n);
            fill();
        }
        label(plot.x + 8.0f, plot.y + 5.0f, "spectrum of the preview phrase", true, 9.0f);
        label(plot.x + 8.0f, plot.y + plot.h - 41.0f, "100 Hz", true, 9.0f);
        label(plot.x + plot.w - 8.0f, plot.y + plot.h - 41.0f, "12 kHz", true, 9.0f, ALIGN_RIGHT | ALIGN_TOP);
        label(plot.x + 8.0f, plot.y + plot.h - 27.0f, fmt("brightness %+.1f oct", d.centroidOct).c_str(), false, 10.0f);
        label(plot.x + plot.w - 8.0f, plot.y + plot.h - 27.0f, fmt("attack %.0f ms", d.attackS * 1000.0).c_str(), false, 10.0f,
              ALIGN_RIGHT | ALIGN_TOP);
        label(plot.x + 8.0f, plot.y + plot.h - 14.0f, fmt("noisiness %.0f dB", d.flatnessDb).c_str(), false, 10.0f);
    }

    void drawPerformancePanel(const Rect b)
    {
        drawPanel(b, "PERFORMANCE", kPlayAccent, "how MIDI plays the live sound; saved in presets");
        const float x = b.x + 14.0f, y = b.y + 44.0f;
        const float gap = 18.0f;
        const float cw = (b.w - 28.0f - 3.0f * gap) / 4.0f;
        auto col = [&](int c) { return x + static_cast<float>(c) * (cw + gap); };
        using namespace genie;
        drawSlider(kParamAttack, "Attack", ms(value(kParamAttack)).c_str(), {col(0), y, cw, 34.0f}, kPlayAccent);
        drawSlider(kParamDecay, "Decay", ms(value(kParamDecay)).c_str(), {col(1), y, cw, 34.0f}, kPlayAccent);
        drawSlider(kParamSustain, "Sustain", fmt("%.0f %%", value(kParamSustain) * 100.0).c_str(), {col(2), y, cw, 34.0f}, kPlayAccent);
        drawSlider(kParamRelease, "Release", ms(value(kParamRelease)).c_str(), {col(3), y, cw, 34.0f}, kPlayAccent);
        const float y2 = y + 44.0f;
        drawSlider(kParamLoudness, "Loudness (network input)", fmt("%.1f dB", value(kParamLoudness)).c_str(), {col(0), y2, cw, 34.0f}, kPlayAccent);
        drawSlider(kParamVelocity, "Velocity range", fmt("%.0f dB", value(kParamVelocity) * 30.0).c_str(), {col(1), y2, cw, 34.0f}, kPlayAccent);
        drawSlider(kParamTune, "Tune", fmt("%+.0f ct", value(kParamTune)).c_str(), {col(2), y2, cw, 34.0f}, kPlayAccent);
        drawSlider(kParamBendRange, "Bend range", fmt("%.0f st", value(kParamBendRange)).c_str(), {col(3), y2, cw, 34.0f}, kPlayAccent);
        const float y3 = y2 + 44.0f;
        drawSlider(kParamGlide, "Glide", value(kParamGlide) < 0.5f ? "Off" : ms(value(kParamGlide)).c_str(), {col(0), y3, cw, 34.0f}, kPlayAccent);
        drawSlider(kParamOutput, "Output", fmt("%+.1f dB", value(kParamOutput)).c_str(), {col(1), y3, cw, 34.0f}, kPlayAccent);
        const int voices = intValue(kParamVoices);
        drawStepper(kParamVoices, "Voices", voices == 1 ? "1 (mono legato)" : std::to_string(voices).c_str(), {col(2), y3 - 4.0f, cw, 34.0f});
        drawMeter(col(3), y3, cw);
    }

    void drawMeter(const float x, const float y, const float w)
    {
        const auto& t = theme();
        const float levelDb = value(genie::kParamOutputPeakDb);
        label(x, y, ("Playing " + std::to_string(intValue(genie::kParamActiveVoices)) + " voice(s)").c_str());
        label(x + w, y, fmt("%.0f dBFS", levelDb).c_str(), false, 12.0f, ALIGN_RIGHT | ALIGN_TOP);
        const float by = y + 17.0f;
        beginPath();
        fc(t.controlTrack);
        roundedRect(x, by, w, 10.0f, 3.0f);
        fill();
        const float n = std::clamp((levelDb + 60.0f) / 66.0f, 0.0f, 1.0f);
        if (n > 0.002f) {
            beginPath();
            if (levelDb > -0.5f)
                fillColor(200, 70, 60, 255);
            else
                fillColor(kPlayAccent.r, kPlayAccent.g, kPlayAccent.b, 255);
            roundedRect(x, by, w * n, 10.0f, 3.0f);
            fill();
        }
    }

    genie::ModelLibrary library_;
    std::map<std::string, std::string> displayNames_;
    genie::Session session_;
    std::string lastSessionJson_, lastSoundJson_, message_;
    std::map<std::string, genie::Descriptor> descriptors_;
    std::map<std::string, bool> queued_;
    int previewNonce_ = 0, previewSlot_ = -1;
    int crossFirstSlot_ = -1;   // starters view: index of the first-chosen slot for a cross
    std::uint64_t nextMutateSeed_ = 1;
    std::string previewGenomeId_;
    bool savingPreset_ = false;
    std::string presetDir_, defaultName_;
    int shownProgress_ = -1;
    bool shownPlaying_ = false;

    std::thread worker_;
    std::mutex mutex_;
    std::condition_variable cv_;
    bool quit_ = false;
    std::optional<genie::BreedRequest> breedJob_;
    float breedDistance_ = 0.5f;
    std::uint64_t submittedBreed_ = 0;
    std::deque<genie::Genome> describeJobs_;
    std::vector<BreedOutcome> breedDone_;
    std::vector<std::pair<std::string, genie::Descriptor>> described_;
    std::atomic<bool> cancel_ {false};
    std::atomic<int> progress_ {0};
    std::atomic<bool> breeding_ {false};
};

UI* createUI() { return new GenieUI(); }

END_NAMESPACE_DISTRHO
