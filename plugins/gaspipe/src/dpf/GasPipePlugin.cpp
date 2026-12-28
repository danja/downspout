#include "DistrhoPlugin.hpp"

#include "gaspipe_patches.hpp"
#include "gaspipe_processor.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>

START_NAMESPACE_DISTRHO

namespace gp = downspout::gaspipe;

namespace {

constexpr const char* kScenesKey = "scenes";

template <std::size_t N>
void nameValues(Parameter& parameter, const std::array<const char*, N>& names)
{
    auto* const values = new ParameterEnumerationValue[N];
    for (std::size_t i = 0; i < N; ++i) {
        values[i].value = static_cast<float>(i);
        values[i].label = names[i];
    }
    parameter.enumValues.count = static_cast<uint8_t>(N);
    parameter.enumValues.restrictedMode = true;
    parameter.enumValues.values = values;
    parameter.enumValues.deleteLater = true;
}

}  // namespace

class GasPipePlugin : public Plugin {
public:
    GasPipePlugin()
        : Plugin(gp::kParameterCount, 0, 1)
    {
        processor_.prepare(getSampleRate());
    }

protected:
    const char* getLabel() const override { return "GasPipe"; }
    const char* getDescription() const override { return "Four coupled, physically modelled pipes per voice, played from an Akai MIDImix."; }
    const char* getMaker() const override { return "danja"; }
    const char* getHomePage() const override { return "https://danja.github.io/downspout/"; }
    const char* getLicense() const override { return "MIT"; }
    uint32_t getVersion() const override { return d_version(0, 1, 0); }
    int64_t getUniqueId() const override { return d_cconst('G', 's', 'P', 'p'); }

    void initAudioPort(const bool input, const uint32_t index, AudioPort& port) override
    {
        Plugin::initAudioPort(input, index, port);
        port.groupId = kPortGroupStereo;
        port.name = String(input ? "Input " : "Output ") + String(static_cast<int>(index + 1));
        port.symbol = String(input ? "in_" : "out_") + String(static_cast<int>(index + 1));
    }

    void initParameter(const uint32_t index, Parameter& parameter) override
    {
        const int i = static_cast<int>(index);
        parameter.hints = kParameterIsAutomatable;
        if (i < gp::kValueCount) {
            const gp::ControlSpec& spec = gp::valueSpec(i);
            parameter.name = gp::valueName(i).c_str();
            parameter.symbol = gp::valueSymbol(i).c_str();
            parameter.unit = spec.unit;
            parameter.ranges.min = spec.minimum;
            parameter.ranges.max = spec.maximum;
            parameter.ranges.def = gp::defaultValue(i);
            if (spec.curve == gp::Curve::Log) parameter.hints |= kParameterIsLogarithmic;
            if (spec.curve == gp::Curve::Integer) {
                parameter.hints |= kParameterIsInteger;
                if (spec.minimum == 0.0f && spec.maximum == 1.0f) parameter.hints |= kParameterIsBoolean;
            }
            if (i < gp::kLfoStart) {
                if (i % gp::kPipeParamCount == gp::kMouth) nameValues(parameter, gp::kMouthNames);
            } else if (i < gp::kGlobalStart) {
                if ((i - gp::kLfoStart) % gp::kLfoParamCount == gp::kLfoDest) {
                    std::array<const char*, gp::kDestCount> names {};
                    for (int d = 0; d < gp::kDestCount; ++d) names[static_cast<std::size_t>(d)] = gp::destinationName(d);
                    nameValues(parameter, names);
                }
            } else {
                switch (i - gp::kGlobalStart) {
                case gp::kTopology: nameValues(parameter, gp::kTopologyNames); break;
                case gp::kVoiceMode: nameValues(parameter, gp::kVoiceModeNames); break;
                case gp::kPage: nameValues(parameter, gp::kPageNames); break;
                default: break;
                }
            }
            return;
        }
        if (i < gp::kPatchIndex) {
            // Request counters: each change is one press (see downspout/request_counter.hpp).
            const auto r = static_cast<std::size_t>(i - gp::kRequestStart);
            parameter.hints |= kParameterIsInteger;
            parameter.name = gp::kRequestNames[r];
            parameter.symbol = gp::kRequestSymbols[r];
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(downspout::kMaxRequestCount);
            parameter.ranges.def = 0.0f;
            return;
        }
        if (i == gp::kPatchIndex) {
            // Remembers which patch the panel last loaded. Changing it here loads nothing.
            parameter.hints |= kParameterIsInteger;
            parameter.name = "Panel Patch";
            parameter.symbol = "panel_patch";
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(gp::kPatchCount);
            parameter.ranges.def = 0.0f;
            return;
        }

        const int s = i - gp::kStatusStart;
        const auto status = [&](const char* const name, const char* const symbol, const float low, const float high, const bool integer) {
            parameter.hints = kParameterIsOutput | (integer ? kParameterIsInteger : 0u);
            parameter.name = name;
            parameter.symbol = symbol;
            parameter.ranges.min = low;
            parameter.ranges.max = high;
            parameter.ranges.def = std::clamp(0.0f, low, high);
        };
        if (s < gp::kStatusCents1) { status(("Pipe Level " + std::to_string(s + 1)).c_str(), ("status_level_" + std::to_string(s + 1)).c_str(), 0.0f, 2.0f, false); return; }
        if (s < gp::kStatusMeterL) {
            const std::string p = std::to_string(s - gp::kStatusCents1 + 1);
            status(("Pipe Pitch " + p).c_str(), ("status_cents_" + p).c_str(), -120.0f, 120.0f, false);
            return;
        }
        switch (s) {
        case gp::kStatusMeterL: status("Meter L", "status_meter_l", 0.0f, 1.0f, false); break;
        case gp::kStatusMeterR: status("Meter R", "status_meter_r", 0.0f, 1.0f, false); break;
        case gp::kStatusVoices: status("Voices", "status_voices", 0.0f, 8.0f, true); break;
        case gp::kStatusLeds: status("MIDImix Lights", "status_leds", 0.0f, 262143.0f, true); break;
        case gp::kStatusScenes: status("Stored Scenes", "status_scenes", 0.0f, 15.0f, true); break;
        case gp::kStatusScene: status("Current Scene", "status_scene", 0.0f, 4.0f, true); break;
        case gp::kStatusPickup: status("Pickup Guide", "status_pickup", 0.0f, 2.0f * gp::kControlCount, true); break;
        default: status("Last Note", "status_note", 0.0f, 127.0f, true); break;
        }
    }

    float getParameterValue(const uint32_t index) const override { return processor_.parameter(static_cast<int>(index)); }
    void setParameterValue(const uint32_t index, const float value) override { processor_.setParameter(static_cast<int>(index), value); }

    void initState(const uint32_t index, State& state) override
    {
        if (index != 0) return;
        state.key = kScenesKey;
        state.label = "Scenes";
        state.hints = kStateIsOnlyForDSP;
        state.defaultValue = "";
    }

    String getState(const char* key) const override
    {
        if (std::strcmp(key, kScenesKey) != 0) return String();
        return String(processor_.serializeScenes().c_str());
    }

    void setState(const char* key, const char* value) override
    {
        if (std::strcmp(key, kScenesKey) != 0 || value == nullptr || value[0] == '\0') return;
        static_cast<void>(processor_.deserializeScenes(value));   // a damaged state is ignored whole
    }

    void activate() override { processor_.reset(); }
    void sampleRateChanged(const double newSampleRate) override { processor_.prepare(newSampleRate); }

    void run(const float** inputs, float** outputs, const uint32_t frames, const MidiEvent* midiEvents, const uint32_t midiEventCount) override
    {
        int count = 0;
        for (uint32_t i = 0; i < midiEventCount && count < static_cast<int>(input_.size()); ++i) {
            const MidiEvent& event = midiEvents[i];
            if (event.size < 2 || event.size > 3) continue;
            input_[static_cast<std::size_t>(count++)] = {event.frame, {event.data[0], event.data[1], event.size > 2 ? event.data[2] : uint8_t {0}}};
        }
        gp::Transport transport;
        const TimePosition& position = getTimePosition();
        transport.playing = position.playing && position.bbt.valid;
        if (position.bbt.valid) {
            const double beatType = position.bbt.beatType > 0.0f ? position.bbt.beatType : 4.0;
            const double beats = static_cast<double>(position.bbt.bar - 1) * position.bbt.beatsPerBar + static_cast<double>(position.bbt.beat - 1)
                                 + (position.bbt.ticksPerBeat > 0.0 ? position.bbt.tick / position.bbt.ticksPerBeat : 0.0);
            transport.quarters = beats * 4.0 / beatType;
            transport.bpm = position.bbt.beatsPerMinute;
        }

        const int sent = processor_.process(inputs[0], inputs[1], outputs[0], outputs[1], frames, transport, input_.data(), count, output_);
        for (int i = 0; i < sent; ++i) {
            const gp::TimedMessage& m = output_[static_cast<std::size_t>(i)];
            MidiEvent event {};
            event.frame = m.frame;
            event.size = 3;
            event.data[0] = m.message.status;
            event.data[1] = m.message.data1;
            event.data[2] = m.message.data2;
            writeMidiEvent(event);
        }
        const gp::Processor::Changed changed = processor_.takeChanged();
        if (changed.any())
            for (std::size_t i = 0; i < changed.size(); ++i)
                if (changed.test(i)) requestParameterValueChange(static_cast<uint32_t>(i), processor_.parameter(static_cast<int>(i)));
    }

private:
    gp::Processor processor_ {};
    std::array<gp::TimedMessage, 1024> input_ {};
    std::array<gp::TimedMessage, gp::Processor::kMaxOutput> output_ {};

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GasPipePlugin)
};

Plugin* createPlugin() { return new GasPipePlugin(); }

END_NAMESPACE_DISTRHO
