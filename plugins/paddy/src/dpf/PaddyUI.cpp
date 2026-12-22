#include "downspout/dpf/MagnetoKit.hpp"
#include "paddy.hpp"

START_NAMESPACE_DISTRHO
namespace {
using namespace paddy;
constexpr kit::Accent teal{50, 137, 142};
constexpr kit::Accent amber{184, 116, 48};
constexpr kit::Accent violet{126, 100, 160};
constexpr kit::Accent blue{77, 116, 157};
constexpr kit::Accent green{75, 135, 101};

const auto ranges = [] {
    std::array<kit::Range, Count> result{};
    for (unsigned i = 0; i < Count; ++i) {
        const auto& s = specs[i];
        result[i] = {s.minimum, s.maximum, s.integer, s.logarithmic};
    }
    return result;
}();
const auto initial = defaults();

class PaddyUI final : public MagnetoUI {
public:
    PaddyUI() : MagnetoUI(ranges.data(), Count, initial.data()) {}

protected:
    void onAction(int id) override
    {
        if (id == 1)
            commit(Audition, (intValue(Audition) + 1) % 65536);
        if (id == 2)
            for (unsigned i = 0; i < Audition; ++i)
                commit(i, specs[i].initial);
    }

    bool onMouse(const MouseEvent& e) override
    {
        if (e.button == DGL_NAMESPACE::kMouseButtonRight && e.press) {
            for (unsigned i = 0; i < Audition; ++i) {
                if (controls[i].contains(e.pos.getX(), e.pos.getY())) {
                    commit(i, specs[i].initial);
                    return true;
                }
            }
        }
        if (e.button == 1 && e.press && plot.contains(e.pos.getX(), e.pos.getY())) {
            dragSpan = span();
            dragging = std::abs(e.pos.getX() - xFor(value(Rise) + value(Ring))) < 14 ? Ring : Rise;
            drag(e.pos.getX());
            return true;
        }
        if (!e.press && dragging != Count) {
            dragging = Count;
            repaint();
        }
        return MagnetoUI::onMouse(e);
    }

    bool onScroll(const ScrollEvent& e) override
    {
        const auto delta = e.delta.getY();
        if (delta == 0)
            return false;
        for (unsigned i = 0; i < Audition; ++i) {
            if (!controls[i].contains(e.pos.getX(), e.pos.getY()))
                continue;
            float step = 1;
            if (i == Rise || i == Ring || i == RoomDecay || i == Release)
                step = .01f;
            if (i == Colour || i == Output)
                step = .1f;
            if (i == Damping)
                step = 10;
            commit(i, value(i) + (delta > 0 ? step : -step));
            return true;
        }
        return false;
    }

    bool onMotion(const MotionEvent& e) override
    {
        if (dragging == Count)
            return MagnetoUI::onMotion(e);
        drag(e.pos.getX());
        return true;
    }

    void onNanoDisplay() override
    {
        beginFrame();
        drawHeader("Paddy", "Reverse bell instrument",
                   "Play a MIDI note to swell into a strike. Shape the ring with five pairs of bell modes.");
        drawButton(1, "Audition C4", {874, 43, 122, 30}, teal);
        drawButton(2, "Defaults", {1006, 43, 90, 30}, amber, false);
        drawEnvelope();

        drawPanel({784, 108, 392, 182}, "PERFORMANCE", green);
        static const char* gates[] = {"One shot", "Held"};
        drawSegments(Gate, gates, 2, {798, 151, 174, 28}, green);
        setDim(!intValue(Gate));
        slider(Release, "Release", 988, 149, 174, green);
        setDim(false);
        slider(Transpose, "Transpose", 798, 197, 174, green);
        slider(Velocity, "Velocity", 988, 197, 174, green);
        char status[96];
        std::snprintf(status, sizeof(status), "%d / 16 voices      Peak %.1f dBFS", intValue(Voices), value(Peak));
        label(798, 254, status, false, 13);

        column(24, "GESTURE", teal, {Rise, Ring, Focus, Strike});
        column(412, "BELL", amber, {Hardness, Colour, Beating, Width});
        column(800, "SPACE & OUTPUT", violet, {Space, RoomDecay, Damping, Output});

        constexpr const char* names[] = {"HUM", "PRIME", "TIERCE", "QUINT", "NOMINAL"};
        for (unsigned i = 0; i < std::size(names); ++i) {
            const float x = 24 + i * 232.8f;
            const unsigned id = HumLevel + i * 3;
            const auto color = i == 0 ? teal : i == 4 ? amber : blue;
            char ratio[32];
            const double centre = (bell[i * 2].hz + bell[i * 2 + 1].hz) / 5789.9;
            std::snprintf(ratio, sizeof(ratio), "%.3f x", centre * std::exp2(value(id + 1) / 1200.));
            drawPanel({x, 528, 220.8f, 210}, names[i], color, ratio);
            slider(id, "Level", x + 12, 574, 196, color);
            slider(id + 1, "Tune", x + 12, 626, 196, color);
            slider(id + 2, "Decay", x + 12, 678, 196, color);
        }
        label(24, 754, "Decay shapes both sides of the strike. Wheel for fine adjustment. Right-click a slider to reset it.", false, 12);
    }

private:
    void column(float x, const char* title, kit::Accent color, std::array<unsigned, 4> ids)
    {
        drawPanel({x, 302, 376, 214}, title, color);
        float y = 346;
        for (unsigned id : ids) {
            slider(id, specs[id].name, x + 14, y, 348, color);
            y += 42;
        }
    }

    void slider(unsigned id, const char* name, float x, float y, float w, kit::Accent color)
    {
        char display[40];
        const auto& spec = specs[id];
        const int digits = spec.unit[0] == 's' && !spec.integer ? 2 : (id == Output || id == Colour);
        std::snprintf(display, sizeof(display), "%.*f %s", digits, value(id), spec.unit);
        controls[id] = {x, y, w, 34};
        drawSlider(id, name, display, controls[id], color);
    }

    float span() const { return (value(Rise) + value(Ring)) * 1.12f; }
    float xFor(float t) const { return plot.x + t * plot.w / (dragging == Count ? span() : dragSpan); }
    void drag(float x)
    {
        const float t = (x - plot.x) * dragSpan / plot.w;
        commit(dragging, dragging == Rise ? t : t - value(Rise));
    }

    void marker(float x, kit::Accent color)
    {
        if (x > plot.x + plot.w)
            return;
        beginPath();
        strokeColor(color.r, color.g, color.b, 255);
        strokeWidth(2);
        moveTo(x, plot.y + 2);
        lineTo(x, plot.y + plot.h - 2);
        stroke();
    }

    void drawEnvelope()
    {
        drawPanel({24, 108, 748, 182}, "SWELL & RING", teal, "Drag the strike or ring marker");
        drawPlotFrame(plot);
        const float rise = value(Rise), ring = value(Ring);
        for (unsigned i : {0u, 8u}) {
            const auto color = i == 0 ? teal : amber;
            beginPath();
            strokeColor(color.r, color.g, color.b, 255);
            strokeWidth(2);
            const double w = weight(i, value(HumDecay + i / 2 * 3));
            for (int j = -240; j <= 240; ++j) {
                const float f = j / 240.f;
                const float x = xFor(rise + f * (j < 0 ? rise : ring));
                if (x > plot.x + plot.w)
                    break;
                const float y = plot.y + plot.h - 4 - (plot.h - 9) * envelope(std::abs(f), w);
                if (j == -240)
                    moveTo(x, y);
                else
                    lineTo(x, y);
            }
            stroke();
        }
        marker(xFor(rise), amber);
        marker(xFor(rise + ring), blue);
        if (intValue(Voices))
            marker(xFor((rise + ring) * value(Position) / 100), {219, 219, 186});
        char timing[80];
        std::snprintf(timing, sizeof(timing), "Strike %.2f s      Ring marker %.2f s", rise, rise + ring);
        label(38, 262, timing, false);
        label(479, 262, "Teal  Hum      Amber  Nominal", false);
    }

    std::array<Rect, Audition> controls{};
    Rect plot{38, 150, 720, 101};
    unsigned dragging = Count;
    float dragSpan = 0;
};
} // namespace

UI* createUI() { return new PaddyUI; }
END_NAMESPACE_DISTRHO
