#include "downspout/dpf/MagnetoKit.hpp"

#include "drumgen_edit.hpp"
#include "drumgen_grid.hpp"
#include "drumgen_randomise.hpp"
#include "drumgen_serialization.hpp"
#include "drumgen_status_params.hpp"
#include "drumgen_template.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <string>

START_NAMESPACE_DISTRHO

namespace edit = downspout::drumgen::edit;
namespace grid = downspout::drumgen::grid;
namespace status = downspout::drumgen::status_params;

namespace {

// Must match DrumgenPlugin.cpp.
enum ParameterIndex : uint32_t {
    kParamGenre = 0,
    kParamStyleMode,
    kParamChannel,
    kParamKitMap,
    kParamBars,
    kParamResolution,
    kParamDensity,
    kParamVariation,
    kParamFillAmount,
    kParamSeed,
    kParamKickAmount,
    kParamBackbeatAmount,
    kParamHatAmount,
    kParamAuxAmount,
    kParamActionNew,
    kParamActionMutate,
    kParamActionFill,
    kParamTomAmount,
    kParamMetalAmount,
    kParamVary,
    kParamConductorChannel,
    kParamCaRule,
    kParamCaTarget,
    kParamCaEvery,
    kParamConductorScene,
    kParamStatusDensity = status::kDensity,
    kParamStatusVariation = status::kVariation,
    kParamStatusVary = status::kVary,
    kParamVoiceLinks = status::kVoiceLinks,
    kParamPlayStep = status::kPlayStep,
    kParamGridLayout = status::kGridLayout,
    kParamGrid0 = status::kGrid0,
    kParamGridLast = status::kGridLast,
    kParamGridEdit0 = status::kGridEdit0,
    kParamGridEditLast = status::kGridEditLast,
    kParameterCount = status::kParameterCount
};

constexpr const char* kStateKeyTemplateLoad = "template_load";

constexpr kit::Accent kPatternAccent {120, 126, 170};  // slate violet
constexpr kit::Accent kMixAccent {198, 120, 64};       // copper
constexpr kit::Accent kLinkAccent {92, 140, 156};      // cold steel
constexpr kit::Accent kGrooveAccent {94, 158, 112};    // leaf green

constexpr int kActionNew = 1;
constexpr int kActionMutate = 2;
constexpr int kActionFill = 3;
constexpr int kActionRandomise = 4;
constexpr int kActionDice = 5;
constexpr int kActionLoadTemplate = 6;
constexpr int kActionPreviewTemplate = 7;

// New/Mutate/Fill are request counters, not trigger parameters: DPF's VST3 bridge drops trigger writes.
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
        const downspout::drumgen::Controls d;
        set(kParamGenre, 0.0f, 16.0f, true, 0.0f);
        set(kParamStyleMode, 0.0f, 6.0f, true, 0.0f);
        set(kParamChannel, 1.0f, 16.0f, true, 10.0f);
        set(kParamKitMap, 0.0f, 1.0f, true, 0.0f);
        set(kParamBars, 1.0f, 4.0f, true, 2.0f);
        set(kParamResolution, 0.0f, 3.0f, true, 1.0f);
        set(kParamDensity, 0.0f, 1.0f, false, d.density);
        set(kParamVariation, 0.0f, 1.0f, false, d.variation);
        set(kParamFillAmount, 0.0f, 1.0f, false, d.fill);
        set(kParamSeed, 0.0f, 65535.0f, true, 1.0f);
        set(kParamKickAmount, 0.0f, 1.0f, false, d.kickAmt);
        set(kParamBackbeatAmount, 0.0f, 1.0f, false, d.backbeatAmt);
        set(kParamHatAmount, 0.0f, 1.0f, false, d.hatAmt);
        set(kParamAuxAmount, 0.0f, 1.0f, false, d.auxAmt);
        set(kParamActionNew, 0.0f, static_cast<float>(kMaxCounter), true, 0.0f);
        set(kParamActionMutate, 0.0f, static_cast<float>(kMaxCounter), true, 0.0f);
        set(kParamActionFill, 0.0f, static_cast<float>(kMaxCounter), true, 0.0f);
        set(kParamTomAmount, 0.0f, 1.0f, false, d.tomAmt);
        set(kParamMetalAmount, 0.0f, 1.0f, false, d.metalAmt);
        set(kParamVary, 0.0f, 100.0f, true, 0.0f);
        set(kParamConductorChannel, 0.0f, 16.0f, true, 0.0f);
        set(kParamCaRule, 0.0f, 10.0f, true, 0.0f);
        set(kParamCaTarget, 0.0f, 4.0f, true, 0.0f);
        set(kParamCaEvery, 1.0f, 8.0f, true, 1.0f);
        set(kParamConductorScene, 0.0f, 1.0f, true, 0.0f);
        set(kParamStatusDensity, 0.0f, 1.0f, false, d.density);
        set(kParamStatusVariation, 0.0f, 1.0f, false, d.variation);
        set(kParamStatusVary, 0.0f, 100.0f, true, 0.0f);
        set(kParamVoiceLinks, 0.0f, 1.0f, true, 0.0f);
        set(kParamPlayStep, -1.0f, 127.0f, true, -1.0f);
        set(kParamGridLayout, 0.0f, grid::kMaxPackedValue, true, 0.0f);
        for (uint32_t i = kParamGrid0; i <= kParamGridLast; ++i)
            set(i, 0.0f, grid::kMaxPackedValue, true, 0.0f);
        for (uint32_t i = kParamGridEdit0; i <= kParamGridEditLast; ++i)
            set(i, 0.0f, static_cast<float>(edit::kMaxValue), true, 0.0f);
    }
};

const Tables& tables()
{
    static const Tables t;
    return t;
}

constexpr const char* kGenreNames[] = {"Rock", "Disco", "Shuffle", "Electro", "Dub", "Motorik", "Bossa", "Afro", "Breakbeat",
                                       "Amen", "Jungle", "Hip Hop", "Jazz", "Fugue", "Rumba", "Samba", "Township Jive"};
constexpr const char* kStyleNames[] = {"Auto", "Straight", "Reel", "Waltz", "Jig", "Slip Jig", "Diddley"};
constexpr const char* kResolutionNames[] = {"1/8", "1/16", "1/16 triplet", "1/4"};
constexpr const char* kCaRuleNames[] = {"Off", "Rule 30", "Rule 90", "Rule 110", "Rule 150", "Rule 18",
                                        "Rule 54", "Rule 60", "Rule 22", "Rule 105", "Rule 126"};
constexpr const char* kCaTargetNames[] = {"Hats", "Percussion", "Toms", "Hats, perc, toms", "Every lane"};
constexpr const char* kKitNames[] = {"Flues kit", "GM"};
constexpr const char* kOffOn[] = {"Off", "On"};

// The grid, top to bottom: cymbals, hats, toms, percussion, backbeat, kick. Colours follow the Mix sliders.
struct LaneRow {
    downspout::drumgen::LaneId lane;
    const char* name;
    kit::Accent colour;
};
constexpr kit::Accent kKickColour {214, 128, 70};
constexpr kit::Accent kBackbeatColour {222, 170, 92};
constexpr kit::Accent kHatColour {110, 176, 128};
constexpr kit::Accent kTomColour {140, 146, 196};
constexpr kit::Accent kPercColour {96, 160, 178};
constexpr kit::Accent kMetalColour {200, 190, 120};
constexpr LaneRow kRows[] = {
    {downspout::drumgen::LaneId::crash, "Crash", kMetalColour},
    {downspout::drumgen::LaneId::bash, "Bash", kMetalColour},
    {downspout::drumgen::LaneId::openHat, "Open hat", kHatColour},
    {downspout::drumgen::LaneId::closedHat, "Closed hat", kHatColour},
    {downspout::drumgen::LaneId::highTom, "High tom", kTomColour},
    {downspout::drumgen::LaneId::lowTom, "Low tom", kTomColour},
    {downspout::drumgen::LaneId::cowbell, "Cowbell", kPercColour},
    {downspout::drumgen::LaneId::clave, "Clave", kPercColour},
    {downspout::drumgen::LaneId::clap, "Clap", kBackbeatColour},
    {downspout::drumgen::LaneId::snare, "Snare", kBackbeatColour},
    {downspout::drumgen::LaneId::kick, "Kick", kKickColour},
};

}  // namespace

class DrumgenUI : public MagnetoUI {
public:
    DrumgenUI() : MagnetoUI(tables().ranges.data(), kParameterCount, tables().defaults.data())
    {
        // getBundlePath() is null outside a bundle (the standalone app used for screenshots).
        const char* const bundlePath = getBundlePath();
        if (bundlePath != nullptr)
            templates_.scan(std::string(bundlePath) + "/Contents/Resources/patterns");
        const char* const home = std::getenv("HOME");
        templates_.scan(std::string(home != nullptr ? home : "") + "/.vst3/drumgen-data/patterns");
    }

protected:
    void parameterChanged(const uint32_t index, const float value) override
    {
        if (index >= kParamGrid0 && index <= kParamGridLast) {
            grid::decodeValue(bits_, static_cast<int>(index - kParamGrid0), value);
            repaint();
            return;
        }
        if (index >= kParamGridEdit0 && index <= kParamGridEditLast) {
            edits_[index - kParamGridEdit0] = static_cast<int>(std::lround(value));
            return;
        }
        if (index == kParamGridLayout) {
            layout_ = grid::decodeLayout(value);
            repaint();
            return;
        }
        // Conductor CCs move the live mirrors, not the ordinary parameters: draw them on the matching slider.
        const uint32_t shown = status::displayControlFor(index);
        if (shown != index) {
            setValue(shown, value);
            return;
        }
        MagnetoUI::parameterChanged(index, value);
    }

    void onAction(const int id) override
    {
        switch (id) {
        case kActionNew: bump(kParamActionNew); loadedTemplate_ = false; break;
        case kActionMutate: bump(kParamActionMutate); loadedTemplate_ = false; break;
        case kActionFill: bump(kParamActionFill); break;
        case kActionRandomise: randomise(); loadedTemplate_ = false; break;
        case kActionDice:
            diceState_ = diceState_ * 1664525u + 1013904223u + static_cast<uint32_t>(intValue(kParamSeed));
            commit(kParamSeed, static_cast<float>(1u + (diceState_ >> 8) % 65535u));
            break;
        case kActionLoadTemplate: loadTemplate(); break;
        case kActionPreviewTemplate:
            previewing_ = selectedTemplate_ >= 0 && !previewing_;
            repaint();
            break;
        default: break;
        }
    }

    bool onMouse(const MouseEvent& ev) override
    {
        if (ev.button == 1) {
            painting_ = false;
            const float mx = static_cast<float>(ev.pos.getX());
            const float my = static_cast<float>(ev.pos.getY());
            if (ev.press && (handleTemplateMouse(mx, my) || handleDropdownMouse(mx, my) || startPainting(mx, my)))
                return true;
        }
        return MagnetoUI::onMouse(ev);
    }

    bool onMotion(const MotionEvent& ev) override
    {
        const float mx = static_cast<float>(ev.pos.getX());
        const float my = static_cast<float>(ev.pos.getY());
        if (painting_) {
            paintTo(mx, my);
            return true;
        }
        const Cell cell = openDropdown_ >= 0 || templateMenuOpen_ ? Cell {} : cellAt(mx, my, false);
        if (cell.lane != hover_.lane || cell.step != hover_.step) {
            hover_ = cell;
            repaint();
        }
        return MagnetoUI::onMotion(ev);
    }

    // The wheel steps a closed drop-down list.
    bool onScroll(const ScrollEvent& ev) override
    {
        if (openDropdown_ >= 0 || templateMenuOpen_)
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
        drawHeader("DrumGen", DOWNSPOUT_PLUGIN_VERSION_STRING "  transport-synced drum pattern generator",
                   "Genre, Style and Seed draw a looping beat. Mix controls re-fit it (move one back and it returns); "
                   "New and Randomise draw a new one, Mutate re-rolls one bar.");

        drawPatternPanel({24.0f, 108.0f, 952.0f, 300.0f});

        const float y = 420.0f, h = 384.0f, gap = 12.0f;
        const float w = (952.0f - 2.0f * gap) / 3.0f;
        drawGroovePanel({24.0f, y, w, h});
        drawMixPanel({24.0f + w + gap, y, w, h});
        drawLinkPanel({24.0f + 2.0f * (w + gap), y, w, h});
        drawOpenDropdown();
        drawTemplateMenu();
    }

private:
    grid::Bits bits_ {};
    grid::Layout layout_ {};
    // Grid editing: a press flips a cell, and dragging gives every cell it crosses the same state.
    struct Cell {
        int lane = -1;  // -1 = none
        int step = -1;
    };
    Rect gridArea_ {};   // the cells as last drawn, empty when the grid cannot be edited
    int gridSteps_ = 0;
    Cell hover_ {};
    Cell painted_ {};
    bool painting_ = false;
    bool paintOn_ = false;
    std::array<int, downspout::drumgen::kGridEditSlots> edits_ {};
    std::size_t nextEdit_ = 0;

    uint32_t diceState_ = 0x9e3779b9u;

    downspout::drumgen::TemplateLibrary templates_ {};
    int selectedTemplate_ = -1;
    bool templateMenuOpen_ = false;
    bool previewing_ = false;
    bool loadedTemplate_ = false;
    Rect templateBox_ {};

    // A counter parameter: any change is one press of the action.
    void bump(const uint32_t parameter)
    {
        const int next = intValue(parameter) >= kMaxCounter ? 1 : intValue(parameter) + 1;
        commit(parameter, static_cast<float>(next));
    }

    // Randomise: the core picks a new genre, mix and seed from the panel's values; each changed control is
    // committed as an ordinary parameter change.
    void randomise()
    {
        namespace dg = downspout::drumgen;
        dg::Controls c;
        c.genre = static_cast<dg::GenreId>(intValue(kParamGenre));
        c.seed = static_cast<std::uint32_t>(intValue(kParamSeed));
        diceState_ = diceState_ * 1664525u + 1013904223u;
        const dg::Controls r = dg::randomiseControls(c, diceState_ ^ (c.seed * 40503u));
        const auto send = [this](const uint32_t parameter, const float v) {
            if (std::fabs(value(parameter) - v) > 1.0e-6f)
                commit(parameter, v);
        };
        send(kParamGenre, static_cast<float>(static_cast<int>(r.genre)));
        send(kParamDensity, r.density);
        send(kParamVariation, r.variation);
        send(kParamFillAmount, r.fill);
        send(kParamKickAmount, r.kickAmt);
        send(kParamBackbeatAmount, r.backbeatAmt);
        send(kParamHatAmount, r.hatAmt);
        send(kParamAuxAmount, r.auxAmt);
        send(kParamTomAmount, r.tomAmt);
        send(kParamMetalAmount, r.metalAmt);
        send(kParamSeed, static_cast<float>(r.seed));
    }

    // ---- Pattern grid ----------------------------------------------------------------------------------------

    // `clampStep` keeps a drag that runs off the left or right edge on the first or last step.
    [[nodiscard]] Cell cellAt(const float mx, const float my, const bool clampStep) const
    {
        const Rect& a = gridArea_;
        if (gridSteps_ <= 0 || my < a.y || my >= a.y + a.h || (!clampStep && (mx < a.x || mx >= a.x + a.w)))
            return {};
        const int rows = static_cast<int>(std::size(kRows));
        const int row = std::clamp(static_cast<int>((my - a.y) / a.h * static_cast<float>(rows)), 0, rows - 1);
        const int step = std::clamp(static_cast<int>((mx - a.x) / a.w * static_cast<float>(gridSteps_)), 0, gridSteps_ - 1);
        return {static_cast<int>(kRows[row].lane), step};
    }

    bool startPainting(const float mx, const float my)
    {
        const Cell cell = cellAt(mx, my, false);
        if (cell.lane < 0)
            return false;
        painting_ = true;
        paintOn_ = !bits_[static_cast<std::size_t>(grid::bitIndex(cell.lane, cell.step))];
        painted_ = cell;
        hover_ = cell;
        sendEdit({cell.lane, cell.step, 1, paintOn_});
        return true;
    }

    void paintTo(const float mx, const float my)
    {
        const Cell cell = cellAt(mx, my, true);
        if (cell.lane < 0 || (cell.lane == painted_.lane && cell.step == painted_.step))
            return;
        // Along a lane, fill the cells a fast drag jumped over.
        const int from = cell.lane == painted_.lane ? painted_.step : cell.step;
        painted_ = cell;
        hover_ = cell;
        sendEdit({cell.lane, std::min(from, cell.step), std::abs(cell.step - from) + 1, paintOn_});
    }

    void sendEdit(const edit::Span& span)
    {
        const std::size_t slot = nextEdit_;
        nextEdit_ = (nextEdit_ + 1) % edits_.size();
        edits_[slot] = edit::encode(span, edits_[slot]);
        sendValue(kParamGridEdit0 + static_cast<uint32_t>(slot), static_cast<float>(edits_[slot]));
        // Show it at once; the processor's grid outputs confirm it.
        for (int s = span.start; s < span.start + span.length; ++s)
            bits_[static_cast<std::size_t>(grid::bitIndex(span.lane, s))] = span.on;
        repaint();
    }

    void drawPatternPanel(const Rect b)
    {
        const downspout::drumgen::PatternTemplate* preview = previewing_ ? templates_.get(selectedTemplate_) : nullptr;
        const int playing = intValue(kParamPlayStep);
        char right[128];
        int steps = 0, perBeat = 4, perBar = 16;
        if (preview != nullptr) {
            steps = std::clamp(preview->pattern.totalSteps, 0, downspout::drumgen::kMaxPatternSteps);
            perBeat = std::max(1, preview->pattern.stepsPerBeat);
            perBar = std::max(perBeat, preview->pattern.stepsPerBar);
            std::snprintf(right, sizeof(right), "PREVIEW  %s (%s): Load plays it, Preview again returns", preview->name.c_str(),
                          preview->timeSig.c_str());
        } else {
            steps = std::clamp(layout_.totalSteps, 0, downspout::drumgen::kMaxPatternSteps);
            perBeat = std::max(1, layout_.stepsPerBeat);
            perBar = std::max(perBeat, layout_.stepsPerBar);
            if (steps > 0) {
                const int bars = steps / perBar;
                std::snprintf(right, sizeof(right), "click or drag to edit  |  %s%d bar%s, %d steps  |  %s", loadedTemplate_ ? "template  |  " : "", bars,
                              bars == 1 ? "" : "s", steps, playing >= 0 ? "playing" : "stopped");
            } else {
                std::snprintf(right, sizeof(right), "no pattern yet");
            }
        }
        drawPanel(b, "PATTERN", kPatternAccent, right);

        const float buttonW = 112.0f;
        const Rect roll {b.x + 14.0f, b.y + 44.0f, b.w - 28.0f - buttonW - 14.0f, b.h - 58.0f};
        drawPlotFrame(roll);
        gridSteps_ = 0;  // a preview is not editable
        if (steps <= 0) {
            label(roll.x + roll.w * 0.5f, roll.y + roll.h * 0.5f, "The beat appears once the plugin is running.", true, 12.0f,
                  ALIGN_CENTER | ALIGN_MIDDLE);
        } else {
            const auto hit = [&](const int lane, const int step) {
                if (preview != nullptr)
                    return preview->pattern.lanes[static_cast<std::size_t>(lane)].steps[static_cast<std::size_t>(step)].velocity > 0;
                return bits_[static_cast<std::size_t>(grid::bitIndex(lane, step))];
            };
            const float labelW = 74.0f;
            const Rect area {roll.x + labelW, roll.y + 6.0f, roll.w - labelW - 8.0f, roll.h - 12.0f};
            if (preview == nullptr) {
                gridArea_ = area;
                gridSteps_ = steps;
            }
            drawGrid(roll, area, steps, perBeat, perBar, preview != nullptr ? -1 : playing, hit);
        }

        const float bx = roll.x + roll.w + 14.0f;
        const float bh = 30.0f, pitch = (roll.h - bh) / 3.0f;
        drawButton(kActionNew, "New", {bx, roll.y, buttonW, bh}, kPatternAccent);
        drawButton(kActionMutate, "Mutate bar", {bx, roll.y + pitch, buttonW, bh}, kPatternAccent, false);
        drawButton(kActionFill, "Fill", {bx, roll.y + 2.0f * pitch, buttonW, bh}, kPatternAccent, false);
        drawButton(kActionRandomise, "Randomise", {bx, roll.y + 3.0f * pitch, buttonW, bh}, kMixAccent);
    }

    template <typename Hit>
    void drawGrid(const Rect roll, const Rect area, const int steps, const int perBeat, const int perBar, const int playing,
                  const Hit& hit)
    {
        const auto& t = theme();
        const int rows = static_cast<int>(std::size(kRows));
        const float rowH = area.h / static_cast<float>(rows);
        const float stepW = area.w / static_cast<float>(steps);

        if (playing >= 0 && playing < steps) {
            beginPath();
            fillColor(255, 255, 255, 30);
            rect(area.x + static_cast<float>(playing) * stepW, area.y, stepW, area.h);
            fill();
        }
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
        const float pad = std::min(2.0f, stepW * 0.15f);
        for (int r = 0; r < rows; ++r) {
            const LaneRow& row = kRows[r];
            const float y = area.y + static_cast<float>(r) * rowH;
            label(roll.x + 8.0f, y + rowH * 0.5f, row.name, true, 10.5f, ALIGN_LEFT | ALIGN_MIDDLE);
            const int lane = static_cast<int>(row.lane);
            for (int s = 0; s < steps; ++s) {
                const bool on = hit(lane, s);
                beginPath();
                if (on)
                    fillColor(row.colour.r, row.colour.g, row.colour.b, s == playing ? 255 : 215);
                else
                    fillColor(t.controlTrack.r, t.controlTrack.g, t.controlTrack.b, 110);
                roundedRect(area.x + static_cast<float>(s) * stepW + pad, y + 2.0f, std::max(1.0f, stepW - 2.0f * pad),
                            std::max(2.0f, rowH - 4.0f), 2.0f);
                fill();
                if (gridSteps_ > 0 && lane == hover_.lane && s == hover_.step) {
                    sc(t.textPrimary);
                    strokeWidth(1.2f);
                    stroke();
                }
            }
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

    void notes(const Rect b, const int afterRows, std::initializer_list<const char*> lines)
    {
        float y = b.y + 46.0f + static_cast<float>(afterRows) * 54.0f + 2.0f;
        for (const char* line : lines) {
            label(b.x + 14.0f, y, line, true, 10.5f);
            y += 14.0f;
        }
    }

    void drawGroovePanel(const Rect b)
    {
        drawPanel(b, "GROOVE", kGrooveAccent, "what is drawn");
        char buf[48];
        drawDropdown(kParamGenre, "Genre", cellOf(b, 0, 0));
        drawDropdown(kParamStyleMode, "Style (meter feel)", cellOf(b, 1, 0));
        drawDropdown(kParamResolution, "Step grid", cellOf(b, 0, 1));
        const int bars = intValue(kParamBars);
        std::snprintf(buf, sizeof(buf), "%d bar%s", bars, bars == 1 ? "" : "s");
        drawStepper(kParamBars, "Loop length", buf, cellOf(b, 1, 1));

        Rect seed = cellOf(b, 0, 2);
        seed.w -= 48.0f;
        std::snprintf(buf, sizeof(buf), "%d", intValue(kParamSeed));
        drawStepper(kParamSeed, "Seed", buf, seed);
        drawButton(kActionDice, "Dice", {seed.x + seed.w + 6.0f, seed.y + 15.0f, 42.0f, 22.0f}, kGrooveAccent, false);
        const Rect kit = cellOf(b, 1, 2);
        label(kit.x, kit.y, "Kit map (notes)");
        drawSegments(kParamKitMap, kKitNames, 2, {kit.x, kit.y + 15.0f, kit.w, 22.0f}, kGrooveAccent);

        const int vary = intValue(kParamVary);
        if (vary == 0)
            std::snprintf(buf, sizeof(buf), "Off");
        else
            std::snprintf(buf, sizeof(buf), "%d%% a loop", vary);
        drawSlider(kParamVary, "Vary (new bars as it loops)", buf, wideCellOf(b, 3), kGrooveAccent);
        drawDropdown(kParamChannel, "MIDI output channel", wideCellOf(b, 4));

        notes(b, 5, {"Fill writes a fill into the bar that is playing.", "Style forces a meter feel; Auto follows the host.",
                     "Channel only routes notes: the beat stays."});
    }

    void drawMixPanel(const Rect b)
    {
        drawPanel(b, "MIX", kMixAccent, "re-fits the same beat");
        char buf[32];
        const auto percent = [&buf](const float v) {
            std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::lround(v * 100.0f)));
            return buf;
        };
        drawSlider(kParamDensity, "Density", percent(value(kParamDensity)), cellOf(b, 0, 0), kMixAccent);
        drawSlider(kParamVariation, "Variation", percent(value(kParamVariation)), cellOf(b, 1, 0), kMixAccent);
        drawSlider(kParamKickAmount, "Kick", percent(value(kParamKickAmount)), cellOf(b, 0, 1), kKickColour);
        drawSlider(kParamBackbeatAmount, "Snare / clap", percent(value(kParamBackbeatAmount)), cellOf(b, 1, 1), kBackbeatColour);
        drawSlider(kParamHatAmount, "Hats", percent(value(kParamHatAmount)), cellOf(b, 0, 2), kHatColour);
        drawSlider(kParamAuxAmount, "Percussion", percent(value(kParamAuxAmount)), cellOf(b, 1, 2), kPercColour);
        drawSlider(kParamTomAmount, "Fill toms", percent(value(kParamTomAmount)), cellOf(b, 0, 3), kTomColour);
        drawSlider(kParamMetalAmount, "Crash / bash", percent(value(kParamMetalAmount)), cellOf(b, 1, 3), kMetalColour);
        drawSlider(kParamFillAmount, "Fill amount", percent(value(kParamFillAmount)), cellOf(b, 0, 4), kMixAccent);
        const Rect links = cellOf(b, 1, 4);
        label(links.x, links.y, "Voice links");
        drawSegments(kParamVoiceLinks, kOffOn, 2, {links.x, links.y + 15.0f, links.w, 22.0f}, kMixAccent);

        notes(b, 5, {"Below its default an amount strips hits, 16ths first", "and the downbeat last; 0 is silent.",
                     "Voice links: a clap answers the snare, claves fill", "kick gaps, open and closed hats take turns."});
    }

    void drawLinkPanel(const Rect b)
    {
        drawPanel(b, "CONDUCTOR AND AUTOMATON", kLinkAccent);
        drawDropdown(kParamConductorChannel, "Conductor channel", cellOf(b, 0, 0));
        setDim(intValue(kParamConductorChannel) == 0);
        const Rect scene = cellOf(b, 1, 0);
        label(scene.x, scene.y, "Scene CC 20 to Fill");
        drawSegments(kParamConductorScene, kOffOn, 2, {scene.x, scene.y + 15.0f, scene.w, 22.0f}, kLinkAccent);
        setDim(false);

        drawDropdown(kParamCaRule, "Automaton", cellOf(b, 0, 1));
        setDim(intValue(kParamCaRule) == 0);
        drawDropdown(kParamCaTarget, "Plays on", cellOf(b, 1, 1));
        drawDropdown(kParamCaEvery, "New row every", cellOf(b, 0, 2));
        setDim(false);

        drawTemplateBox(wideCellOf(b, 3));
        const Rect buttons = wideCellOf(b, 4);
        const float half = (buttons.w - 12.0f) * 0.5f;
        setDim(selectedTemplate_ < 0);
        drawButton(kActionLoadTemplate, "Load", {buttons.x, buttons.y + 2.0f, half, 24.0f}, kLinkAccent);
        drawButton(kActionPreviewTemplate, previewing_ ? "End preview" : "Preview", {buttons.x + half + 12.0f, buttons.y + 2.0f, half, 24.0f},
                   kLinkAccent, false);
        setDim(false);

        notes(b, 5, {"Conductor: CC 21 density, 22 variation, 23 vary,", "24 (127) new beat.",
                     "Automaton replays the chosen lanes as a cellular", "automaton row; the stored beat is untouched."});
    }

    // ---- Templates -------------------------------------------------------------------------------------------

    void drawTemplateBox(const Rect b)
    {
        const auto& t = theme();
        char title[48];
        std::snprintf(title, sizeof(title), "Template (%d found)", templates_.count());
        label(b.x, b.y, title);
        templateBox_ = {b.x, b.y + 15.0f, b.w, 22.0f};
        beginPath();
        fc(t.buttonFace);
        roundedRect(templateBox_.x, templateBox_.y, templateBox_.w, templateBox_.h, laf::kRadiusSmall);
        fill();
        beginPath();
        sc(t.border);
        strokeWidth(1.0f);
        roundedRect(templateBox_.x, templateBox_.y, templateBox_.w, templateBox_.h, laf::kRadiusSmall);
        stroke();
        std::string shown = "none in ~/.vst3/drumgen-data/patterns";
        if (const auto* tmpl = templates_.get(selectedTemplate_))
            shown = tmpl->name + "  (" + tmpl->timeSig + ")";
        else if (templates_.count() > 0)
            shown = "choose...";
        fc(templates_.count() > 0 ? t.textPrimary : t.textDim);
        fontSize(12.0f);
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        text(templateBox_.x + 8.0f, templateBox_.y + templateBox_.h * 0.5f, shown.c_str(), nullptr);
        if (templates_.count() > 0) {
            fc(t.textDim);
            textAlign(ALIGN_RIGHT | ALIGN_MIDDLE);
            text(templateBox_.x + templateBox_.w - 8.0f, templateBox_.y + templateBox_.h * 0.5f, "v", nullptr);
        }
    }

    static constexpr int kTemplateRows = 18;
    static constexpr float kTemplateItemH = 22.0f;
    static constexpr float kTemplateColumnW = 180.0f;

    [[nodiscard]] Rect templateMenuRect() const
    {
        const int n = templates_.count();
        const int columns = std::max(1, (n + kTemplateRows - 1) / kTemplateRows);
        const int rows = std::min(n, kTemplateRows);
        const float w = kTemplateColumnW * static_cast<float>(columns);
        const float h = kTemplateItemH * static_cast<float>(rows) + 8.0f;
        const float x = std::clamp(templateBox_.x + templateBox_.w - w, 8.0f, static_cast<float>(getWidth()) - w - 8.0f);
        const float y = std::max(8.0f, templateBox_.y - 3.0f - h);
        return {x, y, w, h};
    }

    void drawTemplateMenu()
    {
        if (!templateMenuOpen_)
            return;
        const auto& t = theme();
        const Rect m = templateMenuRect();
        beginPath();
        fc(t.surface);
        roundedRect(m.x, m.y, m.w, m.h, laf::kRadiusSmall);
        fill();
        beginPath();
        sc(t.border);
        strokeWidth(1.0f);
        roundedRect(m.x, m.y, m.w, m.h, laf::kRadiusSmall);
        stroke();
        fontSize(12.0f);
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        for (int i = 0; i < templates_.count(); ++i) {
            const auto* tmpl = templates_.get(i);
            if (tmpl == nullptr)
                continue;
            const Rect item {m.x + static_cast<float>(i / kTemplateRows) * kTemplateColumnW + 4.0f,
                             m.y + 4.0f + static_cast<float>(i % kTemplateRows) * kTemplateItemH, kTemplateColumnW - 8.0f, kTemplateItemH};
            if (i == selectedTemplate_) {
                beginPath();
                fillColor(kLinkAccent.r, kLinkAccent.g, kLinkAccent.b, 255);
                roundedRect(item.x, item.y + 1.0f, item.w, item.h - 2.0f, 4.0f);
                fill();
                fillColor(250, 248, 242, 255);
            } else {
                fc(t.textPrimary);
            }
            const std::string name = tmpl->name + "  " + tmpl->timeSig;
            text(item.x + 8.0f, item.y + item.h * 0.5f, name.c_str(), nullptr);
        }
    }

    bool handleTemplateMouse(const float mx, const float my)
    {
        if (templateMenuOpen_) {
            templateMenuOpen_ = false;
            const Rect m = templateMenuRect();
            if (m.contains(mx, my)) {
                const int column = static_cast<int>((mx - m.x) / kTemplateColumnW);
                const int row = std::clamp(static_cast<int>((my - m.y - 4.0f) / kTemplateItemH), 0, kTemplateRows - 1);
                const int index = column * kTemplateRows + row;
                if (index >= 0 && index < templates_.count()) {
                    selectedTemplate_ = index;
                    previewing_ = true;   // choosing one shows it; Load plays it
                }
            }
            repaint();
            return true;
        }
        if (templates_.count() > 0 && templateBox_.contains(mx, my)) {
            openDropdown_ = -1;
            templateMenuOpen_ = true;
            repaint();
            return true;
        }
        return false;
    }

    void loadTemplate()
    {
        const auto* tmpl = templates_.get(selectedTemplate_);
        if (tmpl == nullptr)
            return;
        downspout::drumgen::PatternState pattern = tmpl->pattern;
        downspout::drumgen::applyKitNotes(pattern, static_cast<downspout::drumgen::KitMapId>(intValue(kParamKitMap)));
        setState(kStateKeyTemplateLoad, downspout::drumgen::serializePatternState(pattern).c_str());
        loadedTemplate_ = true;
        previewing_ = false;
        repaint();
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
        case kParamGenre: return static_cast<int>(std::size(kGenreNames));
        case kParamStyleMode: return static_cast<int>(std::size(kStyleNames));
        case kParamResolution: return static_cast<int>(std::size(kResolutionNames));
        case kParamCaRule: return static_cast<int>(std::size(kCaRuleNames));
        case kParamCaTarget: return static_cast<int>(std::size(kCaTargetNames));
        case kParamCaEvery: return 8;
        case kParamChannel: return 16;
        case kParamConductorChannel: return 17;
        default: return 1;
        }
    }

    // The parameter value of the first item.
    static int itemOffset(const uint32_t parameter) { return parameter == kParamChannel || parameter == kParamCaEvery ? 1 : 0; }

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
        case kParamGenre: return pick(kGenreNames);
        case kParamStyleMode: return pick(kStyleNames);
        case kParamResolution: return pick(kResolutionNames);
        case kParamCaRule: return pick(kCaRuleNames);
        case kParamCaTarget: return pick(kCaTargetNames);
        case kParamCaEvery:
            std::snprintf(buffer, size, index == 0 ? "1 loop" : "%d loops", index + 1);
            return buffer;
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

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumgenUI)
};

UI* createUI()
{
    return new DrumgenUI();
}

END_NAMESPACE_DISTRHO
