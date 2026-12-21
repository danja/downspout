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
constexpr kit::Accent kSlotAccent {72, 126, 150};     // teal
constexpr kit::Accent kParentAccent {168, 82, 70};    // red: the live sound
constexpr kit::Accent kPlayAccent {82, 132, 100};     // green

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
        kMore = 1, kBreed, kBack, kSave, kLoad, kPrev,
        kSelect0 = 10,
        kVote0 = 30,
        kPreview0 = 20,
    };

    void stateChanged(const char* key, const char* value) override
    {
        const std::string v = value != nullptr ? value : "";
        if (std::strcmp(key, genie::kStateSession) == 0) {
            if (!v.empty() && v != lastSessionJson_ && session_.fromJson(v))
                lastSessionJson_ = v;
        } else if (std::strcmp(key, genie::kStateSound) == 0) {
            genie::Genome sound = session_.initial();
            if (v.empty() || genie::genomeFromJson(v, sound, nullptr))
                session_.load(sound);
        }
        repaint();
    }

    void sendValue(const std::uint32_t parameter, const float v) override
    {
        setParameterValue(parameter, v);
    }

    // MagnetoUI registers only 16 actions. Track all 25 card buttons locally.
    bool onMouse(const MouseEvent& ev) override
    {
        if (ev.press && ev.button == 1) {
            for (const auto& [id, bounds] : cardButtons_) {
                if (bounds.contains(ev.pos.getX(), ev.pos.getY())) {
                    onAction(id);
                    return true;
                }
            }
        }
        return MagnetoUI::onMouse(ev);
    }

    void onAction(const int id) override
    {
        message_.clear();
        if (id >= kVote0 && id < kVote0 + 3 * genie::kSlots) {
            session_.rate((id - kVote0) / 3, 1 - (id - kVote0) % 3);
        } else if (id >= kSelect0 && id < kSelect0 + genie::kSlots) {
            session_.select(id - kSelect0);
            sendSound();
        } else if (id >= kPreview0 && id < kPreview0 + genie::kSlots) {
            preview(id - kPreview0);
        } else {
            switch (id) {
            case kMore: session_.page(1); break;
            case kPrev: session_.page(-1); break;
            case kBreed:
                if (!session_.breed(value(genie::kParamDistance)))
                    message_ = "Keep at least two candidates rated + or 0.";
                break;
            case kBack:
                session_.back();
                cancel_.store(true);
                break;
            case kSave: browse(true); break;
            case kLoad: browse(false); break;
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
                if (session_.applyBreed(r.id, r.variants) && !r.error.empty())
                    message_ = "Cannot breed: " + r.error;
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
            message_ = genie::saveGenomeFile(path, g, &error) ? "Saved " + std::filesystem::path(path).filename().string() : "Cannot save: " + error;
        } else {
            genie::Genome g;
            if (genie::loadGenomeFile(path, g, &error)) {
                session_.load(g);
                sendSound();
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
        cardButtons_.clear();
        drawHeader("Genie", "DDSP instrument breeder",
                   "Preview and rate candidates, then breed the next generation. Select any sound to play it live.");
        const float x = 24.0f, w = width - 48.0f;
        constexpr float kLiveW = 252.0f;
        const float breedW = w - 312.0f - 12.0f - kLiveW;
        drawTargetPanel({x, 108.0f, 300.0f, 116.0f});
        drawBreedPanel({x + 312.0f, 108.0f, breedW, 116.0f});
        drawLivePanel({x + 312.0f + breedW + 12.0f, 108.0f, kLiveW, 116.0f});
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

    void sendSound()
    {
        const auto sound = genie::genomeToJson(session_.live());
        setState(genie::kStateSound, sound.c_str());
    }

    void sync()
    {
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
        if (const auto& req = session_.pendingBreed(); req && req->id != submittedBreed_) {
            submittedBreed_ = req->id;
            breedJob_ = *req;
            progress_.store(0);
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
            {
                std::unique_lock<std::mutex> lock(mutex_);
                cv_.wait(lock, [this] { return quit_ || breedJob_ || !describeJobs_.empty(); });
                if (quit_)
                    return;
                if (breedJob_) {
                    breed = std::move(breedJob_);
                    breedJob_.reset();
                    cancel_.store(false);
                    progress_.store(0);
                } else {
                    describe = describeJobs_.front();
                    describeJobs_.pop_front();
                }
            }
            if (breed) {
                BreedOutcome out;
                out.id = breed->id;
                genie::Rng rng(breed->seed);
                for (int attempt = 0; attempt < 2 * genie::kPopulation && !cancel_.load(); ++attempt) {
                    auto child = breed->child(rng);
                    genie::ResolvedSound sound;
                    if (!genie::resolve(child, library_, sound, &out.error))
                        continue;
                    auto d = genie::describe(genie::renderProbe(sound, 32000.0));
                    if (!d.finite || d.peak > 1.0 || d.levelDb < -60.0)
                        continue;
                    out.descriptors.emplace_back(genie::genomeId(child), d);
                    out.variants.push_back(std::move(child));
                    progress_.store(static_cast<int>(out.variants.size()));
                    if (out.variants.size() == genie::kPopulation)
                        break;
                }
                if (cancel_.load())
                    continue;
                if (out.variants.size() >= 2)
                    out.error.clear();
                else if (out.error.empty())
                    out.error = "Too few sounds passed screening. Try different ratings.";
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
        const auto first = session_.size() ? session_.offset() + 1 : 0;
        const auto last = std::min(session_.size(), session_.offset() + genie::kSlots);
        const auto range = "Generation " + std::to_string(session_.generation()) + "    /    "
                         + std::to_string(first) + " - " + std::to_string(last)
                         + " of " + std::to_string(session_.size());
        drawPanel(b, "POPULATION", kBreedAccent, range.c_str());
        const float x = b.x + 14, y = b.y + 44;
        const float d = value(genie::kParamDistance);
        drawSlider(genie::kParamDistance, "Distance", fmt("%.0f %%", d * 100).c_str(),
                   {x, y, 142, 34}, kBreedAccent);
        drawButton(kPrev, "< Prev", {x + 160, y, 72, 28}, kSlotAccent);
        drawButton(kMore, "Next >", {x + 238, y, 72, 28}, kSlotAccent);
        if (session_.canGoBack())
            drawButton(kBack, session_.busy() ? "Cancel" : "Back", {x + 326, y, 76, 28}, kBreedAccent);
        if (!session_.busy())
            drawButton(kBreed, "Breed next", {x + 410, y, 138, 28}, kBreedAccent, true);

        std::string status = "+ Favour   0 Neutral   - Exclude   /   Distance = mutation size";
        if (!session_.size())
            status = "No models found. Install Genie's models with the plugin.";
        if (!message_.empty())
            status = message_;
        if (session_.busy())
            status = "Breeding and screening     " + std::to_string(progress_.load()) + " / "
                   + std::to_string(genie::kPopulation) + " accepted";
        label(x, b.y + 88, status.c_str(), false, 12);
    }

    void drawLivePanel(const Rect b)
    {
        drawPanel(b, "LIVE SOUND", kParentAccent);
        const float x = b.x + 14;
        const auto name = session_.live().name;
        const auto title = name.size() > 25 ? name.substr(0, 22) + "..." : name;
        label(x, b.y + 43, value(genie::kParamSoundStatus) > 1.5f ? "Sound unavailable" : title.c_str(), false, 15);
        if (!session_.live().base.empty())
            drawButton(kSave, "Save preset", {x, b.y + 74, 108, 28}, kParentAccent);
        drawButton(kLoad, "Load preset", {x + 116, b.y + 74, 108, 28}, kParentAccent);
    }

    void cardButton(int id, const char* name, Rect bounds, kit::Accent accent, bool filled)
    {
        cardButtons_.emplace_back(id, bounds);
        drawButton(id, name, bounds, accent, filled);
    }

    void drawSlot(int i, const Rect b)
    {
        const auto& t = theme();
        const genie::Genome* g = session_.slot(i);
        if (!g)
            return;
        const bool selected = genie::genomeId(*g) == genie::genomeId(session_.live());
        const auto title = "CANDIDATE " + std::to_string(session_.offset() + i + 1);
        const kit::Accent accent = selected ? kParentAccent : kSlotAccent;
        drawPanel(b, title.c_str(), accent, selected ? "LIVE" : nullptr);
        const float x = b.x + 12.0f, w = b.w - 24.0f;
        fc(t.textPrimary);
        fontSize(15.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        text(x, b.y + 42.0f, g->name.c_str(), nullptr);
        std::string lineage = g->blend.empty() ? character(g->base.model) : modelName(g->base.model);
        if (!g->blend.empty())
            lineage += fmt(" + %.0f%% ", g->blendAmount * 100.0) + modelName(g->blend.model);
        label(x, b.y + 62.0f, lineage.c_str(), true, 11.0f);
        drawFingerprint(*g, {x, b.y + 82, w, 130}, accent);
        static constexpr const char* votes[] = {"+", "0", "-"};
        const kit::Accent colors[] = {kPlayAccent, kSlotAccent, kParentAccent};
        const float voteWidth = (w - 12) / 3;
        for (int j = 0; j < 3; ++j) {
            const Rect box{x + j * (voteWidth + 6), b.y + 222, voteWidth, 28};
            if (!session_.busy())
                cardButton(kVote0 + 3 * i + j, votes[j], box, colors[j], session_.vote(i) == 1 - j);
            else if (session_.vote(i) == 1 - j)
                label(box.x + voteWidth / 2, box.y + 14, votes[j], false, 14, ALIGN_CENTER | ALIGN_MIDDLE);
        }

        const float by = b.y + b.h - 40.0f;
        const float bw = (w - 8.0f) * 0.5f;
        const bool playing = shownPlaying_ && previewSlot_ == i && previewGenomeId_ == genie::genomeId(*g);
        cardButton(kPreview0 + i, playing ? "Playing" : "Preview", {x, by, bw, 28.0f}, kPlayAccent, playing);
        cardButton(kSelect0 + i, selected ? "Selected" : "Select", {x + bw + 8, by, bw, 28}, accent, selected);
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
    std::vector<std::pair<int, Rect>> cardButtons_;
    std::string lastSessionJson_, message_;
    std::map<std::string, genie::Descriptor> descriptors_;
    std::map<std::string, bool> queued_;
    int previewNonce_ = 0, previewSlot_ = -1;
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
    std::uint64_t submittedBreed_ = 0;
    std::deque<genie::Genome> describeJobs_;
    std::vector<BreedOutcome> breedDone_;
    std::vector<std::pair<std::string, genie::Descriptor>> described_;
    std::atomic<bool> cancel_ {false};
    std::atomic<int> progress_ {0};
};

UI* createUI() { return new GenieUI(); }

END_NAMESPACE_DISTRHO
