#include "DistrhoPlugin.hpp"
#include "downspout/request_counter.hpp"

#include "rift_engine.hpp"
#include "rift_params.hpp"
#include "rift_sample_loader.hpp"
#include "rift_serialization.hpp"

#include <array>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

START_NAMESPACE_DISTRHO

namespace {

using CoreAudioBlock = downspout::rift::AudioBlock;
using CoreEngineState = downspout::rift::EngineState;
using CoreOutputStatus = downspout::rift::OutputStatus;
using CoreParameters = downspout::rift::Parameters;
using CoreSamplePlayback = downspout::rift::SamplePlayback;
using CoreSampleSource = downspout::rift::SampleSource;
using CoreSampleLoadResult = downspout::rift::SampleLoadResult;
using CoreSequencePattern = downspout::rift::SequencePattern;
using CoreTransport = downspout::rift::TransportSnapshot;
using CoreTriggers = downspout::rift::Triggers;

using downspout::rift::ActionType;
using downspout::rift::InputSourceMode;
using downspout::rift::kActionCount;
using downspout::rift::kActionNames;
using downspout::rift::kParamDamage;
using downspout::rift::kParamDensity;
using downspout::rift::kParamDrift;
using downspout::rift::kParamGrid;
using downspout::rift::kParamHold;
using downspout::rift::kParamBlend;
using downspout::rift::kParamChop;
using downspout::rift::kParamMemoryBars;
using downspout::rift::kParamMix;
using downspout::rift::kParamDub;
using downspout::rift::kParamPitch;
using downspout::rift::kParamRecover;
using downspout::rift::kParamScatter;
using downspout::rift::kParamSampleBeats;
using downspout::rift::kParamSourceMode;
using downspout::rift::kParamStatusAction;
using downspout::rift::kParamStatusActivity;
using downspout::rift::kParamStatusSequenceCell;
using downspout::rift::kParameterCount;
using downspout::rift::kStateCount;
using downspout::rift::kStateKeyParameters;
using downspout::rift::kStateKeySamplePath;
using downspout::rift::kStateKeySequence;
using downspout::rift::kStateKeyCCDensity;
using downspout::rift::kStateKeyCCReach;
using downspout::rift::kStateKeyCCChannel;
using downspout::rift::kStateParameters;
using downspout::rift::kStateSamplePath;
using downspout::rift::kStateSequence;
using downspout::rift::kStateCCDensity;
using downspout::rift::kStateCCReach;
using downspout::rift::kStateCCChannel;

ParameterEnumerationValue kActionEnumValues[] = {
    {0.0f, "Pass"},
    {1.0f, "Repeat"},
    {2.0f, "Reverse"},
    {3.0f, "Skip"},
    {4.0f, "Smear"},
    {5.0f, "Slip"},
    {6.0f, "Dub"},
};

ParameterEnumerationValue kSourceModeEnumValues[] = {
    {0.0f, "Live"},
    {1.0f, "Sample"},
    {2.0f, "Live + Sample"},
};

constexpr std::uint32_t kWrapperChannelCount =
    DISTRHO_PLUGIN_NUM_INPUTS < DISTRHO_PLUGIN_NUM_OUTPUTS ? DISTRHO_PLUGIN_NUM_INPUTS : DISTRHO_PLUGIN_NUM_OUTPUTS;
constexpr double kPi = 3.14159265358979323846;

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

CoreSampleSource makeTestSampleSource(const double sampleRate)
{
    CoreSampleSource source;
    if (sampleRate <= 0.0)
        return source;

    source.channelCount = 2;
    source.sampleRate = sampleRate;
    source.loopBeats = 4.0;
    source.sourceBpm = 120.0;

    const uint32_t frames = std::max<uint32_t>(16u, static_cast<uint32_t>(std::lround(sampleRate * 2.0)));
    source.interleaved.assign(static_cast<std::size_t>(frames) * source.channelCount, 0.0f);

    const auto addHit = [&](const double beat, const float amp, const double decaySeconds, const float toneHz, const float pan) {
        const uint32_t start = std::min<uint32_t>(
            frames - 1u,
            static_cast<uint32_t>(std::lround((beat / source.loopBeats) * static_cast<double>(frames))));
        const uint32_t length = std::min<uint32_t>(
            frames - start,
            std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(sampleRate * decaySeconds * 6.0))));

        const float leftGain = std::sqrt(std::max(0.0f, 1.0f - pan));
        const float rightGain = std::sqrt(std::max(0.0f, pan));
        for (uint32_t i = 0; i < length; ++i) {
            const double t = static_cast<double>(i) / sampleRate;
            const float env = static_cast<float>(std::exp(-t / decaySeconds));
            const float body = std::sin(static_cast<float>(2.0 * kPi * toneHz * t));
            const float click = (i < 12u) ? (1.0f - static_cast<float>(i) / 12.0f) : 0.0f;
            const float value = amp * env * (body * 0.65f + click * 0.35f);
            const std::size_t base = static_cast<std::size_t>(start + i) * source.channelCount;
            source.interleaved[base] += value * leftGain;
            source.interleaved[base + 1u] += value * rightGain;
        }
    };

    addHit(0.0, 0.95f, 0.080, 72.0f, 0.40f);
    addHit(1.0, 0.52f, 0.045, 190.0f, 0.62f);
    addHit(1.5, 0.35f, 0.030, 420.0f, 0.30f);
    addHit(2.0, 0.78f, 0.065, 118.0f, 0.55f);
    addHit(2.75, 0.34f, 0.028, 520.0f, 0.72f);
    addHit(3.0, 0.60f, 0.050, 230.0f, 0.48f);
    addHit(3.5, 0.28f, 0.026, 610.0f, 0.22f);

    for (float& value : source.interleaved)
        value = std::max(-1.0f, std::min(1.0f, value));

    return source;
}

}  // namespace

class RiftPlugin : public Plugin
{
public:
    RiftPlugin()
        : Plugin(kParameterCount, 0, kStateCount)
    {
        parameters_ = downspout::rift::clampParameters(parameters_);
    }

protected:
    const char* getLabel() const override
    {
        return "Rift";
    }

    const char* getDescription() const override
    {
        return "Transport-aware stereo micro-loop disruption effect with repeat, reverse, smear, and slip actions.";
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
        return d_version(0, 1, 0);
    }

    int64_t getUniqueId() const override
    {
        return d_cconst('R', 'f', 'x', 't');
    }

    void initAudioPort(const bool input, const uint32_t index, AudioPort& port) override
    {
        Plugin::initAudioPort(input, index, port);

        if (index < 2)
            port.groupId = kPortGroupStereo;
        port.name = String(input ? "Input " : "Output ") + String(static_cast<int>(index + 1));
        port.symbol = String(input ? "in_" : "out_") + String(static_cast<int>(index + 1));
    }

    void initParameter(uint32_t index, Parameter& parameter) override
    {
        parameter.hints = kParameterIsAutomatable;

        switch (index)
        {
        case kParamGrid:
            parameter.name = "Grid";
            parameter.symbol = "grid";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 1.0f;
            parameter.ranges.max = 16.0f;
            parameter.ranges.def = 8.0f;
            break;
        case kParamDensity:
            parameter.name = "Density";
            parameter.symbol = "density";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 100.0f;
            parameter.ranges.def = 0.0f;
            break;
        case kParamDamage:
            parameter.name = "Damage";
            parameter.symbol = "damage";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 100.0f;
            parameter.ranges.def = 45.0f;
            break;
        case kParamMemoryBars:
            parameter.name = "Memory";
            parameter.symbol = "memory_bars";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 1.0f;
            parameter.ranges.max = 8.0f;
            parameter.ranges.def = 2.0f;
            break;
        case kParamDrift:
            parameter.name = "Drift";
            parameter.symbol = "drift";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 100.0f;
            parameter.ranges.def = 20.0f;
            break;
        case kParamPitch:
            parameter.name = "Pitch";
            parameter.symbol = "pitch";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = -12.0f;
            parameter.ranges.max = 12.0f;
            parameter.ranges.def = 0.0f;
            break;
        case kParamMix:
            parameter.name = "Mix";
            parameter.symbol = "mix";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 100.0f;
            parameter.ranges.def = 100.0f;
            break;
        case kParamBlend:
            parameter.name = "Blend";
            parameter.symbol = "blend";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 100.0f;
            parameter.ranges.def = 20.0f;
            break;
        case kParamHold:
            parameter.name = "Hold";
            parameter.symbol = "hold";
            parameter.hints |= kParameterIsBoolean | kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.0f;
            break;
        case kParamScatter:
            parameter.name = "Scatter";
            parameter.symbol = "scatter";
            // Scatter and Recover are request counters (each change is one press), not
            // kParameterIsTrigger: DPF's VST3 bridge never passes trigger values to the plugin.
            parameter.hints = kParameterIsAutomatable | kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(downspout::kMaxRequestCount);
            parameter.ranges.def = 0.0f;
            break;
        case kParamRecover:
            parameter.name = "Recover";
            parameter.symbol = "recover";
            parameter.hints = kParameterIsAutomatable | kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(downspout::kMaxRequestCount);
            parameter.ranges.def = 0.0f;
            break;
        case kParamSourceMode:
            parameter.name = "Source";
            parameter.symbol = "source";
            parameter.hints = kParameterIsAutomatable | kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 2.0f;
            parameter.ranges.def = 0.0f;
            parameter.enumValues.count = 3;
            parameter.enumValues.restrictedMode = true;
            parameter.enumValues.values = kSourceModeEnumValues;
            parameter.enumValues.deleteLater = false;
            break;
        case kParamSampleBeats:
            parameter.name = "Sample Beats";
            parameter.symbol = "sample_beats";
            parameter.hints = kParameterIsAutomatable | kParameterIsInteger;
            parameter.ranges.min = 1.0f;
            parameter.ranges.max = 32.0f;
            parameter.ranges.def = 4.0f;
            break;
        case kParamStatusAction:
            parameter.name = "Current Action";
            parameter.symbol = "status_action";
            parameter.hints = kParameterIsOutput | kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(kActionCount - 1);
            parameter.ranges.def = 0.0f;
            parameter.enumValues.count = static_cast<uint8_t>(kActionCount);
            parameter.enumValues.restrictedMode = true;
            parameter.enumValues.values = kActionEnumValues;
            parameter.enumValues.deleteLater = false;
            break;
        case kParamStatusActivity:
            parameter.name = "Current Activity";
            parameter.symbol = "status_activity";
            parameter.hints = kParameterIsOutput;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 1.0f;
            parameter.ranges.def = 0.0f;
            break;
        case kParamStatusSequenceCell:
            parameter.name = "Current Sequence Cell";
            parameter.symbol = "status_sequence_cell";
            parameter.hints = kParameterIsOutput | kParameterIsInteger;
            parameter.ranges.min = -1.0f;
            parameter.ranges.max = static_cast<float>(downspout::rift::kSequenceCellCount - 1);
            parameter.ranges.def = -1.0f;
            break;
        case kParamChop:
            parameter.name = "Chop";
            parameter.symbol = "chop";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 100.0f;
            parameter.ranges.def = 0.0f;
            break;
        case kParamDub:
            parameter.name = "Dub";
            parameter.symbol = "dub";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = 100.0f;
            parameter.ranges.def = 0.0f;
            break;
        }
    }

    void initState(uint32_t index, State& state) override
    {
        if (index == kStateParameters)
        {
            state.key = kStateKeyParameters;
            state.label = "Parameters";
            state.hints = kStateIsOnlyForDSP;
            state.defaultValue = "";
        }
        else if (index == kStateSamplePath)
        {
            state.key = kStateKeySamplePath;
            state.label = "Sample Path";
            state.hints = kStateIsFilenamePath;
            state.defaultValue = "";
        }
        else if (index == kStateSequence)
        {
            static const std::string defaultSequenceState =
                downspout::rift::serializeSequencePattern(CoreSequencePattern {});
            state.key = kStateKeySequence;
            state.label = "Sequence";
            state.hints = kStateIsOnlyForDSP;
            state.defaultValue = defaultSequenceState.c_str();
        }
        else if (index == kStateCCDensity)
        {
            state.key = kStateKeyCCDensity;
            state.label = "CC Density";
            state.hints = kStateIsOnlyForDSP;
            state.defaultValue = "3";
        }
        else if (index == kStateCCReach)
        {
            state.key = kStateKeyCCReach;
            state.label = "CC Reach";
            state.hints = kStateIsOnlyForDSP;
            state.defaultValue = "4";
        }
        else if (index == kStateCCChannel)
        {
            state.key = kStateKeyCCChannel;
            state.label = "CC Channel";
            state.hints = kStateIsOnlyForDSP;
            state.defaultValue = "1";
        }
    }

    float getParameterValue(uint32_t index) const override
    {
        switch (index)
        {
        case kParamGrid: return parameters_.grid;
        case kParamDensity: return parameters_.density;
        case kParamDamage: return parameters_.damage;
        case kParamMemoryBars: return parameters_.memoryBars;
        case kParamDrift: return parameters_.drift;
        case kParamPitch: return parameters_.pitch;
        case kParamMix: return parameters_.mix;
        case kParamBlend: return parameters_.blend;
        case kParamHold: return parameters_.hold;
        case kParamSourceMode: return parameters_.sourceMode;
        case kParamSampleBeats: return parameters_.sampleBeats;
        case kParamChop: return parameters_.chop;
        case kParamDub: return parameters_.dub;
        case kParamScatter: return scatterRequests_.value();
        case kParamRecover: return recoverRequests_.value();
        case kParamStatusAction: return statusAction_;
        case kParamStatusActivity: return statusActivity_;
        case kParamStatusSequenceCell: return statusSequenceCell_;
        default: return 0.0f;
        }
    }

    void setParameterValue(uint32_t index, float value) override
    {
        switch (index)
        {
        case kParamGrid: parameters_.grid = value; break;
        case kParamDensity: parameters_.density = value; break;
        case kParamDamage: parameters_.damage = value; break;
        case kParamMemoryBars: parameters_.memoryBars = value; break;
        case kParamDrift: parameters_.drift = value; break;
        case kParamPitch: parameters_.pitch = value; break;
        case kParamMix: parameters_.mix = value; break;
        case kParamBlend: parameters_.blend = value; break;
        case kParamHold: parameters_.hold = value; break;
        case kParamSourceMode:
            if (std::fabs(parameters_.sourceMode - value) >= 0.5f)
                pendingHistoryReset_.store(true, std::memory_order_release);
            parameters_.sourceMode = value;
            break;
        case kParamSampleBeats:
            if (std::fabs(parameters_.sampleBeats - value) >= 0.5f)
                pendingHistoryReset_.store(true, std::memory_order_release);
            parameters_.sampleBeats = value;
            break;
        case kParamChop: parameters_.chop = value; break;
        case kParamDub: parameters_.dub = value; break;
        case kParamScatter: scatterRequests_.set(value); break;
        case kParamRecover: recoverRequests_.set(value); break;
        default:
            break;
        }

        parameters_ = downspout::rift::clampParameters(parameters_);
    }

    String getState(const char* key) const override
    {
        if (std::strcmp(key, kStateKeyParameters) == 0)
            return String(downspout::rift::serializeParameters(parameters_).c_str());
        if (std::strcmp(key, kStateKeySamplePath) == 0)
            return String(samplePath_.c_str());
        if (std::strcmp(key, kStateKeySequence) == 0)
            return String(downspout::rift::serializeSequencePattern(sequence_).c_str());

        char buf[8];
        if (std::strcmp(key, kStateKeyCCDensity) == 0)
            { std::snprintf(buf, sizeof(buf), "%d", ccDensityNum_); return String(buf); }
        if (std::strcmp(key, kStateKeyCCReach) == 0)
            { std::snprintf(buf, sizeof(buf), "%d", ccReachNum_); return String(buf); }
        if (std::strcmp(key, kStateKeyCCChannel) == 0)
            { std::snprintf(buf, sizeof(buf), "%d", ccChannelNum_); return String(buf); }

        return String();
    }

    void setState(const char* key, const char* value) override
    {
        if (std::strcmp(key, kStateKeyParameters) == 0)
        {
            const std::string text = value != nullptr ? value : "";
            const auto parameters = downspout::rift::deserializeParameters(text);
            if (parameters.has_value())
                parameters_ = *parameters;
            return;
        }

        if (std::strcmp(key, kStateKeySamplePath) == 0)
        {
            loadSamplePath(value != nullptr ? value : "");
            return;
        }

        if (std::strcmp(key, kStateKeySequence) == 0)
        {
            const auto sequence = downspout::rift::deserializeSequencePattern(value != nullptr ? value : "");
            if (sequence.has_value())
                sequence_ = *sequence;
            return;
        }

        if (value == nullptr) return;
        const int n = static_cast<int>(std::atoi(value));
        if (std::strcmp(key, kStateKeyCCDensity) == 0)
            { ccDensityNum_ = std::max(0, std::min(127, n)); return; }
        if (std::strcmp(key, kStateKeyCCReach) == 0)
            { ccReachNum_ = std::max(0, std::min(127, n)); return; }
        if (std::strcmp(key, kStateKeyCCChannel) == 0)
            { ccChannelNum_ = std::max(1, std::min(16, n)); return; }
    }

    void activate() override
    {
        downspout::rift::activate(engineState_, getSampleRate(), kWrapperChannelCount);
        testSampleSource_ = makeTestSampleSource(getSampleRate());
        statusAction_ = 0.0f;
        statusActivity_ = 0.0f;
        statusSequenceCell_ = -1.0f;
    }

    void run(const float** inputs, float** outputs, uint32_t frames,
             const MidiEvent* midiEvents, uint32_t midiEventCount) override
    {
        if (scatterRequests_.take())
            triggers_.scatterSerial += 1u;
        if (recoverRequests_.take())
            triggers_.recoverSerial += 1u;

        // Apply incoming CC to Density and Reach (Drift) parameters.
        for (uint32_t i = 0; i < midiEventCount; ++i) {
            const auto& ev = midiEvents[i];
            if (ev.size < 3) continue;
            const uint8_t status = ev.data[0];
            if ((status & 0xF0) != 0xB0) continue;
            if ((status & 0x0F) + 1 != ccChannelNum_) continue;

            const uint8_t evCC  = ev.data[1];
            const uint8_t evVal = ev.data[2];
            const float   norm  = std::round(static_cast<float>(evVal) / 127.0f * 100.0f);

            if (ccDensityNum_ > 0 && evCC == static_cast<uint8_t>(ccDensityNum_))
                parameters_.density = norm;
            if (ccReachNum_ > 0 && evCC == static_cast<uint8_t>(ccReachNum_))
                parameters_.drift = norm;
        }

        if (pendingHistoryReset_.exchange(false, std::memory_order_acq_rel))
            downspout::rift::resetHistory(engineState_);

        std::array<const float*, downspout::rift::kMaxChannels> safeInputs {};
        std::array<float*, downspout::rift::kMaxChannels> safeOutputs {};

        for (uint32_t channel = 0; channel < kWrapperChannelCount; ++channel)
        {
            safeInputs[channel] = inputs[channel];
            safeOutputs[channel] = outputs[channel];
        }

        CoreAudioBlock audio;
        audio.inputs = safeInputs;
        audio.outputs = safeOutputs;
        audio.channelCount = kWrapperChannelCount;

        const CoreTransport transport = toCoreTransport(getTimePosition());
        CoreOutputStatus status;
        if (parameters_.sourceMode >= 0.5f)
        {
            const std::shared_ptr<const CoreSampleSource> fileSample =
                std::atomic_load_explicit(&fileSampleSource_, std::memory_order_acquire);
            const CoreSampleSource* source = fileSample && downspout::rift::isSampleSourceUsable(*fileSample)
                ? fileSample.get()
                : &testSampleSource_;

            CoreSamplePlayback playback;
            playback.source = source;
            playback.mode = parameters_.sourceMode >= 1.5f ? InputSourceMode::LiveAndSample : InputSourceMode::Sample;
            playback.loopBeats = parameters_.sampleBeats;
            status = downspout::rift::processBlock(engineState_,
                                                   parameters_,
                                                   triggers_,
                                                   sequence_,
                                                   transport,
                                                   frames,
                                                   getSampleRate(),
                                                   audio,
                                                   playback);
        }
        else
        {
            status = downspout::rift::processBlock(engineState_,
                                                   parameters_,
                                                   triggers_,
                                                   sequence_,
                                                   transport,
                                                   frames,
                                                   getSampleRate(),
                                                   audio);
        }
        statusAction_ = static_cast<float>(status.action);
        statusActivity_ = status.activity;
        statusSequenceCell_ = static_cast<float>(status.sequenceCell);
    }

private:
    void loadSamplePath(const std::string& path)
    {
        samplePath_ = path;
        sampleLoadError_.clear();

        if (samplePath_.empty())
        {
            std::atomic_store_explicit(&fileSampleSource_,
                                       std::shared_ptr<const CoreSampleSource> {},
                                       std::memory_order_release);
            pendingHistoryReset_.store(true, std::memory_order_release);
            return;
        }

        CoreSampleLoadResult loaded = downspout::rift::loadWavSampleSource(samplePath_, parameters_.sampleBeats);
        if (!loaded.error.empty())
        {
            sampleLoadError_ = loaded.error;
            std::atomic_store_explicit(&fileSampleSource_,
                                       std::shared_ptr<const CoreSampleSource> {},
                                       std::memory_order_release);
            pendingHistoryReset_.store(true, std::memory_order_release);
            return;
        }

        std::atomic_store_explicit(
            &fileSampleSource_,
            std::make_shared<const CoreSampleSource>(std::move(loaded.source)),
            std::memory_order_release);
        pendingHistoryReset_.store(true, std::memory_order_release);
    }

    CoreParameters parameters_ {};
    CoreTriggers triggers_ {};
    int ccDensityNum_  = 3;  // CC → Density (Drift lane 3 default)
    int ccReachNum_    = 4;  // CC → Reach   (Drift lane 4 default)
    int ccChannelNum_  = 1;  // MIDI channel
    CoreSequencePattern sequence_ {};
    CoreEngineState engineState_ {};
    CoreSampleSource testSampleSource_ {};
    // Use the C++11 shared_ptr atomic free functions rather than
    // std::atomic<shared_ptr<T>>. The latter is unavailable in older MinGW
    // libstdc++ versions used by the Windows cross-build.
    std::shared_ptr<const CoreSampleSource> fileSampleSource_ {};
    std::atomic<bool> pendingHistoryReset_ {false};
    std::string samplePath_ {};
    std::string sampleLoadError_ {};
    downspout::RequestCounter scatterRequests_;
    downspout::RequestCounter recoverRequests_;
    float statusAction_ = 0.0f;
    float statusActivity_ = 0.0f;
    float statusSequenceCell_ = -1.0f;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(RiftPlugin)
};

Plugin* createPlugin()
{
    return new RiftPlugin();
}

END_NAMESPACE_DISTRHO
