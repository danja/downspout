#include "downspout/dpf/MagnetoKit.hpp"

#include "dapple_params.hpp"
#include "dapple_pattern.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

START_NAMESPACE_DISTRHO

namespace core = downspout::dapple;

namespace {

constexpr kit::Accent kRingAccent {184, 128, 64};      // giraffe
constexpr kit::Accent kPatternAccent {92, 132, 116};   // lichen
constexpr kit::Accent kShapeAccent {116, 112, 152};    // shell
constexpr kit::Accent kEnvelopeAccent {172, 96, 76};   // terracotta
constexpr kit::Accent kOutputAccent {120, 124, 100};   // sage

constexpr double kPi = 3.14159265358979323846;
constexpr int kColumns = 180;                 // of the stripe map
constexpr int kRows = 64;
constexpr double kColumnsPerSecond = 30.0;

struct Tables {
    std::array<kit::Range, core::kControlCount> ranges {};
    std::array<float, core::kControlCount> defaults {};
    Tables()
    {
        for (std::uint32_t i = 0; i < core::kControlCount; ++i) {
            const auto& s = core::kParameterSpecs[i];
            ranges[i] = {s.minimum, s.maximum, s.integer, s.logarithmic};
            defaults[i] = s.defaultValue;
        }
    }
};

const Tables& tables()
{
    static const Tables t;
    return t;
}

}  // namespace

class DappleUI : public MagnetoUI
{
public:
    DappleUI() : MagnetoUI(tables().ranges.data(), core::kControlCount, tables().defaults.data())
    {
        history_.assign(static_cast<std::size_t>(kColumns * kRows), 0.0f);
        pixels_.assign(static_cast<std::size_t>(kColumns * kRows * 4), 0);
        startPreview();
        // Open on a grown pattern with its history rather than an empty map.
        for (int i = 0; i < kColumns; ++i) {
            advancePreview(1.0 / kColumnsPerSecond);
            addColumn();
        }
        last_ = Clock::now();
    }

protected:
    void parameterChanged(const uint32_t index, const float v) override
    {
        if (index >= core::kFirstHarmonicOut && index < core::kParameterCount) {
            const uint32_t at = index - core::kFirstHarmonicOut;
            auto& c = live_[at / 2 + 1];
            c = at % 2 ? std::complex<double>(c.real(), v) : std::complex<double>(v, c.imag());
            return;
        }
        if (index == core::kVoicesOut) {
            voices_ = static_cast<int>(std::lround(v));
            return;
        }
        const bool newSeed = index == core::kSeed && std::fabs(v - value(core::kSeed)) > 0.5f;
        MagnetoUI::parameterChanged(index, v);
        if (newSeed) startPreview();
    }

    void uiIdle() override
    {
        const auto now = Clock::now();
        const double elapsed = std::min(std::chrono::duration<double>(now - last_).count(), 0.1);
        if (elapsed < 1.0 / 60.0) return;
        last_ = now;
        if (voices_ == 0) advancePreview(elapsed);
        columnDue_ += elapsed * kColumnsPerSecond;
        while (columnDue_ >= 1.0) {
            columnDue_ -= 1.0;
            addColumn();
        }
        repaint();
    }

    void onAction(const int id) override
    {
        if (id < 0 || id >= static_cast<int>(core::kPresets.size())) return;
        const auto& preset = core::kPresets[static_cast<std::size_t>(id)];
        for (std::uint32_t i = 0; i < core::kControlCount; ++i) commit(i, preset.values[i]);
        startPreview();
    }

    void sendValue(const std::uint32_t parameter, const float v) override
    {
        MagnetoUI::sendValue(parameter, v);
        if (parameter == core::kSeed) startPreview();
    }

    void onNanoDisplay() override
    {
        beginFrame();
        drawHeader("DAPPLE", "reaction-diffusion synthesiser",
                   "One cycle of the sound is a ring of cells. Stripes grow on it as they do on animal coats, and what you hear is the ring read round and round.");
        const float full = static_cast<float>(getWidth()) - 48.0f;
        const core::Ring ring = shownRing();
        drawRingPanel({24.0f, 108.0f, 276.0f, 296.0f}, ring);
        drawStripesPanel({312.0f, 108.0f, 376.0f, 296.0f});
        drawWavePanel({700.0f, 108.0f, 276.0f, 296.0f}, ring);
        drawPresets({24.0f, 416.0f, full, 26.0f});
        drawPatternPanel({24.0f, 454.0f, 580.0f, 196.0f});
        drawShapePanel({616.0f, 454.0f, 360.0f, 196.0f});
        drawEnvelopePanel({24.0f, 662.0f, 700.0f, 192.0f});
        drawOutputPanel({736.0f, 662.0f, 240.0f, 192.0f});
    }

private:
    using Clock = std::chrono::steady_clock;

    [[nodiscard]] core::Controls controls() const
    {
        core::Controls c {};
        for (std::uint32_t i = 0; i < core::kControlCount; ++i) c[i] = core::clampControl(i, value(i));
        return c;
    }

    // ── The pattern shown: the newest voice, or a preview run here while nothing plays ──

    void startPreview()
    {
        const auto seed = static_cast<std::uint64_t>(std::max(1, intValue(core::kSeed)));
        preview_.start(seed, core::startLevel(static_cast<double>(value(core::kBloom))));
        quiet_ = 0.0;
    }

    void advancePreview(const double seconds)
    {
        const core::Controls c = controls();
        const core::Settings s = core::settingsFor(c, static_cast<double>(c[core::kSustain]));
        preview_.advance(s, seconds, core::substepsFor(s, seconds));
        // Settings that let the pattern die away replay it every so often.
        quiet_ = preview_.level() < 0.02 ? quiet_ + seconds : 0.0;
        if (quiet_ > 1.5) startPreview();
    }

    [[nodiscard]] const core::Spectrum& shownSpectrum() const { return voices_ > 0 ? live_ : preview_.spectrum(); }

    [[nodiscard]] core::Ring shownRing() const
    {
        core::Ring ring;
        core::ringOf(shownSpectrum(), ring);
        return ring;
    }

    void addColumn()
    {
        const core::Ring ring = shownRing();
        float top = 0.0f;
        for (int row = 0; row < kRows; ++row) {
            const auto v = static_cast<float>(ring[static_cast<std::size_t>(row) * core::kRing / kRows]);
            history_[static_cast<std::size_t>(column_ * kRows + row)] = v;
            top = std::max(top, std::fabs(v));
        }
        column_ = (column_ + 1) % kColumns;
        // The scale follows the pattern's size slowly, so growing and fading still show.
        scale_ = std::max({0.25f, top, scale_ * 0.985f});
    }

    // Cream troughs to dark crests, as on a coat.
    [[nodiscard]] laf::Colour coat(const float v) const
    {
        const float x = std::clamp(0.5f + 0.5f * v / scale_, 0.0f, 1.0f);
        const auto mix = [x](const int a, const int b) { return static_cast<std::uint8_t>(std::lround(static_cast<float>(a) + x * static_cast<float>(b - a))); };
        return {mix(238, 74), mix(214, 40), mix(168, 22), 255};
    }

    // ── Panels ──────────────────────────────────────────────────────────────

    void slider(const std::uint32_t id, const char* name, const char* caption, const Rect r, const Accent a)
    {
        drawSlider(id, name, format(id).c_str(), r, a);
        if (caption != nullptr) label(r.x, r.y + 31.0f, caption, true, 10.5f);
    }

    void drawRingPanel(const Rect b, const core::Ring& ring)
    {
        char right[32];
        if (voices_ > 0) std::snprintf(right, sizeof(right), voices_ == 1 ? "%d voice" : "newest of %d voices", voices_);
        else std::snprintf(right, sizeof(right), "preview, play a note");
        drawPanel(b, "THE RING", kRingAccent, right);
        const float cx = b.x + b.w * 0.5f, cy = b.y + 32.0f + (b.h - 32.0f) * 0.5f;
        constexpr int cells = 128;
        const float base = 84.0f, thick = 22.0f, swing = 18.0f;
        const auto radius = [&](const int i) {
            return base + swing * std::clamp(static_cast<float>(ring[static_cast<std::size_t>(i % cells) * core::kRing / cells]) / scale_, -1.0f, 1.0f);
        };
        // Clockwise from the top, where Focus makes the pattern strongest.
        const auto point = [&](const int i, const float r) {
            const double a = 2.0 * kPi * i / cells - 0.5 * kPi;
            return std::pair {cx + r * static_cast<float>(std::cos(a)), cy + r * static_cast<float>(std::sin(a))};
        };
        for (int i = 0; i < cells; ++i) {
            const auto [x0, y0] = point(i, radius(i) + thick);
            const auto [x1, y1] = point(i + 1, radius(i + 1) + thick);
            const auto [x2, y2] = point(i + 1, radius(i + 1));
            const auto [x3, y3] = point(i, radius(i));
            const auto colour = coat(static_cast<float>(ring[static_cast<std::size_t>(i) * core::kRing / cells]));
            beginPath();
            moveTo(x0, y0);
            lineTo(x1, y1);
            lineTo(x2, y2);
            lineTo(x3, y3);
            closePath();
            fc(colour);
            fill();
            sc(colour);   // covers the hairline between neighbours
            strokeWidth(1.0f);
            stroke();
        }
        beginPath();
        fc(theme().textDim);
        moveTo(cx, cy - 58.0f);
        lineTo(cx - 5.0f, cy - 50.0f);
        lineTo(cx + 5.0f, cy - 50.0f);
        closePath();
        fill();
        label(cx, cy - 46.0f, "Focus", true, 10.5f, ALIGN_CENTER | ALIGN_TOP);
        label(cx, cy - 6.0f, "read once round", true, 11.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        label(cx, cy + 9.0f, "for every cycle", true, 11.0f, ALIGN_CENTER | ALIGN_MIDDLE);
    }

    void drawStripesPanel(const Rect b)
    {
        drawPanel(b, "STRIPES OVER TIME", kRingAccent, "last 6 seconds, now at the right");
        const Rect plot {b.x + 14.0f, b.y + 46.0f, b.w - 28.0f, b.h - 78.0f};
        // Position 0 (the top of the ring, where Focus is strongest) runs through the middle.
        for (int row = 0; row < kRows; ++row) {
            for (int col = 0; col < kColumns; ++col) {
                const int from = (column_ + col) % kColumns;
                const auto c = coat(history_[static_cast<std::size_t>(from * kRows + (row + kRows / 2) % kRows)]);
                auto* p = &pixels_[static_cast<std::size_t>((row * kColumns + col) * 4)];
                p[0] = c.r;
                p[1] = c.g;
                p[2] = c.b;
                p[3] = 255;
            }
        }
        image_ = createImageFromRGBA(static_cast<uint>(kColumns), static_cast<uint>(kRows), pixels_.data(), 0);
        if (image_.isValid()) {
            beginPath();
            rect(plot.x, plot.y, plot.w, plot.h);
            fillPaint(imagePattern(plot.x, plot.y, plot.w, plot.h, 0.0f, image_, 1.0f));
            fill();
        }
        label(plot.x, plot.y + plot.h + 8.0f, "Each column is the ring cut open and laid flat, Focus in the middle.", true, 10.5f);
    }

    void drawWavePanel(const Rect b, const core::Ring& ring)
    {
        drawPanel(b, "WHAT YOU HEAR", kRingAccent, "one cycle, and its harmonics");
        const Rect wave {b.x + 14.0f, b.y + 46.0f, b.w - 28.0f, 104.0f};
        const Rect bars {b.x + 14.0f, b.y + 162.0f, b.w - 28.0f, b.h - 162.0f - 32.0f};
        drawPlotFrame(wave);
        const float mid = wave.y + wave.h * 0.5f;
        beginPath();
        sc(theme().border);
        strokeWidth(1.0f);
        moveTo(wave.x, mid);
        lineTo(wave.x + wave.w, mid);
        stroke();
        beginPath();
        strokeColor(kRingAccent.r, kRingAccent.g, kRingAccent.b, 255);
        strokeWidth(2.0f);
        for (std::size_t i = 0; i <= core::kRing; ++i) {
            const float x = wave.x + static_cast<float>(i) / static_cast<float>(core::kRing) * wave.w;
            const float y = mid - std::clamp(static_cast<float>(ring[(i + core::kRing / 2) % core::kRing]) / scale_, -1.0f, 1.0f) * wave.h * 0.44f;
            if (i == 0) moveTo(x, y); else lineTo(x, y);
        }
        stroke();

        drawPlotFrame(bars);
        const auto& u = shownSpectrum();
        const float w = bars.w / static_cast<float>(core::kShownHarmonics);
        for (std::uint32_t h = 1; h <= core::kShownHarmonics; ++h) {
            const double db = 20.0 * std::log10(2.0 * std::abs(u[h]) / static_cast<double>(scale_) + 1e-9);
            const float height = static_cast<float>(std::clamp((db + 60.0) / 60.0, 0.0, 1.0)) * (bars.h - 8.0f);
            const float x = bars.x + static_cast<float>(h - 1) * w;
            beginPath();
            fillColor(kRingAccent.r, kRingAccent.g, kRingAccent.b, 255);
            rect(x + 1.5f, bars.y + bars.h - 2.0f - height, w - 3.0f, height);
            fill();
            if (h == 1 || h % 4 == 0) {
                char n[8];
                std::snprintf(n, sizeof(n), "%u", h);
                label(x + w * 0.5f, bars.y + bars.h + 5.0f, n, true, 10.0f, ALIGN_CENTER | ALIGN_TOP);
            }
        }
        // Where the Harmonic control sits among them.
        const float at = bars.x + (value(core::kHarmonic) - 0.5f) * w;
        beginPath();
        strokeColor(kPatternAccent.r, kPatternAccent.g, kPatternAccent.b, 255);
        strokeWidth(2.0f);
        moveTo(at, bars.y + 2.0f);
        lineTo(at, bars.y + bars.h - 2.0f);
        stroke();
        label(bars.x + bars.w - 5.0f, bars.y + 4.0f, "0 to -60 dB", true, 10.0f, ALIGN_RIGHT | ALIGN_TOP);
    }

    void drawPresets(const Rect b)
    {
        label(b.x, b.y + b.h * 0.5f, "Start from", true, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        const float left = 78.0f, gap = 8.0f;
        const float w = (b.w - left - gap * static_cast<float>(core::kPresets.size() - 1)) / static_cast<float>(core::kPresets.size());
        for (std::size_t i = 0; i < core::kPresets.size(); ++i) {
            bool same = true;
            for (std::uint32_t k = 0; k < core::kControlCount; ++k)
                same = same && std::fabs(value(k) - core::kPresets[i].values[k]) < 1e-4f * (tables().ranges[k].maximum - tables().ranges[k].minimum);
            drawButton(static_cast<int>(i), core::kPresets[i].name, {b.x + left + static_cast<float>(i) * (w + gap), b.y, w, b.h}, kRingAccent, same);
        }
    }

    void drawPatternPanel(const Rect b)
    {
        drawPanel(b, "PATTERN", kPatternAccent, "how the stripes grow and move");
        const float pad = 14.0f, gap = 20.0f;
        const float w = (b.w - 2.0f * pad - 2.0f * gap) / 3.0f;
        const auto cell = [&](const int col, const int row) {
            return Rect {b.x + pad + static_cast<float>(col) * (w + gap), b.y + 50.0f + static_cast<float>(row) * 70.0f, w, 34.0f};
        };
        slider(core::kHarmonic, "Harmonic", "stripes round the ring", cell(0, 0), kPatternAccent);
        slider(core::kDrive, "Drive", "below 0 they die away", cell(1, 0), kPatternAccent);
        slider(core::kFocus, "Focus", "gathers them at one side", cell(2, 0), kPatternAccent);
        slider(core::kEdge, "Edge", "sharper stripes, brighter", cell(0, 1), kPatternAccent);
        slider(core::kUnrest, "Unrest", "keeps them moving", cell(1, 1), kPatternAccent);
        slider(core::kRate, "Rate", "speed of all of this", cell(2, 1), kPatternAccent);
    }

    void drawShapePanel(const Rect b)
    {
        drawPanel(b, "SHAPE AND START", kShapeAccent);
        const float pad = 14.0f, gap = 20.0f;
        const float half = (b.w - 2.0f * pad - gap) * 0.5f;
        const float x0 = b.x + pad, x1 = x0 + half + gap;
        slider(core::kWidth, "Width", "range of harmonics fed", {x0, b.y + 44.0f, half, 34.0f}, kShapeAccent);
        slider(core::kAsymmetry, "Asymmetry", "adds even harmonics", {x1, b.y + 44.0f, half, 34.0f}, kShapeAccent);
        slider(core::kDrift, "Drift", "slides high harmonics", {x0, b.y + 94.0f, half, 34.0f}, kShapeAccent);
        slider(core::kBloom, "Bloom", "starts smaller, grows in", {x1, b.y + 94.0f, half, 34.0f}, kShapeAccent);
        slider(core::kSeed, "Seed (0 = new for each note)", nullptr, {x0, b.y + 146.0f, b.w - 2.0f * pad, 34.0f}, kShapeAccent);
    }

    void drawEnvelopePanel(const Rect b)
    {
        drawPanel(b, "ENVELOPE", kEnvelopeAccent, "the volume of each note, and optionally its Drive");
        const float pad = 14.0f, gap = 20.0f;
        const float w = 142.0f;
        const float x0 = b.x + pad, x1 = x0 + w + gap;
        slider(core::kAttack, "Attack", nullptr, {x0, b.y + 48.0f, w, 34.0f}, kEnvelopeAccent);
        slider(core::kDecay, "Decay", nullptr, {x1, b.y + 48.0f, w, 34.0f}, kEnvelopeAccent);
        slider(core::kSustain, "Sustain", nullptr, {x0, b.y + 92.0f, w, 34.0f}, kEnvelopeAccent);
        slider(core::kRelease, "Release", nullptr, {x1, b.y + 92.0f, w, 34.0f}, kEnvelopeAccent);
        slider(core::kEnvDrive, "Env to Drive", "the pattern grows and dissolves with the note", {x0, b.y + 136.0f, 2.0f * w + gap, 34.0f}, kEnvelopeAccent);

        // The envelope, on a square-root time scale so that short stages stay visible.
        const Rect plot {x1 + w + 24.0f, b.y + 48.0f, b.x + b.w - pad - (x1 + w + 24.0f), 108.0f};
        drawPlotFrame(plot);
        const auto width = [&](const std::uint32_t id) { return std::sqrt(value(id) / 10000.0f) * plot.w * 0.36f + 3.0f; };
        const float hold = plot.w * 0.12f, sustain = value(core::kSustain);
        const float bottom = plot.y + plot.h - 6.0f, height = plot.h - 14.0f;
        const float a = plot.x + 6.0f + width(core::kAttack), d = a + width(core::kDecay), s = d + hold, r = s + width(core::kRelease);
        const auto y = [&](const float v) { return bottom - v * height; };
        beginPath();
        strokeColor(kEnvelopeAccent.r, kEnvelopeAccent.g, kEnvelopeAccent.b, 255);
        strokeWidth(2.0f);
        moveTo(plot.x + 6.0f, y(0.0f));
        lineTo(a, y(1.0f));
        for (int i = 1; i <= 16; ++i) {
            const float t = static_cast<float>(i) / 16.0f;
            lineTo(a + t * (d - a), y(sustain + (1.0f - sustain) * std::pow(10.0f, -3.0f * t)));
        }
        lineTo(s, y(sustain));
        for (int i = 1; i <= 16; ++i) {
            const float t = static_cast<float>(i) / 16.0f;
            lineTo(s + t * (r - s), y(sustain * std::pow(10.0f, -3.0f * t)));
        }
        stroke();
        const float rest = value(core::kDrive), top = rest + value(core::kEnvDrive);
        char text[64];
        if (std::fabs(value(core::kEnvDrive)) < 0.005f) std::snprintf(text, sizeof(text), "Drive stays at %.2f", static_cast<double>(rest));
        else std::snprintf(text, sizeof(text), "Drive goes from %.2f to %.2f at the peak", static_cast<double>(rest), static_cast<double>(top));
        label(plot.x, plot.y + plot.h + 8.0f, text, true, 10.5f);
    }

    void drawOutputPanel(const Rect b)
    {
        drawPanel(b, "PLAYING", kOutputAccent);
        const float pad = 14.0f, w = b.w - 2.0f * pad;
        slider(core::kVelocity, "Velocity", "soft notes: quieter, slower to bloom", {b.x + pad, b.y + 48.0f, w, 34.0f}, kOutputAccent);
        slider(core::kBendRange, "Bend range", nullptr, {b.x + pad, b.y + 100.0f, w, 34.0f}, kOutputAccent);
        slider(core::kLevel, "Level", nullptr, {b.x + pad, b.y + 144.0f, w, 34.0f}, kOutputAccent);
    }

    [[nodiscard]] std::string format(const std::uint32_t id) const
    {
        char buffer[32];
        const double v = static_cast<double>(value(id));
        switch (id) {
        case core::kRate:
            std::snprintf(buffer, sizeof(buffer), v < 10.0 ? "%.1f" : "%.0f", v);
            break;
        case core::kAttack: case core::kDecay: case core::kRelease:
            std::snprintf(buffer, sizeof(buffer), v >= 1000.0 ? "%.2f s" : (v < 10.0 ? "%.1f ms" : "%.0f ms"), v >= 1000.0 ? v / 1000.0 : v);
            break;
        case core::kSeed:
            std::snprintf(buffer, sizeof(buffer), "%.0f", v);
            break;
        case core::kBendRange:
            std::snprintf(buffer, sizeof(buffer), "%.0f st", v);
            break;
        case core::kEnvDrive:
            std::snprintf(buffer, sizeof(buffer), "%+.2f", v);
            break;
        default:
            std::snprintf(buffer, sizeof(buffer), "%.2f", v);
            break;
        }
        return buffer;
    }

    core::Pattern preview_;
    core::Spectrum live_ {};
    int voices_ = 0;
    double quiet_ = 0.0;
    double columnDue_ = 0.0;
    std::vector<float> history_;            // kColumns columns of kRows, a ring buffer from column_
    int column_ = 0;
    float scale_ = 0.25f;
    std::vector<std::uint8_t> pixels_;
    NanoImage image_;
    Clock::time_point last_ {};

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DappleUI)
};

UI* createUI()
{
    return new DappleUI();
}

END_NAMESPACE_DISTRHO
