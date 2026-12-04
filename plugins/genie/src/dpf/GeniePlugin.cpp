#include "DistrhoPlugin.hpp"

#include "genie_engine.hpp"
#include "genie_params.hpp"
#include "genie_paths.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

START_NAMESPACE_DISTRHO

// Genie. The UI breeds sounds and sends the chosen one ("sound") and previews ("preview")
// as state; this side builds a Rig or PreviewClip for each on the host's main thread and
// publishes it to the audio thread via atomic pointer swap (the NAM pattern).
//
// Two engines:
//   engine_       — instrument mode: MIDI-driven, includes preview playback.
//   effectEngine_ — effect mode: pitch-tracks stereo/mono audio input at L (input 0).
//
// When kParamTarget == 1 the effectEngine_ generates output; otherwise engine_ does.
// In both cases superseded rigs and clips are parked in graveyard_ until released.
class GeniePlugin : public Plugin {
public:
    GeniePlugin()
        : Plugin(genie::kParamCount, 0, 3)
    {
        for (std::uint32_t i = 0; i < genie::kParamCount; ++i) {
            values_[i] = genie::kParamSpecs[i].defaultValue;
            pending_[i].store(values_[i]);
        }
        for (const std::string& dir : genie::modelDirectories(getBundlePath()))
            library_.addDirectory(dir);
        const std::size_t block = std::max<std::size_t>(getBufferSize(), 512);
        engine_.prepare(getSampleRate(), block);
        effectEngine_.prepare(getSampleRate(), block);
        engine_.setPerformance(genie::performanceFromParams(values_.data()));
        effectEngine_.setPerformance(genie::performanceFromParams(values_.data()));
        scratchL_.resize(block);
        scratchR_.resize(block);
        loadSound();
    }

protected:
    const char* getLabel() const override { return "Genie"; }
    const char* getDescription() const override
    {
        return "DDSP instrument breeder: pick a neural instrument, then breed variants of it.";
    }
    const char* getMaker() const override { return "danja"; }
    const char* getHomePage() const override { return "https://danja.github.io/downspout/"; }
    const char* getLicense() const override { return "MIT; DDSP-VST models Apache-2.0"; }
    uint32_t getVersion() const override { return d_version(0, 1, 0); }
    int64_t getUniqueId() const override { return d_cconst('G', 'e', 'n', 'i'); }

    void initParameter(uint32_t index, Parameter& parameter) override
    {
        const auto& s = genie::kParamSpecs[index];
        parameter.name = s.name;
        parameter.symbol = s.symbol;
        parameter.unit = s.unit;
        parameter.hints = s.output ? kParameterIsOutput : kParameterIsAutomatable;
        if (s.integer)
            parameter.hints |= kParameterIsInteger;
        if (s.logarithmic)
            parameter.hints |= kParameterIsLogarithmic;
        parameter.ranges.min = s.minimum;
        parameter.ranges.max = s.maximum;
        parameter.ranges.def = s.defaultValue;
    }

    void initState(uint32_t index, State& state) override
    {
        switch (index) {
        case 0:
            state.key = genie::kStateSound;
            state.label = "Sound";
            break;
        case 1:
            state.key = genie::kStateSession;
            state.label = "Breeding session";
            break;
        default:
            state.key = genie::kStatePreview;
            state.label = "Preview request";
            state.hints = kStateIsOnlyForDSP;
            break;
        }
        state.defaultValue = "";
    }

    float getParameterValue(uint32_t index) const override
    {
        switch (index) {
        case genie::kParamSoundStatus: return static_cast<float>(soundStatus_.load());
        case genie::kParamPreviewPlaying: return previewPlaying_.load() ? 1.0f : 0.0f;
        case genie::kParamActiveVoices: return static_cast<float>(activeVoices_.load());
        case genie::kParamOutputPeakDb: return peakDb_.load();
        default: return index < genie::kParamCount ? values_[index] : 0.0f;
        }
    }

    void setParameterValue(uint32_t index, float value) override
    {
        if (index >= genie::kParamCount || genie::kParamSpecs[index].output)
            return;
        const auto& s = genie::kParamSpecs[index];
        values_[index] = std::clamp(value, s.minimum, s.maximum);
        pending_[index].store(values_[index]);
        dirty_.store(true);
    }

    String getState(const char* key) const override
    {
        if (std::strcmp(key, genie::kStateSound) == 0)
            return String(soundJson_.c_str());
        if (std::strcmp(key, genie::kStateSession) == 0)
            return String(sessionJson_.c_str());
        return String();   // previews are never saved
    }

    // Main thread.
    void setState(const char* key, const char* value) override
    {
        const std::string v = value != nullptr ? value : "";
        if (std::strcmp(key, genie::kStateSound) == 0) {
            soundJson_ = v;
            loadSound();
        } else if (std::strcmp(key, genie::kStateSession) == 0) {
            sessionJson_ = v;
        } else if (std::strcmp(key, genie::kStatePreview) == 0) {
            playPreview(v);
        }
    }

    void bufferSizeChanged(uint32_t newBufferSize) override
    {
        const std::size_t block = std::max<std::size_t>(newBufferSize, 512);
        engine_.prepare(getSampleRate(), block);
        effectEngine_.prepare(getSampleRate(), block);
        scratchL_.resize(newBufferSize);
        scratchR_.resize(newBufferSize);
    }

    void sampleRateChanged(double newSampleRate) override
    {
        const std::size_t block = std::max<std::size_t>(getBufferSize(), 512);
        engine_.prepare(newSampleRate, block);
        effectEngine_.prepare(newSampleRate, block);
        loadSound();   // rigs are prepared for one rate
    }

    // Runtime state only: the sound, session and parameters stay.
    void activate() override
    {
        engine_.reset();
        effectEngine_.reset();
        // Report current latency to the host.
        const bool effectMode = values_[genie::kParamTarget] >= 0.5f;
        setLatency(effectMode ? static_cast<uint32_t>(effectEngine_.latencySamples()) : 0);
    }

    void run(const float** inputs, float** outputs, uint32_t frames,
             const MidiEvent* midiEvents, uint32_t midiEventCount) override
    {
        // Apply any pending parameter changes.
        if (dirty_.exchange(false)) {
            float v[genie::kParamCount];
            for (std::uint32_t i = 0; i < genie::kParamCount; ++i)
                v[i] = pending_[i].load();
            const genie::InstrumentParams perf = genie::performanceFromParams(v);
            engine_.setPerformance(perf);
            effectEngine_.setPerformance(perf);
        }

        // Publish new rig to the instrument engine.
        if (auto rig = std::atomic_load(&rigPublished_); rig != rigApplied_) {
            rigApplied_ = std::move(rig);
            engine_.setRig(rigApplied_);
        }
        // Publish a separate rig to the effect engine (each engine owns its Rig state).
        if (auto erig = std::atomic_load(&effectRigPublished_); erig != effectRigApplied_) {
            effectRigApplied_ = std::move(erig);
            effectEngine_.setRig(effectRigApplied_);
        }
        if (auto clip = std::atomic_load(&previewPublished_); clip != previewApplied_) {
            previewApplied_ = std::move(clip);
            engine_.setPreview(previewApplied_);
        }

        const bool effectMode = pending_[genie::kParamTarget].load() >= 0.5f;

        // On mode transitions, reset the engine that is becoming idle.
        if (effectMode && !runEffectMode_)
            engine_.reset();
        else if (!effectMode && runEffectMode_)
            effectEngine_.reset();
        runEffectMode_ = effectMode;

        if (effectMode) {
            // Effect mode: pitch-track audio input.
            const float* audioIn = (inputs != nullptr && inputs[0] != nullptr)
                                   ? inputs[0] : nullptr;
            if (audioIn != nullptr) {
                const float dryWet = pending_[genie::kParamDryWet].load();
                effectEngine_.process(outputs[0], outputs[1], frames, audioIn, dryWet);
            } else {
                std::fill(outputs[0], outputs[0] + frames, 0.0f);
                std::fill(outputs[1], outputs[1] + frames, 0.0f);
            }
            // Mix in any active preview (previews play through the instrument engine).
            if (engine_.previewPlaying()) {
                engine_.process(scratchL_.data(), scratchR_.data(), frames, nullptr, 0);
                for (std::uint32_t i = 0; i < frames; ++i) {
                    outputs[0][i] += scratchL_[i];
                    outputs[1][i] += scratchR_[i];
                }
            }
            previewPlaying_.store(engine_.previewPlaying());
            activeVoices_.store(effectEngine_.activeVoices());
            peakDb_.store(effectEngine_.peakDb());
        } else {
            // Instrument mode: MIDI-driven.
            std::uint32_t count = 0;
            for (std::uint32_t i = 0; i < midiEventCount && count < events_.size(); ++i) {
                const MidiEvent& in = midiEvents[i];
                if (in.size == 0 || in.size > 3)
                    continue;
                genie::MidiEvent& e = events_[count++];
                e.offset  = in.frame;
                e.data[0] = in.data[0];
                e.data[1] = in.size > 1 ? in.data[1] : 0;
                e.data[2] = in.size > 2 ? in.data[2] : 0;
            }
            engine_.process(outputs[0], outputs[1], frames, events_.data(), count);
            previewPlaying_.store(engine_.previewPlaying());
            activeVoices_.store(engine_.activeVoices());
            peakDb_.store(engine_.peakDb());
        }
    }

private:
    void loadSound()
    {
        genie::Genome g;
        std::string error;
        bool ok = false;
        if (soundJson_.empty()) {
            // Before anything is chosen: the first starter that is installed.
            for (const std::string& name : genie::starterModels()) {
                const genie::ModelRef ref = library_.ref(name);
                if (!ref.empty()) {
                    g = genie::starterGenome(ref);
                    ok = true;
                    break;
                }
            }
            if (!ok)
                error = "no Genie models are installed";
        } else {
            ok = genie::genomeFromJson(soundJson_, g, &error);
        }
        std::shared_ptr<genie::Rig> rig;
        if (ok)
            rig = genie::buildRig(g, library_, getSampleRate(), &error);
        if (!rig) {
            // Keep playing the current sound; the panel reports the problem.
            d_stderr2("Genie: cannot load the sound: %s", error.c_str());
            soundStatus_.store(genie::kSoundError);
            return;
        }
        soundStatus_.store(soundJson_.empty() ? genie::kSoundDefault : genie::kSoundLoaded);
        // Build a separate rig for the effect engine: each engine needs its own
        // prepared Instrument and EffectStage state (they share the same genome).
        std::string err2;
        if (auto erig = genie::buildRig(g, library_, getSampleRate(), &err2))
            publish(effectRigPublished_, std::move(erig));
        publish(rigPublished_, std::move(rig));
    }

    void playPreview(const std::string& request)
    {
        const auto nl = request.find('\n');
        if (nl == std::string::npos)
            return;
        genie::Genome g;
        std::string error;
        if (!genie::genomeFromJson(request.substr(nl + 1), g, &error)) {
            d_stderr2("Genie: bad preview request: %s", error.c_str());
            return;
        }
        auto clip = genie::buildPreview(g, library_, getSampleRate(), &error);
        if (!clip) {
            d_stderr2("Genie: cannot preview: %s", error.c_str());
            return;
        }
        publish(previewPublished_, std::move(clip));
    }

    template <class T>
    void publish(std::shared_ptr<T>& slot, std::shared_ptr<T> next)
    {
        graveyard_.erase(std::remove_if(graveyard_.begin(), graveyard_.end(),
                                        [](const std::shared_ptr<void>& p) { return p.use_count() <= 1; }),
                         graveyard_.end());
        if (auto old = std::atomic_load(&slot))
            graveyard_.push_back(std::move(old));
        std::atomic_store(&slot, std::move(next));
    }

    std::array<float, genie::kParamCount> values_ {};
    std::array<std::atomic<float>, genie::kParamCount> pending_ {};
    std::atomic<bool> dirty_ {false};

    genie::ModelLibrary library_;
    genie::Engine engine_;
    genie::EffectEngine effectEngine_;
    std::shared_ptr<genie::Rig> rigPublished_, rigApplied_;
    std::shared_ptr<genie::Rig> effectRigPublished_, effectRigApplied_;
    std::shared_ptr<genie::PreviewClip> previewPublished_, previewApplied_;
    std::vector<std::shared_ptr<void>> graveyard_;
    std::string soundJson_, sessionJson_;
    std::array<genie::MidiEvent, 512> events_ {};

    std::vector<float> scratchL_, scratchR_;
    bool runEffectMode_ = false;

    std::atomic<int> soundStatus_ {genie::kSoundDefault};
    std::atomic<bool> previewPlaying_ {false};
    std::atomic<int> activeVoices_ {0};
    std::atomic<float> peakDb_ {-90.0f};

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GeniePlugin)
};

Plugin* createPlugin() { return new GeniePlugin(); }

END_NAMESPACE_DISTRHO
