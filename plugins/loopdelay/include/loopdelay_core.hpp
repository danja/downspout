#pragma once

#include "generative_common.hpp"
#include "downspout/request_counter.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace downspout::loopdelay {

using downspout::generative::ParamSpec;
using downspout::generative::Transport;
using downspout::kMaxRequestCount;

inline constexpr float kMaximumDelaySeconds = 32.0f;
inline constexpr std::uint8_t kTimeController = 30;
inline constexpr std::uint8_t kFeedbackController = 31;
inline constexpr std::uint8_t kProducerLifecycleController = 19;
inline constexpr int kSyncChoiceCount = 7;

enum Parameter : std::uint32_t {
    kMode = 0,
    kTimeMode,
    kFreeTimeMs,
    kSyncLength,
    kFeedback,
    kMix,
    kTone,
    kPingPong,
    kOverdub,
    kOutputDb,
    kMidiEnabled,
    kClear,
    kResetMidi,
    kStatusState,
    kStatusDelayMs,
    kStatusFeedback,
    kStatusTimeMidi,
    kStatusFeedbackMidi,
    kStatusLoopProgress,
    kStatusInputPeak,
    kStatusOutputPeak,
    kControlChannel,
    kRequireProducerGate,
    kStatusProducerActive,
    kFeel,
    kCaptureStart,
    kTempoChange,
    kOnStop,
    kLowCut,
    kDuck,
    kClearCount,
    kReleaseCount,
    kStatusLock,
    kParameterCount
};

inline constexpr std::array<ParamSpec, kParameterCount> kParameterSpecs {{
    {"mode", "Engine mode", 0.0f, 1.0f, 0.0f, true},
    {"time_mode", "Time mode", 0.0f, 1.0f, 1.0f, true},
    {"free_time_ms", "Free delay time", 20.0f, 4000.0f, 375.0f},
    {"sync_length", "Synchronized length", 0.0f, 6.0f, 2.0f, true},
    {"feedback", "Feedback", 0.0f, 1.0f, 0.55f},
    {"mix", "Wet mix", 0.0f, 1.0f, 0.35f},
    {"tone", "Repeat tone", 0.0f, 1.0f, 0.72f},
    {"ping_pong", "Ping-pong", 0.0f, 1.0f, 0.28f},
    {"overdub", "Loop overdub", 0.0f, 1.0f, 0.22f},
    {"output_db", "Output trim", -12.0f, 6.0f, 0.0f},
    {"midi_enabled", "MIDI producer control", 0.0f, 1.0f, 1.0f, true},
    {"clear", "Clear / recapture", 0.0f, 1.0f, 0.0f, true},
    {"reset_midi", "Release MIDI takeover", 0.0f, 1.0f, 0.0f, true},
    {"status_state", "Engine state", 0.0f, 3.0f, 0.0f, true, true},
    {"status_delay_ms", "Effective delay", 0.0f, 32000.0f, 500.0f, false, true},
    {"status_feedback", "Effective feedback", 0.0f, 1.0f, 0.55f, false, true},
    {"status_time_midi", "Time MIDI takeover", 0.0f, 1.0f, 0.0f, true, true},
    {"status_feedback_midi", "Feedback MIDI takeover", 0.0f, 1.0f, 0.0f, true, true},
    {"status_loop_progress", "Loop progress", 0.0f, 1.0f, 0.0f, false, true},
    {"status_input_peak", "Input peak", 0.0f, 1.0f, 0.0f, false, true},
    {"status_output_peak", "Output peak", 0.0f, 1.0f, 0.0f, false, true},
    {"control_channel", "Producer control channel", 0.0f, 16.0f, 0.0f, true},
    {"require_producer_gate", "Require producer gate", 0.0f, 1.0f, 0.0f, true},
    {"status_producer_active", "Producer bus active", 0.0f, 1.0f, 0.0f, true, true},
    {"feel", "Length feel", 0.0f, 2.0f, 0.0f, true},
    {"capture_start", "Loop capture start", 0.0f, 3.0f, 2.0f, true},
    {"tempo_change", "On tempo change", 0.0f, 1.0f, 0.0f, true},
    {"on_stop", "On host stop", 0.0f, 1.0f, 0.0f, true},
    {"low_cut", "Repeat low cut", 20.0f, 1000.0f, 20.0f},
    {"duck", "Duck repeats", 0.0f, 1.0f, 0.0f},
    {"clear_count", "Clear request count", 0.0f, static_cast<float>(kMaxRequestCount), 0.0f, true},
    {"release_count", "Release MIDI request count", 0.0f, static_cast<float>(kMaxRequestCount), 0.0f, true},
    {"status_lock", "Transport lock", 0.0f, 2.0f, 0.0f, true, true},
}};

inline constexpr std::array<const char*, 2> kModeNames {{"Delay", "Loop"}};
inline constexpr std::array<const char*, 2> kTimeModeNames {{"Free", "Sync"}};
inline constexpr std::array<const char*, kSyncChoiceCount> kSyncNames {{
    "1/4 beat", "1/2 beat", "1 beat", "2 beats", "1 bar", "2 bars", "4 bars"
}};
inline constexpr std::array<const char*, 3> kFeelNames {{"Straight", "Dotted", "Triplet"}};
inline constexpr std::array<const char*, 4> kCaptureStartNames {{"Now", "Beat", "Bar", "Loop"}};
inline constexpr std::array<const char*, 2> kTempoChangeNames {{"Follow", "Renew"}};
inline constexpr std::array<const char*, 2> kOnStopNames {{"Ring on", "Silence"}};
inline constexpr std::array<const char*, 4> kStateNames {{"DELAY", "CAPTURE", "LOOP", "ARMED"}};
inline constexpr std::array<const char*, 3> kLockNames {{"FREE", "HOST STOPPED", "LOCKED"}};

// One-shot and read-only parameters are not part of the saved text.
[[nodiscard]] constexpr bool isSavedParameter(const std::uint32_t index) noexcept
{
    return !kParameterSpecs[index].output && index != kClear && index != kResetMidi
        && index != kClearCount && index != kReleaseCount;
}

struct Parameters {
    std::array<float, kParameterCount> values {};
    Parameters();
};

struct MidiControlEvent {
    std::uint32_t frame = 0;
    std::uint8_t size = 3;
    std::array<std::uint8_t, 3> data {};
};

struct AudioBlock {
    const float* leftIn = nullptr;
    const float* rightIn = nullptr;
    float* leftOut = nullptr;
    float* rightOut = nullptr;
};

struct OutputStatus {
    int state = 0;
    float delayMs = 0.0f;
    float feedback = 0.0f;
    bool timeMidi = false;
    bool feedbackMidi = false;
    float loopProgress = 0.0f;
    float inputPeak = 0.0f;
    float outputPeak = 0.0f;
    bool producerActive = false;
    int lock = 0;
};

// A delay time or loop length: musical in Sync, a frame count in Free.
struct Length {
    bool sync = false;
    double quarters = 0.0;
    double frames = 0.0;
};

struct StereoSample {
    float left = 0.0f;
    float right = 0.0f;
};

struct PendingOverdub {
    std::uint32_t cell = 0;
    StereoSample input {};
};

// One pole of tone and one of low cut, per channel.
struct RepeatFilter {
    StereoSample lowpass {};
    StereoSample lowCut {};
};

struct State {
    std::vector<float> leftBuffer;
    std::vector<float> rightBuffer;
    std::uint32_t bufferFrames = 0;
    double sampleRate = 48000.0;
    std::uint64_t frameCount = 0;

    // Last values the host reported, kept while it reports none.
    Transport heldTransport {};
    double heldBpm = 0.0;

    // Musical clock: total quarters elapsed, sampled every kClockStride frames.
    // It is what lets an echo find the audio from exactly one length ago when
    // the tempo has moved in between.
    std::vector<double> clockHistory;
    double clock = 0.0;
    std::uint64_t framesAtThisTempo = 0;

    // Delay line and its read tap.
    std::uint32_t writeHead = 0;
    std::uint32_t validFrames = 0;
    bool tapReady = false;
    Length tapLength {};
    double tapDelay = 1.0;
    double tapStep = 0.0;
    double fadingTapDelay = 0.0;
    float tapFade = 0.0f;
    double filterDelay = 0.0;
    float recordGain = 1.0f;

    RepeatFilter outputFilter {};
    RepeatFilter memoryFilter {};
    StereoSample dcInput {};
    StereoSample dcOutput {};

    // Hides the step when the wet signal changes source.
    StereoSample lastWet {};
    StereoSample declick {};
    bool declickPending = false;

    bool smoothingInitialized = false;
    float smoothedFeedback = 0.0f;
    float smoothedMix = 0.0f;
    float smoothedTrim = 1.0f;
    float smoothedPingPong = 0.0f;
    float smoothedOverdub = 0.0f;
    float duckEnvelope = 0.0f;
    float stopGain = 1.0f;

    bool timeMidiActive = false;
    bool feedbackMidiActive = false;
    float timeMidiValue = 0.0f;
    float feedbackMidiValue = 0.0f;
    bool producerActive = false;
    int previousMode = -1;
    bool clearRequested = false;

    // Loop memory. A cell belongs to the current loop when its stamp equals
    // loopStamp, so a new capture never has to wipe the buffer.
    std::vector<std::uint16_t> stamps;
    std::uint16_t loopStamp = 1;
    bool loopDefined = false;
    bool loopArmed = false;
    bool loopCapturing = false;
    bool loopLocked = false;
    Length loopLengthSetting {};
    double loopBpm = 0.0;
    std::uint32_t loopLength = 1;
    double loopPosition = 0.0;
    double loopPreviousPosition = 0.0;
    std::int64_t loopWrittenCell = 0;
    double loopPositionError = 0.0;
    double loopContentDelay = 0.0; // how late the tone filter has made the recording so far
    std::uint32_t loopStartCell = 0;
    bool loopWasPlaying = false;
    StereoSample captureOffset {};
    StereoSample previousInput {};
    std::array<PendingOverdub, 64> pendingOverdub {};
    std::uint32_t pendingCount = 0;
    std::uint32_t pendingHead = 0;

    // The last few milliseconds of input, joined onto the end of a new loop.
    std::vector<StereoSample> inputHistory;
    std::vector<StereoSample> preRoll;
    std::uint32_t inputHistoryHead = 0;
};

void prepare(State& state, double sampleRate);
void reset(State& state) noexcept;
// Empties the delay line, or drops the loop and arms a new capture.
void requestClear(State& state) noexcept;
void releaseMidiTakeover(State& state) noexcept;
[[nodiscard]] Parameters clampParameters(const Parameters& parameters) noexcept;
[[nodiscard]] bool handleMidi(State& state, const std::uint8_t* data, std::uint32_t size,
                              bool midiEnabled, int controlChannel = 0,
                              bool requireProducerGate = false) noexcept;
// DPF's VST3 bridge divides song position by a whole number of quarters per bar,
// so in meters such as 7/8 its bar and beat run at the wrong rate. This recovers
// the host's song position and restates it in the real meter.
[[nodiscard]] Transport correctVst3Meter(const Transport& transport) noexcept;
[[nodiscard]] float effectiveDelayMilliseconds(const State& state,
                                               const Parameters& parameters,
                                               const Transport& transport) noexcept;
[[nodiscard]] float effectiveFeedback(const State& state,
                                      const Parameters& parameters) noexcept;
[[nodiscard]] OutputStatus process(State& state,
                                   const Parameters& parameters,
                                   const Transport& transport,
                                   std::uint32_t frames,
                                   const AudioBlock& audio,
                                   const MidiControlEvent* midiEvents = nullptr,
                                   std::uint32_t midiEventCount = 0) noexcept;

} // namespace downspout::loopdelay
