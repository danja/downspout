#include "DistrhoPlugin.hpp"

#include "dapple_engine.hpp"
#include "dapple_params.hpp"

#include <array>
#include <atomic>
#include <cstdint>

START_NAMESPACE_DISTRHO

namespace core = downspout::dapple;

// Eight-voice synthesiser whose waveforms are reaction-diffusion patterns. Every control is an ordinary automatable
// parameter, which DPF saves by symbol, so there is no plugin state. The read-only outputs carry the newest voice's
// harmonics to the panel, because DPF's VST3 bridge has no other route from the processor to the editor.
class DapplePlugin : public Plugin
{
public:
    DapplePlugin()
        : Plugin(core::kParameterCount, 0, 0)
    {
        engine_.setSampleRate(getSampleRate());
    }

protected:
    const char* getLabel() const override       { return "Dapple"; }
    const char* getDescription() const override { return "Eight-voice synthesiser whose waveforms grow, merge and move as Turing's reaction-diffusion patterns do."; }
    const char* getMaker() const override       { return "danja"; }
    const char* getHomePage() const override    { return "https://danja.github.io/downspout/"; }
    const char* getLicense() const override     { return "MIT"; }

    uint32_t getVersion() const override
    {
        return d_version(DOWNSPOUT_PLUGIN_VERSION_MAJOR,
                         DOWNSPOUT_PLUGIN_VERSION_MINOR,
                         DOWNSPOUT_PLUGIN_VERSION_PATCH);
    }

    int64_t getUniqueId() const override { return d_cconst('D', 'p', 'p', 'l'); }

    void initAudioPort(const bool input, const uint32_t index, AudioPort& port) override
    {
        Plugin::initAudioPort(input, index, port);
        if (index < 2) port.groupId = kPortGroupStereo;
        port.name   = String(input ? "Input " : "Output ") + String(static_cast<int>(index + 1));
        port.symbol = String(input ? "in_" : "out_")       + String(static_cast<int>(index + 1));
    }

    void initParameter(uint32_t index, Parameter& parameter) override
    {
        if (index < core::kControlCount) {
            const auto& spec = core::kParameterSpecs[index];
            parameter.name   = spec.name;
            parameter.symbol = spec.symbol;
            parameter.unit   = spec.unit;
            parameter.hints  = kParameterIsAutomatable;
            if (spec.integer)     parameter.hints |= kParameterIsInteger;
            if (spec.logarithmic) parameter.hints |= kParameterIsLogarithmic;
            parameter.ranges.min = spec.minimum;
            parameter.ranges.max = spec.maximum;
            parameter.ranges.def = spec.defaultValue;
            return;
        }
        parameter.hints = kParameterIsOutput;
        parameter.ranges.def = 0.0f;
        if (index == core::kVoicesOut) {
            parameter.name = "Voices";
            parameter.symbol = "voices";
            parameter.hints |= kParameterIsInteger;
            parameter.ranges.min = 0.0f;
            parameter.ranges.max = static_cast<float>(core::kVoices);
        } else if (index < core::kParameterCount) {
            const uint32_t at = index - core::kFirstHarmonicOut;
            const String number(static_cast<int>(at / 2 + 1));
            parameter.name   = String("Harmonic ") + number + (at % 2 ? " Im" : " Re");
            parameter.symbol = String("harmonic_") + number + (at % 2 ? "_im" : "_re");
            parameter.ranges.min = -4.0f;
            parameter.ranges.max = 4.0f;
        }
    }

    float getParameterValue(uint32_t index) const override
    {
        if (index < core::kControlCount) return engine_.control(index);
        if (index < core::kParameterCount) return outputs_[index - core::kControlCount].load(std::memory_order_relaxed);
        return 0.0f;
    }

    void setParameterValue(uint32_t index, float value) override
    {
        if (index < core::kControlCount) engine_.setControl(index, value);
    }

    // Both silence the voices only. The patch lives in the parameters.
    void activate() override { engine_.reset(); }
    void sampleRateChanged(const double rate) override { engine_.setSampleRate(rate); }

    void run(const float**, float** outputs, uint32_t frames, const MidiEvent* midiEvents, uint32_t midiEventCount) override
    {
        uint32_t count = 0;
        for (uint32_t i = 0; i < midiEventCount && count < events_.size(); ++i) {
            const MidiEvent& in = midiEvents[i];
            if (in.size < 2 || in.size > MidiEvent::kDataSize) continue;
            const uint8_t status = in.data[0] & 0xF0;
            core::MidiEvent e;
            e.frame = in.frame;
            e.channel = in.data[0] & 0x0F;
            e.data1 = in.data[1];
            if (status == 0x90 && in.size >= 3)      { e.type = core::MidiEvent::Type::NoteOn;     e.data2 = in.data[2]; }
            else if (status == 0x80)                 { e.type = core::MidiEvent::Type::NoteOff; }
            else if (status == 0xB0 && in.size >= 3) { e.type = core::MidiEvent::Type::Controller; e.data2 = in.data[2]; }
            else if (status == 0xE0 && in.size >= 3) { e.type = core::MidiEvent::Type::PitchBend;  e.bend = (static_cast<int>(in.data[2]) << 7 | in.data[1]) - 8192; }
            else continue;
            events_[count++] = e;
        }
        engine_.process(outputs[0], outputs[1], frames, events_.data(), count);

        outputs_[0].store(static_cast<float>(engine_.activeVoices()), std::memory_order_relaxed);
        const auto& spectrum = engine_.shownSpectrum();
        for (uint32_t h = 0; h < core::kShownHarmonics; ++h) {
            outputs_[1 + 2 * h].store(static_cast<float>(spectrum[h + 1].real()), std::memory_order_relaxed);
            outputs_[2 + 2 * h].store(static_cast<float>(spectrum[h + 1].imag()), std::memory_order_relaxed);
        }
    }

private:
    core::Engine engine_;
    std::array<core::MidiEvent, 512> events_ {};
    std::array<std::atomic<float>, core::kParameterCount - core::kControlCount> outputs_ {};

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DapplePlugin)
};

Plugin* createPlugin()
{
    return new DapplePlugin();
}

END_NAMESPACE_DISTRHO
