#include "DistrhoUI.hpp"
#include "downspout/look_and_feel.hpp"
#include "downspout/request_counter.hpp"
#include "bassops_core_types.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

START_NAMESPACE_DISTRHO

namespace laf = downspout::laf;

namespace {

enum ParameterIndex : uint32_t {
    kParamDuckDepth = 0,
    kParamAttackMs,
    kParamReleaseMs,
    kParamCutoffHz,
    kParamSideShape,
    kParamWet,
    kParamInputLevel,
    kParamScLevel,
    kParamDuckGain,
    kParamOutputLevel,
    kParamMidiEnabled,
    kParamControlChannel,
    kParamRequireGate,
    kParamResetMidi,
    kParamStatusProducer,
    kParamStatusDuckMidi,
    kParamStatusWetMidi,
    kParamStatusDuckDepth,
    kParamStatusWet,
    kParamBassPhase,
    kParamDelayBeat,
    kParamDelayMs,
    kParamStatusDelayMs,
    kParameterCount
};

struct Rect {
    float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    [[nodiscard]] bool contains(float px, float py) const noexcept
    {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

struct SliderDef {
    uint32_t    index;
    const char* label;
    const char* unit;
    float       min, max;
    bool        logScale;
    float       logMin;  // log sliders: bottom of the log span; the slider foot below it reads 0 if min is 0
};

constexpr std::array<SliderDef, 6> kSliders = {{
    {kParamDuckDepth, "Duck\nDepth",  "%",   0.0f,    100.0f, false, 0.0f},
    {kParamAttackMs,  "Attack",       "ms",  0.0f,    500.0f, true,  1.0f},
    {kParamReleaseMs, "Release",      "ms",  0.0f,   2000.0f, true,  10.0f},
    {kParamCutoffHz,  "M/S\nCutoff",  "Hz",  50.0f,  5000.0f, true,  50.0f},
    {kParamSideShape, "Side\nShape",  "%",   0.0f,    100.0f, false, 0.0f},
    {kParamWet,       "Wet",          "%",   0.0f,    100.0f, false, 0.0f},
}};

// The two horizontal sliders under the vertical ones: delay of the main inputs, so a bass note lands
// just after the kick that ducks it. Beats is stepped and tempo-locked; ms is free.
struct HSliderDef {
    uint32_t    index;
    const char* label;
    const char* sub;
    float       max;
    bool        stepped;
};

constexpr std::array<HSliderDef, 2> kHSliders = {{
    {kParamDelayBeat, "Delay",  "beat", static_cast<float>(downspout::bassops::kBeatSteps - 1), true},
    {kParamDelayMs,   "Delay",  "ms",   downspout::bassops::kMaxDelayMs,                       false},
}};

struct MeterDef {
    uint32_t    index;
    const char* label;
    bool        isDb;
    bool        isInverted;
    uint8_t     r, g, b;
};

constexpr std::array<MeterDef, 4> kMeters = {{
    {kParamInputLevel,  "In",   true,  false, 100, 160, 220},
    {kParamScLevel,     "Side", false, false, 210, 140,  50},
    {kParamDuckGain,    "Cut",  false, true,  200,  70,  60},
    {kParamOutputLevel, "Out",  true,  false,  80, 190, 120},
}};

[[nodiscard]] float clampf(float v, float lo, float hi) noexcept
{
    return v < lo ? lo : (v > hi ? hi : v);
}

// Log sliders whose min is 0 (attack, release) keep the bottom kZeroFoot of travel as a
// dead zone that means exactly 0; the log span runs above it.
constexpr float kZeroFoot = 0.06f;

[[nodiscard]] float toNorm(const SliderDef& def, float value) noexcept
{
    if (def.logScale) {
        const float foot = def.min <= 0.0f ? kZeroFoot : 0.0f;
        if (value <= 0.0f) return 0.0f;
        const float lMin = std::log(def.logMin), lMax = std::log(def.max);
        const float t = clampf((std::log(std::max(value, def.logMin)) - lMin) / (lMax - lMin), 0.0f, 1.0f);
        return foot + (1.0f - foot) * t;
    }
    return clampf((value - def.min) / (def.max - def.min), 0.0f, 1.0f);
}

[[nodiscard]] float fromNorm(const SliderDef& def, float t) noexcept
{
    t = clampf(t, 0.0f, 1.0f);
    if (def.logScale) {
        const float foot = def.min <= 0.0f ? kZeroFoot : 0.0f;
        if (t < foot) return 0.0f;
        const float lMin = std::log(def.logMin), lMax = std::log(def.max);
        return std::exp(lMin + (t - foot) / (1.0f - foot) * (lMax - lMin));
    }
    return def.min + t * (def.max - def.min);
}

[[nodiscard]] std::string fmtSlider(const SliderDef& def, float v)
{
    char buf[32];
    if (def.index == kParamDuckDepth)
        std::snprintf(buf, sizeof(buf), "%.0f%%", v);
    else if (def.index == kParamCutoffHz)
        v >= 1000.0f
            ? std::snprintf(buf, sizeof(buf), "%.1fk", v / 1000.0f)
            : std::snprintf(buf, sizeof(buf), "%.0f", v);
    else
        std::snprintf(buf, sizeof(buf), "%.0f", v);
    return buf;
}

[[nodiscard]] float meterFill(const MeterDef& def, float value) noexcept
{
    if (def.isInverted) return clampf(1.0f - value, 0.0f, 1.0f);
    if (def.isDb) {
        if (value < 1e-6f) return 0.0f;
        return clampf((20.0f * std::log10(value) + 60.0f) / 60.0f, 0.0f, 1.0f);
    }
    return clampf(value, 0.0f, 1.0f);
}

[[nodiscard]] std::string fmtMeter(const MeterDef& def, float value)
{
    char buf[16];
    if (def.isInverted) {
        const float g = clampf(value, 0.0001f, 1.0f);
        std::snprintf(buf, sizeof(buf), "%.0fdB", -20.0f * std::log10(g));
    } else if (def.isDb) {
        if (value < 1e-6f) std::snprintf(buf, sizeof(buf), "-inf");
        else               std::snprintf(buf, sizeof(buf), "%.0f", 20.0f * std::log10(value));
    } else {
        std::snprintf(buf, sizeof(buf), "%.0f%%", value * 100.0f);
    }
    return buf;
}

} // namespace

class BassopsUI : public UI
{
public:
    BassopsUI() : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT)
    {
        values_[kParamDuckDepth]      = 80.0f;
        values_[kParamAttackMs]       = 10.0f;
        values_[kParamReleaseMs]      = 100.0f;
        values_[kParamCutoffHz]       = 200.0f;
        values_[kParamSideShape]      = 0.0f;
        values_[kParamWet]            = 100.0f;
        values_[kParamInputLevel]     = 0.0f;
        values_[kParamScLevel]        = 0.0f;
        values_[kParamDuckGain]       = 1.0f;
        values_[kParamOutputLevel]    = 0.0f;
        values_[kParamMidiEnabled]    = 0.0f;
        values_[kParamControlChannel] = 0.0f;
        values_[kParamRequireGate]    = 0.0f;
        values_[kParamResetMidi]      = 0.0f;
        values_[kParamStatusProducer] = 0.0f;
        values_[kParamStatusDuckMidi] = 0.0f;
        values_[kParamStatusWetMidi]  = 0.0f;
        values_[kParamStatusDuckDepth]= 80.0f;
        values_[kParamStatusWet]      = 100.0f;
        values_[kParamBassPhase]      = 0.0f;
        values_[kParamDelayBeat]      = 0.0f;
        values_[kParamDelayMs]        = 0.0f;
        values_[kParamStatusDelayMs]  = 0.0f;

       #ifdef DGL_NO_SHARED_RESOURCES
        createFontFromFile("sans", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
       #else
        loadSharedResources();
       #endif
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        if (index < kParameterCount) { values_[index] = value; repaint(); }
    }

    void onNanoDisplay() override
    {
        const float W = static_cast<float>(getWidth());
        const float H = static_cast<float>(getHeight());
        constexpr float pad    = 18.0f;
        constexpr float busH   = 72.0f;
        constexpr float busGap = 8.0f;

        drawBackground(W, H);
        drawHeader(pad, pad, W - pad * 2.0f, 64.0f);

        const float cy = pad + 80.0f;
        const float ch = H - cy - pad - busH - busGap;
        const float splitX = W * 0.54f;

        drawSliderPanel(pad, cy, splitX - pad * 1.5f, ch);
        drawMeterPanel(splitX + pad * 0.5f, cy, W - splitX - pad * 1.5f, ch);

        const float busY = cy + ch + busGap;
        drawBusPanel(pad, busY, W - pad * 2.0f, busH);
    }

    bool onMouse(const MouseEvent& ev) override
    {
        if (ev.button != 1) return false;
        const float x = static_cast<float>(ev.pos.getX());
        const float y = static_cast<float>(ev.pos.getY());
        if (!ev.press) { dragging_ = -1; draggingH_ = -1; return false; }

        for (int i = 0; i < static_cast<int>(hSliderRects_.size()); ++i) {
            if (hSliderRects_[i].contains(x, y)) {
                draggingH_ = i;
                updateFromX(i, x);
                return true;
            }
        }

        for (int i = 0; i < static_cast<int>(sliderRects_.size()); ++i) {
            if (sliderRects_[i].contains(x, y)) {
                dragging_ = i;
                updateFromY(i, y);
                return true;
            }
        }

        if (bassPhaseRect_.contains(x, y)) { cycleBassPhase(); return true; }
        if (busMidiToggleRect_.contains(x, y)) { commitBusToggle(kParamMidiEnabled);  return true; }
        if (busGateToggleRect_.contains(x, y)) { commitBusToggle(kParamRequireGate);  return true; }
        if (busResetRect_.contains(x, y))       { fireBusReset();                      return true; }
        return false;
    }

    bool onMotion(const MotionEvent& ev) override
    {
        if (dragging_ >= 0) { updateFromY(dragging_, static_cast<float>(ev.pos.getY())); return true; }
        if (draggingH_ >= 0) { updateFromX(draggingH_, static_cast<float>(ev.pos.getX())); return true; }
        return false;
    }

    bool onScroll(const ScrollEvent& ev) override
    {
        const float x = static_cast<float>(ev.pos.getX());
        const float y = static_cast<float>(ev.pos.getY());
        for (int i = 0; i < static_cast<int>(sliderRects_.size()); ++i) {
            if (sliderRects_[i].contains(x, y)) {
                nudge(i, ev.delta.getY() > 0.0f ? 1.0f : -1.0f);
                return true;
            }
        }
        for (int i = 0; i < static_cast<int>(hSliderRects_.size()); ++i) {
            if (hSliderRects_[i].contains(x, y)) {
                nudgeH(i, ev.delta.getY() > 0.0f ? 1.0f : -1.0f);
                return true;
            }
        }
        if (busChannelRect_.contains(x, y)) {
            nudgeBusChannel(ev.delta.getY() > 0.0f ? 1.0f : -1.0f);
            return true;
        }
        return false;
    }

private:
    const laf::Theme& t_ { laf::defaultTheme() };
    void fc(const laf::Colour& c) { fillColor(c.r, c.g, c.b, c.a); }
    void sc(const laf::Colour& c) { strokeColor(c.r, c.g, c.b, c.a); }

    std::array<float, kParameterCount> values_ {};
    std::array<Rect,  kSliders.size()> sliderRects_ {};
    std::array<Rect,  kHSliders.size()> hSliderRects_ {};   // the track of each delay slider, for hit tests
    int draggingH_ = -1;
    Rect busMidiToggleRect_ {};
    Rect busGateToggleRect_ {};
    Rect busResetRect_ {};
    Rect busChannelRect_ {};
    Rect bassPhaseRect_ {};
    int dragging_ = -1;

    // ── drawing helpers ────────────────────────────────────────────────────

    void drawBackground(float W, float H)
    {
        beginPath(); fc(t_.background); rect(0, 0, W, H); fill(); closePath();
        beginPath(); fc(t_.panel); rect(0, 0, W, H * 0.22f); fill(); closePath();
    }

    void drawHeader(float x, float y, float w, float h)
    {
        beginPath(); roundedRect(x, y, w, h, 16.0f); fc(t_.panel); fill(); closePath();

        fontSize(26.0f); textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fc(t_.textPrimary);
        text(x + 18.0f, y + h * 0.38f, "Bassops", nullptr);

        fontSize(11.0f); fc(t_.textDim);
        text(x + 20.0f, y + h * 0.76f,
             DOWNSPOUT_PLUGIN_VERSION_STRING "  |  Sidechain ducker + mid/side EQ  |  CC 34 duck · CC 35 wet · CC 19 gate", nullptr);
    }

    void drawSliderPanel(float x, float y, float w, float h)
    {
        beginPath(); roundedRect(x, y, w, h, 16.0f); fc(t_.panel); fill(); closePath();

        fontSize(12.0f); textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textPrimary);
        text(x + 16.0f, y + 14.0f, "Controls", nullptr);
        drawBassPhaseButton(x + w - 150.0f, y + 8.0f, 136.0f);

        // Total delay now in force (the beat part at the host tempo plus the ms part).
        if (values_[kParamStatusDelayMs] > 0.05f) {
            char total[40];
            std::snprintf(total, sizeof(total), "input delay %.1f ms", values_[kParamStatusDelayMs]);
            fontSize(10.0f); textAlign(ALIGN_RIGHT | ALIGN_TOP);
            fillColor(235, 170, 90, 255);
            text(x + w - 160.0f, y + 15.0f, total, nullptr);
        }

        const float innerX = x + 14.0f;
        const float innerW = w - 28.0f;
        constexpr float kRowH = 30.0f, kRowGap = 4.0f;
        const float rowsH  = 2.0f * kRowH + kRowGap;
        const float barH   = h - 138.0f;
        const float barY   = y + 42.0f;
        const float colW   = (innerW - 5.0f * 10.0f) / 6.0f;

        for (int i = 0; i < 6; ++i) {
            const float cx = innerX + i * (colW + 10.0f);
            sliderRects_[i] = {cx, barY, colW, barH};
            drawVSlider(kSliders[i], cx, barY, colW, barH,
                        values_[kSliders[i].index], dragging_ == i);
        }

        const float rowsY = y + h - 26.0f - rowsH;
        for (int i = 0; i < 2; ++i)
            drawHSlider(i, innerX, rowsY + static_cast<float>(i) * (kRowH + kRowGap), innerW, kRowH);
    }

    // One delay slider: label, track, value. The beat slider has a tick per step and shows what its
    // step comes to in ms at the host tempo (the status total less the ms slider).
    void drawHSlider(int i, float x, float y, float w, float h)
    {
        const HSliderDef& def = kHSliders[static_cast<std::size_t>(i)];
        const float labelW = 70.0f, valueW = 118.0f;
        const float trackX = x + labelW;
        const float trackW = w - labelW - valueW;
        const float trackH = 14.0f;
        const float trackY = y + (h - trackH) * 0.5f;
        hSliderRects_[static_cast<std::size_t>(i)] = {trackX - 6.0f, y, trackW + 12.0f, h};

        fontSize(11.0f); textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fc(t_.textDim);
        char label[24];
        std::snprintf(label, sizeof(label), "%s  %s", def.label, def.sub);
        text(x + 2.0f, y + h * 0.5f, label, nullptr);

        beginPath(); roundedRect(trackX, trackY, trackW, trackH, trackH * 0.5f);
        fc(t_.surface); fill(); closePath();

        const float value = values_[def.index];
        const float t = clampf(value / def.max, 0.0f, 1.0f);
        const float fillW = std::max(trackH, trackW * t);
        const bool active = draggingH_ == i;
        beginPath(); roundedRect(trackX, trackY, fillW, trackH, trackH * 0.5f);
        fillColor(active ? 220 : 175, active ? 128 : 98, 50, 255);
        fill(); closePath();

        if (def.stepped) {
            for (std::size_t s = 1; s < downspout::bassops::kBeatSteps; ++s) {
                const float tx = trackX + trackW * static_cast<float>(s) / def.max;
                beginPath(); sc(t_.textDim.withAlpha(90)); strokeWidth(1.0f);
                moveTo(tx, trackY + trackH + 2.0f); lineTo(tx, trackY + trackH + 5.0f);
                stroke(); closePath();
            }
        }

        char buf[48];
        if (def.stepped) {
            const auto step = static_cast<std::size_t>(clampf(std::round(value), 0.0f, def.max));
            const float beatMs = std::max(0.0f, values_[kParamStatusDelayMs] - values_[kParamDelayMs]);
            if (step == 0)
                std::snprintf(buf, sizeof(buf), "Off");
            else
                std::snprintf(buf, sizeof(buf), "%s  %.1f ms", downspout::bassops::kBeatNames[step], beatMs);
        } else {
            std::snprintf(buf, sizeof(buf), value <= 0.0f ? "Off" : "%.1f ms", value);
        }
        fontSize(11.0f); textAlign(ALIGN_RIGHT | ALIGN_MIDDLE);
        fc(t_.textPrimary);
        text(x + w - 2.0f, y + h * 0.5f, buf, nullptr);
    }

    // Click to cycle Off / Left / Right: which channel's bass leads the 90 degree shift.
    void drawBassPhaseButton(float x, float y, float w)
    {
        static constexpr const char* kNames[] = {"Off", "Left", "Right"};
        const int mode = static_cast<int>(clampf(std::round(values_[kParamBassPhase]), 0.0f, 2.0f));
        const float h = 22.0f;
        bassPhaseRect_ = {x, y, w, h};

        beginPath(); roundedRect(x, y, w, h, 4.0f);
        fc(mode ? t_.controlTrack : t_.panel); fill();
        sc(t_.buttonFace.withAlpha(180)); strokeWidth(1.0f); stroke();
        closePath();

        char label[32];
        std::snprintf(label, sizeof(label), "Bass 90\xC2\xB0: %s", kNames[mode]);
        fontSize(11.0f); textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        if (mode) fillColor(235, 170, 90, 255); else fc(t_.textDim);
        text(x + w * 0.5f, y + h * 0.5f, label, nullptr);
    }

    void drawVSlider(const SliderDef& def, float x, float y, float w, float h, float value, bool active)
    {
        const float trackW = 18.0f;
        const float trackX = x + (w - trackW) * 0.5f;

        fontSize(11.0f); textAlign(ALIGN_CENTER | ALIGN_TOP);
        fc(t_.textDim);
        std::string lbl(def.label);
        const auto nl = lbl.find('\n');
        if (nl != std::string::npos) {
            text(x + w * 0.5f, y,         lbl.substr(0, nl).c_str(), nullptr);
            text(x + w * 0.5f, y + 13.0f, lbl.substr(nl + 1).c_str(), nullptr);
        } else {
            text(x + w * 0.5f, y + 6.0f, lbl.c_str(), nullptr);
        }

        const float trackTop = y + 28.0f;
        const float trackH   = h - 54.0f;
        beginPath(); roundedRect(trackX, trackTop, trackW, trackH, trackW * 0.5f);
        fc(t_.surface); fill(); closePath();

        const float t     = toNorm(def, value);
        const float fillH = std::max(trackW, trackH * t);
        const float fillY = trackTop + trackH - fillH;
        beginPath(); roundedRect(trackX, fillY, trackW, fillH, trackW * 0.5f);
        fillColor(active ? 220 : 175, active ? 128 : 98, 50, 255);
        fill(); closePath();

        fontSize(9.0f); textAlign(ALIGN_CENTER | ALIGN_TOP);
        fc(t_.textDim.withAlpha(180));
        text(trackX + trackW * 0.5f, trackTop + 4.0f, def.unit, nullptr);

        fontSize(11.0f); textAlign(ALIGN_CENTER | ALIGN_TOP);
        fc(t_.textPrimary);
        text(x + w * 0.5f, trackTop + trackH + 6.0f, fmtSlider(def, value).c_str(), nullptr);
    }

    void drawMeterPanel(float x, float y, float w, float h)
    {
        beginPath(); roundedRect(x, y, w, h, 16.0f); fc(t_.panel); fill(); closePath();

        fontSize(12.0f); textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textPrimary);
        const bool ringMod = values_[kParamAttackMs] <= 0.0f && values_[kParamReleaseMs] <= 0.0f;
        text(x + 16.0f, y + 14.0f, ringMod ? "Ring mod (attack & release 0)" : "Ducker", nullptr);

        const float innerX = x + 14.0f;
        const float innerW = w - 28.0f;
        const float barH   = h - 100.0f;
        const float barY   = y + 42.0f;
        const float colW   = (innerW - 3.0f * 10.0f) / 4.0f;

        for (int i = 0; i < 4; ++i) {
            const float cx = innerX + i * (colW + 10.0f);
            drawVMeter(kMeters[i], cx, barY, colW, barH, values_[kMeters[i].index]);
        }

        drawDbScale(innerX, barY, barH);
    }

    void drawVMeter(const MeterDef& def, float x, float y, float w, float h, float value)
    {
        const float barW   = 20.0f;
        const float barX   = x + (w - barW) * 0.5f;
        const float barTop = y + 20.0f;
        const float barH   = h - 44.0f;

        fontSize(11.0f); textAlign(ALIGN_CENTER | ALIGN_TOP);
        fc(t_.textPrimary);
        text(x + w * 0.5f, y + 2.0f, def.label, nullptr);

        beginPath(); roundedRect(barX, barTop, barW, barH, barW * 0.5f);
        fc(t_.panel); fill(); closePath();

        const float fillFrac = meterFill(def, value);
        if (fillFrac > 0.0f) {
            const float fillH = std::max(barW, barH * fillFrac);
            const float fillY = def.isInverted ? barTop : barTop + barH - fillH;
            const float brt = 0.45f + 0.55f * fillFrac;
            beginPath(); roundedRect(barX, fillY, barW, fillH, barW * 0.5f);
            fillColor(static_cast<uint8_t>(def.r * brt),
                      static_cast<uint8_t>(def.g * brt),
                      static_cast<uint8_t>(def.b * brt), 255);
            fill(); closePath();
        }

        if (!def.isInverted) {
            const float tickY = barTop;
            beginPath(); sc(t_.textDim.withAlpha(60)); strokeWidth(1.0f);
            moveTo(barX - 2.0f, tickY); lineTo(barX + barW + 2.0f, tickY);
            stroke(); closePath();
        }

        fontSize(10.0f); textAlign(ALIGN_CENTER | ALIGN_TOP);
        fillColor(static_cast<uint8_t>(def.r * 0.9f),
                  static_cast<uint8_t>(def.g * 0.9f),
                  static_cast<uint8_t>(def.b * 0.9f), 220);
        text(x + w * 0.5f, barTop + barH + 5.0f, fmtMeter(def, value).c_str(), nullptr);
    }

    void drawDbScale(float x, float y, float h)
    {
        const float barTop = y + 20.0f;
        const float barH   = h - 44.0f;

        struct Tick { float dB; };
        constexpr Tick ticks[] = {{0.0f},{-6.0f},{-12.0f},{-24.0f},{-48.0f}};

        fontSize(8.0f); textAlign(ALIGN_RIGHT | ALIGN_MIDDLE);
        fc(t_.buttonFace.withAlpha(200));

        for (const Tick& t : ticks) {
            const float frac = (t.dB + 60.0f) / 60.0f;
            const float ty   = barTop + barH * (1.0f - frac);
            beginPath(); sc(t_.border.withAlpha(160)); strokeWidth(1.0f);
            moveTo(x, ty); lineTo(x + 6.0f, ty); stroke(); closePath();
            char buf[8]; std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(t.dB));
            text(x - 1.0f, ty, buf, nullptr);
        }
    }

    void drawBusPanel(float bx, float by, float bw, float bh)
    {
        beginPath(); roundedRect(bx, by, bw, bh, 12.0f);
        fc(t_.panel); fill(); closePath();

        fontSize(10.0f); textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.border.withAlpha(220));
        text(bx + 14.0f, by + 8.0f,
             "PRODUCER CONTROL BUS  ·  CC 19 lifecycle  ·  CC 34 duck depth  ·  CC 35 wet", nullptr);

        // Controls row
        const float ry = by + 28.0f;

        drawBusToggle(bx + 14.0f,  ry, 130.0f, "Accept MIDI",   values_[kParamMidiEnabled]  >= 0.5f, busMidiToggleRect_);
        drawBusChannel(bx + 152.0f, ry, 104.0f, busChannelRect_);
        drawBusToggle(bx + 264.0f, ry, 130.0f, "Require Gate",  values_[kParamRequireGate]  >= 0.5f, busGateToggleRect_);
        drawBusButton(bx + 402.0f, ry, 110.0f, "Release MIDI",  busResetRect_);

        // Lamps
        const float lx = bx + 524.0f;
        drawBusLamp(lx,         ry, "BUS",  values_[kParamStatusProducer] >= 0.5f,  80, 200,  80);
        drawBusLamp(lx + 62.0f, ry, "DUCK", values_[kParamStatusDuckMidi] >= 0.5f, 100, 160, 220);
        drawBusLamp(lx + 124.0f, ry, "WET", values_[kParamStatusWetMidi]  >= 0.5f,  80, 190, 120);

        // Live readout
        char liveText[48];
        std::snprintf(liveText, sizeof(liveText), "duck %.0f%%  wet %.0f%%",
                      values_[kParamStatusDuckDepth], values_[kParamStatusWet]);
        fontSize(10.0f); textAlign(ALIGN_RIGHT | ALIGN_TOP);
        fc(t_.textDim.withAlpha(200));
        text(bx + bw - 14.0f, by + 8.0f, liveText, nullptr);
    }

    void drawBusToggle(float x, float y, float w, const char* label, bool on, Rect& rect)
    {
        const float boxSz = 16.0f;
        const float boxY  = y + 2.0f;

        beginPath(); roundedRect(x, boxY, boxSz, boxSz, 3.0f);
        fc(t_.panel); fill();
        sc(t_.border.withAlpha(200)); strokeWidth(1.0f); stroke();
        closePath();

        if (on) {
            beginPath(); strokeColor(60, 200, 100, 255); strokeWidth(2.0f);
            moveTo(x + 3.0f,       boxY + boxSz * 0.5f);
            lineTo(x + boxSz * 0.4f, boxY + boxSz - 3.5f);
            lineTo(x + boxSz - 3.0f, boxY + 3.5f);
            stroke(); closePath();
        }

        fontSize(11.0f); textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fillColor(on ? 200 : 160, on ? 220 : 185, on ? 200 : 200, 255);
        text(x + boxSz + 5.0f, boxY + boxSz * 0.5f, label, nullptr);

        rect = {x, boxY - 3.0f, w, boxSz + 6.0f};
    }

    void drawBusChannel(float x, float y, float w, Rect& rect)
    {
        const int ch = static_cast<int>(std::lround(values_[kParamControlChannel]));
        char label[24];
        if (ch == 0)
            std::snprintf(label, sizeof(label), "Ch: Omni");
        else
            std::snprintf(label, sizeof(label), "Ch: %d", ch);

        const float boxH = 22.0f;
        rect = {x, y, w, boxH + 14.0f};

        beginPath(); roundedRect(x, y, w, boxH, 4.0f);
        fc(t_.panel); fill();
        sc(t_.border.withAlpha(200)); strokeWidth(1.0f); stroke();
        closePath();

        fontSize(11.0f); textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fc(t_.textPrimary);
        text(x + w * 0.5f, y + boxH * 0.5f, label, nullptr);

        fontSize(8.5f); textAlign(ALIGN_CENTER | ALIGN_TOP);
        fc(t_.buttonFace.withAlpha(180));
        text(x + w * 0.5f, y + boxH + 2.0f, "scroll", nullptr);
    }

    void drawBusButton(float x, float y, float w, const char* label, Rect& rect)
    {
        const float h = 22.0f;
        rect = {x, y, w, h};

        beginPath(); roundedRect(x, y, w, h, 4.0f);
        fc(t_.controlTrack); fill();
        sc(t_.buttonFace.withAlpha(180)); strokeWidth(1.0f); stroke();
        closePath();

        fontSize(11.0f); textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fillColor(180, 205, 225, 255);
        text(x + w * 0.5f, y + h * 0.5f, label, nullptr);
    }

    void drawBusLamp(float x, float y, const char* label, bool on,
                     uint8_t r, uint8_t g, uint8_t b)
    {
        const float sz = 12.0f;
        const float cx = x + sz * 0.5f;
        const float cy = y + sz * 0.5f + 4.0f;

        beginPath(); circle(cx, cy, sz * 0.5f);
        if (on)
            fillColor(r, g, b, 255);
        else
            fc(t_.surface);
        fill(); closePath();

        if (on) {
            beginPath(); circle(cx, cy, sz * 0.8f);
            fillColor(r, g, b, 50); fill(); closePath();
        }

        fontSize(8.5f); textAlign(ALIGN_CENTER | ALIGN_TOP);
        fc(t_.border.withAlpha(200));
        text(cx, cy + sz * 0.5f + 2.0f, label, nullptr);
    }

    // ── interaction ───────────────────────────────────────────────────────

    void updateFromY(int idx, float mouseY)
    {
        const SliderDef& def  = kSliders[idx];
        const Rect&      rect = sliderRects_[idx];
        const float t = clampf(1.0f - (mouseY - rect.y) / rect.h, 0.0f, 1.0f);
        commit(def.index, fromNorm(def, t));
    }

    void updateFromX(int idx, float mouseX)
    {
        const HSliderDef& def  = kHSliders[static_cast<std::size_t>(idx)];
        const Rect&       rect = hSliderRects_[static_cast<std::size_t>(idx)];
        const float t = clampf((mouseX - (rect.x + 6.0f)) / (rect.w - 12.0f), 0.0f, 1.0f);
        commitDelay(def, def.stepped ? std::round(t * def.max) : t * def.max);
    }

    void nudgeH(int idx, float dir)
    {
        const HSliderDef& def = kHSliders[static_cast<std::size_t>(idx)];
        commitDelay(def, values_[def.index] + dir * (def.stepped ? 1.0f : 1.0f));
    }

    void commitDelay(const HSliderDef& def, float value)
    {
        value = clampf(value, 0.0f, def.max);
        if (def.stepped) value = std::round(value);
        if (value == values_[def.index]) return;
        editParameter(def.index, true);
        setParameterValue(def.index, value);
        editParameter(def.index, false);
        values_[def.index] = value;
        repaint();
    }

    void nudge(int idx, float dir)
    {
        const SliderDef& def = kSliders[idx];
        const float step = def.logScale ? (def.max - def.min) / 150.0f
                                        : (def.max - def.min) / 100.0f;
        commit(def.index, values_[def.index] + dir * step);
    }

    void commit(uint32_t index, float value)
    {
        for (const SliderDef& def : kSliders) {
            if (def.index == index) { value = clampf(value, def.min, def.max); break; }
        }
        editParameter(index, true);
        setParameterValue(index, value);
        editParameter(index, false);
        values_[index] = value;
        repaint();
    }

    void commitBusToggle(uint32_t index)
    {
        const float newVal = values_[index] >= 0.5f ? 0.0f : 1.0f;
        editParameter(index, true);
        setParameterValue(index, newVal);
        editParameter(index, false);
        values_[index] = newVal;
        repaint();
    }

    void cycleBassPhase()
    {
        const float newVal = std::fmod(std::round(values_[kParamBassPhase]) + 1.0f, 3.0f);
        editParameter(kParamBassPhase, true);
        setParameterValue(kParamBassPhase, newVal);
        editParameter(kParamBassPhase, false);
        values_[kParamBassPhase] = newVal;
        repaint();
    }

    void fireBusReset()
    {
        // Reset MIDI is a request counter in the plugin: each press sends the next count.
        const float next = downspout::RequestCounter::next(values_[kParamResetMidi]);
        editParameter(kParamResetMidi, true);
        setParameterValue(kParamResetMidi, next);
        editParameter(kParamResetMidi, false);
        values_[kParamResetMidi] = next;
    }

    void nudgeBusChannel(float dir)
    {
        const float newVal = clampf(values_[kParamControlChannel] + dir, 0.0f, 16.0f);
        editParameter(kParamControlChannel, true);
        setParameterValue(kParamControlChannel, newVal);
        editParameter(kParamControlChannel, false);
        values_[kParamControlChannel] = newVal;
        repaint();
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BassopsUI)
};

UI* createUI() { return new BassopsUI(); }

END_NAMESPACE_DISTRHO
