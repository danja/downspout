#include "downspout/dpf/MagnetoKit.hpp"

#include "melgen_edit.hpp"
#include "melgen_randomise.hpp"
#include "melgen_strip.hpp"
#include "melgen_scale_names.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <string>

START_NAMESPACE_DISTRHO

namespace strip = downspout::melgen::strip;

namespace {

// Must match MelgenPlugin.cpp.
enum ParameterIndex : uint32_t {
    kParamRootNote = 0,
    kParamScale,
    kParamChannel,
    kParamLengthBeats,
    kParamPhraseLength,
    kParamSubdivision,
    kParamPeriod,
    kParamContour,
    kParamAnswer,
    kParamDensity,
    kParamRegister,
    kParamHold,
    kParamAccent,
    kParamStructure,
    kParamRange,
    kParamLeap,
    kParamRest,
    kParamCadence,
    kParamSeed,
    kParamVary,
    kParamActionNew,
    kParamActionNotes,
    kParamActionRhythm,
    kParamFollow,
    kParamColor,
    kParamConductorChannel,
    kParamInertia,
    kParamHarmony,
    kParamProgression,
    kParamPlayStep,
    kParamStripLayout,
    kParamStrip0,
    kParamStripLast = kParamStrip0 + strip::kValueCount - 1,
    kParamGridEdit,   // above MagnetoUI's mirrored values: sent directly, never drawn
    kParamLock,       // above MagnetoUI's mirrored values: kept in lock_, drawn as the Lock button
    kParameterCount
};

constexpr kit::Accent kMelodyAccent {120, 126, 170};  // slate violet
constexpr kit::Accent kLineAccent {198, 120, 64};     // copper
constexpr kit::Accent kShapeAccent {94, 158, 112};    // leaf green
constexpr kit::Accent kFormAccent {92, 140, 156};     // cold steel

constexpr int kActionNew = 1;
constexpr int kActionNotes = 2;
constexpr int kActionRhythm = 3;
constexpr int kActionRandomise = 4;
constexpr int kActionDice = 5;
constexpr int kActionLock = 6;

// New/Notes/Rhythm are request counters, not triggers: DPF's VST3 bridge drops trigger writes.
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
        const downspout::melgen::Controls d;
        set(kParamRootNote, 0.0f, 127.0f, true, static_cast<float>(d.rootNote));
        set(kParamScale, 0.0f, static_cast<float>(static_cast<int>(downspout::melgen::ScaleId::count) - 1), true, 0.0f);
        set(kParamChannel, 1.0f, 16.0f, true, 1.0f);
        set(kParamLengthBeats, static_cast<float>(downspout::melgen::kMinLengthBeats), static_cast<float>(downspout::melgen::kMaxLengthBeats),
            true, static_cast<float>(d.lengthBeats));
        set(kParamPhraseLength, 1.0f, 8.0f, true, static_cast<float>(d.phraseLengthBars));
        set(kParamSubdivision, 0.0f, 3.0f, true, 1.0f);
        set(kParamPeriod, 0.0f, 5.0f, true, 4.0f);
        set(kParamContour, 0.0f, 5.0f, true, 4.0f);
        set(kParamAnswer, 0.0f, 5.0f, true, 0.0f);
        set(kParamDensity, 0.0f, 1.0f, false, d.density);
        set(kParamRegister, 0.0f, 4.0f, true, static_cast<float>(d.reg));
        set(kParamHold, 0.0f, 1.0f, false, d.hold);
        set(kParamAccent, 0.0f, 1.0f, false, d.accent);
        set(kParamStructure, 0.0f, 1.0f, false, d.structure);
        set(kParamRange, 0.0f, 1.0f, false, d.range);
        set(kParamLeap, 0.0f, 1.0f, false, d.leap);
        set(kParamRest, 0.0f, 1.0f, false, d.rest);
        set(kParamCadence, 0.0f, 1.0f, false, d.cadence);
        set(kParamSeed, 1.0f, 65535.0f, true, 1.0f);
        set(kParamVary, 0.0f, 100.0f, false, 0.0f);
        set(kParamActionNew, 0.0f, static_cast<float>(kMaxCounter), true, 0.0f);
        set(kParamActionNotes, 0.0f, static_cast<float>(kMaxCounter), true, 0.0f);
        set(kParamActionRhythm, 0.0f, static_cast<float>(kMaxCounter), true, 0.0f);
        set(kParamFollow, 0.0f, 1.0f, false, 0.0f);
        set(kParamColor, 0.0f, 1.0f, false, d.color);
        set(kParamConductorChannel, 0.0f, 16.0f, true, 0.0f);
        set(kParamInertia, 0.0f, 1.0f, false, 0.0f);
        set(kParamHarmony, 0.0f, 1.0f, false, 0.0f);
        set(kParamProgression, 0.0f, static_cast<float>(downspout::melgen::kProgressionCount - 1), true, 0.0f);
        set(kParamPlayStep, -1.0f, 383.0f, true, -1.0f);
        set(kParamStripLayout, 0.0f, strip::kMaxLayoutValue, true, 0.0f);
        for (uint32_t i = kParamStrip0; i <= kParamStripLast; ++i)
            set(i, 0.0f, strip::kMaxPackedValue, true, 0.0f);
        set(kParamGridEdit, 0.0f, downspout::melgen::edit::kMaxEditValue, true, 0.0f);
        set(kParamLock, 0.0f, 1.0f, true, 0.0f);
    }
};

const Tables& tables()
{
    static const Tables t;
    return t;
}

using downspout::melgen::kScaleNames;
constexpr const char* kSubdivisionNames[] = {"1/8", "1/16", "1/16 triplet", "1/4"};
constexpr const char* kPeriodNames[] = {"Free", "A A", "A B", "A A'", "Call / answer", "A B A"};
constexpr const char* kContourNames[] = {"Wander", "Flat", "Rise", "Fall", "Arch", "Inverted arch"};
constexpr const char* kAnswerNames[] = {"Related", "Same", "Transpose", "Invert", "Compress", "Expand"};
// Must match kProgressions in melgen_pattern.cpp.
constexpr const char* kProgressionNames[] = {"I IV V I", "I vi IV V", "I V vi IV", "ii V I I", "I IV I V", "vi IV I V"};
constexpr const char* kProgressionChords[][4] = {
    {"I", "IV", "V", "I"}, {"I", "vi", "IV", "V"}, {"I", "V", "vi", "IV"},
    {"ii", "V", "I", "I"}, {"I", "IV", "I", "V"}, {"vi", "IV", "I", "V"}};
static_assert(std::size(kProgressionNames) == downspout::melgen::kProgressionCount);
static_assert(std::size(kProgressionChords) == downspout::melgen::kProgressionCount);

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

class MelgenUI : public MagnetoUI {
public:
    MelgenUI() : MagnetoUI(tables().ranges.data(), kParameterCount, tables().defaults.data()) {}

protected:
    void parameterChanged(const uint32_t index, const float value) override
    {
        if (index >= kParamStrip0 && index <= kParamStripLast) {
            strip::decodeValue(cells_, static_cast<int>(index - kParamStrip0), value);
            repaint();
            return;
        }
        if (index == kParamStripLayout)
            layout_ = strip::decodeLayout(value);
        if (index == kParamLock) {
            lock_ = value >= 0.5f;
            repaint();
            return;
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
        case kActionDice:
            diceState_ = diceState_ * 1664525u + 1013904223u + static_cast<uint32_t>(intValue(kParamSeed));
            commit(kParamSeed, static_cast<float>(1u + (diceState_ >> 8) % 65535u));
            break;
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
            if (item >= 0 && item < itemCount(d.parameter))
                commit(d.parameter, static_cast<float>(item + itemOffset(d.parameter)));
            return true;
        }
        return false;
    }

    void onNanoDisplay() override
    {
        beginFrame();
        dropdownCount_ = 0;
        drawHeader("MelGen", DOWNSPOUT_PLUGIN_VERSION_STRING "  phrase-aware melody generator",
                   "Scale, Period and Seed draw a looping melody. Shape controls re-fit it (move one back and it returns); "
                   "New notes keeps the rhythm, New rhythm the tune.");

        drawMelodyPanel({24.0f, 108.0f, 952.0f, 196.0f});

        const float y = 316.0f, h = 404.0f, gap = 12.0f;
        const float w = (952.0f - 2.0f * gap) / 3.0f;
        drawLinePanel({24.0f, y, w, h});
        drawShapePanel({24.0f + w + gap, y, w, h});
        drawFormPanel({24.0f + 2.0f * (w + gap), y, w, h});
        drawOpenDropdown();
    }

private:
    strip::Cells cells_ {};
    strip::Layout layout_ {};
    uint32_t diceState_ = 0x9e3779b9u;
    bool lock_ = false;

    // A counter parameter: any change is one press of the action.
    void bump(const uint32_t parameter)
    {
        const int next = intValue(parameter) >= kMaxCounter ? 1 : intValue(parameter) + 1;
        commit(parameter, static_cast<float>(next));
    }

    // Randomise: a new phrase design, shape and seed; each changed control is an ordinary parameter change.
    void randomise()
    {
        namespace mg = downspout::melgen;
        mg::Controls c;
        c.seed = static_cast<std::uint32_t>(intValue(kParamSeed));
        diceState_ = diceState_ * 1664525u + 1013904223u;
        const mg::Controls r = mg::randomiseControls(c, diceState_ ^ (c.seed * 40503u));
        const auto send = [this](const uint32_t parameter, const float v) {
            if (std::fabs(value(parameter) - v) > 1.0e-6f)
                commit(parameter, v);
        };
        send(kParamPeriod, static_cast<float>(static_cast<int>(r.period)));
        send(kParamContour, static_cast<float>(static_cast<int>(r.contour)));
        send(kParamAnswer, static_cast<float>(static_cast<int>(r.answer)));
        send(kParamDensity, r.density);
        send(kParamRest, r.rest);
        send(kParamHold, r.hold);
        send(kParamAccent, r.accent);
        send(kParamStructure, r.structure);
        send(kParamRange, r.range);
        send(kParamLeap, r.leap);
        send(kParamInertia, r.inertia);
        send(kParamCadence, r.cadence);
        send(kParamColor, r.color);
        send(kParamSeed, static_cast<float>(r.seed));
    }

    // ---- Grid editing ------------------------------------------------------------------------------------------
    // Edits go to the processor as Grid Edit values (melgen_edit.hpp), addressed by strip cell; the strip it
    // reports back shows them.

    struct GridGeometry {
        bool valid = false;
        Rect area {};
        int cells = 0;
        int bottom = 0;
        int top = 0;
        float cellW = 1.0f;
        float rowH = 1.0f;
    };
    enum class Drag { none, create, move };

    GridGeometry grid_ {};
    Drag drag_ = Drag::none;
    int dragCell_ = 0;      // the cell the edited note starts in
    int dragNote_ = 0;
    int dragLength_ = 0;    // create: the length last sent, in cells
    bool dragMoved_ = false;

    [[nodiscard]] int gridCell(const float mx) const
    {
        return std::clamp(static_cast<int>(std::floor((mx - grid_.area.x) / grid_.cellW)), 0, grid_.cells - 1);
    }

    [[nodiscard]] int gridNote(const float my) const
    {
        return std::clamp(grid_.top - static_cast<int>(std::floor((my - grid_.area.y) / grid_.rowH)), grid_.bottom, grid_.top);
    }

    void sendGridEdit(const int cell, const int note, const int length)
    {
        setParameterValue(kParamGridEdit, downspout::melgen::edit::encode({cell, std::clamp(note, 0, 127), length}));
    }

    bool pressGrid(const float mx, const float my, const bool remove)
    {
        if (!grid_.valid || !grid_.area.contains(mx, my))
            return false;
        const int cell = gridCell(mx);
        const int note = gridNote(my);
        const std::uint8_t value = cells_[static_cast<std::size_t>(cell)];
        const bool onNote = strip::cellNote(value) >= 0 && strip::cellNote(value) == note;
        int onset = cell;
        if (onNote) {   // the start of the run this cell belongs to
            while (onset > 0 && !strip::cellOnset(cells_[static_cast<std::size_t>(onset)]) &&
                   strip::cellNote(cells_[static_cast<std::size_t>(onset - 1)]) == note)
                --onset;
        }
        if (remove) {
            if (onNote) {
                editParameter(kParamGridEdit, true);
                sendGridEdit(onset, note, downspout::melgen::edit::kRemove);
                editParameter(kParamGridEdit, false);
            }
            return true;
        }
        editParameter(kParamGridEdit, true);
        dragMoved_ = false;
        dragNote_ = note;
        if (onNote) {
            drag_ = Drag::move;
            dragCell_ = onset;
        } else {
            drag_ = Drag::create;
            dragCell_ = cell;
            dragLength_ = 1;
            sendGridEdit(cell, note, downspout::melgen::edit::kKeepLength);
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
                sendGridEdit(dragCell_, note, downspout::melgen::edit::kKeepLength);
            }
        } else if (drag_ == Drag::create) {
            const int length = std::max(1, gridCell(mx) - dragCell_ + 1);
            if (length != dragLength_) {
                dragLength_ = length;
                sendGridEdit(dragCell_, dragNote_, length);
            }
        }
    }

    void finishGridDrag()
    {
        if (drag_ == Drag::move && !dragMoved_)
            sendGridEdit(dragCell_, dragNote_, downspout::melgen::edit::kRemove);   // a click on a note removes it
        drag_ = Drag::none;
        editParameter(kParamGridEdit, false);
        repaint();
    }

    // ---- Melody strip ------------------------------------------------------------------------------------------

    void drawMelodyPanel(const Rect b)
    {
        const int steps = std::clamp(layout_.patternSteps, 0, downspout::melgen::kMaxPatternSteps);
        const int stride = std::max(1, layout_.stride);
        const int cells = std::min(strip::kCellCount, (steps + stride - 1) / stride);
        const int perBeat = std::max(1, layout_.stepsPerBeat);
        const int perBar = std::max(perBeat, layout_.stepsPerBar);
        const int playing = intValue(kParamPlayStep);
        char right[96];
        if (steps > 0) {
            const int phraseBars = intValue(kParamPhraseLength);
            std::snprintf(right, sizeof(right), "%d beats, %d-bar phrases  |  %s%s", steps / perBeat, phraseBars,
                          lock_ ? "locked  |  " : "", playing >= 0 ? "playing" : "stopped");
        } else {
            std::snprintf(right, sizeof(right), "no melody yet");
        }
        drawPanel(b, "MELODY", kMelodyAccent, right);

        const float buttonW = 112.0f;
        const Rect roll {b.x + 14.0f, b.y + 44.0f, b.w - 28.0f - buttonW - 14.0f, b.h - 74.0f};
        drawPlotFrame(roll);
        grid_.valid = false;
        if (cells <= 0) {
            label(roll.x + roll.w * 0.5f, roll.y + roll.h * 0.5f, "The melody appears once the plugin is running.", true, 12.0f,
                  ALIGN_CENTER | ALIGN_MIDDLE);
        } else {
            drawRoll(roll, cells, stride, perBeat, perBar, playing);
            label(roll.x, roll.y + roll.h + 5.0f,
                  lock_ ? "Locked: controls, New and Vary leave the melody alone. Click empty grid: add a note, drag right to "
                          "lengthen. Click a note: remove; drag it: re-pitch."
                        : "Click empty grid: add a note, drag right to lengthen. Click a note: remove; drag it: re-pitch. "
                          "Edits last until the melody is redrawn (Lock keeps them).",
                  true, 10.5f);
        }

        // The button column runs past the roll into the hint row: New, New notes, New rhythm, Randomise, Lock.
        const float bx = roll.x + roll.w + 14.0f;
        const float bh = 24.0f, pitch = (roll.h + 22.0f - bh) / 4.0f;
        setDim(lock_);
        drawButton(kActionNew, "New", {bx, roll.y, buttonW, bh}, kMelodyAccent);
        drawButton(kActionNotes, "New notes", {bx, roll.y + pitch, buttonW, bh}, kMelodyAccent, false);
        drawButton(kActionRhythm, "New rhythm", {bx, roll.y + 2.0f * pitch, buttonW, bh}, kMelodyAccent, false);
        drawButton(kActionRandomise, "Randomise", {bx, roll.y + 3.0f * pitch, buttonW, bh}, kLineAccent);
        setDim(false);
        drawButton(kActionLock, lock_ ? "Locked" : "Lock", {bx, roll.y + 4.0f * pitch, buttonW, bh}, kFormAccent, lock_);
    }

    void drawRoll(const Rect roll, const int cells, const int stride, const int perBeat, const int perBar, const int playing)
    {
        const auto& t = theme();
        int low = 127, high = 0;
        for (int c = 0; c < cells; ++c) {
            const int note = strip::cellNote(cells_[static_cast<std::size_t>(c)]);
            if (note < 0)
                continue;
            low = std::min(low, note);
            high = std::max(high, note);
        }
        if (low > high) {
            low = 60;
            high = 72;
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
        const float cellW = area.w / static_cast<float>(cells);
        const float rowH = area.h / static_cast<float>(top - bottom + 1);
        const auto yFor = [&](const int note) { return area.y + static_cast<float>(top - note) * rowH; };
        grid_ = {true, area, cells, bottom, top, cellW, rowH};
        const int root = intValue(kParamRootNote);

        // A guide on every octave of the root, named.
        for (int n = bottom; n <= top; ++n) {
            if (((n - root) % 12 + 12) % 12 != 0)
                continue;
            beginPath();
            sc(t.border);
            strokeWidth(1.0f);
            moveTo(area.x, yFor(n) + rowH * 0.5f);
            lineTo(area.x + area.w, yFor(n) + rowH * 0.5f);
            stroke();
            label(roll.x + 6.0f, yFor(n) + rowH * 0.5f, noteName(n).c_str(), true, 10.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        }
        // Beat and bar lines (beats only when there is room).
        const int totalSteps = cells * stride;
        const bool beatsFit = cellW * static_cast<float>(perBeat) / static_cast<float>(stride) >= 6.0f;
        for (int s = 0; s <= totalSteps; s += perBeat) {
            const bool bar = s % perBar == 0;
            if (!bar && !beatsFit)
                continue;
            const float x = area.x + static_cast<float>(s) / static_cast<float>(stride) * cellW;
            beginPath();
            if (bar)
                sc(t.textDim);
            else
                sc(t.border);
            strokeWidth(bar ? 1.2f : 1.0f);
            moveTo(x, area.y);
            lineTo(x, area.y + area.h);
            stroke();
        }
        // With Harmony on, the implied chords along the top: four per phrase, as the generator spreads them.
        if (value(kParamHarmony) > 0.0f) {
            const int phraseSteps = std::max(1, intValue(kParamPhraseLength) * perBar);
            const auto& chords = kProgressionChords[std::clamp(intValue(kParamProgression), 0, downspout::melgen::kProgressionCount - 1)];
            fontSize(10.0f);
            textAlign(ALIGN_LEFT | ALIGN_TOP);
            for (int phraseStart = 0; phraseStart < totalSteps; phraseStart += phraseSteps) {
                for (int slot = 0; slot < 4; ++slot) {
                    const int step = phraseStart + (slot * phraseSteps + 3) / 4;
                    if (step >= totalSteps)
                        break;
                    const float x = area.x + static_cast<float>(step) / static_cast<float>(stride) * cellW;
                    fc(t.textDim);
                    text(x + 3.0f, area.y + 1.0f, chords[slot], nullptr);
                }
            }
        }

        const int playingCell = playing >= 0 ? playing / stride : -1;
        if (playingCell >= 0 && playingCell < cells) {
            beginPath();
            fillColor(255, 255, 255, 28);
            rect(area.x + static_cast<float>(playingCell) * cellW, area.y, cellW, area.h);
            fill();
        }
        // Notes: each run from an onset to the last cell it holds is one bar.
        int c = 0;
        while (c < cells) {
            const std::uint8_t cell = cells_[static_cast<std::size_t>(c)];
            const int note = strip::cellNote(cell);
            if (note < 0) {
                ++c;
                continue;
            }
            int end = c + 1;
            while (end < cells && strip::cellNote(cells_[static_cast<std::size_t>(end)]) == note &&
                   !strip::cellOnset(cells_[static_cast<std::size_t>(end)]))
                ++end;
            const bool sounding = playingCell >= c && playingCell < end;
            const float x = area.x + static_cast<float>(c) * cellW + 1.0f;
            const float w = std::max(2.0f, static_cast<float>(end - c) * cellW - 2.0f);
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
            c = end;
        }
    }

    // ---- Panels ------------------------------------------------------------------------------------------------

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

    void notes(const Rect b, const int afterRows, std::initializer_list<const char*> lines)
    {
        float y = b.y + 46.0f + static_cast<float>(afterRows) * 54.0f + 2.0f;
        for (const char* line : lines) {
            label(b.x + 14.0f, y, line, true, 10.5f);
            y += 14.0f;
        }
    }

    void drawLinePanel(const Rect b)
    {
        drawPanel(b, "KEY AND LOOP", kLineAccent, "what is drawn");
        char buf[48];
        drawDropdown(kParamScale, "Scale", cellOf(b, 0, 0));
        drawDropdown(kParamSubdivision, "Step grid", cellOf(b, 1, 0));

        const std::string root = noteName(intValue(kParamRootNote));
        std::snprintf(buf, sizeof(buf), "%s (%d)", root.c_str(), intValue(kParamRootNote));
        drawSlider(kParamRootNote, "Root", buf, cellOf(b, 0, 1), kLineAccent);
        const int reg = intValue(kParamRegister) - 1;
        if (reg == 0)
            std::snprintf(buf, sizeof(buf), "Root octave");
        else
            std::snprintf(buf, sizeof(buf), "%+d octave%s", reg, std::abs(reg) == 1 ? "" : "s");
        drawStepper(kParamRegister, "Register", buf, cellOf(b, 1, 1));

        std::snprintf(buf, sizeof(buf), "%d beats", intValue(kParamLengthBeats));
        drawSlider(kParamLengthBeats, "Loop length", buf, cellOf(b, 0, 2), kLineAccent);
        const int bars = intValue(kParamPhraseLength);
        std::snprintf(buf, sizeof(buf), "%d bar%s", bars, bars == 1 ? "" : "s");
        drawStepper(kParamPhraseLength, "Phrase length", buf, cellOf(b, 1, 2));

        Rect seed = cellOf(b, 0, 3);
        seed.w -= 48.0f;
        std::snprintf(buf, sizeof(buf), "%d", intValue(kParamSeed));
        drawStepper(kParamSeed, "Seed", buf, seed);
        drawButton(kActionDice, "Dice", {seed.x + seed.w + 6.0f, seed.y + 15.0f, 42.0f, 22.0f}, kLineAccent, false);
        drawDropdown(kParamChannel, "MIDI output channel", cellOf(b, 1, 3));

        const int vary = static_cast<int>(std::lround(value(kParamVary)));
        if (vary == 0)
            std::snprintf(buf, sizeof(buf), "Off");
        else
            std::snprintf(buf, sizeof(buf), "%d%%", vary);
        drawSlider(kParamVary, "Vary (new notes as it loops)", buf, wideCellOf(b, 4), kLineAccent);

        notes(b, 5, {"Vary swaps some notes for others the phrase", "could have had; the rhythm stays.",
                     "Channel only routes notes: the melody stays."});
    }

    void drawShapePanel(const Rect b)
    {
        drawPanel(b, "SHAPE", kShapeAccent, "re-fits the same line");
        char buf[32];
        const auto percent = [&buf](const float v) {
            std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::lround(v * 100.0f)));
            return buf;
        };
        drawSlider(kParamDensity, "Density", percent(value(kParamDensity)), cellOf(b, 0, 0), kShapeAccent);
        drawSlider(kParamRest, "Rest", percent(value(kParamRest)), cellOf(b, 1, 0), kShapeAccent);
        drawSlider(kParamHold, "Hold (length)", percent(value(kParamHold)), cellOf(b, 0, 1), kShapeAccent);
        drawSlider(kParamAccent, "Accent", percent(value(kParamAccent)), cellOf(b, 1, 1), kShapeAccent);
        drawSlider(kParamRange, "Range", percent(value(kParamRange)), cellOf(b, 0, 2), kShapeAccent);
        drawSlider(kParamLeap, "Leap", percent(value(kParamLeap)), cellOf(b, 1, 2), kShapeAccent);
        drawSlider(kParamInertia, "Inertia", value(kParamInertia) <= 0.0f ? "Off" : percent(value(kParamInertia)), cellOf(b, 0, 3),
                   kShapeAccent);
        drawSlider(kParamColor, "Color (chromatic)", percent(value(kParamColor)), cellOf(b, 1, 3), kShapeAccent);

        notes(b, 4, {"Density and Rest set the rhythm, Range and Leap", "the intervals. Hold changes only lengths,",
                     "Accent only velocities, Color only pitches.", "Inertia: a leap turns back, a step carries on.",
                     "Dense lines on 1/16 and 1/16T use the fine steps."});
    }

    void drawFormPanel(const Rect b)
    {
        drawPanel(b, "PHRASES AND INPUT", kFormAccent);
        char buf[32];
        const auto percent = [&buf](const float v) {
            std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::lround(v * 100.0f)));
            return buf;
        };
        drawDropdown(kParamPeriod, "Period (phrase form)", cellOf(b, 0, 0));
        drawDropdown(kParamContour, "Contour", cellOf(b, 1, 0));
        drawDropdown(kParamAnswer, "Answer", cellOf(b, 0, 1));
        drawSlider(kParamStructure, "Structure", percent(value(kParamStructure)), cellOf(b, 1, 1), kFormAccent);
        drawSlider(kParamCadence, "Cadence", percent(value(kParamCadence)), cellOf(b, 0, 2), kFormAccent);
        const float follow = value(kParamFollow);
        drawSlider(kParamFollow, "Follow (MIDI in)", follow <= 0.0f ? "Off" : percent(follow), cellOf(b, 1, 2), kFormAccent);
        drawDropdown(kParamConductorChannel, "Conductor channel", cellOf(b, 0, 3));
        const float harmony = value(kParamHarmony);
        drawSlider(kParamHarmony, "Harmony", harmony <= 0.0f ? "Off" : percent(harmony), cellOf(b, 0, 4), kFormAccent);
        drawDropdown(kParamProgression, "Progression", cellOf(b, 1, 4));

        // The strict fugue region of the phrase controls (strictFugueMode in melgen_pattern.cpp).
        const bool fugue = intValue(kParamPeriod) == 4 && value(kParamStructure) >= 0.88f && value(kParamLeap) <= 0.22f &&
                           value(kParamRest) <= 0.25f;
        const Rect mode = cellOf(b, 1, 3);
        label(mode.x, mode.y, "Mode");
        label(mode.x, mode.y + 19.0f, fugue ? "Strict fugue subject" : "Free melody", !fugue, 13.0f);

        notes(b, 5, {"Answers and repeats follow the phrase before;", "Structure sets how strictly. Cadence ends on",
                     "the dominant (mid) or tonic (high). Harmony", "puts beats and held notes on the chords.",
                     "Conductor: CC 20 contour, 21 scale, 22 density,", "23 vary, 24 (127) new melody."});
    }

    // ---- Drop-down lists (the kit has none; this follows bassgen's) --------------------------------------------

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
        case kParamSubdivision: return static_cast<int>(std::size(kSubdivisionNames));
        case kParamPeriod: return static_cast<int>(std::size(kPeriodNames));
        case kParamContour: return static_cast<int>(std::size(kContourNames));
        case kParamAnswer: return static_cast<int>(std::size(kAnswerNames));
        case kParamProgression: return static_cast<int>(std::size(kProgressionNames));
        case kParamChannel: return 16;
        case kParamConductorChannel: return 17;
        default: return 1;
        }
    }

    static int itemOffset(const uint32_t parameter) { return parameter == kParamChannel ? 1 : 0; }

    [[nodiscard]] int itemFor(const uint32_t parameter) const
    {
        return std::clamp(intValue(parameter) - itemOffset(parameter), 0, itemCount(parameter) - 1);
    }

    static const char* itemText(const uint32_t parameter, const int index, char* buffer, const std::size_t size)
    {
        const auto pick = [index](const auto& names) -> const char* {
            return names[std::clamp(index, 0, static_cast<int>(std::size(names)) - 1)];
        };
        switch (parameter) {
        case kParamScale: return pick(kScaleNames);
        case kParamSubdivision: return pick(kSubdivisionNames);
        case kParamPeriod: return pick(kPeriodNames);
        case kParamContour: return pick(kContourNames);
        case kParamAnswer: return pick(kAnswerNames);
        case kParamProgression: return pick(kProgressionNames);
        case kParamConductorChannel:
            if (index == 0)
                return "Off";
            std::snprintf(buffer, size, "Ch %d", index);
            return buffer;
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
        char buffer[24];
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

        char buffer[24];
        fontSize(12.0f);
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        for (int i = 0; i < count; ++i) {
            const Rect item {popup.x + static_cast<float>(i / rows) * columnW + 4.0f, popup.y + 4.0f + static_cast<float>(i % rows) * 24.0f,
                             columnW - 8.0f, 24.0f};
            if (i == selected) {
                beginPath();
                fillColor(kMelodyAccent.r, kMelodyAccent.g, kMelodyAccent.b, 255);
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
                    commit(d.parameter, static_cast<float>(index + itemOffset(d.parameter)));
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

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MelgenUI)
};

UI* createUI()
{
    return new MelgenUI();
}

END_NAMESPACE_DISTRHO
