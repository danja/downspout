#include "DistrhoUI.hpp"
#include "downspout/look_and_feel.hpp"

#include "skream_core.hpp"
#include "skream_presets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>

START_NAMESPACE_DISTRHO

namespace laf = downspout::laf;

namespace {

// Must match SkreemPlugin.cpp exactly — indices are stable across saves.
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
    kParamMorph,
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

struct Rect {
    float x, y, w, h;
    [[nodiscard]] bool contains(float px, float py) const noexcept {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

struct SliderDef {
    uint32_t    index;
    const char* label;
    float       min, max;
    bool        integer;
    const char* stateKey;  // nullptr: an ordinary parameter
    float       x, y, w;   // the track
};

constexpr float kGrowlX = 16.0f, kGrowlW = 396.0f;
constexpr float kFilterX = 440.0f, kFilterW = 336.0f;
constexpr float kRowY = 98.0f, kRowH = 52.0f;      // filter column
constexpr float kVoiceY = 266.0f;                  // growl column, below the mouth and the drop-downs
constexpr Rect kMouth {kGrowlX, 150.0f, kGrowlW, 34.0f};

constexpr std::array<SliderDef, 13> kMainSliders = {{
    { kParamGrowl,      "Growl",         0.0f, 100.0f, false, "growl",   kGrowlX, kRowY, kGrowlW },
    { kParamThroat,     "Throat (FM, then rattle)",  0.0f, 100.0f, false, nullptr, kGrowlX, kVoiceY, kGrowlW },
    { kParamSmash,      "Smash (multiband squeeze)", 0.0f, 100.0f, false, nullptr, kGrowlX, kVoiceY + kRowH, kGrowlW },
    { kParamSize,       "Mouth size",  -12.0f,  12.0f, false, nullptr, kGrowlX, kVoiceY + 2.0f * kRowH, kGrowlW },
    { kParamSub,        "Clean sub",     0.0f, 100.0f, false, nullptr, kGrowlX, kVoiceY + 3.0f * kRowH, kGrowlW },
    { kParamInputGain,  "Input Gain",  -24.0f,  24.0f, false, "input_gain"  , kFilterX, kRowY + 0.0f * kRowH, kFilterW },
    { kParamCutoff,     "Cutoff",        0.0f, 100.0f, false, "cutoff"      , kFilterX, kRowY + 1.0f * kRowH, kFilterW },
    { kParamMorph,      "Morph LP-HP", -100.0f, 100.0f, false, "morph"      , kFilterX, kRowY + 2.0f * kRowH, kFilterW },
    { kParamScream,     "Scream",        0.0f, 100.0f, false, "scream"      , kFilterX, kRowY + 3.0f * kRowH, kFilterW },
    { kParamResonance,  "Resonance",     0.0f, 100.0f, false, "resonance"   , kFilterX, kRowY + 4.0f * kRowH, kFilterW },
    { kParamMix,        "Mix",           0.0f, 100.0f, false, "mix"         , kFilterX, kRowY + 5.0f * kRowH, kFilterW },
    { kParamOutputGain, "Output Gain", -24.0f,   0.0f, false, "output_gain" , kFilterX, kRowY + 6.0f * kRowH, kFilterW },
    { kParamTrack,      "Track",         0.0f, 100.0f, false, "track"       , kFilterX, kRowY + 7.0f * kRowH, kFilterW },
}};

enum class DropKind : std::uint8_t {
    Channel,   // 1-16
    CcNumber,  // off + 1-127 with common names
    Rate,
    Shape,
    Restart,
};

struct DropDef {
    uint32_t    index;
    const char* label;
    const char* stateKey;
    DropKind    kind;
    Rect        box;
};

constexpr float kCCX = 804.0f, kCCW = 260.0f;
constexpr float kThird = (kGrowlW - 16.0f) / 3.0f;

constexpr std::array<DropDef, 6> kCCDropDefs = {{
    { kParamCCCutoff,  "CC Cutoff",  "cc_cutoff",  DropKind::CcNumber, {kCCX,  96.0f, kCCW, 22.0f} },
    { kParamCCScream,  "CC Scream",  "cc_scream",  DropKind::CcNumber, {kCCX, 144.0f, kCCW, 22.0f} },
    { kParamCCChannel, "CC Channel", "cc_channel", DropKind::Channel,  {kCCX, 192.0f, kCCW, 22.0f} },
    { kParamRate,      "Talk speed", nullptr,  DropKind::Rate,    {kGrowlX, 212.0f, kThird, 22.0f} },
    { kParamShape,     "Movement",   nullptr,  DropKind::Shape,   {kGrowlX + kThird + 8.0f, 212.0f, kThird, 22.0f} },
    { kParamPerNote,   "Starts",     nullptr,  DropKind::Restart, {kGrowlX + 2.0f * (kThird + 8.0f), 212.0f, kThird, 22.0f} },
}};

struct Accent {
    int r;
    int g;
    int b;
};

// Section accents from the magneto palette: hot metal for the scream,
// cold steel for CC routing plumbing.
constexpr Accent kMainAccent {176, 88, 62};
constexpr Accent kCcAccent {92, 140, 156};
constexpr Accent kGrowlAccent {150, 62, 92};  // raw throat

constexpr int kCreamR = 250;
constexpr int kCreamG = 248;
constexpr int kCreamB = 242;

[[nodiscard]] float clampf(float v, float lo, float hi) noexcept
{
    return std::max(lo, std::min(v, hi));
}

[[nodiscard]] const char* ccCommonName(int cc) noexcept
{
    switch (cc) {
    case 1: return "Mod";
    case 2: return "Breath";
    case 7: return "Volume";
    case 10: return "Pan";
    case 11: return "Expr";
    case 64: return "Sustain";
    case 71: return "Reson";
    case 74: return "Bright";
    default: return nullptr;
    }
}

[[nodiscard]] std::string formatSliderValue(const SliderDef& def, float v)
{
    char buf[32];
    if (def.index == kParamInputGain || def.index == kParamOutputGain)
        std::snprintf(buf, sizeof(buf), "%+.1f dB", v);
    else if (def.index == kParamGrowl && v <= 0.0f)
        std::snprintf(buf, sizeof(buf), "off: scream filter only");
    else if (def.index == kParamSize)
        std::snprintf(buf, sizeof(buf), "%+.1f st%s", v, v < -2.0f ? "  monster" : (v > 2.0f ? "  gremlin" : ""));
    else if (def.index == kParamMorph && std::fabs(v) < 0.5f)
        std::snprintf(buf, sizeof(buf), "off");
    else if (def.index == kParamMorph)
        std::snprintf(buf, sizeof(buf), "%+.0f%%", v);
    else
        std::snprintf(buf, sizeof(buf), "%.1f%%", v);
    return buf;
}

[[nodiscard]] int dropItemCount(DropKind kind) noexcept
{
    switch (kind) {
    case DropKind::Channel:  return 16;
    case DropKind::CcNumber: return 128;
    case DropKind::Rate:     return downspout::skream::kGrowlRateCount;
    case DropKind::Shape:    return downspout::skream::kGrowlShapeCount;
    case DropKind::Restart:  return 2;
    }
    return 0;
}

void dropItemText(DropKind kind, int item, char* buf, std::size_t size)
{
    switch (kind) {
    case DropKind::Channel:
        std::snprintf(buf, size, "Ch %d", item + 1);
        break;
    case DropKind::CcNumber:
        if (item == 0) {
            std::snprintf(buf, size, "off");
        } else if (const char* common = ccCommonName(item)) {
            std::snprintf(buf, size, "%d %s", item, common);
        } else {
            std::snprintf(buf, size, "CC %d", item);
        }
        break;
    case DropKind::Rate:
        std::snprintf(buf, size, "%s", downspout::skream::kGrowlRateNames[static_cast<std::size_t>(item)]);
        break;
    case DropKind::Shape:
        std::snprintf(buf, size, "%s", downspout::skream::kGrowlShapeNames[static_cast<std::size_t>(item)]);
        break;
    case DropKind::Restart:
        std::snprintf(buf, size, "%s", item == 1 ? "Each note" : "Song beat");
        break;
    }
}

[[nodiscard]] int dropCurrentItem(DropKind kind, float value) noexcept
{
    switch (kind) {
    case DropKind::Channel:  return std::clamp(static_cast<int>(std::lround(value)) - 1, 0, 15);
    default: return std::clamp(static_cast<int>(std::lround(value)), 0, dropItemCount(kind) - 1);
    }
}

[[nodiscard]] float dropItemValue(DropKind kind, int item) noexcept
{
    switch (kind) {
    case DropKind::Channel:  return static_cast<float>(item + 1);
    default: return static_cast<float>(item);
    }
}

constexpr float kPad      = 16.0f;

constexpr float kItemH       = 20.0f;
constexpr int   kMaxRows     = 10;
constexpr int   kTwoColLimit = 20;

}  // namespace

class SkreemUI : public UI
{
public:
    SkreemUI()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT)
    {
        loadValues(downspout::skream::Parameters {});
        const downspout::skream::Parameters d;
        values_[kParamCCCutoff]  = d.ccCutoff;
        values_[kParamCCScream]  = d.ccScream;
        values_[kParamCCChannel] = d.ccChannel;

       #ifdef DGL_NO_SHARED_RESOURCES
        createFontFromFile("sans", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
       #else
        loadSharedResources();
       #endif
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        // The filter controls and Growl arrive via stateChanged; ignore host automation replay of those.
        if (index < kParamFrom || index >= kParameterCount) return;
        values_[index] = value;
        repaint();
    }

    void stateChanged(const char* key, const char* value) override
    {
        if (!value) return;
        const float f = static_cast<float>(std::atof(value));
        if      (std::strcmp(key, "input_gain")  == 0) {
            values_[kParamInputGain] = f;
            if (std::strstr(value, " v2") == nullptr) values_[kParamGrowl] = 0.0f;  // a project from before the growl stage
        }
        else if (std::strcmp(key, "cutoff")      == 0) { values_[kParamCutoff]     = f; }
        else if (std::strcmp(key, "scream")      == 0) { values_[kParamScream]     = f; }
        else if (std::strcmp(key, "resonance")   == 0) { values_[kParamResonance]  = f; }
        else if (std::strcmp(key, "mix")         == 0) { values_[kParamMix]        = f; }
        else if (std::strcmp(key, "output_gain") == 0) { values_[kParamOutputGain] = f; }
        else if (std::strcmp(key, "track")       == 0) { values_[kParamTrack]      = f; }
        else if (std::strcmp(key, "cc_cutoff")   == 0) { values_[kParamCCCutoff]   = f; }
        else if (std::strcmp(key, "cc_scream")   == 0) { values_[kParamCCScream]   = f; }
        else if (std::strcmp(key, "cc_channel")  == 0) { values_[kParamCCChannel]  = f; }
        else if (std::strcmp(key, "morph")       == 0) { values_[kParamMorph]      = f; }
        else if (std::strcmp(key, "growl")       == 0) { values_[kParamGrowl]      = f; }
        repaint();
    }

    void onNanoDisplay() override
    {
        const float W = static_cast<float>(getWidth());
        const float H = static_cast<float>(getHeight());

        drawBackground(W, H);
        drawHeader(W);
        drawDivider(H);
        drawMainColumn();
        drawMouth();
        drawDropDowns();
        drawFooterNote();
        if (presetOpen_ || ccOpen_ >= 0)
            drawPopup(W, H);
    }

    bool onMouse(const MouseEvent& ev) override
    {
        if (ev.button != 1) return false;
        const float mx = static_cast<float>(ev.pos.getX());
        const float my = static_cast<float>(ev.pos.getY());
        const float W  = static_cast<float>(getWidth());
        if (!ev.press) {
            dragSlider_ = -1;
            dragMouth_ = -1;
            return false;
        }

        if (themeRect_.contains(mx, my)) {
            darkTheme_ = !darkTheme_;
            closePopups();
            repaint();
            return true;
        }

        if (presetButtonRect(W).contains(mx, my)) {
            const bool was = presetOpen_;
            closePopups();
            presetOpen_ = !was;
            repaint();
            return true;
        }

        if (popupOpen()) {
            const Rect popup = popupRect(W, static_cast<float>(getHeight()));
            if (popup.contains(mx, my)) {
                if (presetOpen_) {
                    const int item = presetItemAt(mx, my, popup, W);
                    if (item >= 0)
                        loadPreset(item);
                } else {
                    const int item = ccItemAt(mx, my, popup);
                    if (item >= 0)
                        commitDrop(item);
                }
                closePopups();
                return true;
            }
            closePopups();
            if (dropHeaderAt(mx, my) < 0) {
                for (int s = 0; s < static_cast<int>(kMainSliders.size()); ++s) {
                    if (mainTrack(s).contains(mx, my))
                        return true;  // swallow: no drag on the closing click
                }
                repaint();
                return false;
            }
        }

        if (kMouth.contains(mx, my)) {
            startMouthDrag(mx);
            return true;
        }
        for (int s = 0; s < static_cast<int>(kMainSliders.size()); ++s) {
            if (mainTrack(s).contains(mx, my)) {
                dragSlider_ = s;
                updateSlider(s, mx);
                return true;
            }
        }
        if (dropHeaderAt(mx, my) >= 0) {
            openDrop(dropHeaderAt(mx, my));
            return true;
        }
        return false;
    }

    bool onMotion(const MotionEvent& ev) override
    {
        const float mx = static_cast<float>(ev.pos.getX());
        const float my = static_cast<float>(ev.pos.getY());
        if (dragMouth_ >= 0) { moveMouth(mx); return true; }
        if (dragSlider_ >= 0) { updateSlider(dragSlider_, mx); return true; }
        if (popupOpen()) {
            const Rect popup = popupRect(static_cast<float>(getWidth()),
                                         static_cast<float>(getHeight()));
            const int item = presetOpen_
                ? presetItemAt(mx, my, popup, static_cast<float>(getWidth()))
                : ccItemAt(mx, my, popup);
            if (item != popupHover_) { popupHover_ = item; repaint(); }
            return true;
        }
        return false;
    }

    bool onScroll(const ScrollEvent& ev) override
    {
        if (presetOpen_ || ccOpen_ < 0) return false;
        const float mx = static_cast<float>(ev.pos.getX());
        const float my = static_cast<float>(ev.pos.getY());
        const Rect popup = popupRect(static_cast<float>(getWidth()),
                                     static_cast<float>(getHeight()));
        if (!popup.contains(mx, my)) return false;
        if (dropScrollable()) {
            const int count = dropItemCount(openKind());
            dropScroll_ = std::clamp(dropScroll_ - static_cast<int>(std::round(ev.delta.getY() * 3.0)),
                                     0, count - kMaxRows);
            repaint();
            return true;
        }
        return false;
    }

private:
    [[nodiscard]] const laf::Theme& theme() const noexcept { return darkTheme_ ? laf::kDarkTheme : laf::kLightTheme; }
    bool darkTheme_ = false;  // magneto default: light test-equipment panel
    Rect themeRect_ {};

    void fc(const laf::Colour& c) { fillColor(c.r, c.g, c.b, c.a); }
    void sc(const laf::Colour& c) { strokeColor(c.r, c.g, c.b, c.a); }

    std::array<float, kParameterCount> values_{};
    int  currentPreset_ = 0;
    bool presetOpen_ = false;
    int  ccOpen_ = -1;  // index into kCCDropDefs, or -1
    int  dropScroll_ = 0;
    int  popupHover_ = -1;
    int  dragSlider_ = -1;
    int  dragMouth_ = -1;  // kParamFrom or kParamTo

    [[nodiscard]] bool popupOpen() const noexcept { return presetOpen_ || ccOpen_ >= 0; }

    [[nodiscard]] const DropDef& openDef() const noexcept
    {
        return kCCDropDefs[static_cast<std::size_t>(ccOpen_)];
    }

    [[nodiscard]] DropKind openKind() const noexcept { return openDef().kind; }

    [[nodiscard]] Rect mainTrack(int s) const noexcept
    {
        const SliderDef& def = kMainSliders[static_cast<std::size_t>(s)];
        return { def.x, def.y, def.w, 14.0f };
    }

    [[nodiscard]] Rect ccDropBox(int d) const noexcept
    {
        return kCCDropDefs[static_cast<std::size_t>(d)].box;
    }

    [[nodiscard]] int dropHeaderAt(float mx, float my) const noexcept
    {
        for (int d = 0; d < static_cast<int>(kCCDropDefs.size()); ++d)
            if (ccDropBox(d).contains(mx, my))
                return d;
        return -1;
    }

    [[nodiscard]] Rect presetButtonRect(float W) const noexcept
    {
        return { W - 316.0f, 16.0f, 210.0f, 26.0f };
    }

    void commitParam(uint32_t index, const char* key, float v)
    {
        if (key == nullptr) {
            setParameterValue(index, v);
        } else {
            // " v2" marks Input Gain as written by a version that has the growl stage (see SkreemPlugin.cpp).
            char buf[32];
            std::snprintf(buf, sizeof(buf), index == kParamInputGain ? "%.6g v2" : "%.6g", v);
            setState(key, buf);
        }
        values_[index] = v;
        repaint();
    }

    void updateSlider(int s, float mx)
    {
        const SliderDef& def = kMainSliders[static_cast<std::size_t>(s)];
        const Rect tr        = mainTrack(s);
        const float t        = clampf((mx - tr.x) / tr.w, 0.0f, 1.0f);
        float v              = def.min + t * (def.max - def.min);
        if (def.integer) v   = std::round(v);
        commitParam(def.index, def.stateKey, v);
    }

    void openDrop(int d)
    {
        closePopups();
        ccOpen_ = d;
        const DropDef& def = kCCDropDefs[static_cast<std::size_t>(d)];
        dropScroll_ = std::max(0, dropCurrentItem(def.kind, values_[def.index]) - kMaxRows / 2);
        popupHover_ = -1;
        repaint();
    }

    void closePopups() noexcept
    {
        presetOpen_ = false;
        ccOpen_ = -1;
        dropScroll_ = 0;
        popupHover_ = -1;
    }

    void commitDrop(int item)
    {
        const DropDef& def = openDef();
        commitParam(def.index, def.stateKey, dropItemValue(def.kind, item));
    }

    void loadPreset(int i)
    {
        currentPreset_ = i;
        loadValues(downspout::skream::kPresets[i].params);
        for (const SliderDef& def : kMainSliders)
            commitParam(def.index, def.stateKey, values_[def.index]);
        for (const uint32_t index : {kParamFrom, kParamTo, kParamRate, kParamShape, kParamPerNote})
            commitParam(index, nullptr, values_[index]);
    }

    // Everything a preset covers (CC routing is left alone).
    void loadValues(const downspout::skream::Parameters& p)
    {
        values_[kParamInputGain]  = p.inputGain;
        values_[kParamCutoff]     = p.cutoff;
        values_[kParamScream]     = p.scream;
        values_[kParamResonance]  = p.resonance;
        values_[kParamMix]        = p.mix;
        values_[kParamOutputGain] = p.outputGain;
        values_[kParamTrack]      = p.track;
        values_[kParamMorph]      = p.morph;
        values_[kParamGrowl]      = p.growl;
        values_[kParamFrom]       = p.voice.from;
        values_[kParamTo]         = p.voice.to;
        values_[kParamRate]       = static_cast<float>(p.voice.rate);
        values_[kParamShape]      = static_cast<float>(p.voice.shape);
        values_[kParamPerNote]    = p.voice.perNote ? 1.0f : 0.0f;
        values_[kParamThroat]     = p.voice.throat;
        values_[kParamSmash]      = p.voice.smash;
        values_[kParamSize]       = p.voice.size;
        values_[kParamSub]        = p.voice.sub;
    }

    [[nodiscard]] bool dropScrollable() const noexcept
    {
        return !presetOpen_ && dropItemCount(openKind()) > kTwoColLimit;
    }

    [[nodiscard]] int popupRows() const noexcept
    {
        if (presetOpen_)
            return downspout::skream::kPresetCount;
        const int count = dropItemCount(openKind());
        if (dropScrollable())
            return kMaxRows;
        return (count + 1) / 2;
    }

    [[nodiscard]] int popupCols() const noexcept
    {
        if (presetOpen_ || dropScrollable())
            return 1;
        return 2;
    }

    [[nodiscard]] Rect openHeaderBox(float W) const noexcept
    {
        if (presetOpen_)
            return presetButtonRect(W);
        return ccDropBox(ccOpen_);
    }

    [[nodiscard]] Rect popupRect(float W, float H) const noexcept
    {
        const Rect header = openHeaderBox(W);
        const float popH = popupRows() * kItemH + 8.0f;
        const float popW = std::max(header.w, 190.0f);
        float x = std::min(header.x, W - popW - 8.0f);
        float y = header.y + header.h + 3.0f;
        if (y + popH > H - 8.0f)
            y = header.y - 3.0f - popH;
        return { x, y, popW, popH };
    }

    [[nodiscard]] int ccItemAt(float mx, float my, const Rect& popup) const noexcept
    {
        const float listX = popup.x + 4.0f;
        const float listY = popup.y + 4.0f;
        const float listW = popup.w - 8.0f - (dropScrollable() ? 10.0f : 0.0f);
        if (mx < listX || mx > listX + listW || my < listY)
            return -1;
        const int row = static_cast<int>((my - listY) / kItemH);
        const int count = dropItemCount(openKind());
        if (dropScrollable()) {
            if (row < 0 || row >= kMaxRows) return -1;
            const int item = dropScroll_ + row;
            return item < count ? item : -1;
        }
        const int rows = popupRows();
        if (row < 0 || row >= rows) return -1;
        const int col = static_cast<int>((mx - listX) / (listW / 2));
        if (col < 0 || col > 1) return -1;
        const int item = row * 2 + col;
        return item < count ? item : -1;
    }

    [[nodiscard]] int presetItemAt(float mx, float my, const Rect& popup, float W) const noexcept
    {
        (void)W;
        const float listX = popup.x + 4.0f;
        const float listY = popup.y + 4.0f;
        if (mx < listX || mx > listX + popup.w - 8.0f || my < listY)
            return -1;
        const int row = static_cast<int>((my - listY) / kItemH);
        if (row < 0 || row >= downspout::skream::kPresetCount) return -1;
        return row;
    }

    void drawBackground(float W, float H)
    {
        const auto& t = theme();
        beginPath();
        fc(t.background);
        rect(0, 0, W, H);
        fill();
        closePath();
    }

    void drawHeader(float W)
    {
        const auto& t = theme();
        beginPath();
        fc(t.panel);
        rect(0, 0, W, 58.0f);
        fill();
        closePath();

        fontSize(24.0f);
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fc(t.textPrimary);
        text(kPad, 27.0f, "SKREAM", nullptr);

        fontSize(11.0f);
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fc(t.textDim);
        text(kPad + 125.0f, 27.0f, DOWNSPOUT_PLUGIN_VERSION_STRING "  dubstep growl: scream filter, then a talking mouth", nullptr);

        beginPath();
        sc(t.controlTrack);
        strokeWidth(1.0f);
        moveTo(0, 58.0f);
        lineTo(W, 58.0f);
        stroke();
        closePath();

        drawColumnStrip(kGrowlX, kGrowlW, "GROWL", kGrowlAccent);
        drawColumnStrip(kFilterX, kFilterW, "SCREAM FILTER (feeds the growl)", kMainAccent);
        drawColumnStrip(kCCX, kCCW, "DRIFT CC ROUTING", kCcAccent);

        drawPresetButton(W);

        themeRect_ = {W - 90.0f, 16.0f, 74.0f, 26.0f};
        beginPath();
        fc(t.buttonFace);
        roundedRect(themeRect_.x, themeRect_.y, themeRect_.w, themeRect_.h, 2.0f);
        fill();
        closePath();
        fc(t.textDim);
        fontSize(11.0f);
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        text(themeRect_.x + themeRect_.w * 0.5f, themeRect_.y + themeRect_.h * 0.5f,
             darkTheme_ ? "DARK" : "LIGHT", nullptr);
    }

    void drawColumnStrip(float x, float w, const char* title, const Accent& accent)
    {
        beginPath();
        fillColor(accent.r, accent.g, accent.b, 255);
        roundedRect(x, 59.0f, w, 18.0f, 2.0f);
        fill();
        closePath();
        fillColor(kCreamR, kCreamG, kCreamB, 255);
        fontSize(10.0f);
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        text(x + 8.0f, 68.0f, title, nullptr);
    }

    void drawPresetButton(float W)
    {
        const auto& t = theme();
        const Rect r = presetButtonRect(W);

        beginPath();
        roundedRect(r.x, r.y, r.w, r.h, 4.0f);
        fc(t.buttonFace);
        fill();
        closePath();
        beginPath();
        sc(t.border);
        strokeWidth(1.0f);
        roundedRect(r.x + 0.5f, r.y + 0.5f, r.w - 1.0f, r.h - 1.0f, 4.0f);
        stroke();
        closePath();

        fontSize(11.0f);
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fc(t.textPrimary);
        text(r.x + 8.0f, r.y + r.h * 0.5f,
             downspout::skream::kPresets[currentPreset_].name, nullptr);

        textAlign(ALIGN_RIGHT | ALIGN_MIDDLE);
        fc(t.textDim);
        text(r.x + r.w - 8.0f, r.y + r.h * 0.5f, presetOpen_ ? "\xe2\x96\xb2" : "\xe2\x96\xbe", nullptr);
    }

    void drawDivider(float H)
    {
        const auto& t = theme();
        beginPath();
        sc(t.panel);
        strokeWidth(1.0f);
        for (const float x : {426.0f, 790.0f}) {
            moveTo(x, 58.0f);
            lineTo(x, H);
        }
        stroke();
        closePath();
    }

    void drawMainColumn()
    {
        const auto& t = theme();

        for (int s = 0; s < static_cast<int>(kMainSliders.size()); ++s) {
            const SliderDef& def = kMainSliders[static_cast<std::size_t>(s)];
            const Rect tr        = mainTrack(s);
            const Accent& accent  = def.x == kGrowlX ? kGrowlAccent : kMainAccent;
            drawLabelValue(tr.x, tr.y - 18.0f, tr.w, def.label,
                           formatSliderValue(def, values_[def.index]).c_str());
            const float norm = clampf((values_[def.index] - def.min) / (def.max - def.min), 0.0f, 1.0f);
            beginPath();
            roundedRect(tr.x, tr.y, tr.w, tr.h, 7.0f);
            fc(t.controlTrack);
            fill();
            closePath();
            if (def.min == -def.max && def.index != kParamInputGain) {
                // Bipolar: the fill grows from the centre, a tick marks 0 (off).
                const float mid = tr.x + tr.w * 0.5f;
                const float end = tr.x + tr.w * norm;
                const float x0  = std::min(mid, end);
                const float w0  = std::max(std::fabs(end - mid), 0.0f);
                if (w0 > 0.5f) {
                    beginPath();
                    roundedRect(x0, tr.y, w0, tr.h, 4.0f);
                    fillColor(accent.r, accent.g, accent.b, 255);
                    fill();
                    closePath();
                }
                beginPath();
                rect(mid - 0.5f, tr.y - 2.0f, 1.0f, tr.h + 4.0f);
                fc(t.textDim);
                fill();
                closePath();
            } else if (norm > 0.0f) {
                beginPath();
                roundedRect(tr.x, tr.y, std::max(tr.h, tr.w * norm), tr.h, 7.0f);
                fillColor(accent.r, accent.g, accent.b, 255);
                fill();
                closePath();
            }
        }
    }

    void drawLabelValue(float x, float y, float w, const char* label, const char* value)
    {
        const auto& t = theme();
        fontSize(12.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t.textDim);
        text(x, y, label, nullptr);

        fontSize(11.0f);
        textAlign(ALIGN_RIGHT | ALIGN_TOP);
        fc(t.textPrimary);
        text(x + w, y, value, nullptr);
    }

    void drawDropDowns()
    {
        const auto& t = theme();
        for (const DropDef& def : kCCDropDefs) {
            char current[32];
            dropItemText(def.kind, dropCurrentItem(def.kind, values_[def.index]), current, sizeof(current));
            fontSize(12.0f);
            textAlign(ALIGN_LEFT | ALIGN_TOP);
            fc(t.textDim);
            text(def.box.x, def.box.y - 16.0f, def.label, nullptr);
            drawDropBox(def.box, current);
        }
        hints(kCCX, 226.0f, {"Route Drift MIDI out \xe2\x86\x92 Skream MIDI in.", "off disables the override for that control.",
                             "Defaults: 1 = Cutoff, 2 = Scream.", "Any MIDI note also restarts Each note movement."});
    }

    void hints(float x, float y, std::initializer_list<const char*> lines)
    {
        fontSize(10.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(theme().textDim);
        for (const char* line : lines) {
            text(x, y, line, nullptr);
            y += 14.0f;
        }
    }

    [[nodiscard]] static float mouthX(float position) noexcept
    {
        return kMouth.x + 16.0f + (kMouth.w - 32.0f) * clampf(position * 0.01f, 0.0f, 1.0f);
    }

    // The mouth: five vowels left to right, the two ends of the movement as handles, the live position as a line.
    void drawMouth()
    {
        const auto& t = theme();
        fontSize(12.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t.textDim);
        text(kMouth.x, kMouth.y - 18.0f, "Mouth moves between", nullptr);
        static constexpr const char* kVowels[] = {"OO", "OH", "AH", "EH", "EE"};
        const auto vowel = [](float p) { return kVowels[std::clamp(static_cast<int>(std::lround(p / 25.0f)), 0, 4)]; };
        char buf[40];
        std::snprintf(buf, sizeof(buf), "%s \xe2\x86\x92 %s", vowel(values_[kParamFrom]), vowel(values_[kParamTo]));
        fontSize(11.0f);
        textAlign(ALIGN_RIGHT | ALIGN_TOP);
        fc(t.textPrimary);
        text(kMouth.x + kMouth.w, kMouth.y - 18.0f, buf, nullptr);

        beginPath();
        roundedRect(kMouth.x, kMouth.y, kMouth.w, kMouth.h, 7.0f);
        fc(t.controlTrack);
        fill();
        const float a = mouthX(values_[kParamFrom]), b = mouthX(values_[kParamTo]);
        beginPath();
        roundedRect(std::min(a, b) - 9.0f, kMouth.y + 3.0f, std::fabs(b - a) + 18.0f, kMouth.h - 6.0f, 6.0f);
        fillColor(kGrowlAccent.r, kGrowlAccent.g, kGrowlAccent.b, 255);
        fill();
        fontSize(11.0f);
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fillColor(kCreamR, kCreamG, kCreamB, 200);
        for (int v = 0; v < 5; ++v)
            text(mouthX(25.0f * static_cast<float>(v)), kMouth.y + 10.0f, kVowels[v], nullptr);
        const float cy = kMouth.y + 24.0f;
        beginPath();
        circle(a, cy, 5.0f);
        strokeColor(kCreamR, kCreamG, kCreamB, 255);
        strokeWidth(2.0f);
        stroke();
        beginPath();
        circle(b, cy, 6.0f);
        fillColor(kCreamR, kCreamG, kCreamB, 255);
        fill();
        if (values_[kParamGrowl] > 0.0f) {
            beginPath();
            rect(mouthX(values_[kParamMouth]) - 1.0f, kMouth.y, 2.0f, kMouth.h);
            fillColor(255, 214, 90, 255);
            fill();
        }
    }

    void startMouthDrag(float mx)
    {
        const float a = mouthX(values_[kParamFrom]), b = mouthX(values_[kParamTo]);
        const float da = std::fabs(mx - a), db = std::fabs(mx - b);
        dragMouth_ = static_cast<int>(da < db ? kParamFrom : kParamTo);
        moveMouth(mx);
    }

    void moveMouth(float mx)
    {
        commitParam(static_cast<uint32_t>(dragMouth_), nullptr,
                    clampf((mx - kMouth.x - 16.0f) / (kMouth.w - 32.0f), 0.0f, 1.0f) * 100.0f);
    }

    void drawDropBox(const Rect& box, const char* current)
    {
        const auto& t = theme();
        beginPath();
        roundedRect(box.x, box.y, box.w, box.h, 4.0f);
        fc(t.buttonFace);
        fill();
        closePath();
        beginPath();
        sc(t.border);
        strokeWidth(1.0f);
        roundedRect(box.x + 0.5f, box.y + 0.5f, box.w - 1.0f, box.h - 1.0f, 4.0f);
        stroke();
        closePath();

        fontSize(11.0f);
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        fc(t.textPrimary);
        text(box.x + 8.0f, box.y + box.h * 0.5f, current, nullptr);

        textAlign(ALIGN_RIGHT | ALIGN_MIDDLE);
        fc(t.textDim);
        text(box.x + box.w - 8.0f, box.y + box.h * 0.5f, "\xe2\x96\xbe", nullptr);
    }

    void drawFooterNote()
    {
        hints(kGrowlX, 452.0f, {"Open ring: where a movement starts. Filled dot: where it goes. Yellow: the mouth now.",
                                "Feed it single bass notes; saws growl hardest.",
                                "Throat above 50% adds a rattle an octave down.",
                                "Smash squeezes body and edge to one loud, dense level."});
        hints(kFilterX, 500.0f, {"Scream is the feedback high-pass. Track locks harmonics.",
                                 "Morph +: low-pass turns high-pass as Cutoff rises; \xe2\x88\x92: reverse."});
    }

    void drawPopup(float W, float H)
    {
        const auto& t = theme();
        const Rect popup = popupRect(W, H);
        const int rows = popupRows();
        const int cols = popupCols();
        const Accent& accent = presetOpen_ || openDef().box.x < kFilterX ? kGrowlAccent : kCcAccent;

        beginPath();
        fillColor(0, 0, 0, 110);
        rect(0, 0, W, H);
        fill();
        closePath();

        beginPath();
        roundedRect(popup.x, popup.y, popup.w, popup.h, 4.0f);
        fc(t.surface);
        fill();
        closePath();
        beginPath();
        sc(t.border);
        strokeWidth(1.0f);
        roundedRect(popup.x + 0.5f, popup.y + 0.5f, popup.w - 1.0f, popup.h - 1.0f, 4.0f);
        stroke();
        closePath();

        const bool scrollable = !presetOpen_ && dropScrollable();
        const float listX = popup.x + 4.0f;
        const float listY = popup.y + 4.0f;
        const float listW = popup.w - 8.0f - (scrollable ? 10.0f : 0.0f);
        const int top = scrollable ? dropScroll_ : 0;
        const int current = presetOpen_
            ? currentPreset_
            : dropCurrentItem(openKind(), values_[openDef().index]);

        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                const int item = scrollable ? top + r : r * cols + c;
                const int count = presetOpen_
                    ? downspout::skream::kPresetCount
                    : dropItemCount(openKind());
                if (item >= count) continue;
                const float cw = listW / cols;
                const float cx = listX + c * cw;
                const float cy = listY + r * kItemH;
                const bool hovered = item == popupHover_;
                const bool selected = item == current;
                if (hovered || selected) {
                    beginPath();
                    roundedRect(cx, cy, cw, kItemH, 3.0f);
                    if (selected)
                        fillColor(accent.r, accent.g, accent.b, 255);
                    else
                        fillColor(accent.r, accent.g, accent.b, 90);
                    fill();
                    closePath();
                }
                fontSize(11.0f);
                textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
                if (selected)
                    fillColor(kCreamR, kCreamG, kCreamB, 255);
                else
                    fc(t.textPrimary);
                if (presetOpen_)
                    text(cx + 8.0f, cy + kItemH * 0.5f,
                         downspout::skream::kPresets[item].name, nullptr);
                else {
                    char itemText[32];
                    dropItemText(openKind(), item, itemText, sizeof(itemText));
                    text(cx + 8.0f, cy + kItemH * 0.5f, itemText, nullptr);
                }
            }
        }

        if (scrollable) {
            const float trackX = popup.x + popup.w - 10.0f;
            const float trackY = listY;
            const float trackH = rows * kItemH;
            const int count = dropItemCount(openKind());
            beginPath();
            roundedRect(trackX, trackY, 5.0f, trackH, 2.0f);
            fc(t.controlTrack);
            fill();
            closePath();
            const float thumbH = std::max(16.0f, trackH * rows / count);
            const float thumbY = trackY + (trackH - thumbH) * dropScroll_
                / std::max(1, count - rows);
            beginPath();
            roundedRect(trackX, thumbY, 5.0f, thumbH, 2.0f);
            fillColor(accent.r, accent.g, accent.b, 255);
            fill();
            closePath();
        }
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SkreemUI)
};

UI* createUI()
{
    return new SkreemUI();
}

END_NAMESPACE_DISTRHO
