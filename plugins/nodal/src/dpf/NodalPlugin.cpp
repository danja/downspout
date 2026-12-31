#include "DistrhoPlugin.hpp"

#include "nodal_engine.hpp"
#include "nodal_kits.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <string>

START_NAMESPACE_DISTRHO

namespace nd = downspout::nodal;

namespace {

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

// Everything that makes the sound is an ordinary parameter, so the host saves it and no plugin state is needed.
class NodalPlugin : public Plugin {
public:
    NodalPlugin()
        : Plugin(nd::kParameterCount, 0, 0), engine_(std::make_unique<nd::Engine>())
    {
        engine_->prepare(getSampleRate());
    }

protected:
    const char* getLabel() const override { return "Nodal"; }
    const char* getDescription() const override { return "A drum kit made of ringing patterns: drums and cymbals built from size, tension and thickness, and sounding different wherever they are hit."; }
    const char* getMaker() const override { return "danja"; }
    const char* getHomePage() const override { return "https://danja.github.io/downspout/"; }
    const char* getLicense() const override { return "MIT"; }
    uint32_t getVersion() const override { return d_version(0, 1, 0); }
    int64_t getUniqueId() const override { return d_cconst('N', 'o', 'd', 'l'); }

    void initAudioPort(const bool input, const uint32_t index, AudioPort& port) override
    {
        Plugin::initAudioPort(input, index, port);
        port.groupId = kPortGroupStereo;
    }

    void initParameter(const uint32_t index, Parameter& parameter) override
    {
        const int i = static_cast<int>(index);
        parameter.hints = kParameterIsAutomatable;
        const auto describe = [&](const std::string& name, const std::string& symbol, const float low, const float high, const float def) {
            parameter.name = name.c_str();
            parameter.symbol = symbol.c_str();
            parameter.ranges.min = low;
            parameter.ranges.max = high;
            parameter.ranges.def = std::clamp(def, low, high);
        };
        if (i < nd::kValueCount) {
            const nd::ControlSpec& spec = nd::valueSpec(i);
            describe(nd::valueName(i), nd::valueSymbol(i), spec.minimum, spec.maximum, nd::defaultValue(i));
            parameter.unit = spec.unit;
            if (spec.curve == nd::Curve::Log) parameter.hints |= kParameterIsLogarithmic;
            if (spec.curve == nd::Curve::Integer) parameter.hints |= kParameterIsInteger;
            if (i < nd::kGlobalStart) {
                if (nd::isSkin(i / nd::kPieceParams) && i % nd::kPieceParams == nd::kShell) nameValues(parameter, nd::kShellNames);
            } else if (i == nd::globalIndex(nd::kNoteMap)) nameValues(parameter, nd::kNoteMapNames);
            return;
        }
        if (i < nd::kStrikeStart) {
            // Where the panel's next hit lands, and the kit it last loaded. Changing these plays and loads nothing.
            const float now = engine_->parameter(i);
            switch (i - nd::kPanelStart) {
            case nd::kPanelSpot: describe("Panel Spot", "panel_spot", 0.0f, 1.0f, now); break;
            case nd::kPanelAngle: describe("Panel Angle", "panel_angle", -3.1416f, 3.1416f, now); break;
            case nd::kPanelForce: describe("Panel Force", "panel_force", 0.0f, 1.0f, now); break;
            default:
                describe("Panel Kit", "panel_kit", 0.0f, static_cast<float>(nd::kitCount()), now);
                parameter.hints |= kParameterIsInteger;
                break;
            }
            return;
        }
        if (i < nd::kInputCount) {
            // Request counters: each change is one press (see downspout/request_counter.hpp).
            parameter.hints |= kParameterIsInteger;
            const auto p = static_cast<std::size_t>(i - nd::kStrikeStart);
            const float most = static_cast<float>(downspout::kMaxRequestCount);
            if (i == nd::kDampAll) describe("Damp All", "damp_all", 0.0f, most, 0.0f);
            else describe(std::string("Hit ") + nd::kPieceNames[p], std::string("hit_") + nd::kPieceSymbols[p], 0.0f, most, 0.0f);
            return;
        }

        parameter.hints = kParameterIsOutput;
        const int s = i - nd::kStatusStart;
        const auto piece = static_cast<std::size_t>(s % nd::kPieces);
        const std::string name = nd::kPieceNames[piece], symbol = nd::kPieceSymbols[piece];
        if (s < nd::kStatusSpot) describe(name + " Ringing", "status_ringing_" + symbol, 0.0f, 4.0f, 0.0f);
        else if (s < nd::kStatusAngle) describe(name + " Last Spot", "status_spot_" + symbol, 0.0f, 1.0f, 0.0f);
        else if (s < nd::kStatusMeterL) describe(name + " Last Angle", "status_angle_" + symbol, -7.0f, 7.0f, 0.0f);
        else if (s == nd::kStatusMeterL) describe("Meter L", "status_meter_l", 0.0f, 1.0f, 0.0f);
        else if (s == nd::kStatusMeterR) describe("Meter R", "status_meter_r", 0.0f, 1.0f, 0.0f);
        else describe("Hat Now Open", "status_hat_open", 0.0f, 1.0f, 0.0f);
    }

    float getParameterValue(const uint32_t index) const override { return engine_->parameter(static_cast<int>(index)); }
    void setParameterValue(const uint32_t index, const float value) override { engine_->setParameter(static_cast<int>(index), value); }

    void activate() override { engine_->reset(); }
    void sampleRateChanged(const double newSampleRate) override { engine_->prepare(newSampleRate); }

    void run(const float**, float** outputs, const uint32_t frames, const MidiEvent* midiEvents, const uint32_t midiEventCount) override
    {
        int count = 0;
        for (uint32_t i = 0; i < midiEventCount && count < static_cast<int>(input_.size()); ++i) {
            const MidiEvent& event = midiEvents[i];
            if (event.size < 2 || event.size > 3) continue;
            input_[static_cast<std::size_t>(count++)] = {event.frame, event.data[0], event.data[1], event.size > 2 ? event.data[2] : uint8_t {0}};
        }
        engine_->process(outputs[0], outputs[1], frames, input_.data(), count);
    }

private:
    std::unique_ptr<nd::Engine> engine_;
    std::array<nd::MidiMessage, 1024> input_ {};

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NodalPlugin)
};

Plugin* createPlugin() { return new NodalPlugin(); }

END_NAMESPACE_DISTRHO
