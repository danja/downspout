#include "DistrhoPlugin.hpp"

#include "monochord_core.hpp"
#include "monochord_params.hpp"

#include <array>

START_NAMESPACE_DISTRHO

namespace core = downspout::monochord;

// Eight-voice waveguide string. Every control is an ordinary automatable host parameter,
// which DPF saves by symbol, so there is no plugin state. Drive and Feedback can also be set by
// MIDI CC (Drive CC, Feedback CC, Feedback Delay CC); three read-only outputs report the values in use for the panel.
class MonochordPlugin : public Plugin
{
public:
    MonochordPlugin()
        : Plugin(core::kParameterCount, 0, 0)
    {
    }

protected:
    const char* getLabel() const override       { return "Monochord"; }
    const char* getDescription() const override { return "Eight-voice waveguide string with plucked, bowed and hammered excitation, a tuned loop, damping, stiffness, a pickup comb, a small body, and drive and feedback that MIDI CCs can set."; }
    const char* getMaker() const override       { return "danja"; }
    const char* getHomePage() const override    { return "https://danja.github.io/downspout/"; }
    const char* getLicense() const override     { return "MIT"; }

    uint32_t getVersion() const override
    {
        return d_version(DOWNSPOUT_PLUGIN_VERSION_MAJOR,
                         DOWNSPOUT_PLUGIN_VERSION_MINOR,
                         DOWNSPOUT_PLUGIN_VERSION_PATCH);
    }

    int64_t getUniqueId() const override { return d_cconst('M', 'n', 'c', 'h'); }

    void initAudioPort(const bool input, const uint32_t index, AudioPort& port) override
    {
        Plugin::initAudioPort(input, index, port);
        if (index < 2) port.groupId = kPortGroupStereo;
        port.name   = String(input ? "Input " : "Output ") + String(static_cast<int>(index + 1));
        port.symbol = String(input ? "in_" : "out_")       + String(static_cast<int>(index + 1));
    }

    void initParameter(uint32_t index, Parameter& parameter) override
    {
        if (index >= core::kParameterCount)
            return;
        const auto& spec = core::kParameterSpecs[index];
        parameter.name   = spec.name;
        parameter.symbol = spec.symbol;
        parameter.unit   = spec.unit;
        parameter.hints  = spec.output ? kParameterIsOutput : kParameterIsAutomatable;
        if (spec.integer)     parameter.hints |= kParameterIsInteger;
        if (spec.logarithmic) parameter.hints |= kParameterIsLogarithmic;
        parameter.ranges.min = spec.minimum;
        parameter.ranges.max = spec.maximum;
        parameter.ranges.def = spec.defaultValue;
    }

    float getParameterValue(uint32_t index) const override
    {
        if (index == core::kDriveLive)    return engine_.driveLive;
        if (index == core::kFeedbackLive) return engine_.feedbackLive;
        if (index == core::kFeedbackDelayLive) return engine_.delayLive;
        return index < core::kControlCount ? core::field(parameters_, index) : 0.0f;
    }

    void setParameterValue(uint32_t index, float value) override
    {
        if (index >= core::kControlCount)
            return;
        core::field(parameters_, index) = value;
        parameters_ = core::clampParameters(parameters_);
    }

    // Silences the voices only. The patch lives in the parameters.
    void activate() override { core::resetState(engine_); }

    void run(const float**, float** outputs, uint32_t frames, const MidiEvent* midiEvents, uint32_t midiEventCount) override
    {
        uint32_t count = 0;
        for (uint32_t i = 0; i < midiEventCount && count < events_.size(); ++i) {
            const MidiEvent& in = midiEvents[i];
            if (in.size < 2) continue;
            const uint8_t status = in.data[0] & 0xF0;
            core::MidiEvent e;
            e.frame = in.frame;
            e.channel = in.data[0] & 0x0F;
            if (status == 0x90 && in.size >= 3)       { e.type = core::MidiEvent::Type::NoteOn;     e.data1 = in.data[1]; e.data2 = in.data[2]; }
            else if (status == 0x80)                  { e.type = core::MidiEvent::Type::NoteOff;    e.data1 = in.data[1]; }
            else if (status == 0xB0 && in.size >= 3)  { e.type = core::MidiEvent::Type::Controller; e.data1 = in.data[1]; e.data2 = in.data[2]; }
            else if (status == 0xE0 && in.size >= 3)  { e.type = core::MidiEvent::Type::PitchBend;  e.bend = (static_cast<int>(in.data[2]) << 7 | in.data[1]) - 8192; }
            else continue;
            events_[count++] = e;
        }
        core::processBlock(engine_, parameters_, static_cast<float>(getSampleRate()), frames, events_.data(), count, outputs[0], outputs[1]);
    }

private:
    core::Parameters  parameters_ {};
    core::EngineState engine_ {};
    std::array<core::MidiEvent, 512> events_ {};

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MonochordPlugin)
};

Plugin* createPlugin()
{
    return new MonochordPlugin();
}

END_NAMESPACE_DISTRHO
