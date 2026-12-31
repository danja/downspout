#include "generative_panel_ui.hpp"
#include "downspout/look_and_feel.hpp"
#include "loopdelay_core.hpp"
#include "downspout/request_counter.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

START_NAMESPACE_DISTRHO

namespace laf = downspout::laf;

class LoopdelayUI : public GenerativePanelUI {
public:
    LoopdelayUI()
        : GenerativePanelUI(
            "Loopdelay",
            "Stereo echo and capture loop, locked to the song  ·  T-Mix  →  Loopdelay  →  Lightverb  →  Guardian",
            downspout::loopdelay::kParameterSpecs.data(),
            downspout::loopdelay::kParameterCount, 111, 204, 167) {}

private:
    const laf::Theme& t_ { laf::defaultTheme() };
    void fc(const laf::Colour& c) { fillColor(c.r, c.g, c.b, c.a); }
    void sc(const laf::Colour& c) { strokeColor(c.r, c.g, c.b, c.a); }

    void onNanoDisplay() override
    {
        using namespace downspout::loopdelay;
        beginPanel();
        const bool loop = value(kMode) >= 0.5f;
        const bool sync = value(kTimeMode) >= 0.5f;

        const bool locked = value(kStatusLock) >= 1.5f;

        drawSection(24, 100, 612, 326, "TIME", "how long, and how it holds to the song");
        static constexpr const char* modes[] {"Delay", "Loop"};
        static constexpr const char* clocks[] {"Free", "Sync"};
        static constexpr const char* lengths[] {
            "¼ beat", "½ beat", "1 beat", "2 beats", "1 bar", "2 bars", "4 bars"
        };
        static constexpr const char* feels[] {"Straight", "Dotted", "Triplet"};
        static constexpr const char* starts[] {"Now", "Next beat", "Next bar", "Next loop"};
        static constexpr const char* tempos[] {"Follow", "Renew"};
        static constexpr const char* stops[] {"Ring on", "Silence"};
        drawChoice(kMode, 38, 132, 282, "What should it do?", modes, 2,
                   "Delay echoes continuously; Loop records one length and repeats it.");
        drawChoice(kTimeMode, 334, 132, 288, "Time source", clocks, 2,
                   "Free uses milliseconds; Sync takes its length, and the loop its position, from the host.");
        drawChoice(kSyncLength, 38, 190, 584, "Musical length", lengths, 7,
                   "¼ beat is always a sixteenth note. Beats and bars follow the host's time signature.", sync);
        drawChoice(kFeel, 38, 248, 282, "Length feel", feels, 3,
                   "Dotted is one and a half times the length; Triplet is two thirds of it.", sync);
        drawSlider(kFreeTimeMs, 334, 248, 288, "Free time", " ms",
                   "Delay or loop length when Time source is Free.", 0, !sync);
        drawChoice(kTempoChange, 38, 306, 282, "When the tempo changes", tempos, 2,
                   loop ? "Follow keeps the loop and shifts its speed and pitch; Renew records a new one at the new tempo."
                        : "Follow keeps every echo on its beat, bending pitch; Renew keeps pitch and fades to the new time.",
                   sync);
        drawChoice(kOnStop, 334, 306, 288, "When the host stops", stops, 2,
                   "Ring on lets echoes and loops continue; Silence fades them out. A loop returns in place on play.");
        drawChoice(kCaptureStart, 38, 364, 282, "Start recording a loop", starts, 4,
                   "Now records at once. The others wait for that line in the song, and for the host to be playing.",
                   loop && sync);
        drawAction(0, 334, 367, 288, 42, loop ? "CLEAR AND RECORD A NEW LOOP" : "CLEAR ECHOES",
                   loop ? "Drop this loop. The next one starts as set on the left."
                        : "Empty the delay line.", true);

        drawSection(652, 100, 404, 326, "SOUND", "shape the repeats");
        drawPercentSlider(kFeedback, 666, 132, 180, loop ? "Loop memory" : "Feedback",
                          loop ? "How much of the loop survives each pass. 100% holds it."
                               : "How much of each repeat feeds the next.");
        drawPercentSlider(kMix, 860, 132, 182, "Dry / wet",
                          "0% is transparent dry audio; 100% is effect only.");
        drawPercentSlider(kTone, 666, 190, 180, "Repeat tone",
                          "Lower values darken the repeats a little more each time.");
        char lowCutText[24] {};
        if (value(kLowCut) <= kParameterSpecs[kLowCut].minimum)
            std::snprintf(lowCutText, sizeof(lowCutText), "Low cut · off");
        else
            std::snprintf(lowCutText, sizeof(lowCutText), "Low cut");
        drawSlider(kLowCut, 860, 190, 182, lowCutText, " Hz",
                   "Keeps bass out of the repeats. Fully left is off.", 0);
        drawPercentSlider(kPingPong, 666, 248, 180, "Ping-pong",
                          "Repeats alternate between left and right.", !loop);
        drawPercentSlider(kOverdub, 860, 248, 182, "Loop overdub",
                          "How much live input is added to the loop on each pass.", loop);
        drawPercentSlider(kDuck, 666, 306, 376, "Duck repeats under the input",
                          "Turns repeats down while the input plays, and lets them up in the gaps.");
        drawSlider(kOutputDb, 666, 364, 376, "Output trim", " dB",
                   "Match the processed signal to the surrounding chain.", 1);

        drawSection(24, 444, 612, 214, "MIDI CONTROL", "CC 19 owner  ·  CC 30 time  ·  CC 31 feedback  ·  MIDI passes through");
        drawToggle(kMidiEnabled, 38, 480, 176, "Accept MIDI",
                   "Listen for the Loopdelay controllers: CC 19, 30 and 31.");
        drawSlider(kControlChannel, 226, 477, 190, "Channel · 0 = all", "",
                   "0 listens on every channel; 1–16 separates this chain from other producers.", 0);
        drawToggle(kRequireProducerGate, 428, 480, 194, "Wait for CC 19",
                   "Ignore CC 30 and 31 until a producer claims this plugin with CC 19.");
        drawReadout(38, 538, 282, 48, "CC 30 · TIME", sync ? "selects the musical length" : "20–4000 ms");
        drawReadout(334, 538, 288, 48, "CC 31 · FEEDBACK", "0–100%");
        drawLamp(38, 602, 136, "CLAIMED", value(kStatusProducerActive) >= 0.5f);
        drawLamp(186, 602, 136, "TIME", value(kStatusTimeMidi) >= 0.5f);
        drawLamp(334, 602, 136, "FEEDBACK", value(kStatusFeedbackMidi) >= 0.5f);
        drawAction(1, 482, 602, 140, 37, "RELEASE MIDI",
                   "Return time and feedback to the panel values.");

        drawSection(652, 444, 404, 214, "LIVE", "what the engine is doing");
        const int stateIndex = std::clamp(static_cast<int>(std::lround(value(kStatusState))), 0, 3);
        const int lockIndex = std::clamp(static_cast<int>(std::lround(value(kStatusLock))), 0, 2);
        char timeText[32] {};
        std::snprintf(timeText, sizeof(timeText), value(kStatusDelayMs) >= 1000.0f ? "%.2f s" : "%.0f ms",
                      value(kStatusDelayMs) >= 1000.0f ? value(kStatusDelayMs) / 1000.0f : value(kStatusDelayMs));
        char feedbackText[24] {};
        std::snprintf(feedbackText, sizeof(feedbackText), "%d%%",
                      static_cast<int>(std::lround(value(kStatusFeedback) * 100.0f)));
        drawReadout(666, 477, 118, 50, "ENGINE", kStateNames[static_cast<std::size_t>(stateIndex)]);
        drawReadout(796, 477, 118, 50, "TIME", timeText);
        drawReadout(926, 477, 116, 50, "FEEDBACK", feedbackText);
        drawLamp(666, 541, 180, lockIndex == 1 ? "HOST STOPPED" : locked ? "ON THE SONG" : "RUNNING FREE",
                 lockIndex != 0, lockIndex == 1);
        drawLoopPosition(860, 539, 182, loop);
        drawMeter(kStatusInputPeak, 666, 597, 180, "Input level");
        drawMeter(kStatusOutputPeak, 860, 597, 182, "Output level");
        endPanel();
    }

    void drawLoopPosition(const float x, const float y, const float w, const bool loop)
    {
        if (loop)
            drawMeter(downspout::loopdelay::kStatusLoopProgress, x, y, w, "Loop position");
        else
            drawReadout(x, y, w, 42, "LOOP POSITION", "–");
    }

    void actionTriggered(const int action) override
    {
        using namespace downspout::loopdelay;
        // A count, not a 1-then-0 pulse: hosts may pass on only the last value of a pulse.
        const std::uint32_t parameter = action == 0 ? kClearCount : kReleaseCount;
        commitParameter(parameter, downspout::RequestCounter::next(value(parameter)));
    }
};

UI* createUI() { return new LoopdelayUI(); }
END_NAMESPACE_DISTRHO
