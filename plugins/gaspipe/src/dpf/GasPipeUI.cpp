#include "downspout/dpf/MagnetoKit.hpp"
#include "downspout/request_counter.hpp"

#include "gaspipe_midimix.hpp"
#include "gaspipe_patches.hpp"
#include "gaspipe_text.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

START_NAMESPACE_DISTRHO

namespace gp = downspout::gaspipe;

namespace {

constexpr kit::Accent kSteel {62, 96, 116};
constexpr kit::Accent kCopper {150, 88, 52};
constexpr kit::Range kNoRange {0.0f, 1.0f, false};
constexpr float kNoDefault = 0.0f;
// Each pipe keeps its colour everywhere: fader, tube, edited knobs.
constexpr std::array<kit::Accent, gp::kPipes> kPipeColours {{{214, 126, 44}, {82, 160, 170}, {186, 96, 128}, {128, 158, 78}}};

// The MIDImix on the left.
constexpr float kDeskX = 16.0f, kDeskY = 104.0f, kDeskW = 838.0f, kDeskH = 700.0f;
constexpr float kColumnX = 26.0f, kColumnW = 88.0f, kMasterX = kColumnX + 8.0f * kColumnW + 8.0f, kMasterW = 100.0f;
constexpr float kKnobY = 176.0f, kKnobRow = 90.0f, kKnobRadius = 23.0f;
constexpr float kMuteY = 446.0f, kRecY = 490.0f, kButtonH = 32.0f;
constexpr float kFaderTop = 566.0f, kFaderH = 176.0f;
constexpr float kSideX = 868.0f, kSideW = 396.0f;

}  // namespace

class GasPipeUI : public MagnetoUI {
public:
    GasPipeUI()
        : MagnetoUI(&kNoRange, 0, &kNoDefault)
    {
        sound_ = gp::defaultValues();
        // The catalog picture shows a held note rather than a silent panel.
        if (std::getenv("DOWNSPOUT_SCREENSHOT_DEMO") != nullptr) {
            demo_ = true;
            sound_[static_cast<std::size_t>(gp::globalIndex(gp::kCouple))] = 0.35f;
            for (int p = 2; p < gp::kPipes; ++p) sound_[static_cast<std::size_t>(gp::pipeIndex(p, gp::kPipeOn))] = 1.0f;
            status_ = {0.62f, 0.34f, 0.45f, 0.5f, 2.0f, -3.0f, 21.0f, -8.0f, 0.42f, 0.36f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 48.0f};
        }
    }

protected:
    void onAction(int) override {}

    void parameterChanged(const uint32_t index, const float value) override
    {
        if (demo_) return;
        const int i = static_cast<int>(index);
        if (i < gp::kValueCount) sound_[index] = value;
        else if (i < gp::kInputCount) others_[index - gp::kValueCount] = value;
        else if (i < gp::kParameterCount) {
            // Meters arrive with every audio block. Only a change that shows is drawn, and uiIdle() limits how often.
            float& shown = status_[index - gp::kStatusStart];
            const int s = i - gp::kStatusStart;
            const float steps = s < gp::kStatusCents1 || s == gp::kStatusMeterL || s == gp::kStatusMeterR ? 200.0f : 1.0f;
            if (std::round(shown * steps) != std::round(value * steps)) statusMoved_ = true;
            shown = value;
            return;
        }
        repaint();
    }

    void uiIdle() override
    {
        if (!statusMoved_) return;
        const auto now = std::chrono::steady_clock::now();
        if (now - statusDrawn_ < std::chrono::milliseconds(50)) return;
        statusDrawn_ = now;
        statusMoved_ = false;
        repaint();
    }

    void onNanoDisplay() override
    {
        hits_.clear();
        beginFrame();
        drawHeader("GASPIPE", "four coupled pipes, played from an Akai MIDImix",
                   "Steam blows a mouth, the mouth drives a pipe, the pipe answers back. Play a note, or press Drone. Drag knobs up and down; Shift is fine, double-click resets.");
        char text[48];
        std::snprintf(text, sizeof text, "%d of %d voices", statusInt(gp::kStatusVoices), gp::kVoices);
        label(1156.0f, 37.0f, text, true, 12.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
        drawDesk();
        drawPipes();
        drawScenes();
        drawPatches();
        drawSetup();
    }

    bool onMouse(const MouseEvent& ev) override
    {
        const float x = static_cast<float>(ev.pos.getX()), y = static_cast<float>(ev.pos.getY());
        if (ev.button != 1) return false;
        if (!ev.press) {
            releaseAll();
            return true;
        }
        if (MagnetoUI::onMouse(ev)) return true;
        const bool shift = (ev.mod & kModifierShift) != 0;
        for (const Hit& h : hits_) {
            if (!h.bounds.contains(x, y)) continue;
            switch (h.kind) {
            case Kind::Knob:
            case Kind::Fader: {
                const bool twice = h.a == lastPressed_ && ev.time - lastPressTime_ < 350;
                lastPressed_ = h.a;
                lastPressTime_ = ev.time;
                if (twice) { setAll(h.a, gp::defaultValue(h.a)); return true; }
                dragging_ = h.a;
                dragFader_ = h.kind == Kind::Fader;
                dragAt_ = gp::toNormalized(gp::valueSpec(h.a), sound(h.a));
                dragY_ = y;
                for (const int i : targets(h.a)) editParameter(static_cast<uint32_t>(i), true);
                if (dragFader_ && !shift) {
                    dragAt_ = std::clamp(1.0f - (y - kFaderTop) / kFaderH, 0.0f, 1.0f);
                    setAll(h.a, gp::fromNormalized(gp::valueSpec(h.a), dragAt_));
                }
                return true;
            }
            case Kind::Note:
                if (h.a == gp::kNoteSolo) { solo_ = !solo_; note(gp::kNoteSolo, solo_); repaint(); return true; }
                if (shift && !solo_ && page() == gp::Page::Pipe && h.a >= gp::kNoteRec && h.a < gp::kNoteRec + 12 && (h.a - gp::kNoteRec) % 3 == 0) {
                    joinPipe((h.a - gp::kNoteRec) / 3);
                    return true;
                }
                held_ = h.a;
                note(h.a, true);
                return true;
            case Kind::Request: request(h.a); return true;
            case Kind::Pipe:
                if (shift) joinPipe(h.a); else send(gp::globalIndex(gp::kEditMask), static_cast<float>(1 << h.a));
                return true;
            case Kind::Patch: loadPatch(h.a); return true;
            case Kind::Step: {
                const gp::ControlSpec& s = gp::valueSpec(h.a);
                float v = sound(h.a) + (x < h.bounds.x + h.bounds.w * 0.5f ? -1.0f : 1.0f);
                if (v > s.maximum) v = s.minimum;
                if (v < s.minimum) v = s.maximum;
                send(h.a, v);
                return true;
            }
            }
        }
        return false;
    }

    bool onMotion(const MotionEvent& ev) override
    {
        const float x = static_cast<float>(ev.pos.getX()), y = static_cast<float>(ev.pos.getY());
        if (dragging_ < 0) {
            int over = -1;
            for (const Hit& h : hits_)
                if (h.kind == Kind::Patch && h.bounds.contains(x, y)) over = h.a;
            if (over != hoverPatch_) { hoverPatch_ = over; repaint(); }
            return false;
        }
        const float travel = (dragFader_ ? kFaderH : 180.0f) * ((ev.mod & kModifierShift) != 0 ? 8.0f : 1.0f);
        dragAt_ = std::clamp(dragAt_ + (dragY_ - y) / travel, 0.0f, 1.0f);
        dragY_ = y;
        setAll(dragging_, gp::fromNormalized(gp::valueSpec(dragging_), dragAt_));
        return true;
    }

    bool onScroll(const ScrollEvent& ev) override
    {
        const float x = static_cast<float>(ev.pos.getX()), y = static_cast<float>(ev.pos.getY());
        for (const Hit& h : hits_) {
            if ((h.kind != Kind::Knob && h.kind != Kind::Fader) || !h.bounds.contains(x, y)) continue;
            const gp::ControlSpec& s = gp::valueSpec(h.a);
            const float up = ev.delta.getY() > 0.0 ? 1.0f : -1.0f;
            const float next = s.curve == gp::Curve::Integer
                                   ? sound(h.a) + up
                                   : gp::fromNormalized(s, gp::toNormalized(s, sound(h.a)) + up * ((ev.mod & kModifierShift) != 0 ? 0.002f : 0.02f));
            setAll(h.a, gp::clampValue(s, next));
            return true;
        }
        return false;
    }

private:
    enum class Kind { Knob, Fader, Note, Request, Pipe, Patch, Step };
    struct Hit { Kind kind; int a; Rect bounds; };

    [[nodiscard]] float sound(const int i) const { return sound_[static_cast<std::size_t>(i)]; }
    [[nodiscard]] int soundInt(const int i) const { return static_cast<int>(std::lround(sound(i))); }
    [[nodiscard]] float status(const int s) const { return status_[static_cast<std::size_t>(s)]; }
    [[nodiscard]] int statusInt(const int s) const { return static_cast<int>(std::lround(status(s))); }
    [[nodiscard]] gp::Page page() const { return static_cast<gp::Page>(std::clamp(soundInt(gp::globalIndex(gp::kPage)), 0, 2)); }
    [[nodiscard]] unsigned editMask() const { return static_cast<unsigned>(std::clamp(soundInt(gp::globalIndex(gp::kEditMask)), 1, 15)); }
    [[nodiscard]] int leadPipe() const
    {
        for (int p = 0; p < gp::kPipes; ++p)
            if ((editMask() >> p) & 1u) return p;
        return 0;
    }

    // ── Sending ──────────────────────────────────────────────────────────────

    void send(const int index, const float value)
    {
        sound_[static_cast<std::size_t>(index)] = value;
        setParameterValue(static_cast<uint32_t>(index), value);
        repaint();
    }

    // A knob on the PIPE page moves every pipe being edited.
    [[nodiscard]] std::vector<int> targets(const int index) const
    {
        if (index >= gp::kLfoStart || index % gp::kPipeParamCount >= gp::kKnobs) return {index};
        std::vector<int> all;
        for (int p = 0; p < gp::kPipes; ++p)
            if ((editMask() >> p) & 1u) all.push_back(gp::pipeIndex(p, index % gp::kPipeParamCount));
        return all;
    }
    void setAll(const int index, const float value)
    {
        for (const int i : targets(index))
            if (sound(i) != value) send(i, value);
    }

    void request(const int r)
    {
        float& count = others_[static_cast<std::size_t>(r)];
        count = downspout::RequestCounter::next(count);
        setParameterValue(static_cast<uint32_t>(gp::kRequestStart + r), count);
        repaint();
    }

    // Clicking a button is pressing it on the desk: the same code decides what it does.
    void note(const int number, const bool down)
    {
        gp::Values v = sound_;
        v[static_cast<std::size_t>(gp::globalIndex(gp::kControllerCh))] = 1.0f;
        gp::MidiMix::Changed changed;
        unsigned requests = 0;
        desk_.handle({static_cast<std::uint8_t>(down ? 0x90 : 0x80), static_cast<std::uint8_t>(number), static_cast<std::uint8_t>(down ? 127 : 0)}, v, changed, requests);
        for (int i = 0; i < gp::kValueCount; ++i)
            if (changed.test(static_cast<std::size_t>(i))) send(i, v[static_cast<std::size_t>(i)]);
        for (int r = 0; r < gp::kRequestCount; ++r)
            if ((requests >> r) & 1u) request(r);
    }

    void joinPipe(const int pipe)
    {
        const unsigned next = editMask() ^ (1u << pipe);
        send(gp::globalIndex(gp::kEditMask), static_cast<float>(next != 0 ? next : 1u << pipe));
    }

    void loadPatch(const int patch)
    {
        // The number goes first: it tells the processor to remember what was there, for Undo.
        float& shown = others_[gp::kPatchIndex - gp::kValueCount];
        shown = static_cast<float>(patch + 1);
        setParameterValue(gp::kPatchIndex, shown);
        gp::Values v = sound_;
        gp::applyPatch(patch, v);
        for (int i = 0; i < gp::kSoundCount; ++i)
            if (v[static_cast<std::size_t>(i)] != sound(i)) send(i, v[static_cast<std::size_t>(i)]);
        repaint();
    }

    void releaseAll()
    {
        if (dragging_ >= 0)
            for (const int i : targets(dragging_)) editParameter(static_cast<uint32_t>(i), false);
        dragging_ = -1;
        if (held_ >= 0) note(held_, false);
        held_ = -1;
    }

    // ── Drawing ──────────────────────────────────────────────────────────────

    void box(const Rect& b, const laf::Colour& face, const bool edged = true)
    {
        beginPath(); fc(face); roundedRect(b.x, b.y, b.w, b.h, laf::kRadiusSmall); fill();
        if (!edged) return;
        beginPath(); sc(theme().border); strokeWidth(1.0f); roundedRect(b.x, b.y, b.w, b.h, laf::kRadiusSmall); stroke();
    }

    [[nodiscard]] static laf::Colour colour(const Accent& a, const int alpha = 255)
    {
        return {static_cast<uint8_t>(a.r), static_cast<uint8_t>(a.g), static_cast<uint8_t>(a.b), static_cast<uint8_t>(alpha)};
    }

    void centred(const float x, const float y, const std::string& s, const laf::Colour& c, const float size)
    {
        fc(c);
        fontSize(size);
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        text(x, y, s.c_str(), nullptr);
    }

    void button(const Rect& b, const std::string& name, const bool lit, const laf::Colour& lamp, const Kind kind, const int a, const float size = 12.0f)
    {
        box(b, lit ? lamp : theme().buttonFace);
        centred(b.x + b.w * 0.5f, b.y + b.h * 0.5f, name, lit ? laf::Colour(18, 16, 12) : theme().textPrimary, size);
        hits_.push_back({kind, a, b});
    }

    // Which control the hardware is being guided to: -1 none.
    [[nodiscard]] int guided() const { return statusInt(gp::kStatusPickup) > 0 ? (statusInt(gp::kStatusPickup) - 1) / 2 : -1; }
    [[nodiscard]] bool guidedUp() const { return ((statusInt(gp::kStatusPickup) - 1) & 1) != 0; }

    void guideMark(const float x, const float y)
    {
        const float d = guidedUp() ? -1.0f : 1.0f;
        beginPath();
        fc(theme().accent);
        moveTo(x, y + d * 6.0f); lineTo(x - 6.0f, y - d * 4.0f); lineTo(x + 6.0f, y - d * 4.0f);
        closePath();
        fill();
    }

    void drawKnob(const int control, const float cx, const float cy, const int index)
    {
        const auto& t = theme();
        const gp::ControlSpec& s = gp::valueSpec(index);
        const float n = gp::toNormalized(s, sound(index));
        const float from = 0.75f * static_cast<float>(M_PI), sweep = 1.5f * static_cast<float>(M_PI);
        centred(cx, cy - kKnobRadius - 13.0f, s.label, t.textDim, 11.0f);
        beginPath(); sc(t.controlTrack); strokeWidth(5.0f); arc(cx, cy, kKnobRadius, from, from + sweep, CW); stroke();
        // Two-sided controls fill from their centre.
        const bool centredRange = s.minimum < 0.0f && s.maximum == -s.minimum;
        const float zero = centredRange ? 0.5f : 0.0f;
        const Accent accent = page() == gp::Page::Pipe ? kPipeColours[static_cast<std::size_t>(leadPipe())] : page() == gp::Page::Motion ? Accent {150, 132, 190} : Accent {104, 156, 196};
        if (std::fabs(n - zero) > 0.004f) {
            beginPath(); sc(colour(accent)); strokeWidth(5.0f);
            arc(cx, cy, kKnobRadius, from + sweep * std::min(n, zero), from + sweep * std::max(n, zero), CW);
            stroke();
        }
        beginPath(); fc(t.controlKnob); circle(cx, cy, kKnobRadius - 6.0f); fill();
        const float a = from + sweep * n;
        beginPath(); sc(t.textPrimary); strokeWidth(2.0f);
        moveTo(cx + 5.0f * std::cos(a), cy + 5.0f * std::sin(a)); lineTo(cx + 15.0f * std::cos(a), cy + 15.0f * std::sin(a)); stroke();
        centred(cx, cy + kKnobRadius + 8.0f, gp::valueText(index, sound_), t.textPrimary, 11.5f);
        if (guided() == control) guideMark(cx + 32.0f, cy);
        hits_.push_back({Kind::Knob, index, {cx - 34.0f, cy - 34.0f, 68.0f, 72.0f}});
    }

    void drawFader(const int fader, const float cx)
    {
        const auto& t = theme();
        const int index = gp::faderParameter(fader);
        const float n = gp::toNormalized(gp::valueSpec(index), sound(index));
        const Accent accent = fader < gp::kPipes ? kPipeColours[static_cast<std::size_t>(fader)] : fader == 8 ? Accent {200, 195, 180} : Accent {176, 150, 92};
        centred(cx, kFaderTop - 18.0f, gp::faderName(fader), t.textDim, 12.0f);
        beginPath(); fc(t.controlTrack); roundedRect(cx - 4.0f, kFaderTop, 8.0f, kFaderH, 3.0f); fill();
        const float y = kFaderTop + kFaderH * (1.0f - n);
        beginPath(); fc(colour(accent)); roundedRect(cx - 4.0f, y, 8.0f, kFaderH * n, 3.0f); fill();
        for (int i = 0; i <= 4; ++i) {
            const float ty = kFaderTop + kFaderH * 0.25f * static_cast<float>(i);
            beginPath(); sc(t.border); strokeWidth(1.0f);
            moveTo(cx - 20.0f, ty); lineTo(cx - 11.0f, ty); moveTo(cx + 11.0f, ty); lineTo(cx + 20.0f, ty);
            stroke();
        }
        const Rect cap {cx - 17.0f, y - 9.0f, 34.0f, 18.0f};
        box(cap, t.controlKnob);
        beginPath(); sc(t.textPrimary); strokeWidth(2.0f); moveTo(cap.x + 4.0f, y); lineTo(cap.x + cap.w - 4.0f, y); stroke();
        centred(cx, kFaderTop + kFaderH + 21.0f, gp::valueText(index, sound_), t.textPrimary, 11.5f);
        if (guided() == gp::kKnobs + fader) guideMark(cx + 28.0f, y);
        hits_.push_back({Kind::Fader, index, {cx - 26.0f, kFaderTop - 8.0f, 52.0f, kFaderH + 16.0f}});
    }

    void drawDesk()
    {
        const auto& t = theme();
        std::string edited;
        if (page() == gp::Page::Pipe) {
            edited = "knobs edit pipe";
            for (int p = 0; p < gp::kPipes; ++p)
                if ((editMask() >> p) & 1u) edited += " " + std::to_string(p + 1);
        } else {
            edited = page() == gp::Page::Motion ? "knobs edit the four LFOs" : "knobs edit coupling, voices and reverb";
        }
        const std::string title = std::string("MIDIMIX: ") + gp::kPageNames[static_cast<std::size_t>(page())] + " PAGE";
        drawPanel({kDeskX, kDeskY, kDeskW, kDeskH}, title.c_str(), kSteel, edited.c_str());

        std::uint32_t lights = static_cast<std::uint32_t>(std::max(0, statusInt(gp::kStatusLeds)));
        if (solo_ || demo_) {
            gp::LedInputs in;
            in.scene = statusInt(gp::kStatusScene);
            in.storedScenes = static_cast<unsigned>(statusInt(gp::kStatusScenes));
            lights = desk_.leds(sound_, in);
        }
        const auto lit = [&](const int led) { return ((lights >> led) & 1u) != 0; };
        const laf::Colour amber(232, 168, 48), red(226, 92, 76), green(120, 190, 104);

        for (int c = 0; c < gp::kColumns; ++c) {
            const float x = kColumnX + kColumnW * static_cast<float>(c), cx = x + kColumnW * 0.5f;
            if (c > 0) { beginPath(); sc(t.border); strokeWidth(1.0f); moveTo(x, kDeskY + 40.0f); lineTo(x, kDeskY + kDeskH - 12.0f); stroke(); }
            centred(cx, kDeskY + 48.0f, gp::columnName(page(), c), t.textPrimary, 12.0f);
            for (int r = 0; r < gp::kRows; ++r)
                drawKnob(c * gp::kRows + r, cx, kKnobY + 32.0f + kKnobRow * static_cast<float>(r), gp::knobParameter(page(), c, r, leadPipe()));
            button({x + 6.0f, kMuteY, kColumnW - 12.0f, kButtonH}, gp::muteName(c, solo_), lit(gp::kLedMute + c), amber, Kind::Note, gp::kNoteMute + 3 * c);
            button({x + 6.0f, kRecY, kColumnW - 12.0f, kButtonH}, gp::recName(page(), c, solo_), lit(gp::kLedRec + c), red, Kind::Note, gp::kNoteRec + 3 * c);
            drawFader(c, cx);
        }

        // Right-hand strip, as on the desk: bank buttons, SOLO, master fader.
        const float mx = kMasterX + kMasterW * 0.5f;
        beginPath(); sc(t.border); strokeWidth(1.0f); moveTo(kMasterX - 2.0f, kDeskY + 40.0f); lineTo(kMasterX - 2.0f, kDeskY + kDeskH - 12.0f); stroke();
        const Rect wide {kMasterX + 6.0f, 0.0f, kMasterW - 12.0f, kButtonH};
        centred(mx, 172.0f, "PAGES", t.textPrimary, 11.0f);
        button({wide.x, 186.0f, wide.w, wide.h}, "Motion", lit(gp::kLedBankLeft), green, Kind::Note, gp::kNoteBankLeft);
        centred(mx, 230.0f, "BANK LEFT", t.textDim, 10.0f);
        button({wide.x, 246.0f, wide.w, wide.h}, "Space", lit(gp::kLedBankRight), green, Kind::Note, gp::kNoteBankRight);
        centred(mx, 290.0f, "BANK RIGHT", t.textDim, 10.0f);
        centred(mx, 318.0f, "both dark: PIPE", t.textDim, 10.0f);
        centred(mx, kMuteY - 14.0f, "MUTE and REC", t.textDim, 10.0f);
        button({wide.x, kMuteY, wide.w, kRecY + kButtonH - kMuteY}, solo_ ? "SOLO on" : "SOLO", solo_, laf::Colour(200, 195, 180), Kind::Note, gp::kNoteSolo, 13.0f);
        drawFader(8, mx - 14.0f);
        for (int c = 0; c < 2; ++c) {
            const float level = std::clamp(status(gp::kStatusMeterL + c), 0.0f, 1.0f);
            const float x = mx + 24.0f + 9.0f * static_cast<float>(c), h = kFaderH * std::sqrt(level);
            beginPath(); fc(t.meterOff); rect(x, kFaderTop, 6.0f, kFaderH); fill();
            beginPath(); fc(level > 0.75f ? t.danger : t.meterOn); rect(x, kFaderTop + kFaderH - h, 6.0f, h); fill();
        }
    }

    void drawPipes()
    {
        const auto& t = theme();
        const Rect b {kSideX, 104.0f, kSideW, 252.0f};
        const int shape = soundInt(gp::globalIndex(gp::kTopology));
        const float couple = sound(gp::globalIndex(gp::kCouple));
        char right[48];
        std::snprintf(right, sizeof right, "coupled: %s %.0f%%", gp::kTopologyNames[static_cast<std::size_t>(std::clamp(shape, 0, 3))], 100.0 * couple);
        drawPanel(b, "PIPES", kCopper, right);

        const float w = b.w / 4.0f, base = b.y + 186.0f;
        const auto centre = [&](const int p) { return b.x + w * (static_cast<float>(p) + 0.5f); };
        const auto on = [&](const int p) { return sound(gp::pipeIndex(p, gp::kPipeOn)) >= 0.5f; };

        // Links under the pipes, drawn only between pipes that are on, as the engine does it.
        std::vector<int> live;
        for (int p = 0; p < gp::kPipes; ++p) if (on(p)) live.push_back(p);
        const auto link = [&](const int from, const int to, const bool arrow) {
            const float a = centre(from), z = centre(to), drop = base + 14.0f + 5.0f * static_cast<float>(std::abs(to - from));
            beginPath();
            sc(couple > 0.001f ? t.accent : t.border);
            strokeWidth(1.0f + 3.0f * couple);
            moveTo(a, base + 4.0f); bezierTo(a, drop + 8.0f, z, drop + 8.0f, z, base + 4.0f);
            stroke();
            if (arrow) { beginPath(); fc(couple > 0.001f ? t.accent : t.border); moveTo(z, base + 1.0f); lineTo(z - 5.0f, base + 11.0f); lineTo(z + 5.0f, base + 11.0f); closePath(); fill(); }
        };
        const int n = static_cast<int>(live.size());
        const auto pipeAt = [&](const int i) { return live[static_cast<std::size_t>(i % n)]; };
        if (n > 1) {
            if (shape == 0) for (int i = 0; i + 1 < n; i += 2) link(pipeAt(i), pipeAt(i + 1), false);
            else if (shape == 1) for (int i = 0; i < (n == 2 ? 1 : n); ++i) link(pipeAt(i), pipeAt(i + 1), false);
            else for (int i = 1; i < n; ++i) link(shape == 2 ? pipeAt(i - 1) : pipeAt(0), pipeAt(i), shape == 2);
        }

        for (int p = 0; p < gp::kPipes; ++p) {
            const float cx = centre(p);
            const Accent accent = kPipeColours[static_cast<std::size_t>(p)];
            const bool edited = ((editMask() >> p) & 1u) != 0;
            const int mouth = std::clamp(soundInt(gp::pipeIndex(p, gp::kMouth)), 0, 3);
            // Length follows Tune: an octave up is a shorter pipe.
            const float tune = sound(gp::pipeIndex(p, gp::kTune));
            const float height = 36.0f + 76.0f * (24.0f - tune) / 60.0f;
            const Rect tube {cx - 13.0f, base - height, 26.0f, height};
            globalAlpha(on(p) ? 1.0f : 0.35f);
            beginPath(); fc(t.controlTrack); rect(tube.x, tube.y, tube.w, tube.h); fill();
            const float level = std::clamp(std::sqrt(std::max(0.0f, status(gp::kStatusLevel1 + p)) * 0.8f), 0.0f, 1.0f);
            beginPath(); fc(colour(accent)); rect(tube.x + 2.0f, tube.y + tube.h * (1.0f - level), tube.w - 4.0f, tube.h * level); fill();
            beginPath(); sc(colour(accent)); strokeWidth(2.0f); rect(tube.x, tube.y, tube.w, tube.h); stroke();
            // A stopped pipe wears a cap, as much as Bore closes it.
            const float bore = sound(gp::pipeIndex(p, gp::kBore));
            if (bore > 0.02f) { beginPath(); fc(colour(accent)); rect(tube.x - 3.0f, tube.y - 5.0f, (tube.w + 6.0f) * bore, 5.0f); fill(); }
            globalAlpha(1.0f);
            const std::string name = std::to_string(p + 1) + " " + gp::kMouthNames[static_cast<std::size_t>(mouth)];
            const Rect tag {cx - 40.0f, b.y + 40.0f, 80.0f, 22.0f};
            box(tag, edited ? colour(accent) : t.buttonFace);
            centred(cx, tag.y + 11.0f, name, edited ? laf::Colour(18, 16, 12) : t.textPrimary, 12.0f);
            char text[32];
            const float cents = std::round(status(gp::kStatusCents1 + p)) + 0.0f;
            if (!on(p)) std::snprintf(text, sizeof text, "off");
            else if (status(gp::kStatusLevel1 + p) < 0.005f) std::snprintf(text, sizeof text, "silent");
            else std::snprintf(text, sizeof text, "%+.0f cents", cents);
            centred(cx, b.y + b.h - 14.0f, text, on(p) && std::fabs(cents) > 15.0f ? t.accent : t.textDim, 11.5f);
            hits_.push_back({Kind::Pipe, p, {cx - w * 0.5f + 4.0f, b.y + 36.0f, w - 8.0f, b.h - 40.0f}});
        }
    }

    void drawScenes()
    {
        const Rect b {kSideX, 364.0f, kSideW, 126.0f};
        drawPanel(b, "SCENES", kCopper, "Morph Time glides between them");
        const float w = (b.w - 24.0f - 18.0f) / 4.0f;
        const int current = statusInt(gp::kStatusScene), stored = statusInt(gp::kStatusScenes);
        constexpr std::array<int, 4> actions {{gp::kStrike, gp::kVary, gp::kUndo, gp::kPanic}};
        for (int i = 0; i < 4; ++i) {
            const float x = b.x + 12.0f + (w + 6.0f) * static_cast<float>(i);
            const std::string name = ((stored >> i) & 1) != 0 ? "Scene " + std::to_string(i + 1) : gp::patchName(gp::kStartScenes[static_cast<std::size_t>(i)]);
            button({x, b.y + 40.0f, w, 24.0f}, name, current == i + 1, theme().accent, Kind::Request, gp::kRecall1 + i, 11.0f);
            button({x, b.y + 67.0f, w, 18.0f}, "store", false, theme().accent, Kind::Request, gp::kStore1 + i, 10.0f);
            button({x, b.y + 94.0f, w, 24.0f}, gp::kRequestNames[static_cast<std::size_t>(actions[static_cast<std::size_t>(i)])], false, theme().accent, Kind::Request, actions[static_cast<std::size_t>(i)]);
        }
    }

    void drawPatches()
    {
        const Rect b {kSideX, 498.0f, kSideW, 232.0f};
        drawPanel(b, "PATCHES", kCopper, "Undo brings back what was there");
        const int loaded = static_cast<int>(std::lround(others_[gp::kPatchIndex - gp::kValueCount])) - 1;
        const float w = (b.w - 24.0f - 6.0f) / 2.0f;
        for (int i = 0; i < gp::kPatchCount; ++i) {
            const Rect r {b.x + 12.0f + (w + 6.0f) * static_cast<float>(i / 8), b.y + 38.0f + 20.0f * static_cast<float>(i % 8), w, 18.0f};
            button(r, gp::patchName(i), i == loaded, theme().accent, Kind::Patch, i, 11.5f);
        }
        const int about = hoverPatch_ >= 0 ? hoverPatch_ : loaded;
        fc(theme().textDim);
        fontSize(11.0f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        textBox(b.x + 12.0f, b.y + 203.0f, b.w - 24.0f, about >= 0 ? gp::patchHint(about) : "Point at a patch to see what to try with it.", nullptr);
    }

    void drawSetup()
    {
        const Rect b {kSideX, 738.0f, kSideW, 66.0f};
        beginPath(); fc(theme().surface); roundedRect(b.x, b.y, b.w, b.h, laf::kRadiusPanel); fill();
        constexpr std::array<int, 4> items {{gp::kControllerCh, gp::kPickup, gp::kLeds, gp::kBendRange}};
        constexpr std::array<const char*, 4> names {{"MIDImix channel", "Knob pickup", "MIDImix lights", "Bend range"}};
        const float w = (b.w - 24.0f - 18.0f) / 4.0f;
        for (int i = 0; i < 4; ++i) {
            const int index = gp::globalIndex(items[static_cast<std::size_t>(i)]);
            const Rect r {b.x + 12.0f + (w + 6.0f) * static_cast<float>(i), b.y + 28.0f, w, 24.0f};
            label(r.x, b.y + 10.0f, names[static_cast<std::size_t>(i)], true, 11.0f);
            box(r, theme().buttonFace);
            centred(r.x + r.w * 0.5f, r.y + 12.0f, gp::valueText(index, sound_), theme().textPrimary, 12.0f);
            centred(r.x + 9.0f, r.y + 12.0f, "<", theme().textDim, 12.0f);
            centred(r.x + r.w - 9.0f, r.y + 12.0f, ">", theme().textDim, 12.0f);
            hits_.push_back({Kind::Step, index, r});
        }
    }

    gp::Values sound_ {};
    std::array<float, gp::kInputCount - gp::kValueCount> others_ {};   // request counts, then the patch number
    std::array<float, gp::kStatusCount> status_ {};
    gp::MidiMix desk_ {};
    std::vector<Hit> hits_ {};
    std::chrono::steady_clock::time_point statusDrawn_ {};
    bool statusMoved_ = false;
    bool demo_ = false, solo_ = false, dragFader_ = false;
    int held_ = -1, dragging_ = -1, lastPressed_ = -1, hoverPatch_ = -1;
    uint lastPressTime_ = 0;
    float dragAt_ = 0.0f, dragY_ = 0.0f;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GasPipeUI)
};

UI* createUI() { return new GasPipeUI(); }

END_NAMESPACE_DISTRHO
