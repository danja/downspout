#include "DistrhoPlugin.hpp"

#include "drumgen_conductor_scene.hpp"
#include "drumgen_edit.hpp"
#include "drumgen_engine.hpp"
#include "drumgen_grid.hpp"
#include "drumgen_pattern.hpp"
#include "drumgen_serialization.hpp"
#include "drumgen_status_params.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

START_NAMESPACE_DISTRHO

namespace {

enum ParameterIndex : uint32_t {
    kParamGenre = 0,
    kParamStyleMode,
    kParamChannel,
    kParamKitMap,
    kParamBars,
    kParamResolution,
    kParamDensity,
    kParamVariation,
    kParamFillAmount,
    kParamSeed,
    kParamKickAmount,
    kParamBackbeatAmount,
    kParamHatAmount,
    kParamAuxAmount,
    kParamActionNew,
    kParamActionMutate,
    kParamActionFill,
    kParamTomAmount,
    kParamMetalAmount,
    kParamVary,
    kParamConductorChannel,
    kParamCaRule,    // appended: indices above are saved in projects
    kParamCaTarget,
    kParamCaEvery,
    kParamConductorScene,  // appended: indices above are saved in projects
    // Appended read-only mirrors of the effective controls: DPF/VST3 only pushes
    // output parameters to the UI, so Conductor CC writes stay visible there.
    kParamStatusDensity   = downspout::drumgen::status_params::kDensity,
    kParamStatusVariation = downspout::drumgen::status_params::kVariation,
    kParamStatusVary      = downspout::drumgen::status_params::kVary,
    kParamVoiceLinks      = downspout::drumgen::status_params::kVoiceLinks,
    kParamPlayStep        = downspout::drumgen::status_params::kPlayStep,
    kParamGridLayout      = downspout::drumgen::status_params::kGridLayout,
    kParamGrid0           = downspout::drumgen::status_params::kGrid0,
    kParamGridLast        = downspout::drumgen::status_params::kGridLast,
    kParamGridEdit0       = downspout::drumgen::status_params::kGridEdit0,
    kParamGridEditLast    = downspout::drumgen::status_params::kGridEditLast,
    kParameterCount       = downspout::drumgen::status_params::kParameterCount
};

enum StateIndex : uint32_t {
    kStateControls = 0,
    kStatePattern,
    kStateVariation,
    kStateTemplateLoad,
    kStateCount
};

// DPF's VST3 bridge suppresses UI writes to kParameterIsTrigger parameters.
// New/Mutate/Fill are ordinary integer request counters instead: each click
// writes the next value, and the core sees the change as a fresh request.
constexpr int kMaxActionCount = 1048576;

constexpr const char* kStateKeyControls      = "controls";
constexpr const char* kStateKeyPattern       = "pattern";
constexpr const char* kStateKeyVariation     = "variation";
constexpr const char* kStateKeyTemplateLoad  = "template_load";

using CoreControls = downspout::drumgen::Controls;
using CoreEngineState = downspout::drumgen::EngineState;
using CoreTransport = downspout::drumgen::TransportSnapshot;
using CoreMidiEvent = downspout::drumgen::ScheduledMidiEvent;
using CoreMidiEventType = downspout::drumgen::MidiEventType;

CoreTransport toCoreTransport(const TimePosition& timePos)
{
    CoreTransport transport;
    transport.playing = timePos.playing;
    transport.valid = timePos.bbt.valid;

    if (timePos.bbt.valid)
    {
        transport.bar = static_cast<double>(timePos.bbt.bar - 1);
        transport.barBeat = static_cast<double>(timePos.bbt.beat - 1)
            + (timePos.bbt.ticksPerBeat > 0.0 ? (timePos.bbt.tick / timePos.bbt.ticksPerBeat) : 0.0);
        transport.beatsPerBar = timePos.bbt.beatsPerBar;
        transport.beatType = timePos.bbt.beatType;
        transport.bpm = timePos.bbt.beatsPerMinute;
        transport.meter = downspout::meterFromTimeSignature(timePos.bbt.beatsPerBar, timePos.bbt.beatType);
    }

    return transport;
}

MidiEvent toDpfMidiEvent(const CoreMidiEvent& event)
{
    MidiEvent midiEvent {};
    midiEvent.frame = event.frame;
    midiEvent.size = 3;
    midiEvent.data[0] = static_cast<uint8_t>((event.type == CoreMidiEventType::noteOn ? 0x90 : 0x80) | (event.channel & 0x0f));
    midiEvent.data[1] = event.data1;
    midiEvent.data[2] = event.data2;
    midiEvent.dataExt = nullptr;
    return midiEvent;
}

}  // namespace

class DrumgenPlugin : public Plugin
{
public:
    DrumgenPlugin()
        : Plugin(kParameterCount, 0, kStateCount)
    {
        controls_ = downspout::drumgen::clampControls(controls_);
        engine_.controls = controls_;
        engine_.previousControls = controls_;
    }

protected:
    const char* getLabel() const override
    {
        return "DrumGen";
    }

    const char* getDescription() const override
    {
        return "Transport-synced polyphonic MIDI drum generator.";
    }

    const char* getMaker() const override
    {
        return "danja";
    }

    const char* getHomePage() const override
    {
        return "https://danja.github.io/downspout/";
    }

    const char* getLicense() const override
    {
        return "MIT";
    }

    uint32_t getVersion() const override
    {
        return d_version(DOWNSPOUT_PLUGIN_VERSION_MAJOR,
                         DOWNSPOUT_PLUGIN_VERSION_MINOR,
                         DOWNSPOUT_PLUGIN_VERSION_PATCH);
    }

    int64_t getUniqueId() const override
    {
        return d_cconst('D', 'r', 'G', 'n');
    }

    void initAudioPort(const bool input, const uint32_t index, AudioPort& port) override
    {
        Plugin::initAudioPort(input, index, port);
        if (!input && index < 2)
            port.groupId = kPortGroupStereo;
        port.name = String(input ? "Input " : "Output ") + String(static_cast<int>(index + 1));
        port.symbol = String(input ? "in_" : "out_") + String(static_cast<int>(index + 1));
    }

    void initParameter(uint32_t index, Parameter& parameter) override
    {
        parameter.hints = kParameterIsAutomatable;

        switch (index)
        {
        case kParamGenre:
            parameter.name = "Genre";
            parameter.symbol = "genre";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(static_cast<int>(downspout::drumgen::GenreId::count) - 1);
            parameter.ranges.def = 0.0f;
            break;
        case kParamStyleMode:
            parameter.name = "Style";
            parameter.symbol = "style_mode";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(static_cast<int>(downspout::drumgen::StyleModeId::count) - 1);
            parameter.ranges.def = 0.0f;
            break;
        case kParamChannel:
            parameter.name = "Channel";
            parameter.symbol = "channel";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 1.0f;
            parameter.ranges.max = 16.0f;
            parameter.ranges.def = 10.0f;
            break;
        case kParamKitMap:
            parameter.name = "Kit Map";
            parameter.symbol = "kit_map";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(static_cast<int>(downspout::drumgen::KitMapId::count) - 1);
            parameter.ranges.def = 0.0f;
            break;
        case kParamBars:
            parameter.name = "Bars";
            parameter.symbol = "bars";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = static_cast<float>(downspout::drumgen::kMinBars);
            parameter.ranges.max = static_cast<float>(downspout::drumgen::kMaxBars);
            parameter.ranges.def = 2.0f;
            break;
        case kParamResolution:
            parameter.name = "Resolution";
            parameter.symbol = "resolution";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(static_cast<int>(downspout::drumgen::ResolutionId::count) - 1);
            parameter.ranges.def = 1.0f;
            break;
        case kParamDensity:
            parameter.name = "Density";
            parameter.symbol = "density";
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.58f;
            break;
        case kParamVariation:
            parameter.name = "Variation";
            parameter.symbol = "variation";
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.35f;
            break;
        case kParamFillAmount:
            parameter.name = "Fill Amount";
            parameter.symbol = "fill_amount";
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.30f;
            break;
        case kParamSeed:
            parameter.name = "Seed";
            parameter.symbol = "seed";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 65535.0f;
            parameter.ranges.def = 1.0f;
            break;
        case kParamKickAmount:
            parameter.name = "Kick Hits";
            parameter.symbol = "kick_amt";
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.78f;
            break;
        case kParamBackbeatAmount:
            parameter.name = "Snare/Clap Hits";
            parameter.symbol = "backbeat_amt";
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.28f;   // the core's default (it said 0.76, which a host reset would apply)
            break;
        case kParamHatAmount:
            parameter.name = "Hat Hits";
            parameter.symbol = "hat_amt";
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.82f;
            break;
        case kParamAuxAmount:
            parameter.name = "Percussion Hits";
            parameter.symbol = "aux_amt";
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.28f;
            break;
        case kParamActionNew:
            parameter.name = "New";
            parameter.symbol = "new";
            parameter.hints = kParameterIsAutomatable|kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(kMaxActionCount);
            parameter.ranges.def = 0.0f;
            break;
        case kParamActionMutate:
            parameter.name = "Mutate";
            parameter.symbol = "mutate";
            parameter.hints = kParameterIsAutomatable|kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(kMaxActionCount);
            parameter.ranges.def = 0.0f;
            break;
        case kParamActionFill:
            parameter.name = "Fill";
            parameter.symbol = "fill";
            parameter.hints = kParameterIsAutomatable|kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(kMaxActionCount);
            parameter.ranges.def = 0.0f;
            break;
        case kParamTomAmount:
            parameter.name = "Fill Tom Hits";
            parameter.symbol = "tom_amt";
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.30f;
            break;
        case kParamMetalAmount:
            parameter.name = "Crash/Bash Hits";
            parameter.symbol = "metal_amt";
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.26f;
            break;
        case kParamVary:
            parameter.name = "Vary";
            parameter.symbol = "vary";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 100.0f;
            parameter.ranges.def = 0.0f;
            break;
        case kParamConductorChannel:
            parameter.name = "Conductor Ch";
            parameter.symbol = "conductor_ch";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 16.0f;
            parameter.ranges.def = 0.0f;
            break;
        case kParamCaRule:
            parameter.name = "Automaton";
            parameter.symbol = "ca_rule";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 10.0f;  // 0 off, then rules 30 90 110 150 18 54 60 22 105 126
            parameter.ranges.def = 0.0f;
            break;
        case kParamCaTarget:
            parameter.name = "Automaton On";
            parameter.symbol = "ca_target";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 4.0f;  // hats, percussion, toms, all colour lanes, every lane
            parameter.ranges.def = 0.0f;
            break;
        case kParamCaEvery:
            parameter.name = "Automaton Every";
            parameter.symbol = "ca_every";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 1.0f;
            parameter.ranges.max = 8.0f;  // loops per automaton generation
            parameter.ranges.def = 1.0f;
            break;
        case kParamConductorScene:
            parameter.name = "Conductor Scene";
            parameter.symbol = "conductor_scene";
            parameter.hints |= kParameterIsBoolean | kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = downspout::drumgen::conductor_scene::kDefaultEnabled ? 1.0f : 0.0f;
            break;
        case kParamStatusDensity:
            parameter.name = "Live Density";
            parameter.symbol = "status_density";
            parameter.hints = kParameterIsOutput;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.58f;
            break;
        case kParamStatusVariation:
            parameter.name = "Live Variation";
            parameter.symbol = "status_variation";
            parameter.hints = kParameterIsOutput;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.35f;
            break;
        case kParamStatusVary:
            parameter.name = "Live Vary";
            parameter.symbol = "status_vary";
            parameter.hints = kParameterIsOutput | kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 100.0f;
            parameter.ranges.def = 0.0f;
            break;
        case kParamVoiceLinks:
            parameter.name = "Voice Links";
            parameter.symbol = "voice_links";
            parameter.hints |= kParameterIsBoolean | kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.0f;
            break;
        case kParamPlayStep:
            parameter.name = "Play Step";
            parameter.symbol = "play_step";
            parameter.hints = kParameterIsOutput | kParameterIsInteger;
            parameter.ranges.min = -1.0f;
            parameter.ranges.max = static_cast<float>(downspout::drumgen::kMaxPatternSteps - 1);
            parameter.ranges.def = -1.0f;
            break;
        case kParamGridLayout:
            parameter.name = "Grid Layout";
            parameter.symbol = "grid_layout";
            parameter.hints = kParameterIsOutput | kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = downspout::drumgen::grid::kMaxPackedValue;
            parameter.ranges.def = 0.0f;
            break;
        default:
            if (index >= kParamGrid0 && index <= kParamGridLast) {
                const int n = static_cast<int>(index - kParamGrid0);
                parameter.name = String("Grid ") + String(n);
                parameter.symbol = String("grid_") + String(n);
                parameter.hints = kParameterIsOutput | kParameterIsInteger;
                parameter.ranges.min = 0.0f;
                parameter.ranges.max = downspout::drumgen::grid::kMaxPackedValue;
                parameter.ranges.def = 0.0f;
            } else if (index >= kParamGridEdit0 && index <= kParamGridEditLast) {
                const int n = static_cast<int>(index - kParamGridEdit0) + 1;
                parameter.name = String("Grid Edit ") + String(n);
                parameter.symbol = String("grid_edit_") + String(n);
                parameter.hints |= kParameterIsInteger;
                parameter.ranges.min = 0.0f;
                parameter.ranges.max = static_cast<float>(downspout::drumgen::edit::kMaxValue);
                parameter.ranges.def = 0.0f;
            }
            break;
        }
    }

    void initState(uint32_t index, State& state) override
    {
        state.hints = kStateIsOnlyForDSP;
        state.defaultValue = "";

        switch (index)
        {
        case kStateControls:
            state.key = kStateKeyControls;
            state.label = "Controls";
            break;
        case kStatePattern:
            state.key = kStateKeyPattern;
            state.label = "Pattern";
            break;
        case kStateVariation:
            state.key = kStateKeyVariation;
            state.label = "Variation";
            break;
        case kStateTemplateLoad:
            state.key = kStateKeyTemplateLoad;
            state.label = "Template Load";
            state.hints = kStateIsOnlyForDSP;
            state.defaultValue = "";
            break;
        }
    }

    float getParameterValue(uint32_t index) const override
    {
        switch (index)
        {
        case kParamGenre: return static_cast<float>(static_cast<int>(controls_.genre));
        case kParamStyleMode: return static_cast<float>(static_cast<int>(controls_.styleMode));
        case kParamChannel: return static_cast<float>(controls_.channel);
        case kParamKitMap: return static_cast<float>(static_cast<int>(controls_.kitMap));
        case kParamBars: return static_cast<float>(controls_.bars);
        case kParamResolution: return static_cast<float>(static_cast<int>(controls_.resolution));
        case kParamDensity: return controls_.density;
        case kParamVariation: return controls_.variation;
        case kParamFillAmount: return controls_.fill;
        case kParamSeed: return static_cast<float>(controls_.seed);
        case kParamKickAmount: return controls_.kickAmt;
        case kParamBackbeatAmount: return controls_.backbeatAmt;
        case kParamHatAmount: return controls_.hatAmt;
        case kParamAuxAmount: return controls_.auxAmt;
        case kParamTomAmount: return controls_.tomAmt;
        case kParamMetalAmount: return controls_.metalAmt;
        case kParamVary: return controls_.vary * 100.0f;
        case kParamConductorChannel: return static_cast<float>(conductorChannel_);
        case kParamConductorScene: return static_cast<float>(conductorScene_);
        case kParamCaRule: return static_cast<float>(controls_.caRule);
        case kParamCaTarget: return static_cast<float>(controls_.caTarget);
        case kParamCaEvery: return static_cast<float>(controls_.caEvery);
        case kParamActionNew: return static_cast<float>(controls_.actionNew);
        case kParamActionMutate: return static_cast<float>(controls_.actionMutate);
        case kParamActionFill: return static_cast<float>(controls_.actionFill);
        case kParamStatusDensity: return controls_.density;
        case kParamStatusVariation: return controls_.variation;
        case kParamStatusVary: return controls_.vary * 100.0f;
        case kParamVoiceLinks: return controls_.voiceLinksEnabled ? 1.0f : 0.0f;
        case kParamPlayStep: return static_cast<float>(playStep_);
        case kParamGridLayout: return gridLayout_;
        default:
            if (index >= kParamGrid0 && index <= kParamGridLast)
                return gridValues_[index - kParamGrid0];
            if (index >= kParamGridEdit0 && index <= kParamGridEditLast)
                return static_cast<float>(controls_.gridEdits[index - kParamGridEdit0]);
            return 0.0f;
        }
    }

    void setParameterValue(uint32_t index, float value) override
    {
        // Status outputs mirror controls_; hosts and the UI must not write them.
        switch (index)
        {
        case kParamStatusDensity:
        case kParamStatusVariation:
        case kParamStatusVary:
        case kParamPlayStep:
        case kParamGridLayout:
            return;
        default:
            if (index >= kParamGrid0 && index <= kParamGridLast)
                return;
            break;
        }

        switch (index)
        {
        case kParamGenre: controls_.genre = static_cast<downspout::drumgen::GenreId>(static_cast<int>(value)); break;
        case kParamStyleMode: controls_.styleMode = static_cast<downspout::drumgen::StyleModeId>(static_cast<int>(value)); break;
        case kParamChannel: controls_.channel = static_cast<int>(value); break;
        case kParamKitMap: controls_.kitMap = static_cast<downspout::drumgen::KitMapId>(static_cast<int>(value)); break;
        case kParamBars: controls_.bars = static_cast<int>(value); break;
        case kParamResolution: controls_.resolution = static_cast<downspout::drumgen::ResolutionId>(static_cast<int>(value)); break;
        case kParamDensity: controls_.density = value; break;
        case kParamVariation: controls_.variation = value; break;
        case kParamFillAmount: controls_.fill = value; break;
        case kParamSeed: controls_.seed = static_cast<std::uint32_t>(value); break;
        case kParamKickAmount: controls_.kickAmt = value; break;
        case kParamBackbeatAmount: controls_.backbeatAmt = value; break;
        case kParamHatAmount: controls_.hatAmt = value; break;
        case kParamAuxAmount: controls_.auxAmt = value; break;
        case kParamTomAmount: controls_.tomAmt = value; break;
        case kParamMetalAmount: controls_.metalAmt = value; break;
        case kParamVary: controls_.vary = value / 100.0f; break;
        case kParamConductorChannel: conductorChannel_ = static_cast<int>(value); break;
        case kParamConductorScene: conductorScene_ = value >= 0.5f ? 1 : 0; break;
        case kParamCaRule: controls_.caRule = static_cast<int>(value); break;
        case kParamCaTarget: controls_.caTarget = static_cast<int>(value); break;
        case kParamCaEvery: controls_.caEvery = static_cast<int>(value); break;
        case kParamActionNew: controls_.actionNew = static_cast<int>(std::lround(value)); break;
        case kParamActionMutate: controls_.actionMutate = static_cast<int>(std::lround(value)); break;
        case kParamActionFill: controls_.actionFill = static_cast<int>(std::lround(value)); break;
        case kParamVoiceLinks: controls_.voiceLinksEnabled = value >= 0.5f; break;
        default:
            if (index >= kParamGridEdit0 && index <= kParamGridEditLast)
                controls_.gridEdits[index - kParamGridEdit0] = static_cast<int>(std::lround(value));
            break;
        }

        controls_ = downspout::drumgen::clampControls(controls_);
    }

    String getState(const char* key) const override
    {
        if (std::strcmp(key, kStateKeyControls) == 0)
            return String(downspout::drumgen::serializeControls(controls_).c_str());
        if (std::strcmp(key, kStateKeyPattern) == 0)
            return String(downspout::drumgen::serializePatternState(engine_.pattern).c_str());
        if (std::strcmp(key, kStateKeyVariation) == 0)
            return String(downspout::drumgen::serializeVariationState(engine_.variation).c_str());
        // kStateKeyTemplateLoad is write-only; host saves pattern via kStateKeyPattern
        return String();
    }

    void setState(const char* key, const char* value) override
    {
        const std::string text = value != nullptr ? value : "";

        if (std::strcmp(key, kStateKeyControls) == 0)
        {
            const auto controls = downspout::drumgen::deserializeControls(text);
            if (controls.has_value())
            {
                controls_ = *controls;
                engine_.controls = controls_;
                engine_.previousControls = controls_;
            }
            return;
        }

        if (std::strcmp(key, kStateKeyPattern) == 0)
        {
            const auto pattern = downspout::drumgen::deserializePatternState(text);
            if (pattern.has_value())
            {
                engine_.pattern = *pattern;
                engine_.patternValid = true;
            }
            return;
        }

        if (std::strcmp(key, kStateKeyVariation) == 0)
        {
            const auto variation = downspout::drumgen::deserializeVariationState(text);
            if (variation.has_value())
                engine_.variation = *variation;
            return;
        }

        if (std::strcmp(key, kStateKeyTemplateLoad) == 0)
        {
            const auto pattern = downspout::drumgen::deserializePatternState(text);
            if (pattern.has_value())
            {
                engine_.pattern = *pattern;
                engine_.patternValid = true;
            }
        }
    }

    void activate() override
    {
        downspout::drumgen::activate(engine_, controls_);
        publishGrid();
    }

    void deactivate() override
    {
        downspout::drumgen::deactivate(engine_);
    }

    void run(const float**,
             float** outputs,
             uint32_t frames,
             const MidiEvent* midiEvents,
             uint32_t midiEventCount) override
    {
        std::fill_n(outputs[0], frames, 0.0f);
        std::fill_n(outputs[1], frames, 0.0f);

        if (conductorChannel_ > 0 && midiEvents != nullptr) {
            const int ch = conductorChannel_ - 1;
            for (uint32_t i = 0; i < midiEventCount; ++i) {
                const auto& ev = midiEvents[i];
                if (ev.size >= 3 && (ev.data[0] & 0xf0) == 0xb0 && (ev.data[0] & 0x0f) == ch) {
                    const uint8_t cc  = ev.data[1];
                    const uint8_t val = ev.data[2];
                    switch (cc) {
                    case 20:
                        if (conductorScene_ != 0) {
                            const auto response =
                                downspout::drumgen::conductor_scene::forSceneCc(val);
                            if (response.apply)
                                controls_.fill = response.fill;
                        }
                        break;
                    case 21: controls_.density   = val / 127.0f; break;
                    case 22: controls_.variation = val / 127.0f; break;
                    case 23: controls_.vary      = val / 127.0f; break;
                    case 24: if (val == 127) ++controls_.actionNew; break;
                    default: break;
                    }
                }
            }
            controls_ = downspout::drumgen::clampControls(controls_);
        }

        const downspout::drumgen::BlockResult result =
            downspout::drumgen::processBlock(engine_,
                                             controls_,
                                             toCoreTransport(getTimePosition()),
                                             frames,
                                             getSampleRate());

        for (int index = 0; index < result.eventCount; ++index)
        {
            const MidiEvent midiEvent = toDpfMidiEvent(result.events[index]);
            writeMidiEvent(midiEvent);
        }

        publishGrid();
    }

    // The panel's grid and playhead, as output parameters (the only DSP-to-UI path in DPF's VST3 bridge).
    void publishGrid()
    {
        const auto& pattern = engine_.pattern;
        const int total = engine_.patternValid ? pattern.totalSteps : 0;
        if (total > 0 && engine_.wasPlaying && engine_.lastTransportStep >= 0)
            playStep_ = static_cast<int>(engine_.lastTransportStep % total);
        else
            playStep_ = -1;
        if (!engine_.patternValid)
        {
            gridLayout_ = 0.0f;
            return;
        }
        gridLayout_ = downspout::drumgen::grid::encodeLayout(downspout::drumgen::grid::layoutOf(pattern));
        gridValues_ = downspout::drumgen::grid::encodePattern(pattern);
    }

private:
    CoreControls controls_ {};
    CoreEngineState engine_ {};
    int conductorChannel_ = 0;
    int playStep_ = -1;
    float gridLayout_ = 0.0f;
    downspout::drumgen::grid::Values gridValues_ {};
    int conductorScene_ = downspout::drumgen::conductor_scene::kDefaultEnabled ? 1 : 0;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumgenPlugin)
};

Plugin* createPlugin()
{
    return new DrumgenPlugin();
}

END_NAMESPACE_DISTRHO
