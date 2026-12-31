#include "downspout/dpf/MagnetoKit.hpp"
#include "downspout/request_counter.hpp"

#include "nodal_kits.hpp"
#include "nodal_model.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

START_NAMESPACE_DISTRHO

namespace nd = downspout::nodal;

namespace {

constexpr kit::Range kNoRange {0.0f, 1.0f, false};
constexpr float kNoDefault = 0.0f;
constexpr kit::Accent kSlate {70, 92, 104};
constexpr kit::Accent kSkinColour {196, 116, 74}, kMetalColour {186, 156, 72}, kRoomColour {92, 132, 150};

// The kit as a drummer sees it: cymbals behind, drums in front.
constexpr std::array<int, nd::kPieces> kLayout {{nd::kHat, nd::kCrash, nd::kRide, nd::kTom1, nd::kTom2, nd::kSpare, nd::kSnare, nd::kKick, nd::kFloor}};
constexpr kit::Rect kKitPanel {16.0f, 104.0f, 612.0f, 700.0f};
constexpr kit::Rect kPiecePanel {640.0f, 104.0f, 624.0f, 424.0f};
constexpr kit::Rect kKitsPanel {640.0f, 536.0f, 624.0f, 126.0f};
constexpr kit::Rect kRoomPanel {640.0f, 670.0f, 624.0f, 134.0f};
constexpr float kPadW = 200.0f, kPadH = 218.0f, kLargest = 84.0f;
constexpr float kPi = 3.14159265f;

}  // namespace

class NodalUI : public MagnetoUI {
public:
    NodalUI()
        : MagnetoUI(&kNoRange, 0, &kNoDefault)
    {
        nd::prepareTables();
        sound_ = nd::defaultValues();
        before_ = sound_;
        others_[nd::kPanelKit] = 1.0f;
        for (auto& p : pads_) p = std::make_unique<Pad>();
        for (int p = 0; p < nd::kPieces; ++p) status_[static_cast<std::size_t>(nd::kStatusSpot + p)] = -1.0f;
        // The catalog picture shows a kit being played rather than a silent one.
        if (std::getenv("DOWNSPOUT_SCREENSHOT_DEMO") != nullptr) {
            demo_ = true;
            status_[nd::kStatusMeterL] = 0.42f;
            status_[nd::kStatusMeterR] = 0.36f;
            status_[nd::kStatusOpen] = 1.0f;
            const auto played = [this](const int piece, const float ringing, const float spot, const float angle) {
                status_[static_cast<std::size_t>(nd::kStatusActivity + piece)] = ringing;
                status_[static_cast<std::size_t>(nd::kStatusSpot + piece)] = spot;
                status_[static_cast<std::size_t>(nd::kStatusAngle + piece)] = angle;
            };
            played(nd::kSnare, 0.8f, 0.55f, 0.7f);
            played(nd::kCrash, 0.5f, 0.92f, 2.2f);
            played(nd::kFloor, 0.3f, 0.25f, -0.6f);
        }
    }

protected:
    void onAction(int) override {}

    void parameterChanged(const uint32_t index, const float value) override
    {
        const int i = static_cast<int>(index);
        if (i < nd::kValueCount) {
            if (sound_[index] == value) return;
            sound_[index] = value;
            if (i < nd::kGlobalStart) pads_[static_cast<std::size_t>(i / nd::kPieceParams)]->stale = true;
        } else if (i < nd::kInputCount) {
            others_[index - nd::kValueCount] = value;
        } else if (i < nd::kParameterCount) {
            // These arrive with every audio block. Only a change that shows is drawn, and uiIdle() limits how often.
            if (demo_) return;
            float& shown = status_[index - nd::kStatusStart];
            if (std::round(shown * 100.0f) != std::round(value * 100.0f)) statusMoved_ = true;
            shown = value;
            return;
        }
        repaint();
    }

    void sampleRateChanged(double) override
    {
        for (auto& p : pads_) p->stale = true;
        repaint();
    }

    void uiIdle() override
    {
        if (!statusMoved_) return;
        const auto now = std::chrono::steady_clock::now();
        if (now - statusDrawn_ < std::chrono::milliseconds(40)) return;
        statusDrawn_ = now;
        statusMoved_ = false;
        repaint();
    }

    void onNanoDisplay() override
    {
        hits_.clear();
        beginFrame();
        drawHeader("NODAL", "a drum kit made of ringing patterns",
                   "Click a drum or cymbal where you want to hit it: Shift is soft, Ctrl is hard. The lines are where it stands still. Right-click sets the spot that notes play.");
        drawKit();
        drawPiece();
        drawKits();
        drawRoom();
    }

    bool onMouse(const MouseEvent& ev) override
    {
        const float x = static_cast<float>(ev.pos.getX()), y = static_cast<float>(ev.pos.getY());
        if (!ev.press) {
            if (dragging_ >= 0) editParameter(static_cast<uint32_t>(dragging_), false);
            dragging_ = -1;
            return ev.button == 1;
        }
        if (ev.button == kMouseButtonRight) {
            for (const Hit& h : hits_)
                if (h.kind == Kind::Pad && h.bounds.contains(x, y)) {
                    chosen_ = h.a;
                    const Place at = placeOn(h, x, y);
                    if (at.spot <= 1.0f) send(nd::pieceIndex(h.a, nd::kSpot), at.spot);
                    repaint();
                    return true;
                }
            return false;
        }
        if (ev.button != 1) return false;
        if (MagnetoUI::onMouse(ev)) return true;
        for (const Hit& h : hits_) {
            if (!h.bounds.contains(x, y)) continue;
            switch (h.kind) {
            case Kind::Pad: {
                chosen_ = h.a;
                const Place at = placeOn(h, x, y);
                if (at.spot <= 1.08f) hit(h.a, std::min(1.0f, at.spot), at.angle, (ev.mod & kModifierShift) != 0 ? 0.3f : (ev.mod & kModifierControl) != 0 ? 1.0f : 0.7f);
                repaint();
                return true;
            }
            case Kind::Slider:
            case Kind::Bar: {
                const bool twice = h.a == lastPressed_ && ev.time - lastPressTime_ < 350;
                lastPressed_ = h.a;
                lastPressTime_ = ev.time;
                if (twice) { send(h.a, nd::defaultValue(h.a)); return true; }
                dragging_ = h.a;
                dragBounds_ = h.bounds;
                dragBar_ = h.kind == Kind::Bar;
                editParameter(static_cast<uint32_t>(h.a), true);
                dragFrom_ = dragBar_ ? y : x;
                dragAt_ = nd::toNormalized(nd::valueSpec(h.a), sound(h.a));
                if ((ev.mod & kModifierShift) == 0) {
                    dragAt_ = along(x, y);
                    send(h.a, nd::fromNormalized(nd::valueSpec(h.a), dragAt_));
                }
                return true;
            }
            case Kind::Choice: send(h.a, static_cast<float>(h.b)); return true;
            case Kind::Kit: loadKit(h.a); return true;
            case Kind::Vary: vary(); return true;
            case Kind::Undo: undo(); return true;
            case Kind::Damp: request(nd::kDampAll); return true;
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
                if (h.kind == Kind::Kit && h.bounds.contains(x, y)) over = h.a;
            if (over != hoverKit_) { hoverKit_ = over; repaint(); }
            return false;
        }
        const float at = dragBar_ ? y : x;
        const float length = dragBar_ ? -dragBounds_.h : dragBounds_.w;
        dragAt_ = (ev.mod & kModifierShift) != 0 ? std::clamp(dragAt_ + (at - dragFrom_) / (8.0f * length), 0.0f, 1.0f) : along(x, y);
        dragFrom_ = at;
        send(dragging_, nd::fromNormalized(nd::valueSpec(dragging_), dragAt_));
        return true;
    }

    bool onScroll(const ScrollEvent& ev) override
    {
        const float x = static_cast<float>(ev.pos.getX()), y = static_cast<float>(ev.pos.getY());
        for (const Hit& h : hits_) {
            if ((h.kind != Kind::Slider && h.kind != Kind::Bar) || !h.bounds.contains(x, y)) continue;
            const nd::ControlSpec& s = nd::valueSpec(h.a);
            const float up = ev.delta.getY() > 0.0 ? 1.0f : -1.0f;
            send(h.a, s.curve == nd::Curve::Integer ? nd::clampValue(s, sound(h.a) + up)
                                                    : nd::fromNormalized(s, nd::toNormalized(s, sound(h.a)) + up * ((ev.mod & kModifierShift) != 0 ? 0.002f : 0.02f)));
            return true;
        }
        return false;
    }

private:
    enum class Kind { Pad, Slider, Bar, Choice, Kit, Vary, Undo, Damp };
    struct Hit { Kind kind; int a, b; Rect bounds; };
    struct Place { float spot, angle; };
    // One pattern: straight lines through the middle and rings around it.
    struct Pattern { int across; float axis, strength; std::vector<float> rings; };
    struct Pad {
        nd::Model model;
        std::array<float, nd::kMaxModes> gains {};
        std::vector<Pattern> patterns;
        float spot = -1.0f, angle = 0.0f;
        bool stale = true;
    };

    [[nodiscard]] float sound(const int i) const { return sound_[static_cast<std::size_t>(i)]; }
    [[nodiscard]] float control(const int piece, const int c) const { return sound(nd::pieceIndex(piece, c)); }
    [[nodiscard]] float status(const int s) const { return status_[static_cast<std::size_t>(s)]; }
    [[nodiscard]] static Accent accentOf(const int piece) { return nd::isSkin(piece) ? kSkinColour : kMetalColour; }
    [[nodiscard]] static laf::Colour colour(const Accent& a, const int alpha = 255)
    {
        return {static_cast<uint8_t>(a.r), static_cast<uint8_t>(a.g), static_cast<uint8_t>(a.b), static_cast<uint8_t>(std::clamp(alpha, 0, 255))};
    }

    // ── Sending ──────────────────────────────────────────────────────────────

    void send(const int index, const float value)
    {
        sound_[static_cast<std::size_t>(index)] = value;
        if (index < nd::kGlobalStart) pads_[static_cast<std::size_t>(index / nd::kPieceParams)]->stale = true;
        setParameterValue(static_cast<uint32_t>(index), value);
        repaint();
    }
    void sendPanel(const int which, const float value)
    {
        others_[static_cast<std::size_t>(which)] = value;
        setParameterValue(static_cast<uint32_t>(nd::kPanelStart + which), value);
    }
    void request(const int index)
    {
        float& count = others_[static_cast<std::size_t>(index - nd::kValueCount)];
        count = downspout::RequestCounter::next(count);
        setParameterValue(static_cast<uint32_t>(index), count);
    }
    void hit(const int piece, const float spot, const float angle, const float force)
    {
        sendPanel(nd::kPanelSpot, spot);
        sendPanel(nd::kPanelAngle, angle);
        sendPanel(nd::kPanelForce, force);
        request(nd::kStrikeStart + piece);
    }

    void change(const nd::Values& to)
    {
        for (int i = 0; i < nd::kValueCount; ++i)
            if (to[static_cast<std::size_t>(i)] != sound(i)) send(i, to[static_cast<std::size_t>(i)]);
        repaint();
    }
    void remember()
    {
        before_ = sound_;
        kitBefore_ = others_[nd::kPanelKit];
        canUndo_ = true;
    }
    void loadKit(const int kitNumber)
    {
        remember();
        nd::Values v = sound_;
        nd::applyKit(kitNumber, v);
        sendPanel(nd::kPanelKit, static_cast<float>(kitNumber + 1));
        change(v);
    }
    // Nudges what the chosen piece is made of. Its level, place and note stay.
    void vary()
    {
        remember();
        nd::Values v = sound_;
        for (int c = 0; c < nd::kPieceParams; ++c) {
            if (c == nd::kLevel || c == nd::kPan || c == nd::kNote) continue;
            const int i = nd::pieceIndex(chosen_, c);
            const nd::ControlSpec& s = nd::valueSpec(i);
            if (s.curve == nd::Curve::Integer) continue;
            const float now = nd::toNormalized(s, sound(i));
            if (now <= 0.0f) continue;                                          // what is off stays off
            random_ = random_ * 1664525u + 1013904223u;
            const float push = static_cast<float>(random_ >> 8) / 8388608.0f - 1.0f;
            v[static_cast<std::size_t>(i)] = nd::fromNormalized(s, now + 0.14f * push);
        }
        change(v);
    }
    // Pressed twice, it brings the change back.
    void undo()
    {
        if (!canUndo_) return;
        const nd::Values now = sound_;
        const float kitNow = others_[nd::kPanelKit];
        sendPanel(nd::kPanelKit, kitBefore_);
        change(before_);
        before_ = now;
        kitBefore_ = kitNow;
    }

    [[nodiscard]] float along(const float x, const float y) const
    {
        return std::clamp(dragBar_ ? 1.0f - (y - dragBounds_.y) / dragBounds_.h : (x - dragBounds_.x) / dragBounds_.w, 0.0f, 1.0f);
    }

    // ── Geometry ─────────────────────────────────────────────────────────────

    // Bigger pieces are drawn bigger, but the smallest still has room to be hit.
    [[nodiscard]] float radiusOf(const int piece) const
    {
        const float n = std::log(control(piece, nd::kSize) / 15.0f) / std::log(75.0f / 15.0f);
        return kLargest * (0.5f + 0.5f * std::clamp(n, 0.0f, 1.0f));
    }
    [[nodiscard]] static Rect padRect(const int place)
    {
        return {kKitPanel.x + 6.0f + kPadW * static_cast<float>(place % 3), kKitPanel.y + 36.0f + kPadH * static_cast<float>(place / 3), kPadW, kPadH};
    }
    [[nodiscard]] static float centreX(const Rect& pad) { return pad.x + pad.w * 0.5f; }
    [[nodiscard]] static float centreY(const Rect& pad) { return pad.y + 112.0f; }
    [[nodiscard]] Place placeOn(const Hit& h, const float x, const float y) const
    {
        const float dx = x - centreX(h.bounds), dy = y - centreY(h.bounds);
        return {std::hypot(dx, dy) / radiusOf(h.a), std::atan2(dy, dx)};
    }

    // Works out which patterns the last hit (or the next note) sets going. The same code decides what is heard.
    Pad& look(const int piece)
    {
        Pad& pad = *pads_[static_cast<std::size_t>(piece)];
        const bool played = status(nd::kStatusActivity + piece) > 0.01f && status(nd::kStatusSpot + piece) >= 0.0f;
        const float spot = played ? status(nd::kStatusSpot + piece) : control(piece, nd::kSpot);
        const float angle = played ? status(nd::kStatusAngle + piece) : 0.6f;
        if (!pad.stale && pad.spot == spot && pad.angle == angle) return pad;
        if (pad.stale) nd::buildModel(piece, sound_.data() + nd::pieceIndex(piece, 0), std::max(8000.0, getSampleRate()), pad.model);
        pad.stale = false;
        pad.spot = spot;
        pad.angle = angle;
        const nd::Model& m = pad.model;
        const nd::Contact contact = nd::contactOf(piece, control(piece, nd::kBeater), 0.7);
        nd::strikeAt(piece, m, spot, angle, contact.patch, pad.gains.data());

        pad.patterns.clear();
        std::vector<std::pair<float, int>> best;
        for (int i = 0; i < std::min(m.listed, 60); ++i) {
            const auto s = static_cast<std::size_t>(i);
            best.push_back({std::fabs(pad.gains[s]) * std::hypot(m.left[s], m.right[s]), i});
        }
        std::sort(best.begin(), best.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        const float most = best.empty() ? 0.0f : best.front().first;
        for (const auto& [strength, i] : best) {
            if (static_cast<int>(pad.patterns.size()) >= (nd::isSkin(piece) ? 6 : 4) || strength < 0.05f * most || most <= 0.0f) break;
            const auto s = static_cast<std::size_t>(i);
            const int across = m.across[s];
            Pattern p {across, m.axis[s] + (across > 0 ? (m.twin[s] != 0 ? 0.0f : 0.5f * kPi / static_cast<float>(across)) : 0.0f), std::sqrt(strength / most), {}};
            if (m.rings[s] > 0) {
                double last = nd::besselJ(across, 0.02 * m.order[s]);
                for (int k = 3; k <= 97; ++k) {
                    const double now = nd::besselJ(across, 0.01 * k * m.order[s]);
                    if (last * now < 0.0) p.rings.push_back(0.01f * static_cast<float>(k) - 0.005f);
                    last = now;
                }
            }
            pad.patterns.push_back(p);
        }
        return pad;
    }

    // ── Drawing ──────────────────────────────────────────────────────────────

    void centred(const float x, const float y, const std::string& s, const laf::Colour& c, const float size)
    {
        fc(c);
        fontSize(size);
        textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
        text(x, y, s.c_str(), nullptr);
    }
    void box(const Rect& b, const laf::Colour& face)
    {
        beginPath(); fc(face); roundedRect(b.x, b.y, b.w, b.h, laf::kRadiusSmall); fill();
        beginPath(); sc(theme().border); strokeWidth(1.0f); roundedRect(b.x, b.y, b.w, b.h, laf::kRadiusSmall); stroke();
    }
    void button(const Rect& b, const std::string& name, const bool lit, const Accent& lamp, const Kind kind, const int a = 0, const int choice = 0)
    {
        box(b, lit ? colour(lamp) : theme().buttonFace);
        centred(b.x + b.w * 0.5f, b.y + b.h * 0.5f, name, lit ? laf::Colour(18, 16, 12) : theme().textPrimary, 12.0f);
        hits_.push_back({kind, a, choice, b});
    }
    void slider(const int index, const Rect& b, const Accent& accent)
    {
        const auto& t = theme();
        const nd::ControlSpec& s = nd::valueSpec(index);
        label(b.x, b.y, s.label);
        label(b.x + b.w, b.y, nd::valueText(index, sound(index)).c_str(), false, 12.0f, ALIGN_RIGHT | ALIGN_TOP);
        const float n = nd::toNormalized(s, sound(index)), y = b.y + 17.0f;
        const float zero = s.minimum < 0.0f && s.maximum == -s.minimum ? 0.5f : 0.0f;      // two-sided controls fill from the middle
        beginPath(); fc(t.controlTrack); roundedRect(b.x, y, b.w, 9.0f, 3.0f); fill();
        if (std::fabs(n - zero) > 0.003f) { beginPath(); fc(colour(accent)); roundedRect(b.x + b.w * std::min(n, zero), y, b.w * std::fabs(n - zero), 9.0f, 3.0f); fill(); }
        hits_.push_back({Kind::Slider, index, 0, {b.x, b.y, b.w, 30.0f}});
    }

    void drawPattern(const float cx, const float cy, const float r, const Pattern& p, const laf::Colour& line)
    {
        beginPath();
        sc(line);
        strokeWidth(1.4f);
        for (int k = 0; k < p.across; ++k) {
            const float a = p.axis + kPi * static_cast<float>(k) / static_cast<float>(p.across);
            moveTo(cx - r * std::cos(a), cy - r * std::sin(a));
            lineTo(cx + r * std::cos(a), cy + r * std::sin(a));
        }
        stroke();
        for (const float ring : p.rings) { beginPath(); circle(cx, cy, r * ring); stroke(); }
    }

    void drawKit()
    {
        const auto& t = theme();
        const bool light = &theme() == &laf::kLightTheme;
        const Accent chalk = light ? Accent {52, 38, 26} : Accent {255, 236, 196};
        drawPanel(kKitPanel, "KIT", kSlate, "strong lines: patterns this hit sets ringing");
        for (int place = 0; place < nd::kPieces; ++place) {
            const int piece = kLayout[static_cast<std::size_t>(place)];
            const Rect b = padRect(place);
            const float cx = centreX(b), cy = centreY(b), r = radiusOf(piece);
            const Pad& pad = look(piece);
            const Accent accent = accentOf(piece);
            const float ringing = std::clamp(std::sqrt(status(nd::kStatusActivity + piece)), 0.0f, 1.0f);
            if (piece == chosen_) {
                beginPath(); fc(t.panel); roundedRect(b.x + 3.0f, b.y + 2.0f, b.w - 6.0f, b.h - 4.0f, laf::kRadiusPanel); fill();
                beginPath(); sc(colour(accent)); strokeWidth(1.5f); roundedRect(b.x + 3.0f, b.y + 2.0f, b.w - 6.0f, b.h - 4.0f, laf::kRadiusPanel); stroke();
            }
            beginPath(); fc(colour(accent, 34 + static_cast<int>(70.0f * ringing))); circle(cx, cy, r); fill();
            for (const Pattern& p : pad.patterns) drawPattern(cx, cy, r, p, colour(chalk, static_cast<int>((70.0f + 150.0f * ringing) * p.strength)));
            beginPath(); sc(colour(accent)); strokeWidth(nd::isSkin(piece) ? 4.0f : 2.0f); circle(cx, cy, r); stroke();
            if (!nd::isSkin(piece)) {                                                       // a cymbal's bell
                beginPath(); sc(colour(accent, 170)); strokeWidth(1.5f); circle(cx, cy, r * (0.08f + 0.14f * control(piece, nd::kBell))); stroke();
            }
            // Where it was hit last, or where a note will hit it.
            const float mx = cx + r * pad.spot * std::cos(pad.angle), my = cy + r * pad.spot * std::sin(pad.angle);
            if (ringing > 0.1f) { beginPath(); fc(t.accent); circle(mx, my, 4.0f + 4.0f * ringing); fill(); }
            else { beginPath(); sc(t.accent); strokeWidth(2.0f); circle(mx, my, 5.0f); stroke(); }

            label(b.x + 12.0f, b.y + 8.0f, nd::kPieceNames[static_cast<std::size_t>(piece)], false, 13.0f);
            const int note = static_cast<int>(std::lround(control(piece, nd::kNote)));
            label(b.x + b.w - 12.0f, b.y + 9.0f, nd::noteName(note).c_str(), true, 11.5f, ALIGN_RIGHT | ALIGN_TOP);
            if (piece == nd::kHat) {
                const float open = status(nd::kStatusOpen);
                centred(cx, b.y + b.h - 11.0f, open < 0.03f ? "closed" : open > 0.97f ? "open" : "part open", t.textDim, 11.0f);
            }
            hits_.push_back({Kind::Pad, piece, 0, b});
        }
    }

    void drawPiece()
    {
        const auto& t = theme();
        const Rect& b = kPiecePanel;
        const Pad& pad = look(chosen_);
        const bool skin = nd::isSkin(chosen_);
        const Accent accent = accentOf(chosen_);
        std::string title = nd::kPieceNames[static_cast<std::size_t>(chosen_)];
        for (char& c : title) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const std::string pitch = skin ? "sounds at " + nd::pitchText(pad.model.pitch) + " cents" : std::to_string(pad.model.listed) + " patterns, from " + std::to_string(static_cast<int>(std::lround(pad.model.pitch))) + " Hz up";
        drawPanel(b, title.c_str(), {accent.r * 3 / 4, accent.g * 3 / 4, accent.b * 3 / 4}, pitch.c_str());

        // What it is made of on the left, how it is played and heard on the right.
        constexpr std::array<int, 7> made {{0, 1, 2, 3, 4, nd::kDamping, nd::kRing}}, played {{nd::kBeater, nd::kSpot, 9, 10, nd::kLevel, nd::kPan, nd::kNote}};
        const float w = 290.0f;
        for (int column = 0; column < 2; ++column)
            for (int row = 0; row < 7; ++row) {
                const int c = (column == 0 ? made : played)[static_cast<std::size_t>(row)], index = nd::pieceIndex(chosen_, c);
                const Rect at {b.x + 14.0f + (w + 16.0f) * static_cast<float>(column), b.y + 40.0f + 34.0f * static_cast<float>(row), w, 30.0f};
                if (skin && c == nd::kShell) {
                    label(at.x, at.y + 6.0f, "Shell");
                    for (int k = 0; k < 3; ++k)
                        button({at.x + 50.0f + 80.0f * static_cast<float>(k), at.y + 3.0f, 76.0f, 22.0f}, nd::kShellNames[static_cast<std::size_t>(k)],
                               static_cast<int>(std::lround(sound(index))) == k, accent, Kind::Choice, index, k);
                    continue;
                }
                const bool idle = skin && c == nd::kLowerHead && control(chosen_, nd::kShell) > 0.5f;   // no second head to tune
                setDim(idle);
                slider(index, at, accent);
                setDim(false);
            }

        // Levels of the patterns.
        const float top = b.y + 286.0f;
        label(b.x + 14.0f, top, skin ? "Nodes: level of each pattern" : "Nodes: level of each band of patterns, Hz");
        const float barTop = top + 20.0f, barH = 72.0f, step = w / static_cast<float>(nd::kNodes);
        for (int n = 0; n < nd::kNodes; ++n) {
            const int index = nd::pieceIndex(chosen_, nd::kNode1 + n);
            const float x = b.x + 14.0f + step * static_cast<float>(n), v = nd::toNormalized(nd::kNodeSpec, sound(index));
            const Rect bar {x + 5.0f, barTop, step - 10.0f, barH};
            beginPath(); fc(t.controlTrack); roundedRect(bar.x, bar.y, bar.w, bar.h, 3.0f); fill();
            if (v > 0.005f) { beginPath(); fc(colour(accent)); roundedRect(bar.x, bar.y + bar.h * (1.0f - v), bar.w, bar.h * v, 3.0f); fill(); }
            beginPath(); sc(t.border); strokeWidth(1.0f); moveTo(bar.x, bar.y + bar.h * 0.5f); lineTo(bar.x + bar.w, bar.y + bar.h * 0.5f); stroke();   // as built
            const float cx = bar.x + bar.w * 0.5f, cy = barTop + barH + 20.0f;
            if (skin && n < nd::kNodes - 1) {
                const auto [across, rings] = nd::kSkinNodes[static_cast<std::size_t>(n)];
                Pattern p {across, 0.5f * kPi, 1.0f, {}};
                if (rings > 1) p.rings.push_back(static_cast<float>(nd::skinZero(across, 1) / nd::skinZero(across, rings)));
                drawPattern(cx, cy, 12.0f, p, t.textPrimary);
                beginPath(); sc(t.textPrimary); strokeWidth(1.5f); circle(cx, cy, 12.0f); stroke();
            } else centred(cx, cy, (skin ? nd::kSkinNodeNames : nd::kMetalNodeNames)[static_cast<std::size_t>(n)], t.textPrimary, 11.0f);
            hits_.push_back({Kind::Bar, index, 0, bar});
        }

        // Everything this hit sets ringing, by pitch.
        const Rect plot {b.x + 14.0f + w + 16.0f, top + 20.0f, w, 92.0f};
        label(plot.x, top, "What this hit sets ringing");
        drawPlotFrame(plot);
        std::array<float, 280> heights {};
        float most = 1.0e-9f;
        const nd::Model& m = pad.model;
        for (int i = 0; i < m.listed; ++i) {
            const auto s = static_cast<std::size_t>(i);
            const int at = static_cast<int>(std::log(m.hz[s] / 20.0f) / std::log(1000.0f) * 280.0f);
            if (at < 0 || at >= 280) continue;
            const float strength = std::fabs(pad.gains[s]) * std::hypot(m.left[s], m.right[s]);
            heights[static_cast<std::size_t>(at)] = std::max(heights[static_cast<std::size_t>(at)], strength);
            most = std::max(most, strength);
        }
        for (int i = 0; i < 280; ++i) {
            const float h = 1.0f + 20.0f * std::log10(std::max(1.0e-6f, heights[static_cast<std::size_t>(i)] / most)) / 60.0f;   // 60 dB from top to bottom
            if (h <= 0.0f) continue;
            beginPath(); fc(colour(accent)); rect(plot.x + 5.0f + static_cast<float>(i), plot.y + plot.h - 2.0f - (plot.h - 8.0f) * h, 1.6f, (plot.h - 8.0f) * h); fill();
        }
        for (const auto& [hz, name] : {std::pair {100.0f, "100"}, {1000.0f, "1k"}, {10000.0f, "10k Hz"}})
            centred(plot.x + 5.0f + 280.0f * std::log(hz / 20.0f) / std::log(1000.0f), plot.y + plot.h + 11.0f, name, t.textDim, 11.0f);
    }

    void drawKits()
    {
        const Rect& b = kKitsPanel;
        const int loaded = static_cast<int>(std::lround(others_[nd::kPanelKit])) - 1, about = hoverKit_ >= 0 ? hoverKit_ : loaded;
        drawPanel(b, "KITS", kSlate, "Undo pressed twice brings the change back");
        const float w = (b.w - 28.0f - 30.0f) / 6.0f;
        const auto at = [&](const int i) { return Rect {b.x + 14.0f + (w + 6.0f) * static_cast<float>(i % 6), b.y + 40.0f + 29.0f * static_cast<float>(i / 6), w, 24.0f}; };
        for (int k = 0; k < nd::kitCount(); ++k) button(at(k), nd::kitName(k), k == loaded, {214, 162, 62}, Kind::Kit, k);
        button(at(9), std::string("Vary ") + nd::kPieceNames[static_cast<std::size_t>(chosen_)], false, kSlate, Kind::Vary);
        setDim(!canUndo_);
        button(at(10), "Undo", false, kSlate, Kind::Undo);
        setDim(false);
        button(at(11), "Damp All", false, kSlate, Kind::Damp);
        label(b.x + 14.0f, b.y + 104.0f, about >= 0 && about < nd::kitCount() ? nd::kitHint(about) : "Point at a kit to read about it.", true, 11.5f);
    }

    void drawRoom()
    {
        const auto& t = theme();
        const Rect& b = kRoomPanel;
        drawPanel(b, "PLAYING AND ROOM", {kRoomColour.r * 3 / 4, kRoomColour.g * 3 / 4, kRoomColour.b * 3 / 4});
        for (int c = 0; c < 2; ++c) {
            const float level = std::clamp(status(nd::kStatusMeterL + c), 0.0f, 1.0f), y = b.y + 10.0f + 7.0f * static_cast<float>(c);
            beginPath(); fc(t.meterOff); rect(b.x + b.w - 164.0f, y, 150.0f, 5.0f); fill();
            beginPath(); fc(level > 0.85f ? t.danger : t.accent); rect(b.x + b.w - 164.0f, y, 150.0f * std::sqrt(level), 5.0f); fill();
        }
        constexpr std::array<int, 9> shown {{nd::kVolume, nd::kDynamics, nd::kWander, nd::kRingTogether, nd::kRoomMix, nd::kRoomSize, nd::kWalls, nd::kMics, nd::kWidth}};
        const float w = (b.w - 28.0f - 64.0f) / 5.0f;
        const auto at = [&](const int i) { return Rect {b.x + 14.0f + (w + 16.0f) * static_cast<float>(i % 5), b.y + 42.0f + 44.0f * static_cast<float>(i / 5), w, 30.0f}; };
        for (int i = 0; i < 9; ++i) slider(nd::globalIndex(shown[static_cast<std::size_t>(i)]), at(i), kRoomColour);
        const Rect r = at(9);
        const int index = nd::globalIndex(nd::kNoteMap), now = static_cast<int>(std::lround(sound(index)));
        label(r.x, r.y, "Note Map");
        button({r.x, r.y + 14.0f, r.w, 20.0f}, nd::kNoteMapNames[static_cast<std::size_t>(now)], false, kRoomColour, Kind::Choice, index, 1 - now);
    }

    nd::Values sound_ {}, before_ {};
    std::array<float, nd::kInputCount - nd::kValueCount> others_ {};   // panel values, then request counts
    std::array<float, nd::kStatusCount> status_ {};
    std::array<std::unique_ptr<Pad>, nd::kPieces> pads_ {};
    std::vector<Hit> hits_ {};
    std::chrono::steady_clock::time_point statusDrawn_ {};
    Rect dragBounds_ {};
    bool statusMoved_ = false, demo_ = false, canUndo_ = false, dragBar_ = false;
    int chosen_ = nd::kSnare, dragging_ = -1, lastPressed_ = -1, hoverKit_ = -1;
    uint lastPressTime_ = 0;
    float dragAt_ = 0.0f, dragFrom_ = 0.0f, kitBefore_ = 1.0f;
    std::uint32_t random_ = static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(NodalUI)
};

UI* createUI() { return new NodalUI(); }

END_NAMESPACE_DISTRHO
