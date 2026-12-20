#include "generative_panel_ui.hpp"
#include "downspout/look_and_feel.hpp"
#include "mosaic_core.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

START_NAMESPACE_DISTRHO

namespace laf = downspout::laf;

class MosaicUI : public GenerativePanelUI {
public:
    MosaicUI()
        : GenerativePanelUI(
            "Mosaic",
            "Load up to four WAV files, then shape deterministic slices, grains, and layers",
            downspout::mosaic::kParameterSpecs.data(),
            downspout::mosaic::kParameterCount, 220, 166, 84) {}

private:
    const laf::Theme& t_ { laf::defaultTheme() };
    void fc(const laf::Colour& c) { fillColor(c.r, c.g, c.b, c.a); }
    void sc(const laf::Colour& c) { strokeColor(c.r, c.g, c.b, c.a); }

    static constexpr std::array<const char*, 4> kStateKeys {
        "sample_1", "sample_2", "sample_3", "sample_4"
    };

    void stateChanged(const char* key, const char* stateValue) override
    {
        for (std::size_t i = 0; i < kStateKeys.size(); ++i) {
            if (std::strcmp(key, kStateKeys[i]) == 0) {
                paths_[i] = stateValue != nullptr ? stateValue : "";
                repaint();
                return;
            }
        }
    }

    void onNanoDisplay() override
    {
        using namespace downspout::mosaic;
        static constexpr const char* modes[] {"MIDI", "Autonomous", "Both"};
        beginPanel();

        drawSection(24, 104, 912, 154, "SAMPLE POOL", "WAV 8-32 bit PCM or float, up to 60 s · loaded outside audio processing");
        for (int i = 0; i < 4; ++i)
            drawSampleSlot(i, 38.0f + i * 221.0f, 137.0f, 207.0f, 101.0f);

        drawSection(24, 270, 430, 361, "PLAYBACK", "triggering and variation");
        drawChoice(kMode, 38, 303, 402, "Trigger source", modes, 3,
                   "Trigger from MIDI, transport-synchronised autonomous events, or both.");
        const bool autonomous = static_cast<int>(std::lround(value(kMode))) != 0;
        drawPercentSlider(kDensity, 38, 362, 194, "Autonomous density",
                          "Density of transport-synchronised autonomous triggers.", autonomous);
        drawSlider(kSeed, 240, 362, 114, "Variation seed", "", "Deterministic sample and slice choices.", 0);
        drawAction(777, 360, 362, 80, 48, "Reroll", "Pick a new variation seed.");
        drawPercentSlider(kReverseChance, 38, 418, 194, "Reverse chance",
                          "Chance that a triggered region plays backward.");
        drawSlider(kPitchRange, 240, 418, 200, "Pitch range", " semitones",
                   "Maximum deterministic pitch variation.", 0);
        drawPercentSlider(kStereoSpread, 38, 474, 194, "Stereo spread",
                          "Spread simultaneous voices across the stereo field.");
        drawSlider(kBendRange, 240, 474, 200, "Pitch bend range", " semitones",
                   "Range of MIDI pitch bend, per channel. Match Retune's Bend range. Pitch range must be 0 for notes to set pitch.", 0);
        drawSlider(kAttack, 38, 530, 194, "Attack", " sec", "Transient-safe fade-in.", 3);
        drawSlider(kRelease, 240, 530, 200, "Release", " sec", "Transient-safe fade-out.", 3);

        drawSection(468, 270, 468, 361, "REGION SHAPE", "slice and grain relationship");
        drawRegionPreview(486, 307, 432, 165);
        drawPercentSlider(kSliceSize, 486, 488, 207, "Slice size",
                          "Fraction of a sample available to the triggered voice.");
        drawSlider(kGrainSize, 701, 488, 217, "Grain size", " sec",
                   "Duration of an individual grain.", 3);
        drawMeter(kStatusLoaded, 486, 544, 207, "Loaded samples", "", 0);
        drawMeter(kStatusVoices, 701, 544, 217, "Active voices", "", 0);
        // One loaded sample is enough to play; a file that failed to load is named so it is not mistaken for one.
        int failed = 0;
        for (int i = 0; i < kPoolSize; ++i)
            failed += slotFailed(i) ? 1 : 0;
        char lamp[96];
        if (value(kStatusMissing) < 0.5f)
            std::snprintf(lamp, sizeof(lamp), failed > 0 ? "Ready (%d file%s could not be loaded)" : "Ready: play MIDI notes or start the transport",
                          failed, failed == 1 ? "" : "s");
        else if (failed > 0)
            std::snprintf(lamp, sizeof(lamp), "No sample loaded: %d file%s could not be read (see the slot)", failed, failed == 1 ? "" : "s");
        else
            std::snprintf(lamp, sizeof(lamp), "No sample loaded: choose a WAV file in any slot");
        drawLamp(486, 594, 432, lamp, true, value(kStatusMissing) >= 0.5f || failed > 0);

        endPanel();
    }

    void drawSampleSlot(const int slot, const float x, const float y, const float w, const float h)
    {
        // Only a slot that really holds audio is lit; a file that failed to load looks empty, with the reason below.
        const bool lit = !paths_[slot].empty() && !slotFailed(slot);
        beginPath();
        fillColor(lit ? accentR() : 34, lit ? accentG() : 41, lit ? accentB() : 48, lit ? 85 : 255);
        roundedRect(x, y, w, h, 6);
        fill();
        char heading[20] {};
        std::snprintf(heading, sizeof(heading), "SLOT %d", slot + 1);
        fc(t_.textPrimary);
        fontSize(11);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        text(x + 10, y + 8, heading, nullptr);
        const std::string display = paths_[slot].empty() ? "Empty - choose a WAV file" : basename(paths_[slot]);
        if (slotFailed(slot)) {
            fillColor(232, 106, 82, 255);
            fontSize(10);
            textAlign(ALIGN_LEFT | ALIGN_TOP);
            text(x + 10, y + 43, failureText(slot), nullptr);
        }
        char shortened[32] {};
        std::snprintf(shortened, sizeof(shortened), "%.28s", display.c_str());
        fillColor(paths_[slot].empty() ? 130 : 205, paths_[slot].empty() ? 142 : 214,
                  paths_[slot].empty() ? 150 : 210, 255);
        fontSize(10);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        text(x + 10, y + 29, shortened, nullptr);
        drawAction(slot, x + 10, y + 61, paths_[slot].empty() ? w - 20 : (w - 28) * 0.62f,
                   28, paths_[slot].empty() ? "Load WAV" : "Replace",
                   "Choose a WAV file for this slot.");
        if (!paths_[slot].empty())
            drawAction(100 + slot, x + 18 + (w - 28) * 0.62f, y + 61,
                       (w - 28) * 0.38f, 28, "Clear", "Remove this sample from the pool.", true);
    }

    void drawRegionPreview(const float x, const float y, const float w, const float h)
    {
        using namespace downspout::mosaic;
        beginPath();
        fc(t_.background);
        roundedRect(x, y, w, h, 6);
        fill();
        beginPath();
        sc(t_.border);
        strokeWidth(1.2f);
        for (int i = 0; i <= 120; ++i) {
            const float t = static_cast<float>(i) / 120.0f;
            const float wave = std::sin(t * 38.0f) * std::sin(t * 4.7f)
                + 0.35f * std::sin(t * 83.0f);
            const float px = x + 10 + t * (w - 20);
            const float py = y + h * 0.5f - wave * h * 0.25f;
            if (i == 0)
                moveTo(px, py);
            else
                lineTo(px, py);
        }
        stroke();
        const float sliceW = std::clamp(value(kSliceSize), 0.01f, 1.0f) * (w - 20);
        beginPath();
        fillColor(accentR(), accentG(), accentB(), 42);
        roundedRect(x + 10, y + 12, sliceW, h - 24, 4);
        fill();
        beginPath();
        strokeColor(accentR(), accentG(), accentB(), 220);
        strokeWidth(2);
        roundedRect(x + 10, y + 12, sliceW, h - 24, 4);
        stroke();
        const float grain = std::clamp(value(kGrainSize) / 0.25f, 0.01f, 1.0f) * sliceW;
        beginPath();
        fc(t_.textPrimary.withAlpha(155));
        roundedRect(x + 10, y + h - 28, std::max(3.0f, grain), 7, 3);
        fill();
        fc(t_.textDim);
        fontSize(10);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        text(x + 12, y + 10, "SELECTED SLICE", nullptr);
        textAlign(ALIGN_RIGHT | ALIGN_BOTTOM);
        text(x + w - 12, y + h - 9, "grain", nullptr);
    }

    void actionTriggered(const int action) override
    {
        if (action == 777) {
            using Clock = std::chrono::high_resolution_clock;
            const auto ticks = static_cast<std::uint64_t>(Clock::now().time_since_epoch().count());
            const auto s = static_cast<std::uint32_t>(ticks ^ (ticks >> 17) ^ (ticks >> 33));
            const float current = value(downspout::mosaic::kSeed);
            float next = 1.0f + static_cast<float>(s % 65535u);
            if (next == current) next = 1.0f + static_cast<float>((s + 1u) % 65535u);
            commitParameter(downspout::mosaic::kSeed, next);
            return;
        }
        if (action >= 0 && action < 4) {
            requestStateFile(kStateKeys[static_cast<std::size_t>(action)]);
            return;
        }
        if (action >= 100 && action < 104) {
            const std::size_t slot = static_cast<std::size_t>(action - 100);
            paths_[slot].clear();
            setState(kStateKeys[slot], "");
            repaint();
        }
    }

    [[nodiscard]] bool slotFailed(const int slot) const
    {
        const auto status = downspout::mosaic::slotStatus(value(downspout::mosaic::kSlotStatus), slot);
        return !paths_[static_cast<std::size_t>(slot)].empty() && status != downspout::mosaic::LoadStatus::loaded &&
            status != downspout::mosaic::LoadStatus::empty;
    }

    [[nodiscard]] const char* failureText(const int slot) const
    {
        using downspout::mosaic::LoadStatus;
        switch (downspout::mosaic::slotStatus(value(downspout::mosaic::kSlotStatus), slot)) {
        case LoadStatus::openFailed: return "Not loaded: file not found";
        case LoadStatus::notWav: return "Not loaded: not a WAV file";
        case LoadStatus::unsupported: return "Not loaded: unsupported WAV format";
        case LoadStatus::tooLong: return "Not loaded: longer than 60 s";
        default: return "";
        }
    }

    static std::string basename(const std::string& path)
    {
        const auto pos = path.find_last_of("/\\");
        return pos == std::string::npos ? path : path.substr(pos + 1);
    }

    std::array<std::string, 4> paths_ {};
};

constexpr std::array<const char*, 4> MosaicUI::kStateKeys;

UI* createUI() { return new MosaicUI(); }

END_NAMESPACE_DISTRHO
