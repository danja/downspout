#include "downspout/dpf/MagnetoKit.hpp"

#include "bassgen_edit.hpp"
#include "bassgen_randomise.hpp"
#include "bassgen_selector_map.hpp"
#include "bassgen_strip.hpp"
#include "bassgen_scale_names.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

START_NAMESPACE_DISTRHO

namespace strip = downspout::bassgen::strip;

namespace {

// Must match BassgenPlugin.cpp.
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
    kParamSwing,
    kParamSlide,
    kParamGuideChannel,
    kParamKeyFollow,
    kParamRepeat,
    kParamKeyShift,
    kParamPlayStep,
    kParamStripLayout,
    kParamStrip0,
    kParamStripLast = kParamStrip0 + strip::kValueCount - 1,
    kParamGridEdit,   // above MagnetoUI's mirrored values: sent directly, never drawn
    kParamLock,       // above MagnetoUI's mirrored values: kept in lock_, drawn as the Lock button
    kParameterCount
};

constexpr kit::Accent kPatternAccent {120, 126, 170};  // slate violet
constexpr kit::Accent kLineAccent {198, 120, 64};      // copper
constexpr kit::Accent kFeelAccent {94, 158, 112};      // leaf green
constexpr kit::Accent kInputAccent {92, 140, 156};     // cold steel

constexpr int kActionNew = 1;
constexpr int kActionNotes = 2;
constexpr int kActionRhythm = 3;
constexpr int kActionDice = 4;
constexpr int kActionRandomise = 5;
constexpr int kActionLock = 6;

constexpr int kMaxCounter = 1048576;

struct Tables {
    std::array<kit::Range, kParameterCount> ranges {};
    std::array<float, kParameterCount> defaults {};
    Tables()
    {
        const auto set = [this](const uint32_t i, const float lo, const float hi, const bool integer, const float def) {
            ranges[i] = {lo, hi, integer};
            defaults[i] = def;
        };
        set(kParamRootNote, 0.0f, 127.0f, true, 36.0f);
        set(kParamScale, 0.0f, 22.0f, true, 2.0f);
        set(kParamGenre, 0.0f, 15.0f, true, 0.0f);
        set(kParamStyleMode, 0.0f, 5.0f, true, 0.0f);
        set(kParamChannel, 1.0f, 16.0f, true, 1.0f);
        set(kParamLengthBeats, 8.0f, 32.0f, true, 16.0f);
        set(kParamSubdivision, 0.0f, 4.0f, true, 1.0f);
        set(kParamDensity, 0.0f, 1.0f, false, 0.45f);
        set(kParamRegister, 0.0f, 3.0f, true, 1.0f);
        set(kParamHold, 0.0f, 1.0f, false, 0.35f);
        set(kParamAccent, 0.0f, 1.0f, false, 0.45f);
        set(kParamSeed, 1.0f, 65535.0f, true, 1.0f);
        set(kParamVary, 0.0f, 100.0f, true, 0.0f);
        set(kParamActionNew, 0.0f, static_cast<float>(kMaxCounter), true, 0.0f);
        set(kParamActionNotes, 0.0f, static_cast<float>(kMaxCounter), true, 0.0f);
        set(kParamActionRhythm, 0.0f, static_cast<float>(kMaxCounter), true, 0.0f);
        set(kParamFollowDodge, -100.0f, 100.0f, true, 0.0f);
        set(kParamListenChannel, 1.0f, 16.0f, true, 10.0f);
        set(kParamListenNote, 0.0f, 127.0f, true, 36.0f);
        set(kParamColor, 0.0f, 1.0f, false, 0.5f);
        set(kParamInputMatchMode, 0.0f, 2.0f, true, 0.0f);
        set(kParamInputSensitivity, 0.0f, 100.0f, true, 100.0f);
        set(kParamConductorChannel, 0.0f, 16.0f, true, 0.0f);
        set(kParamOffset, 0.0f, 1.0f, false, 0.0f);
        set(kParamConductorScene, 0.0f, 1.0f, true, 0.0f);
        set(kParamSwing, 0.0f, 100.0f, true, 0.0f);
        set(kParamSlide, 0.0f, 100.0f, true, 0.0f);
        set(kParamGuideChannel, 0.0f, 16.0f, true, 1.0f);
        set(kParamKeyFollow, 0.0f, 1.0f, true, 0.0f);
        set(kParamRepeat, 0.0f, 3.0f, true, 0.0f);
        set(kParamKeyShift, -5.0f, 6.0f, true, 0.0f);
        set(kParamPlayStep, -1.0f, 191.0f, true, -1.0f);
        set(kParamStripLayout, 0.0f, strip::kMaxLayoutValue, true, 0.0f);
        for (uint32_t i = kParamStrip0; i <= kParamStripLast; ++i)
            set(i, 0.0f, strip::kMaxPackedValue, true, 0.0f);
        set(kParamGridEdit, 0.0f, downspout::bassgen::edit::kMaxEditValue, true, 0.0f);
        set(kParamLock, 0.0f, 1.0f, true, 0.0f);
    }
};

const Tables& tables()
{
    static const Tables t;
    return t;
}

using downspout::bassgen::kScaleNames;
constexpr const char* kGenreNames[] = {
    "Techno", "Acid", "House", "Electro", "Dub", "Ambient", "Funk", "Sabbath",
    "Jazz", "Fugue", "Rock", "Moroder", "Descending", "Descend/bar", "Ascending", "Ascend/bar"};
constexpr const char* kStyleNames[] = {"Auto", "Straight", "Reel", "Waltz", "Jig", "Slip Jig"};
constexpr const char* kSubdivisionNames[] = {"1/8", "1/16", "1/16 triplet", "1/4", "1/4 triplet"};
constexpr const char* kMatchNames[] = {"Exact note", "Whole channel", "Any note"};
constexpr const char* kOffOn[] = {"Off", "On"};
constexpr const char* kRepeatNames[] = {"Auto", "Off", "1 bar", "2 bars"};

const char* pitchClassName(const int pc)
{
    static constexpr const char* kNames[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return kNames[(pc % 12 + 12) % 12];
}

std::string noteName(const int midi)
{
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%s%d", pitchClassName(midi), midi / 12 - 1);
    return buffer;
}

}  // namespace

class BassgenUI : public MagnetoUI {
public:
    BassgenUI() : MagnetoUI(tables().ranges.data(), kParameterCount, tables().defaults.data()) {}

protected:
    void parameterChanged(const uint32_t index, const float value) override
    {
        if (index >= kParamStrip0 && index <= kParamStripLast) {
            strip::decodeValue(cells_, static_cast<int>(index - kParamStrip0), value);
            repaint();
        } else if (index == kParamStripLayout) {
            layout_ = strip::decodeLayout(value);
            repaint();
        } else if (index == kParamLock) {
            lock_ = value >= 0.5f;
            repaint();
        }
        MagnetoUI::parameterChanged(index, value);
    }

    void onAction(const int id) override
    {
        // Locked, the drawing actions would do nothing audible (the processor ignores them): they are greyed out.
        if (lock_ && (id == kActionNew || id == kActionNotes || id == kActionRhythm || id == kActionRandomise))
            return;
        switch (id) {
        case kActionLock:
            lock_ = !lock_;
            editParameter(kParamLock, true);
            setParameterValue(kParamLock, lock_ ? 1.0f : 0.0f);
            editParameter(kParamLock, false);
            repaint();
            break;
        case kActionNew: bump(kParamActionNew); break;
        case kActionNotes: bump(kParamActionNotes); break;
        case kActionRhythm: bump(kParamActionRhythm); break;
        case kActionRandomise: randomise(); break;
        case kActionDice: {
            diceState_ = diceState_ * 1664525u + 1013904223u + static_cast<uint32_t>(intValue(kParamSeed));
            commit(kParamSeed, static_cast<float>(1u + (diceState_ >> 8) % 65535u));
            break;
        }
        default: break;
        }
    }

    bool onMouse(const MouseEvent& ev) override
    {
        const float mx = static_cast<float>(ev.pos.getX());
        const float my = static_cast<float>(ev.pos.getY());
        if (ev.press && ev.button == 1 && handleDropdownMouse(mx, my))
            return true;
        if (!ev.press && drag_ != Drag::none) {
            finishGridDrag();
            return true;
        }
        if (ev.press && openDropdown_ < 0 && (ev.button == 1 || ev.button == 2) && pressGrid(mx, my, ev.button == 2))
            return true;
        return MagnetoUI::onMouse(ev);
    }

    bool onMotion(const MotionEvent& ev) override
    {
        if (drag_ != Drag::none) {
            dragGrid(static_cast<float>(ev.pos.getX()), static_cast<float>(ev.pos.getY()));
            return true;
        }
        return MagnetoUI::onMotion(ev);
    }

    // The wheel steps a closed drop-down list.
    bool onScroll(const ScrollEvent& ev) override
    {
        if (openDropdown_ >= 0)
            return false;
        const float mx = static_cast<float>(ev.pos.getX());
        const float my = static_cast<float>(ev.pos.getY());
        for (std::size_t i = 0; i < dropdownCount_; ++i) {
            const Dropdown& d = dropdowns_[i];
            if (!d.box.contains(mx, my))
                continue;
            const int item = itemFor(d.parameter) + (ev.delta.getY() > 0.0f ? -1 : 1);
            const int count = itemCount(d.parameter);
            if (item >= 0 && item < count)
                commit(d.parameter, downspout::bassgen::selectorValueForItem(itemOffset(d.parameter), count, item));
            return true;
        }
        return false;
    }

    void onNanoDisplay() override
    {
        beginFrame();
        dropdownCount_ = 0;
        drawHeader("BassGen", DOWNSPOUT_PLUGIN_VERSION_STRING "  transport-synced bassline generator",
                   "Genre, Scale and Seed draw a looping line. Shape and feel controls re-fit it (move one back and it returns); "
                   "New and Randomise draw fresh material.");

        drawStripPanel({24.0f, 108.0f, 952.0f, 196.0f});

        const float y = 316.0f, h = 378.0f, gap = 12.0f;
        const float w = (952.0f - 2.0f * gap) / 3.0f;
        drawLinePanel({24.0f, y, w, h});
        drawFeelPanel({24.0f + w + gap, y, w, h});
        drawInputPanel({24.0f + 2.0f * (w + gap), y, w, h});
        drawOpenDropdown();
    }

private:
    strip::Cells cells_ {};
    strip::Layout layout_ {};
    uint32_t diceState_ = 0x9e3779b9u;
    bool lock_ = false;

    // Randomise: the core picks a new sound from the panel's values; each changed control is committed as an
    // ordinary parameter change (DPF's VST3 bridge drops trigger writes).
    void randomise()
    {
        namespace bg = downspout::bassgen;
        bg::Controls c;
        c.genre = static_cast<bg::GenreId>(intValue(kParamGenre));
        c.scale = static_cast<bg::ScaleId>(intValue(kParamScale));
        c.density = value(kParamDensity);
        c.hold = value(kParamHold);
        c.accent = value(kParamAccent);
        c.color = value(kParamColor);
        c.seed = static_cast<std::uint32_t>(intValue(kParamSeed));
        c.swing = value(kParamSwing) / 100.0f;
        c.slide = value(kParamSlide) / 100.0f;
        c.repeat = static_cast<bg::RepeatId>(intValue(kParamRepeat));
        diceState_ = diceState_ * 1664525u + 1013904223u;
        const bg::Controls r = bg::randomiseControls(c, diceState_ ^ (c.seed * 40503u));
        const auto send = [this](const uint32_t parameter, const float v) {
            if (std::fabs(value(parameter) - v) > 1.0e-6f)
                commit(parameter, v);
        };
        send(kParamGenre, static_cast<float>(static_cast<int>(r.genre)));
        send(kParamScale, static_cast<float>(static_cast<int>(r.scale)));
        send(kParamDensity, r.density);
        send(kParamHold, r.hold);
        send(kParamAccent, r.accent);
        send(kParamColor, r.color);
        send(kParamSeed, static_cast<float>(r.seed));
        send(kParamSwing, std::round(r.swing * 100.0f));
        send(kParamSlide, std::round(r.slide * 100.0f));
        send(kParamRepeat, static_cast<float>(static_cast<int>(r.repeat)));
    }

    // A counter parameter: any change is one press of the action.
    void bump(const uint32_t parameter)
    {
        const int next = intValue(parameter) >= kMaxCounter ? 1 : intValue(parameter) + 1;
        commit(parameter, static_cast<float>(next));
    }

    // ---- Grid editing ----------------------------------------------------------------------------------------
    // Edits go to the processor as Grid Edit values (bassgen_edit.hpp); the strip it reports back shows them.

    struct GridGeometry {
        bool valid = false;
        Rect area {};
        int steps = 0;
        int bottom = 0;
        int top = 0;
        float stepW = 1.0f;
        float rowH = 1.0f;
    };
    enum class Drag { none, create, move };

    GridGeometry grid_ {};
    Drag drag_ = Drag::none;
    int dragStep_ = 0;      // the start step of the note being edited
    int dragNote_ = 0;      // its displayed pitch
    int dragLength_ = 0;    // create: the length last sent
    bool dragMoved_ = false;

    [[nodiscard]] int gridStep(const float mx) const
    {
        return std::clamp(static_cast<int>(std::floor((mx - grid_.area.x) / grid_.stepW)), 0, grid_.steps - 1);
    }

    [[nodiscard]] int gridNote(const float my) const
    {
        return std::clamp(grid_.top - static_cast<int>(std::floor((my - grid_.area.y) / grid_.rowH)), grid_.bottom, grid_.top);
    }

    // The strip shows notes as played (key follow shifts them); the pattern stores them unshifted.
    void sendGridEdit(const int step, const int shownNote, const int length)
    {
        const int note = std::clamp(shownNote - intValue(kParamKeyShift), 0, 127);
        setParameterValue(kParamGridEdit, downspout::bassgen::edit::encode({step, note, length}));
    }

    bool pressGrid(const float mx, const float my, const bool remove)
    {
        if (!grid_.valid || !grid_.area.contains(mx, my))
            return false;
        const int step = gridStep(mx);
        const int note = gridNote(my);
        const std::uint8_t cell = cells_[static_cast<std::size_t>(step)];
        const bool onNote = strip::cellNote(cell) >= 0 && strip::cellNote(cell) == note;
        int onset = step;
        if (onNote) {   // the start of the run this step belongs to
            while (onset > 0 && !strip::cellOnset(cells_[static_cast<std::size_t>(onset)]) &&
                   strip::cellNote(cells_[static_cast<std::size_t>(onset - 1)]) == note)
                --onset;
        }
        if (remove) {
            if (onNote) {
                editParameter(kParamGridEdit, true);
                sendGridEdit(onset, note, downspout::bassgen::edit::kRemove);
                editParameter(kParamGridEdit, false);
            }
            return true;
        }
        editParameter(kParamGridEdit, true);
        dragMoved_ = false;
        dragNote_ = note;
        if (onNote) {
            drag_ = Drag::move;
            dragStep_ = onset;
        } else {
            drag_ = Drag::create;
            dragStep_ = step;
            dragLength_ = 1;
            sendGridEdit(step, note, downspout::bassgen::edit::kKeepLength);
        }
        repaint();
        return true;
    }

    void dragGrid(const float mx, const float my)
    {
        if (drag_ == Drag::move) {
            const int note = gridNote(my);
            if (note != dragNote_) {
                dragNote_ = note;
                dragMoved_ = true;
                sendGridEdit(dragStep_, note, downspout::bassgen::edit::kKeepLength);
            }
        } else if (drag_ == Drag::create) {
            const int length = std::max(1, gridStep(mx) - dragStep_ + 1);
            if (length != dragLength_) {
                dragLength_ = length;
                sendGridEdit(dragStep_, dragNote_, length);
            }
        }
    }

    void finishGridDrag()
    {
        if (drag_ == Drag::move && !dragMoved_)
            sendGridEdit(dragStep_, dragNote_, downspout::bassgen::edit::kRemove);   // a click on a note removes it
        drag_ = Drag::none;
        editParameter(kParamGridEdit, false);
        repaint();
    }

    // ---- Pattern strip ---------------------------------------------------------------------------------------

    void drawStripPanel(const Rect b)
    {
        const int steps = std::clamp(layout_.patternSteps, 0, static_cast<int>(cells_.size()));
        const int perBeat = std::max(1, layout_.stepsPerBeat);
        const int perBar = std::max(perBeat, layout_.stepsPerBar);
        const int playing = intValue(kParamPlayStep);
        char right[96];
        if (steps > 0) {
            const int beats = steps / perBeat;
            const int bars = steps / perBar;
            if (steps % perBar == 0)
                std::snprintf(right, sizeof(right), "%d bar%s, %d steps%s%s", bars, bars == 1 ? "" : "s", steps,
                              lock_ ? "  |  locked" : "", playing >= 0 ? "  |  playing" : "  |  stopped");
            else
                std::snprintf(right, sizeof(right), "%d beats, %d steps%s%s", beats, steps, lock_ ? "  |  locked" : "",
                              playing >= 0 ? "  |  playing" : "  |  stopped");
        } else {
            std::snprintf(right, sizeof(right), "no pattern yet");
        }
        drawPanel(b, "PATTERN", kPatternAccent, right);

        const float buttonW = 112.0f;
        const Rect roll {b.x + 14.0f, b.y + 44.0f, b.w - 28.0f - buttonW - 14.0f, b.h - 74.0f};
        drawPlotFrame(roll);
        drawRoll(roll, steps, perBeat, perBar, playing);
        if (steps > 0)
            label(roll.x, roll.y + roll.h + 5.0f,
                  lock_ ? "Locked: controls, New and Vary leave the line alone. Click empty grid: add a note, drag right to "
                          "lengthen. Click a note: remove; drag it: re-pitch."
                        : "Click empty grid: add a note, drag right to lengthen. Click a note: remove; drag it: re-pitch. "
                          "Edits last until the line is redrawn (Lock keeps them).",
                  true, 10.5f);

        // The button column runs past the roll into the hint row: New, New notes, New rhythm, Randomise, Lock.
        const float bx = roll.x + roll.w + 14.0f;
        const float bh = 24.0f, pitch = (roll.h + 22.0f - bh) / 4.0f;
        setDim(lock_);
        drawButton(kActionNew, "New", {bx, roll.y, buttonW, bh}, kPatternAccent);
        drawButton(kActionNotes, "New notes", {bx, roll.y + pitch, buttonW, bh}, kPatternAccent, false);
        drawButton(kActionRhythm, "New rhythm", {bx, roll.y + 2.0f * pitch, buttonW, bh}, kPatternAccent, false);
        drawButton(kActionRandomise, "Randomise", {bx, roll.y + 3.0f * pitch, buttonW, bh}, kLineAccent);
        setDim(false);
        drawButton(kActionLock, lock_ ? "Locked" : "Lock", {bx, roll.y + 4.0f * pitch, buttonW, bh}, kInputAccent, lock_);
    }

    void drawRoll(const Rect roll, const int steps, const int perBeat, const int perBar, const int playing)
    {
        const auto& t = theme();
        grid_.valid = false;
        if (steps <= 0) {
            label(roll.x + roll.w * 0.5f, roll.y + roll.h * 0.5f, "Start the host transport: the line is drawn on the first play.", true, 12.0f,
                  ALIGN_CENTER | ALIGN_MIDDLE);
            return;
        }

        int low = 127, high = 0;
        for (int s = 0; s < steps; ++s) {
            const int note = strip::cellNote(cells_[static_cast<std::size_t>(s)]);
            if (note < 0)
                continue;
            low = std::min(low, note);
            high = std::max(high, note);
        }
        if (low > high) {
            low = 36;
            high = 48;
        }
        // At least an octave, centred on the notes used; held still while a grid edit is dragged.
        const int span = std::max(12, high - low);
        int bottom = std::max(0, low - (span - (high - low)) / 2 - 1);
        int top = std::min(127, bottom + span + 2);
        if (drag_ != Drag::none) {
            bottom = grid_.bottom;
            top = grid_.top;
        }

        const float labelW = 34.0f;
        const Rect area {roll.x + labelW, roll.y + 6.0f, roll.w - labelW - 6.0f, roll.h - 12.0f};
        const float stepW = area.w / static_cast<float>(steps);
        const float rowH = area.h / static_cast<float>(top - bottom + 1);
        const auto yFor = [&](const int note) { return area.y + static_cast<float>(top - note) * rowH; };
        grid_ = {true, area, steps, bottom, top, stepW, rowH};

        // Octave guides on every C, named, and the lowest and highest notes played named too.
        if (low <= high && low % 12 != 0)
            label(roll.x + 6.0f, yFor(low) + rowH * 0.5f, noteName(low).c_str(), true, 10.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        if (high > low && high % 12 != 0 && yFor(low) - yFor(high) > 10.0f)
            label(roll.x + 6.0f, yFor(high) + rowH * 0.5f, noteName(high).c_str(), true, 10.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        for (int n = bottom; n <= top; ++n) {
            if (((n % 12) + 12) % 12 != 0)
                continue;
            beginPath();
            sc(t.border);
            strokeWidth(1.0f);
            moveTo(area.x, yFor(n) + rowH * 0.5f);
            lineTo(area.x + area.w, yFor(n) + rowH * 0.5f);
            stroke();
            label(roll.x + 6.0f, yFor(n) + rowH * 0.5f, noteName(n).c_str(), true, 10.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        }
        // Beat and bar lines.
        for (int s = 0; s <= steps; s += perBeat) {
            const bool bar = s % perBar == 0;
            beginPath();
            if (bar)
                sc(t.textDim);
            else
                sc(t.border);
            strokeWidth(bar ? 1.2f : 1.0f);
            moveTo(area.x + static_cast<float>(s) * stepW, area.y);
            lineTo(area.x + static_cast<float>(s) * stepW, area.y + area.h);
            stroke();
        }
        // The playing step.
        if (playing >= 0 && playing < steps) {
            beginPath();
            fillColor(255, 255, 255, 28);
            rect(area.x + static_cast<float>(playing) * stepW, area.y, stepW, area.h);
            fill();
        }
        // Notes: each run from an onset to the last step it holds is one bar; slides and ties join up.
        int s = 0;
        while (s < steps) {
            const std::uint8_t cell = cells_[static_cast<std::size_t>(s)];
            const int note = strip::cellNote(cell);
            if (note < 0) {
                ++s;
                continue;
            }
            int end = s + 1;
            while (end < steps && strip::cellNote(cells_[static_cast<std::size_t>(end)]) == note &&
                   !strip::cellOnset(cells_[static_cast<std::size_t>(end)]))
                ++end;
            const bool sounding = playing >= s && playing < end;
            const float x = area.x + static_cast<float>(s) * stepW + 1.0f;
            const float w = std::max(2.0f, static_cast<float>(end - s) * stepW - 2.0f);
            const float y = yFor(note) + 1.0f;
            const float h = std::max(3.0f, rowH - 2.0f);
            beginPath();
            fillColor(kLineAccent.r, kLineAccent.g, kLineAccent.b, sounding ? 255 : 210);
            roundedRect(x, y, w, h, 2.0f);
            fill();
            if (strip::cellOnset(cell)) {
                beginPath();
                fillColor(250, 248, 242, 230);
                rect(x, y, std::min(2.0f, w * 0.3f), h);
                fill();
            }
            s = end;
        }
    }

    // ---- Panels ----------------------------------------------------------------------------------------------

    [[nodiscard]] static Rect cellOf(const Rect panel, const int column, const int row)
    {
        const float colW = (panel.w - 28.0f - 12.0f) * 0.5f;
        return {panel.x + 14.0f + static_cast<float>(column) * (colW + 12.0f), panel.y + 46.0f + static_cast<float>(row) * 54.0f, colW, 40.0f};
    }

    [[nodiscard]] static Rect wideCellOf(const Rect panel, const int row)
    {
        Rect r = cellOf(panel, 0, row);
        r.w = panel.w - 28.0f;
        return r;
    }

    void drawLinePanel(const Rect b)
    {
        drawPanel(b, "LINE", kLineAccent, "what is drawn");
        char buf[48];
        drawDropdown(kParamGenre, "Genre", cellOf(b, 0, 0));
        drawDropdown(kParamScale, "Scale", cellOf(b, 1, 0));
        drawDropdown(kParamStyleMode, "Style (meter feel)", cellOf(b, 0, 1));
        drawDropdown(kParamSubdivision, "Step grid", cellOf(b, 1, 1));

        const std::string root = noteName(intValue(kParamRootNote));
        std::snprintf(buf, sizeof(buf), "%s (%d)", root.c_str(), intValue(kParamRootNote));
        drawSlider(kParamRootNote, "Root", buf, cellOf(b, 0, 2), kLineAccent);
        std::snprintf(buf, sizeof(buf), "%d beats", intValue(kParamLengthBeats));
        drawSlider(kParamLengthBeats, "Length", buf, cellOf(b, 1, 2), kLineAccent);

        const int reg = intValue(kParamRegister);
        std::snprintf(buf, sizeof(buf), reg == 0 ? "Root octave" : "+%d octave%s", reg, reg == 1 ? "" : "s");
        drawStepper(kParamRegister, "Register", buf, cellOf(b, 0, 3));

        Rect seed = cellOf(b, 1, 3);
        seed.w -= 48.0f;
        std::snprintf(buf, sizeof(buf), "%d", intValue(kParamSeed));
        drawStepper(kParamSeed, "Seed", buf, seed);
        drawButton(kActionDice, "Dice", {seed.x + seed.w + 6.0f, seed.y + 15.0f, 42.0f, 22.0f}, kLineAccent, false);

        const int vary = intValue(kParamVary);
        if (vary == 0)
            std::snprintf(buf, sizeof(buf), "Off");
        else
            std::snprintf(buf, sizeof(buf), "%d%% a loop", vary);
        drawSlider(kParamVary, "Vary (mutate each loop)", buf, wideCellOf(b, 4), kLineAccent);

        drawDropdown(kParamChannel, "MIDI output channel", wideCellOf(b, 5));
    }

    void drawFeelPanel(const Rect b)
    {
        drawPanel(b, "SHAPE AND FEEL", kFeelAccent, "re-fits the same line");
        char buf[48];
        const auto percent = [&buf](const float v) {
            std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::lround(v * 100.0f)));
            return buf;
        };
        drawSlider(kParamDensity, "Density", percent(value(kParamDensity)), cellOf(b, 0, 0), kFeelAccent);
        drawSlider(kParamHold, "Hold (length)", percent(value(kParamHold)), cellOf(b, 1, 0), kFeelAccent);
        drawSlider(kParamAccent, "Accent", percent(value(kParamAccent)), cellOf(b, 0, 1), kFeelAccent);
        drawSlider(kParamColor, "Color (passing)", percent(value(kParamColor)), cellOf(b, 1, 1), kFeelAccent);

        const int subdivision = intValue(kParamSubdivision);
        const bool swingApplies = subdivision == 0 || subdivision == 1;   // 1/8 and 1/16
        const int swing = intValue(kParamSwing);
        if (!swingApplies)
            std::snprintf(buf, sizeof(buf), "n/a on this grid");
        else if (swing == 0)
            std::snprintf(buf, sizeof(buf), "Straight");
        else
            std::snprintf(buf, sizeof(buf), "%d%%", swing);
        setDim(!swingApplies);
        drawSlider(kParamSwing, "Swing", buf, cellOf(b, 0, 2), kFeelAccent);
        setDim(false);

        const int slide = intValue(kParamSlide);
        if (slide == 0)
            std::snprintf(buf, sizeof(buf), "Off");
        else
            std::snprintf(buf, sizeof(buf), "%d%% of notes", slide);
        drawSlider(kParamSlide, "Slide (legato)", buf, cellOf(b, 1, 2), kFeelAccent);

        std::snprintf(buf, sizeof(buf), "%.2f beat", static_cast<double>(value(kParamOffset)));
        drawSlider(kParamOffset, "Offset (delay)", buf, cellOf(b, 0, 3), kFeelAccent);
        drawDropdown(kParamRepeat, "Repeat (riff cell)", cellOf(b, 1, 3));

        const float ty = b.y + 46.0f + 4.0f * 54.0f + 4.0f;
        label(b.x + 14.0f, ty, "Accent changes only velocities, Hold only lengths;", true, 11.0f);
        label(b.x + 14.0f, ty + 15.0f, "Density draws a new rhythm, Color new turns.", true, 11.0f);
        label(b.x + 14.0f, ty + 34.0f, "Repeat loops a 1- or 2-bar riff with a turnaround", true, 11.0f);
        label(b.x + 14.0f, ty + 49.0f, "into bar 1 (Auto: riff genres only). Slide overlaps", true, 11.0f);
        label(b.x + 14.0f, ty + 64.0f, "notes so a legato mono synth glides.", true, 11.0f);
    }

    void drawInputPanel(const Rect b)
    {
        drawPanel(b, "MIDI INPUT", kInputAccent, "follow, key, conductor");
        char buf[48];
        const int fd = intValue(kParamFollowDodge);
        if (fd == 0)
            std::snprintf(buf, sizeof(buf), "Off");
        else
            std::snprintf(buf, sizeof(buf), "%s %d%%", fd > 0 ? "Follow" : "Dodge", std::abs(fd));
        const Rect fdCell = cellOf(b, 0, 0);
        drawSlider(kParamFollowDodge, "Follow/Dodge", buf, fdCell, kInputAccent);
        // Bipolar: the centre is Off, left dodges, right follows.
        beginPath();
        sc(theme().textPrimary);
        strokeWidth(2.0f);
        moveTo(fdCell.x + fdCell.w * 0.5f, fdCell.y + 14.0f);
        lineTo(fdCell.x + fdCell.w * 0.5f, fdCell.y + 30.0f);
        stroke();
        label(fdCell.x, fdCell.y + 30.0f, "dodge", true, 9.5f);
        label(fdCell.x + fdCell.w, fdCell.y + 30.0f, "follow", true, 9.5f, ALIGN_RIGHT | ALIGN_TOP);

        const bool followOff = fd == 0;
        setDim(followOff);
        std::snprintf(buf, sizeof(buf), "%d%%", intValue(kParamInputSensitivity));
        drawSlider(kParamInputSensitivity, "Sensitivity", buf, cellOf(b, 1, 0), kInputAccent);
        drawDropdown(kParamInputMatchMode, "Listen for", cellOf(b, 0, 1));
        drawDropdown(kParamListenChannel, "Listen channel", cellOf(b, 1, 1));
        setDim(followOff || intValue(kParamInputMatchMode) != 0);
        const std::string listen = noteName(intValue(kParamListenNote));
        std::snprintf(buf, sizeof(buf), "%s (%d)", listen.c_str(), intValue(kParamListenNote));
        drawSlider(kParamListenNote, "Listen note", buf, cellOf(b, 0, 2), kInputAccent);
        setDim(false);

        drawDropdown(kParamGuideChannel, "Guide channel", cellOf(b, 1, 2));

        const bool guideOff = intValue(kParamGuideChannel) == 0;
        setDim(guideOff);
        const Rect key = cellOf(b, 0, 3);
        label(key.x, key.y, "Key follow");
        drawSegments(kParamKeyFollow, kOffOn, 2, {key.x, key.y + 15.0f, key.w, 22.0f}, kInputAccent);
        const Rect shift = cellOf(b, 1, 3);
        label(shift.x, shift.y, "Playing in");
        if (intValue(kParamKeyFollow) != 0) {
            const int semis = intValue(kParamKeyShift);
            std::snprintf(buf, sizeof(buf), "%s  (%+d st)", pitchClassName(intValue(kParamRootNote) + semis), semis);
        } else {
            std::snprintf(buf, sizeof(buf), "%s  (Root)", pitchClassName(intValue(kParamRootNote)));
        }
        label(shift.x, shift.y + 19.0f, buf, false, 13.0f);
        setDim(false);

        drawDropdown(kParamConductorChannel, "Conductor channel", cellOf(b, 0, 4));
        setDim(intValue(kParamConductorChannel) == 0);
        const Rect scene = cellOf(b, 1, 4);
        label(scene.x, scene.y, "Scene CC 20 to Color");
        drawSegments(kParamConductorScene, kOffOn, 2, {scene.x, scene.y + 15.0f, scene.w, 22.0f}, kInputAccent);
        setDim(false);

        const float ty = b.y + 46.0f + 5.0f * 54.0f + 2.0f;
        label(b.x + 14.0f, ty, "Guide-channel notes pull Follow toward their pitch;", true, 10.5f);
        label(b.x + 14.0f, ty + 14.0f, "Key follow moves Root to its lowest held note.", true, 10.5f);
        label(b.x + 14.0f, ty + 28.0f, "Conductor: CC 21 density, 22 accent, 23 vary, 24 new.", true, 10.5f);
    }

    // ---- Drop-down lists (the kit has none; this follows markov's) --------------------------------------------

    struct Dropdown {
        uint32_t parameter = 0;
        Rect box {};
    };
    std::array<Dropdown, 16> dropdowns_ {};
    std::size_t dropdownCount_ = 0;
    int openDropdown_ = -1;

    static int itemCount(const uint32_t parameter)
    {
        switch (parameter) {
        case kParamScale: return static_cast<int>(std::size(kScaleNames));
        case kParamGenre: return static_cast<int>(std::size(kGenreNames));
        case kParamStyleMode: return static_cast<int>(std::size(kStyleNames));
        case kParamSubdivision: return static_cast<int>(std::size(kSubdivisionNames));
        case kParamInputMatchMode: return static_cast<int>(std::size(kMatchNames));
        case kParamRepeat: return static_cast<int>(std::size(kRepeatNames));
        case kParamChannel:
        case kParamListenChannel: return 16;
        case kParamConductorChannel:
        case kParamGuideChannel: return 17;
        default: return 1;
        }
    }

    // The parameter value of the first item: MIDI channel lists without Off start at 1.
    static int itemOffset(const uint32_t parameter)
    {
        return parameter == kParamChannel || parameter == kParamListenChannel ? downspout::bassgen::kMidiChannelSelectorFirstValue : 0;
    }

    [[nodiscard]] int itemFor(const uint32_t parameter) const
    {
        return downspout::bassgen::selectorItemForValue(itemOffset(parameter), itemCount(parameter), value(parameter));
    }

    static const char* itemText(const uint32_t parameter, const int index, char* buffer, const std::size_t size)
    {
        const auto pick = [index](const auto& names) -> const char* {
            return names[std::clamp(index, 0, static_cast<int>(std::size(names)) - 1)];
        };
        switch (parameter) {
        case kParamScale: return pick(kScaleNames);
        case kParamGenre: return pick(kGenreNames);
        case kParamStyleMode: return pick(kStyleNames);
        case kParamSubdivision: return pick(kSubdivisionNames);
        case kParamInputMatchMode: return pick(kMatchNames);
        case kParamRepeat: return pick(kRepeatNames);
        case kParamConductorChannel:
        case kParamGuideChannel:
            if (index == 0)
                return "Off";
            break;
        default: break;
        }
        std::snprintf(buffer, size, "Ch %d", index + itemOffset(parameter));
        return buffer;
    }

    void drawDropdown(const uint32_t parameter, const char* name, const Rect b)
    {
        const auto& t = theme();
        label(b.x, b.y, name);
        const Rect box {b.x, b.y + 15.0f, b.w, 22.0f};
        char buffer[16];
        beginPath();
        fc(t.buttonFace);
        roundedRect(box.x, box.y, box.w, box.h, laf::kRadiusSmall);
        fill();
        beginPath();
        sc(t.border);
        strokeWidth(1.0f);
        roundedRect(box.x, box.y, box.w, box.h, laf::kRadiusSmall);
        stroke();
        fc(t.textPrimary);
        fontSize(12.0f);
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        text(box.x + 8.0f, box.y + box.h * 0.5f, itemText(parameter, itemFor(parameter), buffer, sizeof(buffer)), nullptr);
        fc(t.textDim);
        textAlign(ALIGN_RIGHT | ALIGN_MIDDLE);
        text(box.x + box.w - 8.0f, box.y + box.h * 0.5f, "v", nullptr);
        if (dropdownCount_ < dropdowns_.size())
            dropdowns_[dropdownCount_++] = {parameter, box};
    }

    [[nodiscard]] static int columnsFor(const int count) { return count > 12 ? 2 : 1; }

    [[nodiscard]] Rect dropdownPopup(const Dropdown& d) const
    {
        const int count = itemCount(d.parameter);
        const int columns = columnsFor(count);
        const int rows = (count + columns - 1) / columns;
        const float columnW = std::max(d.box.w, 120.0f);
        const float w = columnW * static_cast<float>(columns);
        const float h = 24.0f * static_cast<float>(rows) + 8.0f;
        const float x = std::clamp(d.box.x, 8.0f, static_cast<float>(getWidth()) - w - 8.0f);
        const float below = d.box.y + d.box.h + 3.0f;
        const float y = below + h <= static_cast<float>(getHeight()) - 8.0f ? below : std::max(8.0f, d.box.y - 3.0f - h);
        return {x, y, w, h};
    }

    void drawOpenDropdown()
    {
        if (openDropdown_ < 0 || openDropdown_ >= static_cast<int>(dropdownCount_))
            return;
        const auto& t = theme();
        const Dropdown& d = dropdowns_[static_cast<std::size_t>(openDropdown_)];
        const Rect popup = dropdownPopup(d);
        const int count = itemCount(d.parameter);
        const int columns = columnsFor(count);
        const int rows = (count + columns - 1) / columns;
        const float columnW = popup.w / static_cast<float>(columns);
        const int selected = itemFor(d.parameter);

        beginPath();
        fc(t.surface);
        roundedRect(popup.x, popup.y, popup.w, popup.h, laf::kRadiusSmall);
        fill();
        beginPath();
        sc(t.border);
        strokeWidth(1.0f);
        roundedRect(popup.x, popup.y, popup.w, popup.h, laf::kRadiusSmall);
        stroke();

        char buffer[16];
        fontSize(12.0f);
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        for (int i = 0; i < count; ++i) {
            const Rect item {popup.x + static_cast<float>(i / rows) * columnW + 4.0f, popup.y + 4.0f + static_cast<float>(i % rows) * 24.0f,
                             columnW - 8.0f, 24.0f};
            if (i == selected) {
                beginPath();
                fillColor(kPatternAccent.r, kPatternAccent.g, kPatternAccent.b, 255);
                roundedRect(item.x, item.y + 1.0f, item.w, item.h - 2.0f, 4.0f);
                fill();
                fillColor(250, 248, 242, 255);
            } else {
                fc(t.textPrimary);
            }
            text(item.x + 8.0f, item.y + item.h * 0.5f, itemText(d.parameter, i, buffer, sizeof(buffer)), nullptr);
        }
    }

    // A click while a list is open picks an item or closes it; a click on a closed box opens its list.
    bool handleDropdownMouse(const float mx, const float my)
    {
        if (openDropdown_ >= 0 && openDropdown_ < static_cast<int>(dropdownCount_)) {
            const Dropdown d = dropdowns_[static_cast<std::size_t>(openDropdown_)];
            const Rect popup = dropdownPopup(d);
            openDropdown_ = -1;
            if (popup.contains(mx, my)) {
                const int count = itemCount(d.parameter);
                const int columns = columnsFor(count);
                const int rows = (count + columns - 1) / columns;
                const float columnW = popup.w / static_cast<float>(columns);
                const int column = std::clamp(static_cast<int>((mx - popup.x) / columnW), 0, columns - 1);
                const int row = std::clamp(static_cast<int>((my - popup.y - 4.0f) / 24.0f), 0, rows - 1);
                const int index = column * rows + row;
                if (index < count)
                    commit(d.parameter, downspout::bassgen::selectorValueForItem(itemOffset(d.parameter), count, index));
            }
            repaint();
            return true;  // the click that closes a list does nothing else
        }
        for (std::size_t i = 0; i < dropdownCount_; ++i) {
            if (dropdowns_[i].box.contains(mx, my)) {
                openDropdown_ = static_cast<int>(i);
                repaint();
                return true;
            }
        }
        return false;
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(BassgenUI)
};

UI* createUI()
{
    return new BassgenUI();
}

END_NAMESPACE_DISTRHO
