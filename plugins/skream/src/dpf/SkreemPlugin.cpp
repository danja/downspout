#include "DistrhoPlugin.hpp"

#include "skream_core.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>

START_NAMESPACE_DISTRHO

namespace {

// Stable parameter indices — never reorder.
enum ParameterIndex : uint32_t {
    kParamInputGain = 0,
    kParamCutoff,
    kParamScream,
    kParamResonance,
    kParamMix,
    kParamOutputGain,
    kParamTrack,
    kParamCCCutoff,
    kParamCCScream,
    kParamCCChannel,
    kParamMorph,      // appended: indices above are saved in projects
    kParamGrowl,      // v0.2, saved as state like the controls above
    kParamFrom,       // from here on: ordinary automatable parameters
    kParamTo,
    kParamRate,
    kParamShape,
    kParamPerNote,
    kParamThroat,
    kParamSmash,
    kParamSize,
    kParamSub,
    kParamMouth,      // output: the live mouth position
    kParameterCount
};

constexpr const char* kStateInputGain  = "input_gain";
constexpr const char* kStateCutoff     = "cutoff";
constexpr const char* kStateScream     = "scream";
constexpr const char* kStateResonance  = "resonance";
constexpr const char* kStateMix        = "mix";
constexpr const char* kStateOutputGain = "output_gain";
constexpr const char* kStateTrack      = "track";
constexpr const char* kStateCCCutoff   = "cc_cutoff";
constexpr const char* kStateCCScream   = "cc_scream";
constexpr const char* kStateCCChannel  = "cc_channel";
constexpr const char* kStateMorph      = "morph";
constexpr const char* kStateGrowl      = "growl";

constexpr uint32_t kStateCount = 12;

// Follows the Input Gain number in everything v0.2 writes. A project without it was saved before the growl
// stage existed, so the stage is switched off and the project sounds as it did.
constexpr const char* kVersionMark = " v2";

using CoreParameters  = downspout::skream::Parameters;
using CoreEngineState = downspout::skream::EngineState;
using CoreAudioBlock  = downspout::skream::AudioBlock;

}  // namespace

class SkreemPlugin : public Plugin
{
public:
    SkreemPlugin()
        : Plugin(kParameterCount, 0, kStateCount)
    {
        parameters_ = downspout::skream::clampParameters(parameters_);
    }

protected:
    const char* getLabel()       const override { return "Skream"; }
    const char* getDescription() const override { return "Scream filter: dubstep growl: scream filter, then a tempo-synced talking mouth."; }
    const char* getMaker()       const override { return "danja"; }
    const char* getHomePage()    const override { return "https://danja.github.io/downspout/"; }
    const char* getLicense()     const override { return "MIT"; }

    uint32_t getVersion() const override
    {
        return d_version(DOWNSPOUT_PLUGIN_VERSION_MAJOR,
                         DOWNSPOUT_PLUGIN_VERSION_MINOR,
                         DOWNSPOUT_PLUGIN_VERSION_PATCH);
    }

    int64_t getUniqueId() const override
    {
        return d_cconst('S', 'k', 'r', 'm');
    }

    void initAudioPort(const bool input, const uint32_t index, AudioPort& port) override
    {
        Plugin::initAudioPort(input, index, port);
        if (index < 2) port.groupId = kPortGroupStereo;
        port.name   = String(input ? "Input " : "Output ") + String(static_cast<int>(index + 1));
        port.symbol = String(input ? "in_"    : "out_")    + String(static_cast<int>(index + 1));
    }

    void initParameter(uint32_t index, Parameter& parameter) override
    {
        // Non-automatable: REAPER Write/Latch mode would permanently override values.
        // Drift controls these via MIDI CC; all other changes come through setState.
        parameter.hints = 0;

        switch (index) {
        case kParamInputGain:
            parameter.name   = "Input Gain";
            parameter.symbol = "input_gain";
            parameter.ranges = { 0.0f, -24.0f, 24.0f };
            break;
        case kParamCutoff:
            parameter.name   = "Cutoff";
            parameter.symbol = "cutoff";
            parameter.ranges = { 85.0f, 0.0f, 100.0f };
            break;
        case kParamScream:
            parameter.name   = "Scream";
            parameter.symbol = "scream";
            parameter.ranges = { 46.5f, 0.0f, 100.0f };
            break;
        case kParamResonance:
            parameter.name   = "Resonance";
            parameter.symbol = "resonance";
            parameter.ranges = { 100.0f, 0.0f, 100.0f };
            break;
        case kParamMix:
            parameter.name   = "Mix";
            parameter.symbol = "mix";
            parameter.ranges = { 100.0f, 0.0f, 100.0f };
            break;
        case kParamOutputGain:
            parameter.name   = "Output Gain";
            parameter.symbol = "output_gain";
            parameter.ranges = { -6.0f, -24.0f, 0.0f };
            break;
        case kParamTrack:
            parameter.name   = "Track";
            parameter.symbol = "track";
            parameter.ranges = { 0.0f, 0.0f, 100.0f };
            break;
        case kParamCCCutoff:
            parameter.name   = "CC Cutoff";
            parameter.symbol = "cc_cutoff";
            parameter.hints  = kParameterIsInteger;
            parameter.ranges = { 1.0f, 0.0f, 127.0f };
            break;
        case kParamCCScream:
            parameter.name   = "CC Scream";
            parameter.symbol = "cc_scream";
            parameter.hints  = kParameterIsInteger;
            parameter.ranges = { 2.0f, 0.0f, 127.0f };
            break;
        case kParamCCChannel:
            parameter.name   = "CC Channel";
            parameter.symbol = "cc_channel";
            parameter.hints  = kParameterIsInteger;
            parameter.ranges = { 1.0f, 1.0f, 16.0f };
            break;
        case kParamMorph:
            parameter.name   = "Morph";
            parameter.symbol = "morph";
            parameter.ranges = { 0.0f, -100.0f, 100.0f };
            break;
        case kParamGrowl:
            parameter.name   = "Growl";
            parameter.symbol = "growl";
            parameter.hints  = 0;
            parameter.ranges = { 100.0f, 0.0f, 100.0f };
            break;
        case kParamFrom:
            parameter.name   = "Vowel From";
            parameter.symbol = "vowel_from";
            parameter.hints  = kParameterIsAutomatable;
            parameter.ranges = { 0.0f, 0.0f, 100.0f };
            break;
        case kParamTo:
            parameter.name   = "Vowel To";
            parameter.symbol = "vowel_to";
            parameter.hints  = kParameterIsAutomatable;
            parameter.ranges = { 100.0f, 0.0f, 100.0f };
            break;
        case kParamRate:
            parameter.name   = "Talk Rate";
            parameter.symbol = "talk_rate";
            parameter.hints  = kParameterIsAutomatable | kParameterIsInteger;
            parameter.ranges = { 6.0f, 0.0f, static_cast<float>(downspout::skream::kGrowlRateCount - 1) };
            break;
        case kParamShape:
            parameter.name   = "Talk Shape";
            parameter.symbol = "talk_shape";
            parameter.hints  = kParameterIsAutomatable | kParameterIsInteger;
            parameter.ranges = { 0.0f, 0.0f, static_cast<float>(downspout::skream::kGrowlShapeCount - 1) };
            break;
        case kParamPerNote:
            parameter.name   = "Talk Per Note";
            parameter.symbol = "talk_per_note";
            parameter.hints  = kParameterIsAutomatable | kParameterIsInteger | kParameterIsBoolean;
            parameter.ranges = { 1.0f, 0.0f, 1.0f };
            break;
        case kParamThroat:
            parameter.name   = "Throat";
            parameter.symbol = "throat";
            parameter.hints  = kParameterIsAutomatable;
            parameter.ranges = { 45.0f, 0.0f, 100.0f };
            break;
        case kParamSmash:
            parameter.name   = "Smash";
            parameter.symbol = "smash";
            parameter.hints  = kParameterIsAutomatable;
            parameter.ranges = { 70.0f, 0.0f, 100.0f };
            break;
        case kParamSize:
            parameter.name   = "Mouth Size";
            parameter.symbol = "mouth_size";
            parameter.hints  = kParameterIsAutomatable;
            parameter.ranges = { 0.0f, -12.0f, 12.0f };
            break;
        case kParamSub:
            parameter.name   = "Sub";
            parameter.symbol = "sub";
            parameter.hints  = kParameterIsAutomatable;
            parameter.ranges = { 80.0f, 0.0f, 100.0f };
            break;
        case kParamMouth:
            parameter.name   = "Mouth";
            parameter.symbol = "mouth";
            parameter.hints  = kParameterIsOutput;
            parameter.ranges = { 0.0f, 0.0f, 100.0f };
            break;
        }
    }

    void initState(uint32_t index, State& state) override
    {
        struct Info { const char* key; const char* label; const char* def; };
        static constexpr Info kInfo[kStateCount] = {
            { kStateInputGain,  "Input Gain",  "0 v2" },
            { kStateCutoff,     "Cutoff",      "85"   },
            { kStateScream,     "Scream",      "46.5" },
            { kStateResonance,  "Resonance",   "100"  },
            { kStateMix,        "Mix",         "100"  },
            { kStateOutputGain, "Output Gain", "-6"   },
            { kStateTrack,      "Track",       "0"    },
            { kStateCCCutoff,   "CC Cutoff",   "1"    },
            { kStateCCScream,   "CC Scream",   "2"    },
            { kStateCCChannel,  "CC Channel",  "1"    },
            { kStateMorph,      "Morph",       "0"    },
            { kStateGrowl,      "Growl",       "100"  },
        };
        if (index < kStateCount) {
            state.key          = kInfo[index].key;
            state.label        = kInfo[index].label;
            state.hints        = kStateIsOnlyForDSP;
            state.defaultValue = kInfo[index].def;
        }
    }

    float getParameterValue(uint32_t index) const override
    {
        switch (index) {
        case kParamInputGain:  return parameters_.inputGain;
        case kParamCutoff:     return parameters_.cutoff;
        case kParamScream:     return parameters_.scream;
        case kParamResonance:  return parameters_.resonance;
        case kParamMix:        return parameters_.mix;
        case kParamOutputGain: return parameters_.outputGain;
        case kParamTrack:      return parameters_.track;
        case kParamCCCutoff:   return parameters_.ccCutoff;
        case kParamCCScream:   return parameters_.ccScream;
        case kParamCCChannel:  return parameters_.ccChannel;
        case kParamMorph:      return parameters_.morph;
        case kParamGrowl:      return parameters_.growl;
        case kParamFrom:       return parameters_.voice.from;
        case kParamTo:         return parameters_.voice.to;
        case kParamRate:       return static_cast<float>(parameters_.voice.rate);
        case kParamShape:      return static_cast<float>(parameters_.voice.shape);
        case kParamPerNote:    return parameters_.voice.perNote ? 1.0f : 0.0f;
        case kParamThroat:     return parameters_.voice.throat;
        case kParamSmash:      return parameters_.voice.smash;
        case kParamSize:       return parameters_.voice.size;
        case kParamSub:        return parameters_.voice.sub;
        case kParamMouth:      return engineState_.growl.position * 100.0f;
        default: return 0.0f;
        }
    }

    void setParameterValue(uint32_t index, float value) override
    {
        auto& voice = parameters_.voice;
        switch (index) {
        case kParamFrom:    voice.from = value; break;
        case kParamTo:      voice.to = value; break;
        case kParamRate:    voice.rate = static_cast<int>(std::lround(value)); break;
        case kParamShape:   voice.shape = static_cast<int>(std::lround(value)); break;
        case kParamPerNote: voice.perNote = value >= 0.5f; break;
        case kParamThroat:  voice.throat = value; break;
        case kParamSmash:   voice.smash = value; break;
        case kParamSize:    voice.size = value; break;
        case kParamSub:     voice.sub = value; break;
        default:
            // The older controls and Growl are driven through setState, to prevent
            // host automation replay from overriding live values.
            return;
        }
        voice = downspout::skream::clampGrowl(voice);
    }

    // The inverse of setState(). Without it (and DISTRHO_PLUGIN_WANT_FULL_STATE)
    // the host never asks the plugin for its values and saves the defaults from
    // initState() into every project.
    String getState(const char* key) const override
    {
        const auto text = [](const float value) {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%.9g", static_cast<double>(value));
            return String(buffer);
        };
        if      (std::strcmp(key, kStateInputGain)  == 0) return text(parameters_.inputGain) + kVersionMark;
        else if (std::strcmp(key, kStateCutoff)     == 0) return text(parameters_.cutoff);
        else if (std::strcmp(key, kStateScream)     == 0) return text(parameters_.scream);
        else if (std::strcmp(key, kStateResonance)  == 0) return text(parameters_.resonance);
        else if (std::strcmp(key, kStateMix)        == 0) return text(parameters_.mix);
        else if (std::strcmp(key, kStateOutputGain) == 0) return text(parameters_.outputGain);
        else if (std::strcmp(key, kStateTrack)      == 0) return text(parameters_.track);
        else if (std::strcmp(key, kStateCCCutoff)   == 0) return text(parameters_.ccCutoff);
        else if (std::strcmp(key, kStateCCScream)   == 0) return text(parameters_.ccScream);
        else if (std::strcmp(key, kStateCCChannel)  == 0) return text(parameters_.ccChannel);
        else if (std::strcmp(key, kStateMorph)      == 0) return text(parameters_.morph);
        else if (std::strcmp(key, kStateGrowl)      == 0) return text(parameters_.growl);
        return String();
    }

    void setState(const char* key, const char* value) override
    {
        if (!value) return;
        auto f = [&] { return static_cast<float>(std::atof(value)); };
        if      (std::strcmp(key, kStateInputGain)  == 0) {
            parameters_.inputGain = f();
            if (std::strstr(value, kVersionMark) == nullptr) parameters_.growl = 0.0f;
        }
        else if (std::strcmp(key, kStateCutoff)     == 0) { parameters_.cutoff     = f(); }
        else if (std::strcmp(key, kStateScream)     == 0) { parameters_.scream     = f(); }
        else if (std::strcmp(key, kStateResonance)  == 0) { parameters_.resonance  = f(); }
        else if (std::strcmp(key, kStateMix)        == 0) { parameters_.mix        = f(); }
        else if (std::strcmp(key, kStateOutputGain) == 0) { parameters_.outputGain = f(); }
        else if (std::strcmp(key, kStateTrack)      == 0) { parameters_.track      = f(); }
        else if (std::strcmp(key, kStateCCCutoff)   == 0) { parameters_.ccCutoff   = f(); }
        else if (std::strcmp(key, kStateCCScream)   == 0) { parameters_.ccScream   = f(); }
        else if (std::strcmp(key, kStateCCChannel)  == 0) { parameters_.ccChannel  = f(); }
        else if (std::strcmp(key, kStateMorph)      == 0) { parameters_.morph      = f(); }
        else if (std::strcmp(key, kStateGrowl)      == 0) { parameters_.growl      = f(); }
        parameters_ = downspout::skream::clampParameters(parameters_);
    }

    void activate() override
    {
        engineState_      = CoreEngineState{};
        ccCutoffOverride_ = -1.0f;
        ccScreamOverride_ = -1.0f;
    }

    void run(const float** inputs, float** outputs, uint32_t frames,
             const MidiEvent* midiEvents, uint32_t midiEventCount) override
    {
        const int ccCutoffNum = static_cast<int>(parameters_.ccCutoff);
        const int ccScreamNum = static_cast<int>(parameters_.ccScream);
        const int ccCh        = static_cast<int>(parameters_.ccChannel);

        for (uint32_t i = 0; i < midiEventCount; ++i) {
            const auto& ev = midiEvents[i];
            if (ev.size < 3) continue;
            const uint8_t status = ev.data[0];
            if ((status & 0xF0) == 0x90 && ev.data[2] > 0) engineState_.growl.noteOn = true;
            if ((status & 0xF0) != 0xB0) continue;  // not CC
            if ((status & 0x0F) + 1 != ccCh) continue;

            const uint8_t evCC  = ev.data[1];
            const uint8_t evVal = ev.data[2];
            const float   norm  = static_cast<float>(evVal) / 127.0f * 100.0f;

            if (ccCutoffNum > 0 && evCC == static_cast<uint8_t>(ccCutoffNum))
                ccCutoffOverride_ = norm;
            if (ccScreamNum > 0 && evCC == static_cast<uint8_t>(ccScreamNum))
                ccScreamOverride_ = norm;
        }

        if (ccCutoffNum == 0) ccCutoffOverride_ = -1.0f;
        if (ccScreamNum == 0) ccScreamOverride_ = -1.0f;

        const float effectiveCutoff = (ccCutoffOverride_ >= 0.0f) ? ccCutoffOverride_ : parameters_.cutoff;
        const float effectiveScream = (ccScreamOverride_ >= 0.0f) ? ccScreamOverride_ : parameters_.scream;

        CoreAudioBlock audio;
        audio.inputs[0]  = inputs[0];
        audio.inputs[1]  = inputs[1];
        audio.outputs[0] = outputs[0];
        audio.outputs[1] = outputs[1];

        downspout::skream::processBlock(engineState_, parameters_, frames,
                                        getSampleRate(), audio,
                                        effectiveCutoff, effectiveScream, clock());
    }

private:
    [[nodiscard]] downspout::skream::GrowlClock clock() const
    {
        const TimePosition& pos = getTimePosition();
        downspout::skream::GrowlClock c;
        if (!pos.bbt.valid || !(pos.bbt.beatsPerMinute > 0.0)) return c;
        c.bpm = pos.bbt.beatsPerMinute;
        c.playing = pos.playing;
        const double beat = (pos.bbt.bar - 1) * static_cast<double>(pos.bbt.beatsPerBar) + (pos.bbt.beat - 1)
            + (pos.bbt.ticksPerBeat > 0.0 ? pos.bbt.tick / pos.bbt.ticksPerBeat : 0.0);
        c.quarters = beat * 4.0 / (pos.bbt.beatType > 0.0f ? pos.bbt.beatType : 4.0);
        return c;
    }

    CoreParameters  parameters_{};
    CoreEngineState engineState_{};
    float           ccCutoffOverride_ = -1.0f;
    float           ccScreamOverride_ = -1.0f;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SkreemPlugin)
};

Plugin* createPlugin()
{
    return new SkreemPlugin();
}

END_NAMESPACE_DISTRHO
