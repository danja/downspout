#include "DistrhoUI.hpp"
#include "downspout/look_and_feel.hpp"

#include "drumkit_params.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

START_NAMESPACE_DISTRHO

namespace laf = downspout::laf;

namespace {

using downspout::drumkit::InstrumentId;
using downspout::drumkit::kInstrumentCount;
using downspout::drumkit::kInstrumentSpecs;
using downspout::drumkit::kParameterCount;
using downspout::drumkit::kParameterSpecs;
using downspout::drumkit::kParamBashDecay;
using downspout::drumkit::kParamBashDrive;
using downspout::drumkit::kParamBashEdge;
using downspout::drumkit::kParamBashNoise;
using downspout::drumkit::kParamBashSize;
using downspout::drumkit::kParamBashSpread;
using downspout::drumkit::kParamBitCrush;
using downspout::drumkit::kParamClapDensity;
using downspout::drumkit::kParamClapMetal;
using downspout::drumkit::kParamClapTone;
using downspout::drumkit::kParamClaveDecay;
using downspout::drumkit::kParamClaveMetal;
using downspout::drumkit::kParamClaveTone;
using downspout::drumkit::kParamClosedHHBrightness;
using downspout::drumkit::kParamClosedHHDecay;
using downspout::drumkit::kParamClosedHHMetal;
using downspout::drumkit::kParamCowbellDecay;
using downspout::drumkit::kParamCowbellMetal;
using downspout::drumkit::kParamCowbellTone;
using downspout::drumkit::kParamCrashBrightness;
using downspout::drumkit::kParamCrashDecay;
using downspout::drumkit::kParamCrashMetal;
using downspout::drumkit::kParamKickDecay;
using downspout::drumkit::kParamKickDrive;
using downspout::drumkit::kParamKickPitch;
using downspout::drumkit::kParamKickPunch;
using downspout::drumkit::kParamKickTransient;
using downspout::drumkit::kParamMasterDrive;
using downspout::drumkit::kParamMasterGain;
using downspout::drumkit::kParamMasterReverb;
using downspout::drumkit::kParamOpenHHBrightness;
using downspout::drumkit::kParamOpenHHDecay;
using downspout::drumkit::kParamOpenHHMetal;
using downspout::drumkit::kParamSnareMetal;
using downspout::drumkit::kParamSnareSnap;
using downspout::drumkit::kParamSnareTone;
using downspout::drumkit::kParamTom1Decay;
using downspout::drumkit::kParamTom1Metal;
using downspout::drumkit::kParamTom1Pitch;
using downspout::drumkit::kParamTom2Decay;
using downspout::drumkit::kParamTom2Metal;
using downspout::drumkit::kParamTom2Pitch;
using downspout::drumkit::normalizedKickPitchToHz;

namespace dk = downspout::drumkit;

// Eight controls per voice, drawn as two columns of four: the left column shapes the drum, the right one adds
// character and extra resonators.
constexpr std::size_t kMaxVoiceControls = 8;
constexpr std::size_t kVoiceControlRows = 4;
constexpr std::size_t kMasterControlCount = 4;

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    [[nodiscard]] bool contains(const float px, const float py) const noexcept
    {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

struct Color {
    int r;
    int g;
    int b;
};

struct ControlDef {
    std::uint32_t parameter;
    const char* label;
};

struct VoiceControls {
    InstrumentId instrument;
    std::array<ControlDef, kMaxVoiceControls> controls;
    std::size_t count;
};

constexpr std::array<Color, kInstrumentCount> kInstrumentColors = {{
    {224, 137, 77},
    {226, 171, 79},
    {215, 96, 93},
    {126, 154, 220},
    {94, 187, 166},
    {140, 176, 91},
    {88, 166, 202},
    {164, 136, 219},
    {206, 111, 151},
    {203, 166, 89},
    {131, 183, 116},
}};

// One colour for every lit solo, so a forgotten one stands out.
constexpr Color kSoloColor {250, 222, 60};

constexpr std::array<VoiceControls, kInstrumentCount> kVoiceControls = {{
    {InstrumentId::Kick, {{{dk::kParamKickPitch, "Pitch"}, {dk::kParamKickDecay, "Decay"}, {dk::kParamKickDrive, "Drive"}, {dk::kParamKickPunch, "Punch"}, {dk::kParamKickTransient, "Transient"}, {dk::kParamKickFold, "Fold"}, {dk::kParamKickShell, "Shell"}, {dk::kParamKickTunnel, "Tunnel"}}}, 8},
    {InstrumentId::Clap, {{{dk::kParamClapDensity, "Density"}, {dk::kParamClapTone, "Tone"}, {dk::kParamClapDecay, "Decay"}, {dk::kParamClapScatter, "Scatter"}, {dk::kParamClapMetal, "Metal"}, {dk::kParamClapRoom, "Room"}, {dk::kParamClapRing, "Ring"}, {dk::kParamClapFold, "Fold"}}}, 8},
    {InstrumentId::Snare, {{{dk::kParamSnareTone, "Tone"}, {dk::kParamSnareSnap, "Snap"}, {dk::kParamSnareDecay, "Decay"}, {dk::kParamSnareRattle, "Rattle"}, {dk::kParamSnareMetal, "Metal"}, {dk::kParamSnareRing, "Ring"}, {dk::kParamSnareTube, "Tube"}, {dk::kParamSnareFold, "Fold"}}}, 8},
    {InstrumentId::Crash, {{{dk::kParamCrashBrightness, "Bright"}, {dk::kParamCrashDecay, "Decay"}, {dk::kParamCrashSwell, "Swell"}, {dk::kParamCrashWobble, "Wobble"}, {dk::kParamCrashMetal, "Metal"}, {dk::kParamCrashBell, "Bell"}, {dk::kParamCrashSizzle, "Sizzle"}, {dk::kParamCrashFold, "Fold"}}}, 8},
    {InstrumentId::ClosedHH, {{{dk::kParamClosedHHBrightness, "Bright"}, {dk::kParamClosedHHDecay, "Decay"}, {dk::kParamClosedHHPitch, "Pitch"}, {dk::kParamClosedHHSpread, "Spread"}, {dk::kParamClosedHHMetal, "Metal"}, {dk::kParamClosedHHBell, "Bell"}, {dk::kParamClosedHHFold, "Fold"}, {dk::kParamClosedHHGrit, "Grit"}}}, 8},
    {InstrumentId::Tom1, {{{dk::kParamTom1Pitch, "Pitch"}, {dk::kParamTom1Decay, "Decay"}, {dk::kParamTom1Sweep, "Sweep"}, {dk::kParamTom1Buzz, "Buzz"}, {dk::kParamTom1Metal, "Metal"}, {dk::kParamTom1Head, "Head"}, {dk::kParamTom1Tube, "Tube"}, {dk::kParamTom1Fold, "Fold"}}}, 8},
    {InstrumentId::OpenHH, {{{dk::kParamOpenHHBrightness, "Bright"}, {dk::kParamOpenHHDecay, "Decay"}, {dk::kParamOpenHHPitch, "Pitch"}, {dk::kParamOpenHHSpread, "Spread"}, {dk::kParamOpenHHMetal, "Metal"}, {dk::kParamOpenHHBell, "Bell"}, {dk::kParamOpenHHFold, "Fold"}, {dk::kParamOpenHHGrit, "Grit"}}}, 8},
    {InstrumentId::Tom2, {{{dk::kParamTom2Pitch, "Pitch"}, {dk::kParamTom2Decay, "Decay"}, {dk::kParamTom2Sweep, "Sweep"}, {dk::kParamTom2Buzz, "Buzz"}, {dk::kParamTom2Metal, "Metal"}, {dk::kParamTom2Head, "Head"}, {dk::kParamTom2Tube, "Tube"}, {dk::kParamTom2Fold, "Fold"}}}, 8},
    {InstrumentId::Bash, {{{dk::kParamBashSize, "Size"}, {dk::kParamBashSpread, "Spread"}, {dk::kParamBashDecay, "Decay"}, {dk::kParamBashDrive, "Drive"}, {dk::kParamBashNoise, "Noise"}, {dk::kParamBashEdge, "Edge"}, {dk::kParamBashGong, "Gong"}, {dk::kParamBashScream, "Scream"}}}, 8},
    {InstrumentId::Cowbell, {{{dk::kParamCowbellTone, "Tone"}, {dk::kParamCowbellDecay, "Decay"}, {dk::kParamCowbellDetune, "Detune"}, {dk::kParamCowbellBend, "Bend"}, {dk::kParamCowbellMetal, "Metal"}, {dk::kParamCowbellBell, "Bell"}, {dk::kParamCowbellRing, "Ring"}, {dk::kParamCowbellFold, "Fold"}}}, 8},
    {InstrumentId::Clave, {{{dk::kParamClaveTone, "Tone"}, {dk::kParamClaveDecay, "Decay"}, {dk::kParamClaveBend, "Bend"}, {dk::kParamClaveRatchet, "Ratchet"}, {dk::kParamClaveMetal, "Metal"}, {dk::kParamClaveWood, "Wood"}, {dk::kParamClaveTube, "Tube"}, {dk::kParamClaveGrit, "Grit"}}}, 8},
}};

static_assert([] {
    for (std::size_t i = 0; i < kVoiceControls.size(); ++i)
        if (static_cast<std::size_t>(kVoiceControls[i].instrument) != i || kVoiceControls[i].count != kMaxVoiceControls)
            return false;
    return true;
}(), "kVoiceControls must list every instrument in InstrumentId order with eight controls");

constexpr std::array<ControlDef, kMasterControlCount> kMasterControls = {{
    {kParamBitCrush, "Crush"},
    {kParamMasterDrive, "Drive"},
    {kParamMasterReverb, "Reverb"},
    {kParamMasterGain, "Gain"},
}};

[[nodiscard]] float clampf(const float value, const float minimum, const float maximum)
{
    return std::max(minimum, std::min(value, maximum));
}

[[nodiscard]] float normalizedValue(const std::uint32_t parameter, const float value)
{
    const auto& spec = kParameterSpecs[parameter];
    if (spec.maximum <= spec.minimum)
        return 0.0f;
    return clampf((value - spec.minimum) / (spec.maximum - spec.minimum), 0.0f, 1.0f);
}

[[nodiscard]] std::string formatValue(const std::uint32_t parameter, const float value)
{
    char buffer[32];
    const auto& spec = kParameterSpecs[parameter];
    if (spec.boolean)
        std::snprintf(buffer, sizeof(buffer), "%s", value >= 0.5f ? "on" : "off");
    else if (parameter == kParamKickPitch)
        std::snprintf(buffer, sizeof(buffer), "%.0f Hz", normalizedKickPitchToHz(value));
    else if (parameter == dk::kParamSnareDecay)
        std::snprintf(buffer, sizeof(buffer), "%.0f ms", dk::snareDecaySeconds(value) * 1000.0f);
    else if (parameter == dk::kParamClapDecay)
        std::snprintf(buffer, sizeof(buffer), "%.0f ms", dk::clapDecaySeconds(value) * 1000.0f);
    else if (parameter == dk::kParamCrashSwell)
        std::snprintf(buffer, sizeof(buffer), "%.0f ms", dk::crashSwellSeconds(value) * 1000.0f);
    else if (parameter == dk::kParamClosedHHPitch || parameter == dk::kParamOpenHHPitch)
        std::snprintf(buffer, sizeof(buffer), "%+.0f st", 12.0f * std::log2(dk::hatPitchRatio(value)));
    else if (parameter == dk::kParamTom1Sweep || parameter == dk::kParamTom2Sweep)
        std::snprintf(buffer, sizeof(buffer), "x%.1f", dk::tomSweepScale(value));
    else if (parameter == dk::kParamCowbellDetune)
        std::snprintf(buffer, sizeof(buffer), "1:%.2f", dk::cowbellRatio(value));
    else if (spec.maximum <= 1.0f)
        std::snprintf(buffer, sizeof(buffer), "%d%%", static_cast<int>(std::lround(value * 100.0f)));
    else
        std::snprintf(buffer, sizeof(buffer), "%.2f", value);
    return buffer;
}

} // namespace

class DrumkitUI : public UI
{
public:
    DrumkitUI()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT)
    {
        for (std::uint32_t i = 0; i < kParameterCount; ++i)
            values_[i] = kParameterSpecs[i].defaultValue;

       #ifdef DGL_NO_SHARED_RESOURCES
        createFontFromFile("sans", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
       #else
        loadSharedResources();
       #endif
    }

protected:
    void parameterChanged(const uint32_t index, const float value) override
    {
        if (index < values_.size())
        {
            values_[index] = value;
            repaint();
        }
    }

    void onNanoDisplay() override
    {
        const float width = static_cast<float>(getWidth());
        const float height = static_cast<float>(getHeight());
        const float pad = 22.0f;

        drawBackground(width, height);
        drawHeader(pad, pad, width - pad * 2.0f, 72.0f);
        drawInstrumentStrips(pad, 112.0f, width - pad * 2.0f, 308.0f);
        drawVoiceEditor(pad, 454.0f, width * 0.62f - pad * 1.5f, height - 476.0f);
        drawMasterPanel(width * 0.62f + pad * 0.5f, 454.0f, width * 0.38f - pad * 1.5f, height - 476.0f);
    }

    bool onMouse(const MouseEvent& ev) override
    {
        if (ev.button != 1)
            return false;

        const float x = static_cast<float>(ev.pos.getX());
        const float y = static_cast<float>(ev.pos.getY());

        if (!ev.press)
        {
            activeControlParam_ = -1;
            activeLevelStrip_ = -1;
            activePanStrip_ = -1;
            return false;
        }

        for (std::size_t i = 0; i < kInstrumentCount; ++i)
        {
            if (soloRects_[i].contains(x, y))
            {
                const std::uint32_t parameter = kInstrumentSpecs[i].soloParam;
                commitParameter(parameter, values_[parameter] >= 0.5f ? 0.0f : 1.0f);
                return true;
            }

            if (muteRects_[i].contains(x, y))
            {
                const std::uint32_t parameter = kInstrumentSpecs[i].muteParam;
                commitParameter(parameter, values_[parameter] >= 0.5f ? 0.0f : 1.0f);
                return true;
            }

            if (levelRects_[i].contains(x, y))
            {
                selectedInstrument_ = static_cast<int>(i);
                activeLevelStrip_ = selectedInstrument_;
                updateLevelFromPosition(selectedInstrument_, y);
                return true;
            }

            if (panRects_[i].contains(x, y))
            {
                selectedInstrument_ = static_cast<int>(i);
                activePanStrip_ = static_cast<int>(i);
                updatePanFromPosition(activePanStrip_, x);
                return true;
            }

            if (stripRects_[i].contains(x, y))
            {
                selectedInstrument_ = static_cast<int>(i);
                repaint();
                return true;
            }
        }

        for (const Rect& rect : controlRects_)
        {
            (void)rect;
        }

        for (std::size_t i = 0; i < selectedControlCount_; ++i)
        {
            if (controlRects_[i].contains(x, y))
            {
                activeControlParam_ = static_cast<int>(selectedControls().controls[i].parameter);
                updateControlFromPosition(activeControlParam_, x, controlRects_[i]);
                return true;
            }
        }

        for (std::size_t i = 0; i < masterRects_.size(); ++i)
        {
            if (masterRects_[i].contains(x, y))
            {
                activeControlParam_ = static_cast<int>(kMasterControls[i].parameter);
                updateControlFromPosition(activeControlParam_, x, masterRects_[i]);
                return true;
            }
        }

        return false;
    }

    bool onMotion(const MotionEvent& ev) override
    {
        if (activeLevelStrip_ >= 0)
        {
            updateLevelFromPosition(activeLevelStrip_, static_cast<float>(ev.pos.getY()));
            return true;
        }

        if (activePanStrip_ >= 0)
        {
            updatePanFromPosition(activePanStrip_, static_cast<float>(ev.pos.getX()));
            return true;
        }

        if (activeControlParam_ >= 0)
        {
            const std::uint32_t parameter = static_cast<std::uint32_t>(activeControlParam_);
            for (std::size_t i = 0; i < selectedControlCount_; ++i)
            {
                if (selectedControls().controls[i].parameter == parameter)
                {
                    updateControlFromPosition(activeControlParam_, static_cast<float>(ev.pos.getX()), controlRects_[i]);
                    return true;
                }
            }
            for (std::size_t i = 0; i < masterRects_.size(); ++i)
            {
                if (kMasterControls[i].parameter == parameter)
                {
                    updateControlFromPosition(activeControlParam_, static_cast<float>(ev.pos.getX()), masterRects_[i]);
                    return true;
                }
            }
        }

        return false;
    }

    bool onScroll(const ScrollEvent& ev) override
    {
        const float x = static_cast<float>(ev.pos.getX());
        const float y = static_cast<float>(ev.pos.getY());
        const float direction = ev.delta.getY() > 0.0f ? 1.0f : -1.0f;

        for (std::size_t i = 0; i < kInstrumentCount; ++i)
        {
            if (levelRects_[i].contains(x, y))
            {
                nudgeParameter(kInstrumentSpecs[i].levelParam, direction * 0.03f);
                return true;
            }

            if (panRects_[i].contains(x, y))
            {
                nudgeParameter(kInstrumentSpecs[i].panParam, direction * 0.02f);
                return true;
            }
        }

        for (std::size_t i = 0; i < selectedControlCount_; ++i)
        {
            if (controlRects_[i].contains(x, y))
            {
                nudgeParameter(selectedControls().controls[i].parameter, direction * 0.02f);
                return true;
            }
        }

        for (std::size_t i = 0; i < masterRects_.size(); ++i)
        {
            if (masterRects_[i].contains(x, y))
            {
                nudgeParameter(kMasterControls[i].parameter, direction * 0.02f);
                return true;
            }
        }

        return false;
    }

private:
    const laf::Theme& t_ { laf::defaultTheme() };
    void fc(const laf::Colour& c) { fillColor(c.r, c.g, c.b, c.a); }
    void sc(const laf::Colour& c) { strokeColor(c.r, c.g, c.b, c.a); }

    std::array<float, kParameterCount> values_ {};
    std::array<Rect, kInstrumentCount> stripRects_ {};
    std::array<Rect, kInstrumentCount> soloRects_ {};
    std::array<Rect, kInstrumentCount> muteRects_ {};
    std::array<Rect, kInstrumentCount> levelRects_ {};
    std::array<Rect, kInstrumentCount> panRects_ {};
    std::array<Rect, kMaxVoiceControls> controlRects_ {};
    std::array<Rect, kMasterControlCount> masterRects_ {};
    int selectedInstrument_ = 0;
    int activeLevelStrip_ = -1;
    int activePanStrip_ = -1;
    int activeControlParam_ = -1;
    std::size_t selectedControlCount_ = 0;

    [[nodiscard]] const VoiceControls& selectedControls() const
    {
        return kVoiceControls[static_cast<std::size_t>(std::max(0, std::min(selectedInstrument_, static_cast<int>(kInstrumentCount - 1))))];
    }

    void drawBackground(const float width, const float height)
    {
        beginPath();
        fc(t_.background);
        rect(0.0f, 0.0f, width, height);
        fill();
        closePath();

        beginPath();
        fc(t_.surface);
        rect(0.0f, 0.0f, width, 436.0f);
        fill();
        closePath();

        beginPath();
        fc(t_.border.withAlpha(26));
        rect(0.0f, 436.0f, width, height - 436.0f);
        fill();
        closePath();
    }

    void drawHeader(const float x, const float y, const float w, const float h)
    {
        beginPath();
        roundedRect(x, y, w, h, 7.0f);
        fc(t_.panel);
        fill();
        closePath();

        fontSize(31.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textPrimary);
        text(x + 22.0f, y + 15.0f, "DrumKit", nullptr);

        fontSize(13.0f);
        fc(t_.textDim);
        text(x + 194.0f, y + 24.0f, "MIDI notes 36, 39, 40, 41, 42, 45, 46, 50, 51, 52, 53", nullptr);

        drawLegend(x + w - 288.0f, y + 19.0f, 260.0f, 34.0f);
    }

    void drawLegend(const float x, const float y, const float w, const float h)
    {
        beginPath();
        roundedRect(x, y, w, h, 7.0f);
        fc(t_.surface);
        fill();
        closePath();

        fontSize(12.0f);
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fc(t_.textPrimary);
        text(x + w * 0.5f, y + h * 0.5f + 1.0f, "select strip | drag level | S solo, M mute", nullptr);
    }

    void drawInstrumentStrips(const float x, const float y, const float w, const float h)
    {
        const float gap = 8.0f;
        const float stripW = (w - gap * static_cast<float>(kInstrumentCount - 1)) / static_cast<float>(kInstrumentCount);

        for (std::size_t i = 0; i < kInstrumentCount; ++i)
        {
            const Rect strip {x + static_cast<float>(i) * (stripW + gap), y, stripW, h};
            stripRects_[i] = strip;
            drawStrip(i, strip);
        }
    }

    void drawStrip(const std::size_t index, const Rect& rect)
    {
        const bool selected = static_cast<int>(index) == selectedInstrument_;
        const bool muteOn = values_[kInstrumentSpecs[index].muteParam] >= 0.5f;
        const bool soloOn = values_[kInstrumentSpecs[index].soloParam] >= 0.5f;
        const bool anySolo = std::any_of(kInstrumentSpecs.begin(), kInstrumentSpecs.end(),
                                         [this](const auto& spec) { return values_[spec.soloParam] >= 0.5f; });
        const bool muted = muteOn || (anySolo && !soloOn);  // silent either way: the strip is dimmed
        const Color color = kInstrumentColors[index];

        beginPath();
        roundedRect(rect.x, rect.y, rect.w, rect.h, 7.0f);
        fillColor(selected ? 32 : 20, selected ? 38 : 24, selected ? 41 : 27, 255);
        fill();
        strokeColor(selected ? color.r : 54, selected ? color.g : 60, selected ? color.b : 62, selected ? 220 : 180);
        strokeWidth(selected ? 2.0f : 1.0f);
        stroke();
        closePath();

        beginPath();
        roundedRect(rect.x + 8.0f, rect.y + 8.0f, rect.w - 16.0f, 6.0f, 3.0f);
        fillColor(color.r, color.g, color.b, muted ? 80 : 230);
        fill();
        closePath();

        fontSize(11.0f);
        textAlign(ALIGN_CENTER | ALIGN_TOP);
        fillColor(221, 226, 224, muted ? 135 : 255);
        text(rect.x + rect.w * 0.5f, rect.y + 27.0f, kInstrumentSpecs[index].shortName, nullptr);

        char noteText[12];
        std::snprintf(noteText, sizeof(noteText), "%u", static_cast<unsigned>(kInstrumentSpecs[index].midiNote));
        fontSize(10.0f);
        fc(t_.textDim);
        text(rect.x + rect.w * 0.5f, rect.y + 48.0f, noteText, nullptr);

        const Rect meter {rect.x + rect.w * 0.5f - 8.0f, rect.y + 70.0f, 16.0f, 108.0f};
        levelRects_[index] = meter;
        drawLevelFader(index, meter, color, muted);

        const float panCx = rect.x + rect.w * 0.5f;
        const float panCy = rect.y + 199.0f;
        const float panR  = 14.0f;
        panRects_[index] = {panCx - panR, panCy - panR, panR * 2.0f, panR * 2.0f};
        drawPanKnob(index, panCx, panCy, panR, color, muted);

        const float ledCx = rect.x + rect.w * 0.5f;
        const float ledCy = rect.y + 225.0f;
        const bool lit = values_[kInstrumentSpecs[index].trigParam] >= 0.5f;
        drawNoteLED(ledCx, ledCy, 6.0f, color, lit, muted);

        const Rect mute {rect.x + 12.0f, rect.y + rect.h - 36.0f, rect.w - 24.0f, 24.0f};
        const Rect solo {mute.x, mute.y - 29.0f, mute.w, mute.h};
        soloRects_[index] = solo;
        muteRects_[index] = mute;
        drawToggleButton(solo, "S", kSoloColor, soloOn);
        drawToggleButton(mute, "M", color, muteOn);
    }

    void drawLevelFader(const std::size_t index, const Rect& rect, const Color& color, const bool muted)
    {
        const float norm = normalizedValue(kInstrumentSpecs[index].levelParam, values_[kInstrumentSpecs[index].levelParam]);

        beginPath();
        roundedRect(rect.x, rect.y, rect.w, rect.h, 6.0f);
        fc(t_.background);
        fill();
        closePath();

        const float fillH = rect.h * norm;
        beginPath();
        roundedRect(rect.x + 3.0f, rect.y + rect.h - fillH + 3.0f, rect.w - 6.0f, std::max(2.0f, fillH - 6.0f), 4.0f);
        fillColor(color.r, color.g, color.b, muted ? 70 : 230);
        fill();
        closePath();

        const float thumbY = rect.y + rect.h - rect.h * norm;
        beginPath();
        roundedRect(rect.x - 10.0f, thumbY - 4.0f, rect.w + 20.0f, 8.0f, 4.0f);
        fillColor(230, 235, 232, muted ? 90 : 230);
        fill();
        closePath();
    }

    void drawNoteLED(const float cx, const float cy, const float r, const Color& color, const bool lit, const bool muted)
    {
        if (lit && !muted) {
            beginPath();
            circle(cx, cy, r + 4.0f);
            fillColor(color.r, color.g, color.b, 50);
            fill();
        }

        beginPath();
        circle(cx, cy, r);
        if (lit && !muted)
            fillColor(color.r, color.g, color.b, 240);
        else
            fc(t_.panel);
        fill();

        if (lit && !muted) {
            beginPath();
            circle(cx - r * 0.28f, cy - r * 0.38f, r * 0.32f);
            fc(t_.textPrimary.withAlpha(90));
            fill();
        }
    }

    void drawToggleButton(const Rect& rect, const char* label, const Color& color, const bool on)
    {
        beginPath();
        roundedRect(rect.x, rect.y, rect.w, rect.h, 6.0f);
        fillColor(on ? color.r : 31, on ? color.g : 36, on ? color.b : 38, on ? 225 : 255);
        fill();
        if (!on) {  // the selected strip is the same shade as an unlit button
            strokeColor(74, 82, 85, 255);
            strokeWidth(1.0f);
            stroke();
        }
        closePath();

        fontSize(12.0f);
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fillColor(on ? 12 : 190, on ? 14 : 199, on ? 15 : 199, 255);
        text(rect.x + rect.w * 0.5f, rect.y + rect.h * 0.5f + 1.0f, label, nullptr);
    }

    void drawPanKnob(const std::size_t index, const float cx, const float cy, const float r, const Color& color, const bool muted)
    {
        constexpr float kPi       = 3.14159265359f;
        constexpr float kStartAng = 0.75f * kPi;
        constexpr float kSweep    = 1.5f  * kPi;
        constexpr float kCenterAng = kStartAng + 0.5f * kSweep;

        const std::uint32_t param = kInstrumentSpecs[index].panParam;
        const float norm = normalizedValue(param, values_[param]);
        const float endAng = kStartAng + norm * kSweep;

        beginPath();
        circle(cx, cy, r);
        fc(t_.panel);
        fill();

        beginPath();
        arc(cx, cy, r - 2.0f, kStartAng, kStartAng + kSweep, CW);
        sc(t_.controlTrack);
        strokeWidth(2.5f);
        stroke();

        const float valueSweep = std::abs(norm - 0.5f) * kSweep;
        if (valueSweep > 0.01f) {
            beginPath();
            if (norm < 0.5f)
                arc(cx, cy, r - 2.0f, endAng, kCenterAng, CW);
            else
                arc(cx, cy, r - 2.0f, kCenterAng, endAng, CW);
            strokeColor(color.r, color.g, color.b, muted ? 80 : 200);
            strokeWidth(2.5f);
            stroke();
        }

        const float ix = cx + (r - 4.0f) * std::cos(endAng);
        const float iy = cy + (r - 4.0f) * std::sin(endAng);
        beginPath();
        moveTo(cx, cy);
        lineTo(ix, iy);
        strokeColor(230, 235, 232, muted ? 80 : 220);
        strokeWidth(2.0f);
        stroke();
    }

    void drawVoiceEditor(const float x, const float y, const float w, const float h)
    {
        const auto& voice = selectedControls();
        selectedControlCount_ = voice.count;
        const std::size_t index = static_cast<std::size_t>(selectedInstrument_);
        const Color color = kInstrumentColors[index];

        drawPanel(x, y, w, h);

        fontSize(17.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textPrimary);
        text(x + 18.0f, y + 17.0f, kInstrumentSpecs[index].name, nullptr);

        char noteText[48];
        std::snprintf(noteText, sizeof(noteText), "note %u", static_cast<unsigned>(kInstrumentSpecs[index].midiNote));
        fontSize(12.0f);
        fillColor(color.r, color.g, color.b, 255);
        text(x + 18.0f, y + 42.0f, noteText, nullptr);

        // Two columns of four: controls 0-3 down the left, 4-7 down the right.
        const float startY = y + 82.0f;
        const float rowH = 42.0f;
        const float rowGap = 14.0f;
        const float colGap = 32.0f;
        const float colW = (w - 36.0f - colGap) * 0.5f;
        fontSize(12.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textDim);
        text(x + 18.0f + colW + colGap, y + 42.0f, "character + extra resonators", nullptr);
        for (std::size_t i = 0; i < voice.count; ++i)
        {
            const std::size_t column = i / kVoiceControlRows;
            const std::size_t row = i % kVoiceControlRows;
            const Rect rect {x + 18.0f + static_cast<float>(column) * (colW + colGap),
                             startY + static_cast<float>(row) * (rowH + rowGap), colW, rowH};
            controlRects_[i] = rect;
            drawHorizontalControl(voice.controls[i], rect, color);
        }
    }

    void drawMasterPanel(const float x, const float y, const float w, const float h)
    {
        drawPanel(x, y, w, h);

        fontSize(17.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textPrimary);
        text(x + 18.0f, y + 17.0f, "Master Bus", nullptr);

        fontSize(12.0f);
        fc(t_.textDim);
        text(x + 18.0f, y + 42.0f, "fixed pan stage, crush, drive, reverb, output", nullptr);

        const Color color {118, 180, 174};
        const float startY = y + 82.0f;
        const float rowH = 42.0f;
        const float rowGap = 13.0f;
        for (std::size_t i = 0; i < kMasterControls.size(); ++i)
        {
            const Rect rect {x + 18.0f, startY + static_cast<float>(i) * (rowH + rowGap), w - 36.0f, rowH};
            masterRects_[i] = rect;
            drawHorizontalControl(kMasterControls[i], rect, color);
        }
    }

    void drawPanel(const float x, const float y, const float w, const float h)
    {
        beginPath();
        roundedRect(x, y, w, h, 7.0f);
        fc(t_.panel);
        fill();
        sc(t_.border);
        strokeWidth(1.0f);
        stroke();
        closePath();
    }

    void drawHorizontalControl(const ControlDef& control, const Rect& rect, const Color& color)
    {
        const float value = values_[control.parameter];
        const float norm = normalizedValue(control.parameter, value);
        const std::string textValue = formatValue(control.parameter, value);

        fontSize(12.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textPrimary);
        text(rect.x, rect.y - 2.0f, control.label, nullptr);

        textAlign(ALIGN_RIGHT | ALIGN_TOP);
        fillColor(color.r, color.g, color.b, 255);
        text(rect.x + rect.w, rect.y - 2.0f, textValue.c_str(), nullptr);

        const float barY = rect.y + 20.0f;
        beginPath();
        roundedRect(rect.x, barY, rect.w, 12.0f, 6.0f);
        fc(t_.controlTrack);
        fill();
        closePath();

        beginPath();
        roundedRect(rect.x, barY, std::max(8.0f, rect.w * norm), 12.0f, 6.0f);
        fillColor(color.r, color.g, color.b, 220);
        fill();
        closePath();

        beginPath();
        roundedRect(rect.x + rect.w * norm - 5.0f, barY - 4.0f, 10.0f, 20.0f, 5.0f);
        fc(t_.textPrimary);
        fill();
        closePath();
    }

    void updateLevelFromPosition(const int stripIndex, const float y)
    {
        if (stripIndex < 0 || stripIndex >= static_cast<int>(kInstrumentCount))
            return;

        const Rect& rect = levelRects_[static_cast<std::size_t>(stripIndex)];
        const float norm = clampf(1.0f - ((y - rect.y) / rect.h), 0.0f, 1.0f);
        const std::uint32_t parameter = kInstrumentSpecs[static_cast<std::size_t>(stripIndex)].levelParam;
        const auto& spec = kParameterSpecs[parameter];
        commitParameter(parameter, spec.minimum + norm * (spec.maximum - spec.minimum));
    }

    void updatePanFromPosition(const int stripIndex, const float x)
    {
        if (stripIndex < 0 || stripIndex >= static_cast<int>(kInstrumentCount))
            return;

        const Rect& strip = stripRects_[static_cast<std::size_t>(stripIndex)];
        const float norm = clampf((x - strip.x) / strip.w, 0.0f, 1.0f);
        const std::uint32_t parameter = kInstrumentSpecs[static_cast<std::size_t>(stripIndex)].panParam;
        const auto& spec = kParameterSpecs[parameter];
        commitParameter(parameter, spec.minimum + norm * (spec.maximum - spec.minimum));
    }

    void updateControlFromPosition(const int parameterIndex, const float x, const Rect& rect)
    {
        if (parameterIndex < 0 || parameterIndex >= static_cast<int>(kParameterCount))
            return;

        const std::uint32_t parameter = static_cast<std::uint32_t>(parameterIndex);
        const auto& spec = kParameterSpecs[parameter];
        const float norm = clampf((x - rect.x) / rect.w, 0.0f, 1.0f);
        commitParameter(parameter, spec.minimum + norm * (spec.maximum - spec.minimum));
    }

    void nudgeParameter(const std::uint32_t parameter, const float delta)
    {
        const auto& spec = kParameterSpecs[parameter];
        commitParameter(parameter, values_[parameter] + delta * (spec.maximum - spec.minimum));
    }

    void commitParameter(const std::uint32_t parameter, const float value)
    {
        if (parameter >= kParameterCount)
            return;

        const auto& spec = kParameterSpecs[parameter];
        const float clamped = spec.boolean ? (value >= 0.5f ? 1.0f : 0.0f) : clampf(value, spec.minimum, spec.maximum);
        editParameter(parameter, true);
        setParameterValue(parameter, clamped);
        editParameter(parameter, false);
        values_[parameter] = clamped;
        repaint();
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumkitUI)
};

UI* createUI()
{
    return new DrumkitUI();
}

END_NAMESPACE_DISTRHO
