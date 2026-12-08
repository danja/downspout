#include "DistrhoUI.hpp"
#include "downspout/look_and_feel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>

START_NAMESPACE_DISTRHO

namespace laf = downspout::laf;

namespace {

enum ParameterIndex : uint32_t {
    kParamRootNote = 0,
    kParamScale,
    kParamGenre,
    kParamStyleMode,
    kParamChannel,
    kParamLengthBeats,
    kParamSubdivision,
    kParamDensity,
    kParamRegister,
    kParamHold,
    kParamAccent,
    kParamSeed,
    kParamVary,
    kParamActionNew,
    kParamActionNotes,
    kParamActionRhythm,
    kParamFollowDodge,
    kParamListenChannel,
    kParamListenNote,
    kParamColor,
    kParamInputMatchMode,
    kParamInputSensitivity,
    kParamConductorChannel,
    kParamOffset,
    kParamConductorScene,
    kParameterCount
};

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    [[nodiscard]] bool contains(float px, float py) const noexcept
    {
        return px >= x && px <= (x + w) && py >= y && py <= (y + h);
    }
};

struct SliderDef {
    uint32_t index;
    const char* label;
    float min;
    float max;
    bool integer;
};

struct SelectorDef {
    uint32_t index;
    const char* label;
    const char* const* items;
    int count;
};

struct ButtonDef {
    uint32_t index;
    const char* label;
};

constexpr SliderDef kSliders[] = {
    {kParamRootNote, "Root", 0.0f, 127.0f, true},
    {kParamLengthBeats, "Length", 8.0f, 32.0f, true},
    {kParamDensity, "Density", 0.0f, 1.0f, false},
    {kParamRegister, "Register", 0.0f, 3.0f, true},
    {kParamHold, "Hold", 0.0f, 1.0f, false},
    {kParamAccent, "Accent", 0.0f, 1.0f, false},
    {kParamColor, "Color", 0.0f, 1.0f, false},
    {kParamSeed, "Seed", 1.0f, 65535.0f, true},
    {kParamVary, "Vary", 0.0f, 100.0f, true},
    {kParamFollowDodge, "Follow/Dodge", -100.0f, 100.0f, true},
    {kParamInputSensitivity, "Follow Sens", 0.0f, 100.0f, true},
    {kParamListenChannel, "Follow Ch", 1.0f, 16.0f, true},
    {kParamListenNote, "Follow Note", 0.0f, 127.0f, true},
    {kParamOffset, "Offset", 0.0f, 1.0f, false},
};

constexpr const char* kScaleNames[] = {
    "Major", "Ionian #5", "Minor", "Harm Minor", "Mel Minor",
    "Dorian", "Phrygian", "Lydian", "Mixolydian", "Locrian",
    "Phryg Dom", "Neo Major", "Neo Minor",
    "Pent Major", "Pent Minor", "Blues",
    "Whole Tone", "Altered", "Half-Whole Dim",
    "Whole-Half Dim", "Bebop Dom", "Bebop Major", "Bebop Minor"
};

constexpr const char* kGenreNames[] = {
    "Techno", "Acid", "House", "Electro", "Dub", "Ambient", "Funk", "Sabbath", "Jazz", "Fugue", "Rock", "Moroder", "Descending", "Descend/bar", "Ascending", "Ascend/bar"
};

constexpr const char* kStyleNames[] = {
    "Auto", "Straight", "Reel", "Waltz", "Jig", "Slip Jig"
};

constexpr const char* kSubdivisionNames[] = {
    "1/8", "1/16", "1/16T", "1/4", "1/4T"
};

constexpr const char* kChannelNames[] = {
    "1", "2", "3", "4", "5", "6", "7", "8",
    "9", "10", "11", "12", "13", "14", "15", "16"
};

constexpr const char* kInputMatchNames[] = {
    "Exact", "Channel", "Any"
};

constexpr const char* kConductorChNames[] = {
    "Off",
    "1", "2", "3", "4", "5", "6", "7", "8",
    "9", "10", "11", "12", "13", "14", "15", "16"
};

constexpr const char* kOffOnNames[] = {"Off", "On"};

constexpr SelectorDef kSelectors[] = {
    {kParamScale, "Scale", kScaleNames, 23},
    {kParamGenre, "Genre", kGenreNames, 16},
    {kParamStyleMode, "Style", kStyleNames, 6},
    {kParamSubdivision, "Subdivision", kSubdivisionNames, 5},
    {kParamChannel, "Channel", kChannelNames, 16},
    {kParamInputMatchMode, "Follow Mode", kInputMatchNames, 3},
    {kParamConductorChannel, "Conductor Ch", kConductorChNames, 17},
    {kParamConductorScene, "Scene map (CC 20)", kOffOnNames, 2},
};

constexpr ButtonDef kButtons[] = {
    {kParamActionNew, "New"},
    {kParamActionNotes, "Notes"},
    {kParamActionRhythm, "Rhythm"},
};

[[nodiscard]] float clampf(float value, float minValue, float maxValue)
{
    return std::max(minValue, std::min(value, maxValue));
}

[[nodiscard]] int clampi(int value, int minValue, int maxValue)
{
    return std::max(minValue, std::min(value, maxValue));
}

[[nodiscard]] const char* noteName(int value)
{
    static constexpr const char* kNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return kNames[(value % 12 + 12) % 12];
}

[[nodiscard]] std::string formatSliderValue(uint32_t index, float value)
{
    char buf[64];
    switch (index) {
    case kParamRootNote: {
        const int midi = static_cast<int>(std::lround(value));
        const int octave = midi / 12 - 1;
        std::snprintf(buf, sizeof(buf), "%s%d (%d)", noteName(midi), octave, midi);
        return buf;
    }
    case kParamListenNote: {
        const int midi = static_cast<int>(std::lround(value));
        const int octave = midi / 12 - 1;
        std::snprintf(buf, sizeof(buf), "%s%d", noteName(midi), octave);
        return buf;
    }
    case kParamFollowDodge:
        if (std::fabs(value) < 0.5f) {
            return "Off";
        }
        std::snprintf(buf, sizeof(buf), "%s %d", value > 0.0f ? "Follow" : "Dodge",
                      static_cast<int>(std::lround(std::fabs(value))));
        return buf;
    case kParamOffset:
        std::snprintf(buf, sizeof(buf), "%.2f beat", value);
        return buf;
    case kParamDensity:
    case kParamHold:
    case kParamAccent:
    case kParamColor:
    case kParamInputSensitivity:
        std::snprintf(buf, sizeof(buf), "%.2f", value);
        return buf;
    default:
        std::snprintf(buf, sizeof(buf), "%d", static_cast<int>(std::lround(value)));
        return buf;
    }
}

}  // namespace

class BassgenUI : public UI
{
public:
    BassgenUI()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT)
    {
        values_.fill(0.0f);

       #ifdef DGL_NO_SHARED_RESOURCES
        createFontFromFile("sans", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf");
       #else
        loadSharedResources();
       #endif

        values_[kParamRootNote] = 36.0f;
        values_[kParamLengthBeats] = 16.0f;
        values_[kParamStyleMode] = 0.0f;
        values_[kParamSubdivision] = 1.0f;
        values_[kParamDensity] = 0.45f;
        values_[kParamRegister] = 1.0f;
        values_[kParamHold] = 0.35f;
        values_[kParamAccent] = 0.45f;
        values_[kParamColor] = 0.5f;
        values_[kParamSeed] = 1.0f;
        values_[kParamVary] = 0.0f;
        values_[kParamFollowDodge] = 0.0f;
        values_[kParamOffset] = 0.0f;
        values_[kParamInputMatchMode] = 0.0f;
        values_[kParamInputSensitivity] = 100.0f;
        values_[kParamListenChannel] = 10.0f;
        values_[kParamListenNote] = 36.0f;
        values_[kParamConductorScene] = 0.0f;
        values_[kParamActionNew] = 0.0f;
        values_[kParamActionNotes] = 0.0f;
        values_[kParamActionRhythm] = 0.0f;
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        if (index < values_.size()) {
            values_[index] = value;
            syncActionCounter(index, value);
            repaint();
        }
    }

    void onNanoDisplay() override
    {
        const float width = static_cast<float>(getWidth());
        const float height = static_cast<float>(getHeight());
        const float pad = 20.0f;
        const float headerH = 72.0f;
        const float selectorH = 42.0f;
        const float buttonH = 44.0f;

        drawBackground(width, height);

        drawHeader(pad, pad, width - pad * 2.0f, headerH);

        const float contentY = pad + headerH + 18.0f;
        const float contentH = height - contentY - pad;
        const float leftW = width * 0.64f;
        const float rightW = width - leftW - pad * 3.0f;

        updateLayout(width, height);
        drawSliderPanel(pad, contentY, leftW, contentH);
        drawRightPanel(pad * 2.0f + leftW, contentY, rightW, contentH, selectorH, buttonH);

        if (openSelector_ >= 0) {
            drawOpenSelectorMenu(openSelector_);
        }
    }

    bool onMouse(const MouseEvent& ev) override
    {
        if (ev.button != 1) {
            return false;
        }

        const float x = static_cast<float>(ev.pos.getX());
        const float y = static_cast<float>(ev.pos.getY());
        updateLayout(static_cast<float>(getWidth()), static_cast<float>(getHeight()));

        if (!ev.press) {
            draggingSlider_ = -1;
            return false;
        }

        if (openSelector_ >= 0) {
            if (handleOpenSelectorClick(x, y)) {
                return true;
            }
            openSelector_ = -1;
        }

        for (std::size_t i = 0; i < sliderRects_.size(); ++i) {
            if (sliderRects_[i].contains(x, y)) {
                draggingSlider_ = static_cast<int>(i);
                updateSliderFromPosition(static_cast<int>(i), x);
                return true;
            }
        }

        for (std::size_t i = 0; i < selectorRects_.size(); ++i) {
            if (selectorRects_[i].contains(x, y)) {
                openSelector_ = static_cast<int>(i);
                repaint();
                return true;
            }
        }

        for (std::size_t i = 0; i < buttonRects_.size(); ++i) {
            if (buttonRects_[i].contains(x, y)) {
                triggerButton(static_cast<int>(i));
                return true;
            }
        }

        return false;
    }

    bool onMotion(const MotionEvent& ev) override
    {
        if (draggingSlider_ >= 0) {
            updateSliderFromPosition(draggingSlider_, static_cast<float>(ev.pos.getX()));
            return true;
        }
        return false;
    }

    bool onScroll(const ScrollEvent& ev) override
    {
        const float x = static_cast<float>(ev.pos.getX());
        const float y = static_cast<float>(ev.pos.getY());
        updateLayout(static_cast<float>(getWidth()), static_cast<float>(getHeight()));

        for (std::size_t i = 0; i < sliderRects_.size(); ++i) {
            if (sliderRects_[i].contains(x, y)) {
                nudgeSlider(static_cast<int>(i), ev.delta.getY() > 0.0f ? 1.0f : -1.0f);
                return true;
            }
        }

        for (std::size_t i = 0; i < selectorRects_.size(); ++i) {
            if (selectorRects_[i].contains(x, y)) {
                if (openSelector_ == static_cast<int>(i)) {
                    openSelector_ = -1;
                    repaint();
                } else {
                    cycleSelector(static_cast<int>(i), ev.delta.getY() > 0.0f ? -1 : 1);
                }
                return true;
            }
        }

        return false;
    }

private:
    const laf::Theme& t_ { laf::defaultTheme() };

    std::array<float, kParameterCount> values_ {};
    std::array<int, std::size(kButtons)> actionCounters_ {};
    std::array<Rect, std::size(kSliders)> sliderRects_ {};
    std::array<Rect, std::size(kSelectors)> selectorRects_ {};
    std::array<Rect, std::size(kButtons)> buttonRects_ {};
    int draggingSlider_ = -1;
    int openSelector_ = -1;

    static constexpr float kSelectorItemHeight = 24.0f;
    static constexpr int kSelectorMenuMaxRows = 12;

    void fc(const laf::Colour& c) { fillColor(c.r, c.g, c.b, c.a); }
    void sc(const laf::Colour& c) { strokeColor(c.r, c.g, c.b, c.a); }

    void updateLayout(float width, float height)
    {
        const float pad = 20.0f;
        const float headerH = 72.0f;
        const float selectorH = 42.0f;
        const float buttonH = 44.0f;
        const float contentY = pad + headerH + 18.0f;
        const float contentH = height - contentY - pad;
        const float leftW = width * 0.64f;
        const float rightX = pad * 2.0f + leftW;
        const float rightW = width - leftW - pad * 3.0f;

        const float innerX = pad + 20.0f;
        const float innerY = contentY + 52.0f;
        const float innerW = leftW - 40.0f;
        const float rowGap = 10.0f;
        const float rowH = 40.0f;
        const float colGap = 16.0f;
        const float colW = (innerW - colGap) * 0.5f;

        for (std::size_t i = 0; i < std::size(kSliders); ++i) {
            const int col = static_cast<int>(i % 2);
            const int row = static_cast<int>(i / 2);
            const float rx = innerX + static_cast<float>(col) * (colW + colGap);
            const float ry = innerY + static_cast<float>(row) * (rowH + rowGap);
            sliderRects_[i] = {rx, ry + 18.0f, colW, 22.0f};
        }

        const float panelBottom = contentY + contentH - 20.0f;
        const float sx = rightX + 20.0f;
        const float sw = rightW - 40.0f;
        const float step = selectorH + 8.0f;
        float cy = contentY + 16.0f;

        cy += 16.0f;  // Pattern header
        for (std::size_t i = 0; i < 5; ++i) {
            selectorRects_[i] = {sx, cy, sw, selectorH};
            cy += step;
        }
        cy += 4.0f + 14.0f;  // MIDI Follow header
        selectorRects_[5] = {sx, cy, sw, selectorH};
        cy += step;
        cy += 4.0f + 14.0f;  // Conductor header
        selectorRects_[6] = {sx, cy, sw, selectorH};
        cy += step;
        selectorRects_[7] = {sx, cy, sw, selectorH};
        cy += step;
        cy += 4.0f + 14.0f;  // Actions header

        const float buttonGap = 8.0f;
        const float buttonW = (sw - buttonGap * (static_cast<float>(std::size(kButtons)) - 1.0f))
            / static_cast<float>(std::size(kButtons));
        const float drawButtonH = std::min(buttonH, std::max(34.0f, panelBottom - cy));
        for (std::size_t i = 0; i < std::size(kButtons); ++i) {
            buttonRects_[i] = {sx + static_cast<float>(i) * (buttonW + buttonGap), cy, buttonW, drawButtonH};
        }
    }

    void drawBackground(float width, float height)
    {
        beginPath();
        fc(t_.background);
        rect(0.0f, 0.0f, width, height);
        fill();
        closePath();

        beginPath();
        fc(t_.surface);
        rect(0.0f, 0.0f, width, height * 0.28f);
        fill();
        closePath();
    }

    void drawHeader(float x, float y, float w, float h)
    {
        beginPath();
        roundedRect(x, y, w, h, laf::kRadiusPanel);
        fc(t_.panel.withAlpha(230));
        fill();
        closePath();

        fontSize(28.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textPrimary);
        text(x + 20.0f, y + 16.0f, "BassGen", nullptr);

        fontSize(laf::kFontSizeLabel);
        fc(t_.textDim);
        text(x + 22.0f, y + 48.0f,
             DOWNSPOUT_PLUGIN_VERSION_STRING "  |  Transport-synced bassline generator",
             nullptr);
    }

    void drawSliderPanel(float x, float y, float w, float h)
    {
        beginPath();
        roundedRect(x, y, w, h, laf::kRadiusPanel);
        fc(t_.panel.withAlpha(250));
        fill();
        closePath();

        fontSize(laf::kFontSizeTitle);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textPrimary);
        text(x + 20.0f, y + 18.0f, "Shape", nullptr);

        const float innerX = x + 20.0f;
        const float innerY = y + 52.0f;
        const float innerW = w - 40.0f;
        const float rowGap = 10.0f;
        const float rowH = 40.0f;
        const float colGap = 16.0f;
        const float colW = (innerW - colGap) * 0.5f;

        for (std::size_t i = 0; i < std::size(kSliders); ++i) {
            const int col = static_cast<int>(i % 2);
            const int row = static_cast<int>(i / 2);
            const float rx = innerX + col * (colW + colGap);
            const float ry = innerY + row * (rowH + rowGap);
            sliderRects_[i] = {rx, ry + 18.0f, colW, 22.0f};
            drawSlider(kSliders[i], sliderRects_[i], values_[kSliders[i].index], draggingSlider_ == static_cast<int>(i));
        }
    }

    void drawSlider(const SliderDef& def, const Rect& rect, float value, bool active)
    {
        fontSize(12.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textPrimary);
        text(rect.x, rect.y - 18.0f, def.label, nullptr);

        const std::string valueText = formatSliderValue(def.index, value);
        textAlign(ALIGN_RIGHT | ALIGN_TOP);
        fc(t_.textPrimary);
        text(rect.x + rect.w, rect.y - 18.0f, valueText.c_str(), nullptr);

        beginPath();
        roundedRect(rect.x, rect.y, rect.w, rect.h, laf::kRadiusSmall);
        fc(t_.controlTrack);
        fill();
        closePath();

        const float t = (value - def.min) / (def.max - def.min);
        beginPath();
        roundedRect(rect.x, rect.y, rect.w * clampf(t, 0.0f, 1.0f), rect.h, laf::kRadiusSmall);
        fc(active ? t_.accent : t_.accent.darker(40));
        fill();
        closePath();
    }

    void drawSectionLabel(float x, float cy, const char* label)
    {
        fontSize(laf::kFontSizeSmall);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textDim);
        text(x, cy + 1.0f, label, nullptr);
    }

    void drawRightPanel(float x, float y, float w, float h, float selectorH, float buttonH)
    {
        beginPath();
        roundedRect(x, y, w, h, laf::kRadiusPanel);
        fc(t_.panel.withAlpha(250));
        fill();
        closePath();

        const float panelBottom = y + h - 20.0f;
        const float sx = x + 20.0f;
        const float sw = w - 40.0f;
        const float step = selectorH + 8.0f;
        float cy = y + 16.0f;

        // Pattern group
        drawSectionLabel(sx, cy, "Pattern");
        cy += 16.0f;
        for (std::size_t i = 0; i < 5; ++i) {
            selectorRects_[i] = {sx, cy, sw, selectorH};
            drawSelector(kSelectors[i], selectorRects_[i], static_cast<int>(std::lround(values_[kSelectors[i].index])));
            cy += step;
        }

        // MIDI Follow group
        cy += 4.0f;
        drawSectionLabel(sx, cy, "MIDI Follow · note-on triggers");
        cy += 14.0f;
        selectorRects_[5] = {sx, cy, sw, selectorH};
        drawSelector(kSelectors[5], selectorRects_[5], static_cast<int>(std::lround(values_[kSelectors[5].index])));
        cy += step;

        // Conductor group
        cy += 4.0f;
        drawSectionLabel(sx, cy, "Conductor · CC 20–24");
        cy += 14.0f;
        selectorRects_[6] = {sx, cy, sw, selectorH};
        drawSelector(kSelectors[6], selectorRects_[6], static_cast<int>(std::lround(values_[kSelectors[6].index])));
        cy += step;
        selectorRects_[7] = {sx, cy, sw, selectorH};
        drawSelector(kSelectors[7], selectorRects_[7], static_cast<int>(std::lround(values_[kSelectors[7].index])));
        cy += step;

        // Actions group
        cy += 4.0f;
        drawSectionLabel(sx, cy, "Actions");
        cy += 14.0f;

        const float buttonGap = 8.0f;
        const float buttonW = (sw - buttonGap * (static_cast<float>(std::size(kButtons)) - 1.0f))
            / static_cast<float>(std::size(kButtons));
        const float drawButtonH = std::min(buttonH, std::max(34.0f, panelBottom - cy));
        for (std::size_t i = 0; i < std::size(kButtons); ++i) {
            buttonRects_[i] = {sx + static_cast<float>(i) * (buttonW + buttonGap), cy, buttonW, drawButtonH};
            drawButton(kButtons[i], buttonRects_[i]);
        }
    }

    void drawSelector(const SelectorDef& def, const Rect& rect, int value)
    {
        beginPath();
        roundedRect(rect.x, rect.y, rect.w, rect.h, laf::kRadiusPanel);
        fc(t_.surface);
        fill();
        closePath();

        fontSize(laf::kFontSizeTitle);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fc(t_.textDim);
        text(rect.x + 16.0f, rect.y + 12.0f, def.label, nullptr);

        fontSize(14.0f);
        textAlign(ALIGN_LEFT | ALIGN_BOTTOM);
        fc(t_.textPrimary);
        text(rect.x + 16.0f, rect.y + rect.h - 7.0f, def.items[clampi(value, 0, def.count - 1)], nullptr);

        fontSize(20.0f);
        textAlign(ALIGN_RIGHT | ALIGN_MIDDLE);
        fc(t_.textDim);
        text(rect.x + rect.w - 18.0f, rect.y + rect.h * 0.5f + 1.0f, openSelector_ == static_cast<int>(&def - kSelectors) ? "˄" : "˅", nullptr);
    }

    void drawButton(const ButtonDef& def, const Rect& rect)
    {
        beginPath();
        roundedRect(rect.x, rect.y, rect.w, rect.h, laf::kRadiusPanel);
        fc(t_.buttonFace);
        fill();
        closePath();

        beginPath();
        roundedRect(rect.x + 1.0f, rect.y + 1.0f, rect.w - 2.0f, rect.h - 2.0f, laf::kRadiusPanel);
        sc(t_.bezel.withAlpha(110));
        strokeWidth(1.0f);
        stroke();
        closePath();

        fontSize(rect.w < 76.0f ? 14.0f : 17.0f);
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        fc(t_.textPrimary);
        text(rect.x + rect.w * 0.5f, rect.y + rect.h * 0.5f, def.label, nullptr);
    }

    void updateSliderFromPosition(int sliderIndex, float mouseX)
    {
        const SliderDef& def = kSliders[sliderIndex];
        const Rect& rect = sliderRects_[sliderIndex];
        const float t = clampf((mouseX - rect.x) / rect.w, 0.0f, 1.0f);
        float value = def.min + t * (def.max - def.min);
        if (def.integer) {
            value = std::round(value);
        }
        setParameter(def.index, value);
    }

    void nudgeSlider(int sliderIndex, float direction)
    {
        const SliderDef& def = kSliders[sliderIndex];
        float step = def.integer ? 1.0f : (def.max - def.min) / 100.0f;
        setParameter(def.index, values_[def.index] + direction * step);
    }

    void cycleSelector(int selectorIndex, int direction)
    {
        const SelectorDef& def = kSelectors[selectorIndex];
        int value = clampi(static_cast<int>(std::lround(values_[def.index])) + direction, 0, def.count - 1);
        setParameter(def.index, static_cast<float>(value));
    }

    void drawOpenSelectorMenu(int selectorIndex)
    {
        const SelectorDef& def = kSelectors[selectorIndex];
        const int selected = clampi(static_cast<int>(std::lround(values_[def.index])), 0, def.count - 1);
        const Rect menuRect = selectorMenuRect(selectorIndex);
        const int columns = selectorMenuColumnCount(def);
        const int rows = selectorMenuRowCount(def);
        const float itemW = menuRect.w / static_cast<float>(columns);

        beginPath();
        roundedRect(menuRect.x, menuRect.y, menuRect.w, menuRect.h, laf::kRadiusPanel);
        fc(t_.panel.withAlpha(248));
        fill();
        sc(t_.border.withAlpha(220));
        strokeWidth(1.0f);
        stroke();
        closePath();

        for (int i = 0; i < def.count; ++i) {
            const int col = i / rows;
            const int row = i % rows;
            const float itemX = menuRect.x + static_cast<float>(col) * itemW;
            const float rowY = menuRect.y + static_cast<float>(row) * kSelectorItemHeight;
            if (i == selected) {
                beginPath();
                roundedRect(itemX + 4.0f, rowY + 3.0f, itemW - 8.0f, kSelectorItemHeight - 6.0f, laf::kRadiusSmall);
                fc(t_.accent.withAlpha(180));
                fill();
                closePath();
            }

            fontSize(columns > 1 ? 11.0f : laf::kFontSizeTitle);
            textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
            fc(t_.textPrimary);
            text(itemX + 14.0f, rowY + kSelectorItemHeight * 0.5f + 1.0f, def.items[i], nullptr);
        }
    }

    bool handleOpenSelectorClick(float x, float y)
    {
        const Rect& base = selectorRects_[openSelector_];
        if (base.contains(x, y)) {
            openSelector_ = -1;
            repaint();
            return true;
        }

        const SelectorDef& def = kSelectors[openSelector_];
        const Rect menuRect = selectorMenuRect(openSelector_);
        if (!menuRect.contains(x, y)) {
            return false;
        }

        const int columns = selectorMenuColumnCount(def);
        const int rows = selectorMenuRowCount(def);
        const float itemW = menuRect.w / static_cast<float>(columns);
        const int col = clampi(static_cast<int>((x - menuRect.x) / itemW), 0, columns - 1);
        const int row = clampi(static_cast<int>((y - menuRect.y) / kSelectorItemHeight), 0, rows - 1);
        const int item = col * rows + row;
        if (item >= def.count) {
            return true;
        }

        setParameter(def.index, static_cast<float>(item));
        openSelector_ = -1;
        repaint();
        return true;
    }

    [[nodiscard]] int selectorMenuColumnCount(const SelectorDef& def) const
    {
        return std::max(1, (def.count + kSelectorMenuMaxRows - 1) / kSelectorMenuMaxRows);
    }

    [[nodiscard]] int selectorMenuRowCount(const SelectorDef& def) const
    {
        const int columns = selectorMenuColumnCount(def);
        return (def.count + columns - 1) / columns;
    }

    [[nodiscard]] Rect selectorMenuRect(int selectorIndex) const
    {
        const SelectorDef& def = kSelectors[selectorIndex];
        const Rect& base = selectorRects_[selectorIndex];
        const int columns = selectorMenuColumnCount(def);
        const int rows = selectorMenuRowCount(def);
        const float itemW = std::max(base.w, 158.0f);
        const float menuW = itemW * static_cast<float>(columns);
        const float menuH = static_cast<float>(rows) * kSelectorItemHeight;
        const float windowW = static_cast<float>(getWidth());
        const float windowH = static_cast<float>(getHeight());
        const float margin = 14.0f;

        float menuX = clampf(base.x, margin, std::max(margin, windowW - margin - menuW));
        float menuY = base.y + base.h + 6.0f;
        if (menuY + menuH > windowH - margin) {
            menuY = base.y - menuH - 6.0f;
        }
        menuY = clampf(menuY, margin, std::max(margin, windowH - margin - menuH));
        return {menuX, menuY, menuW, menuH};
    }

    void syncActionCounter(uint32_t index, float value)
    {
        for (std::size_t i = 0; i < std::size(kButtons); ++i) {
            if (kButtons[i].index == index) {
                actionCounters_[i] = std::max(actionCounters_[i], clampi(static_cast<int>(std::lround(value)), 0, 1048576));
                return;
            }
        }
    }

    void triggerButton(int buttonIndex)
    {
        if (buttonIndex < 0 || buttonIndex >= static_cast<int>(std::size(kButtons))) {
            return;
        }

        const uint32_t index = kButtons[buttonIndex].index;
        int next = actionCounters_[static_cast<std::size_t>(buttonIndex)] + 1;
        if (next > 1048576) {
            next = 1;
        }
        actionCounters_[static_cast<std::size_t>(buttonIndex)] = next;

        const float value = static_cast<float>(next);
        editParameter(index, true);
        setParameterValue(index, value);
        editParameter(index, false);
        values_[index] = value;
        repaint();
    }

    void setParameter(uint32_t index, float value)
    {
        editParameter(index, true);
        setParameterValue(index, value);
        editParameter(index, false);
        values_[index] = value;
        repaint();
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BassgenUI)
};

UI* createUI()
{
    return new BassgenUI();
}

END_NAMESPACE_DISTRHO
