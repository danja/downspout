#include "loopdelay_core.hpp"
#include "loopdelay_serialization.hpp"

#include <algorithm>
#include <array>
#include "downspout/test_assert.h"
#include <cmath>
#include <functional>
#include <random>
#include <vector>

using namespace downspout::loopdelay;

namespace {

constexpr float kTolerance = 1.0e-4f;

Transport transportAt(const double bpm = 120.0,
                      const double beatsPerBar = 4.0,
                      const double beatType = 4.0)
{
    Transport transport;
    transport.valid = true;
    transport.playing = true;
    transport.bpm = bpm;
    transport.beatsPerBar = beatsPerBar;
    transport.beatType = beatType;
    return transport;
}

void testDefaultsClampingAndSerialization()
{
    Parameters parameters;
    parameters.values[kMode] = 9.0f;
    parameters.values[kFreeTimeMs] = -50.0f;
    parameters.values[kFeedback] = 4.0f;
    parameters.values[kOutputDb] = -90.0f;
    const Parameters clamped = clampParameters(parameters);
    assert(clamped.values[kMode] == 1.0f);
    assert(clamped.values[kFreeTimeMs] == 20.0f);
    assert(clamped.values[kFeedback] == 1.0f);
    assert(clamped.values[kOutputDb] == -12.0f);
    const auto decoded = deserializeParameters(serializeParameters(clamped));
    assert(decoded.has_value());
    assert(decoded->values[kMode] == 1.0f);
    assert(decoded->values[kFeedback] == 1.0f);
    assert(!deserializeParameters("unknown=1\n").has_value());

    // A version 2 project knows none of the later settings: they keep their defaults.
    const auto older = deserializeParameters("version=2\nmode=1.0\nfeedback=0.4\n");
    assert(older.has_value());
    assert(older->values[kFeedback] == 0.4f);
    for (const std::uint32_t index : {kFeel, kCaptureStart, kTempoChange, kOnStop, kLowCut, kDuck})
        assert(older->values[index] == kParameterSpecs[index].defaultValue);

    // Presses are not settings and must not be replayed from saved text.
    Parameters pressed;
    pressed.values[kClearCount] = 7.0f;
    pressed.values[kReleaseCount] = 7.0f;
    const std::string text = serializeParameters(pressed);
    assert(text.find("clear_count") == std::string::npos);
    assert(text.find("release_count") == std::string::npos);
}

void testBbtSynchronization()
{
    Parameters parameters;
    State state;
    parameters.values[kTimeMode] = 1.0f;
    parameters.values[kSyncLength] = 2.0f;
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt()) - 500.0f) < kTolerance);
    parameters.values[kSyncLength] = 4.0f;
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt()) - 2000.0f) < kTolerance);
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt(120.0, 6.0, 8.0)) - 1500.0f) < kTolerance);
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt(60.0, 3.0, 4.0)) - 3000.0f) < kTolerance);

    Transport stopped = transportAt(100.0);
    stopped.playing = false;
    assert(effectiveDelayMilliseconds(state, parameters, stopped) > 0.0f);
    Transport invalid;
    assert(effectiveDelayMilliseconds(state, parameters, invalid) > 0.0f);

    parameters.values[kSyncLength] = 2.0f;
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt(60.0)) - 1000.0f) < kTolerance);
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt(180.0)) - 1000.0f / 3.0f) < 0.01f);

    const std::uint8_t shortest[] {0xb0, kTimeController, 0};
    const std::uint8_t longest[] {0xb0, kTimeController, 127};
    assert(handleMidi(state, shortest, 3, true));
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt()) - 125.0f) < kTolerance);
    assert(handleMidi(state, longest, 3, true));
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt()) - 8000.0f) < kTolerance);
}

void testFreeDelayProducesARepeat()
{
    State state;
    prepare(state, 1000.0);
    Parameters parameters;
    parameters.values[kTimeMode] = 0.0f;
    parameters.values[kFreeTimeMs] = 20.0f;
    parameters.values[kFeedback] = 0.0f;
    parameters.values[kMix] = 1.0f;
    parameters.values[kTone] = 1.0f;
    std::array<float, 64> leftIn {};
    std::array<float, 64> rightIn {};
    std::array<float, 64> leftOut {};
    std::array<float, 64> rightOut {};
    leftIn[0] = 0.5f;
    rightIn[0] = -0.5f;
    const AudioBlock audio {leftIn.data(), rightIn.data(), leftOut.data(), rightOut.data()};
    const OutputStatus status = process(state, parameters, transportAt(), 64, audio);
    assert(std::fabs(leftOut[20]) > 0.3f);
    assert(std::fabs(rightOut[20]) > 0.3f);
    assert(std::fabs(leftOut[0]) < kTolerance);
    assert(std::fabs(status.delayMs - 20.0f) < kTolerance);
}

void testMidiTimeAndFeedbackContract()
{
    State state;
    prepare(state, 1000.0);
    Parameters parameters;
    parameters.values[kTimeMode] = 0.0f;
    const std::uint8_t time[] {0xbf, kTimeController, 127};
    const std::uint8_t feedback[] {0xb4, kFeedbackController, 64};
    const std::uint8_t unrelated[] {0xb0, 29, 1};
    assert(!handleMidi(state, unrelated, 3, true));
    assert(handleMidi(state, time, 3, true));
    assert(handleMidi(state, feedback, 3, true));
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt()) - 4000.0f) < 0.1f);
    assert(std::fabs(effectiveFeedback(state, parameters) - 64.0f / 127.0f) < kTolerance);
    releaseMidiTakeover(state);
    assert(!state.timeMidiActive && !state.feedbackMidiActive);
    assert(!handleMidi(state, time, 3, false));
}

void testProducerLifecycleAndChannelIsolation()
{
    State state;
    prepare(state, 1000.0);
    Parameters parameters;
    const std::uint8_t wrongAcquire[] {0xb0, kProducerLifecycleController, 127};
    const std::uint8_t acquire[] {0xb3, kProducerLifecycleController, 127};
    const std::uint8_t payload[] {0xb3, kFeedbackController, 100};
    const std::uint8_t release[] {0xb3, kProducerLifecycleController, 0};
    assert(!handleMidi(state, wrongAcquire, 3, true, 4, true));
    assert(!handleMidi(state, payload, 3, true, 4, true));
    assert(handleMidi(state, acquire, 3, true, 4, true));
    assert(state.producerActive);
    assert(handleMidi(state, payload, 3, true, 4, true));
    assert(state.feedbackMidiActive);
    assert(handleMidi(state, release, 3, true, 4, true));
    assert(!state.producerActive && !state.feedbackMidiActive && !state.timeMidiActive);

    parameters.values[kControlChannel] = 4.0f;
    parameters.values[kRequireProducerGate] = 1.0f;
    const auto decoded = deserializeParameters(serializeParameters(parameters));
    assert(decoded.has_value());
    assert(decoded->values[kControlChannel] == 4.0f);
    assert(decoded->values[kRequireProducerGate] == 1.0f);
}

void testMidiEventIsAppliedAtItsFrame()
{
    State state;
    prepare(state, 1000.0);
    Parameters parameters;
    parameters.values[kTimeMode] = 0.0f;
    parameters.values[kFreeTimeMs] = 100.0f;
    std::array<float, 8> silence {};
    std::array<float, 8> leftOutput {};
    std::array<float, 8> rightOutput {};
    MidiControlEvent event;
    event.frame = 4;
    event.data = {0xb0, kFeedbackController, 127};
    const AudioBlock audio {silence.data(), silence.data(), leftOutput.data(), rightOutput.data()};
    const OutputStatus status = process(state, parameters, transportAt(), 8, audio, &event, 1);
    assert(status.feedbackMidi);
    assert(status.feedback == 1.0f);
}

void testTransportChangesAndRewindRemainStable()
{
    State state;
    prepare(state, 1000.0);
    Parameters parameters;
    parameters.values[kMode] = 1.0f;
    parameters.values[kTimeMode] = 1.0f;
    parameters.values[kSyncLength] = 0.0f;
    parameters.values[kMix] = 1.0f;
    std::array<float, 128> silence {};
    std::array<float, 128> left {};
    std::array<float, 128> right {};
    const AudioBlock audio {silence.data(), silence.data(), left.data(), right.data()};

    Transport moving = transportAt(120.0, 4.0, 4.0);
    moving.bar = 8.0;
    moving.barBeat = 3.75;
    OutputStatus status = process(state, parameters, moving, 128, audio);
    assert(std::fabs(status.delayMs - 125.0f) < kTolerance);

    Transport loopBoundary = transportAt(90.0, 7.0, 8.0);
    loopBoundary.bar = 2.0;
    loopBoundary.barBeat = 0.0;
    status = process(state, parameters, loopBoundary, 128, audio);
    assert(std::fabs(status.delayMs - 1000.0f / 6.0f) < 0.01f);

    Transport rewind = loopBoundary;
    rewind.bar = 0.0;
    rewind.barBeat = 0.0;
    status = process(state, parameters, rewind, 128, audio);
    assert(std::isfinite(status.outputPeak));
    assert(state.loopLength > 0);
}

void testDryPathIsTransparent()
{
    State state;
    prepare(state, 48000.0);
    Parameters parameters;
    parameters.values[kMix] = 0.0f;
    std::array<float, 4> input {0.5f, -0.5f, 0.25f, -0.25f};
    std::array<float, 4> left {};
    std::array<float, 4> right {};
    const AudioBlock audio {input.data(), input.data(), left.data(), right.data()};
    (void)process(state, parameters, transportAt(), input.size(), audio);
    for (std::size_t index = 0; index < input.size(); ++index) {
        assert(left[index] == input[index]);
        assert(right[index] == input[index]);
    }
}

void testLoopCapturesAndPlays()
{
    State state;
    prepare(state, 1000.0);
    Parameters parameters;
    parameters.values[kMode] = 1.0f;
    parameters.values[kTimeMode] = 0.0f;
    parameters.values[kFreeTimeMs] = 20.0f;
    parameters.values[kFeedback] = 1.0f;
    parameters.values[kMix] = 1.0f;
    parameters.values[kTone] = 1.0f;
    parameters.values[kOverdub] = 0.0f;
    std::array<float, 45> input {};
    std::array<float, 45> output {};
    input[0] = 0.4f;
    const AudioBlock audio {input.data(), input.data(), output.data(), output.data()};
    const OutputStatus status = process(state, parameters, transportAt(), 45, audio);
    assert(!state.loopCapturing);
    assert(status.state == 2);
    assert(std::fabs(output[20]) > 0.2f);
    requestClear(state);
    (void)process(state, parameters, transportAt(), 1, audio);
    assert(state.loopCapturing);
}

void testPingPongAlternatesMonoRepeats()
{
    State state;
    prepare(state, 1000.0);
    Parameters parameters;
    parameters.values[kTimeMode] = 0.0f;
    parameters.values[kFreeTimeMs] = 20.0f;
    parameters.values[kFeedback] = 0.8f;
    parameters.values[kMix] = 1.0f;
    parameters.values[kTone] = 1.0f;
    parameters.values[kPingPong] = 1.0f;
    std::array<float, 100> leftIn {};
    std::array<float, 100> rightIn {};
    std::array<float, 100> leftOut {};
    std::array<float, 100> rightOut {};
    leftIn[0] = 0.5f;
    rightIn[0] = 0.5f;  // mono/centred input: the case that used to be a no-op
    const AudioBlock audio {leftIn.data(), rightIn.data(), leftOut.data(), rightOut.data()};
    (void)process(state, parameters, transportAt(), leftOut.size(), audio);

    // Repeats at 20, 40, 60 and 80 frames must alternate ears and decay.
    for (int repeat = 1; repeat <= 4; ++repeat) {
        const std::size_t frame = static_cast<std::size_t>(20 * repeat);
        const float left = std::fabs(leftOut[frame]);
        const float right = std::fabs(rightOut[frame]);
        const bool expectLeft = (repeat % 2) == 1;
        assert(std::max(left, right) > 0.05f);
        assert(expectLeft ? left > right * 4.0f : right > left * 4.0f);
    }
    assert(std::fabs(leftOut[20]) > std::fabs(leftOut[60]));
    assert(std::fabs(rightOut[40]) > std::fabs(rightOut[80]));
}

void testPingPongZeroKeepsStereoSeparate()
{
    State state;
    prepare(state, 1000.0);
    Parameters parameters;
    parameters.values[kTimeMode] = 0.0f;
    parameters.values[kFreeTimeMs] = 20.0f;
    parameters.values[kFeedback] = 0.8f;
    parameters.values[kMix] = 1.0f;
    parameters.values[kTone] = 1.0f;
    parameters.values[kPingPong] = 0.0f;
    std::array<float, 60> leftIn {};
    std::array<float, 60> rightIn {};
    std::array<float, 60> leftOut {};
    std::array<float, 60> rightOut {};
    leftIn[0] = 0.5f;
    rightIn[0] = -0.25f;
    const AudioBlock audio {leftIn.data(), rightIn.data(), leftOut.data(), rightOut.data()};
    (void)process(state, parameters, transportAt(), leftOut.size(), audio);
    assert(leftOut[20] > 0.1f);
    assert(rightOut[20] < -0.05f);
    assert(std::fabs(leftOut[20]) > std::fabs(rightOut[20]) * 1.8f);
    for (std::size_t i = 0; i < leftOut.size(); ++i) {
        assert(std::isfinite(leftOut[i]));
        assert(std::isfinite(rightOut[i]));
    }
}

void testPingPongDefaultChangesMonoOutput()
{
    auto render = [](const float pingPong) {
        State state;
        prepare(state, 1000.0);
        Parameters parameters;
        parameters.values[kTimeMode] = 0.0f;
        parameters.values[kFreeTimeMs] = 20.0f;
        parameters.values[kFeedback] = 0.8f;
        parameters.values[kMix] = 1.0f;
        parameters.values[kTone] = 1.0f;
        parameters.values[kPingPong] = pingPong;
        std::array<float, 100> input {};
        std::array<float, 100> leftOut {};
        std::array<float, 100> rightOut {};
        input[0] = 0.5f;
        const AudioBlock audio {input.data(), input.data(), leftOut.data(), rightOut.data()};
        (void)process(state, parameters, transportAt(), input.size(), audio);
        std::array<float, 100> result {};
        for (std::size_t i = 0; i < result.size(); ++i)
            result[i] = leftOut[i] - rightOut[i];
        return result;
    };
    const auto off = render(0.0f);
    const auto def = render(kParameterSpecs[kPingPong].defaultValue);
    const auto full = render(1.0f);
    float differenceFromDefault = 0.0f;
    float sidewaysAtFull = 0.0f;
    for (std::size_t i = 0; i < off.size(); ++i) {
        differenceFromDefault += std::fabs(off[i] - def[i]);
        sidewaysAtFull += std::fabs(full[i]);
    }
    assert(differenceFromDefault > 0.1f);
    assert(sidewaysAtFull > 0.5f);
}

void testDenseFeedbackRemainsFiniteAndBounded()
{
    State state;
    prepare(state, 48000.0);
    Parameters parameters;
    parameters.values[kTimeMode] = 0.0f;
    parameters.values[kFreeTimeMs] = 20.0f;
    parameters.values[kFeedback] = 1.0f;
    parameters.values[kMix] = 1.0f;
    std::array<float, 4096> input {};
    std::array<float, 4096> outputLeft {};
    std::array<float, 4096> outputRight {};
    input[0] = 4.0f;
    const AudioBlock audio {input.data(), input.data(), outputLeft.data(), outputRight.data()};
    (void)process(state, parameters, transportAt(), input.size(), audio);
    for (const float sample : outputLeft) {
        assert(std::isfinite(sample));
        assert(std::fabs(sample) <= 1.0f);
    }
}

// ---- A small host: keeps song time, feeds the engine block by block ---------

struct Host {
    State state;
    Parameters parameters;
    double sampleRate = 48000.0;
    double bpm = 120.0;
    double beatsPerBar = 4.0;
    double beatType = 4.0;
    double song = 0.0; // quarters
    bool playing = true;
    std::uint32_t block = 256;
    std::vector<float> left;       // everything rendered so far
    std::vector<float> right;
    std::vector<double> songAt;    // song position of each rendered frame
    OutputStatus status;

    explicit Host(const double rate = 48000.0) : sampleRate(rate)
    {
        prepare(state, rate);
        parameters.values[kMix] = 1.0f;
        parameters.values[kTone] = 1.0f;
        parameters.values[kPingPong] = 0.0f;
    }

    Transport transport() const
    {
        Transport t = transportAt(bpm, beatsPerBar, beatType);
        t.playing = playing;
        const double bar = beatsPerBar * 4.0 / beatType;
        t.bar = std::floor(song / bar);
        t.barBeat = (song - t.bar * bar) * beatType / 4.0;
        return t;
    }

    // input(song position) is called for every frame.
    void render(const std::size_t frames, const std::function<float(double)>& input,
                const std::vector<MidiControlEvent>& events = {})
    {
        std::vector<float> in(block), outLeft(block), outRight(block);
        std::size_t done = 0;
        while (done < frames) {
            const std::uint32_t now = static_cast<std::uint32_t>(std::min<std::size_t>(block, frames - done));
            const double step = playing ? bpm / 60.0 / sampleRate : 0.0;
            for (std::uint32_t i = 0; i < now; ++i) {
                songAt.push_back(song + i * step);
                in[i] = input(song + i * step);
            }
            const AudioBlock audio {in.data(), in.data(), outLeft.data(), outRight.data()};
            status = process(state, parameters, transport(), now, audio,
                             done == 0 && !events.empty() ? events.data() : nullptr,
                             done == 0 ? static_cast<std::uint32_t>(events.size()) : 0u);
            left.insert(left.end(), outLeft.begin(), outLeft.begin() + now);
            right.insert(right.end(), outRight.begin(), outRight.begin() + now);
            song += now * step;
            done += now;
        }
    }

    void renderQuarters(const double quarters, const std::function<float(double)>& input)
    {
        render(static_cast<std::size_t>(std::llround(quarters * 60.0 / bpm * sampleRate)), input);
    }

    // Loudest frame between two song positions, searching from a rendered frame.
    std::size_t peakFrame(const double from, const double to, const std::size_t start = 0) const
    {
        std::size_t best = start;
        float size = -1.0f;
        for (std::size_t i = start; i < left.size(); ++i)
            if (songAt[i] >= from && songAt[i] < to && std::fabs(left[i]) > size) {
                size = std::fabs(left[i]);
                best = i;
            }
        assert(size > 0.1f);
        return best;
    }
};

float silence(double) { return 0.0f; }

// A click a few samples wide, centred on a song position.
std::function<float(double)> clickAt(const double quarter, const double widthQuarters = 1.5e-4)
{
    return [=](const double song) {
        const double x = (song - quarter) / widthQuarters;
        return std::fabs(x) < 1.0 ? static_cast<float>(0.6 * (0.5 + 0.5 * std::cos(3.141592653589793 * x))) : 0.0f;
    };
}

void setLoop(Host& host, const int length)
{
    host.parameters.values[kMode] = 1.0f;
    host.parameters.values[kTimeMode] = 1.0f;
    host.parameters.values[kSyncLength] = static_cast<float>(length);
    host.parameters.values[kFeedback] = 1.0f;
    host.parameters.values[kOverdub] = 0.0f;
}

double frameError(const Host& host, const std::size_t frame, const double wantedSong)
{
    return (host.songAt[frame] - wantedSong) * 60.0 / host.bpm * host.sampleRate;
}

// The loop used to be trimmed to a zero crossing and drifted by milliseconds a pass.
void testLoopNeverDriftsFromTheSong()
{
    struct Case { double bpm, beats, type; int length, feel; std::uint32_t block; };
    for (const float tone : {1.0f, 0.5f})
    for (const Case& c : {Case {121.0, 4, 4, 4, 0, 256}, Case {97.3, 4, 4, 2, 0, 480}, Case {133.7, 7, 8, 4, 0, 64},
                          Case {174.0, 3, 4, 5, 0, 1024}, Case {88.8, 4, 4, 3, 2, 333}, Case {141.1, 6, 8, 2, 1, 512}}) {
        Host host;
        host.bpm = c.bpm; host.beatsPerBar = c.beats; host.beatType = c.type; host.block = c.block;
        setLoop(host, c.length);
        host.parameters.values[kTone] = tone;
        host.parameters.values[kFeel] = static_cast<float>(c.feel);
        host.parameters.values[kCaptureStart] = 0.0f;
        const double length = effectiveDelayMilliseconds(host.state, host.parameters, host.transport())
            * 0.001 * c.bpm / 60.0;
        const double click = length * 0.4;
        host.renderQuarters(length * 1.2, clickAt(click, 0.01)); // wide enough to outlast 59 filterings
        host.renderQuarters(length * 60.0, silence);
        double first = 0.0;
        for (const int pass : {1, 7, 30, 59}) {
            const double wanted = click + pass * length;
            const double error = frameError(host, host.peakFrame(wanted - length * 0.3, wanted + length * 0.3), wanted);
            // The wide click peaks early by a fixed amount in the output DC
            // blocker; what may not change is its place from pass to pass.
            if (pass == 1)
                first = error;
            assert(std::fabs(error - first) < 2.0);
        }
        assert(host.status.lock == 2);
    }
}

void testCaptureWaitsForTheSong()
{
    Host host;
    setLoop(host, 4);
    // Stopped: nothing is captured, so the loop cannot fill with silence.
    host.playing = false;
    host.song = 1.0;
    host.render(48000 * 4, silence);
    assert(host.status.state == 3 && host.status.lock == 1);
    // Rolling from beat 2: still waiting until the bar line at quarter 4.
    host.playing = true;
    host.renderQuarters(2.9, clickAt(2.0));
    assert(host.status.state == 3);
    host.renderQuarters(0.3, silence);
    assert(host.status.state == 1);
    host.renderQuarters(3.9, clickAt(5.0));
    assert(host.status.state == 2);
    const std::size_t replayStart = host.left.size();
    host.renderQuarters(4.0, silence);
    const std::size_t peak = host.peakFrame(8.0, 12.0, replayStart);
    assert(std::fabs(frameError(host, peak, 9.0)) < 2.0);

    // Every grid starts on its own line; Now does not wait.
    for (const auto& [choice, starts] : {std::pair {0, 1.3}, std::pair {1, 2.0}, std::pair {2, 4.0}, std::pair {3, 8.0}}) {
        Host other;
        setLoop(other, 5);
        other.parameters.values[kCaptureStart] = static_cast<float>(choice);
        other.block = 1;
        other.sampleRate = 1000.0;
        prepare(other.state, 1000.0);
        other.song = 1.3;
        while (other.status.state != 1 && other.song < 20.0)
            other.render(1, silence);
        assert(std::fabs(other.song - starts) < 0.006);
    }
}

void testLoopFollowsStopRewindAndJump()
{
    Host host;
    setLoop(host, 4);
    host.renderQuarters(4.0, clickAt(1.0));
    host.renderQuarters(4.6, silence);
    // Stop mid-bar for an awkward time, resume elsewhere, rewind, jump ahead.
    host.playing = false;
    host.render(31234, silence);
    for (const double place : {6.3, 0.0, 41.75}) {
        host.playing = true;
        host.song = place;
        const std::size_t from = host.left.size();
        host.renderQuarters(8.0, silence);
        const double wanted = std::ceil((place + 0.5 - 1.0) / 4.0) * 4.0 + 1.0;
        assert(std::fabs(frameError(host, host.peakFrame(wanted - 0.4, wanted + 0.4, from), wanted)) < 2.0);
        assert(host.status.state == 2);
    }
}

// A host cycle of two bars around a four-bar loop, later released.
void testCycleShorterThanLoop()
{
    Host host;
    setLoop(host, 6);
    const auto tone = [](const double song) { return static_cast<float>(0.4 * std::sin(song * 220.0)); };
    for (int cycle = 0; cycle < 3; ++cycle) {
        host.song = 0.0;
        host.renderQuarters(8.0, tone);
    }
    assert(host.status.state == 2);
    host.renderQuarters(8.0, tone); // bars 3 and 4 have not been heard yet
    assert(host.status.state == 1);
    const std::size_t from = host.left.size();
    host.renderQuarters(16.0, silence);
    assert(host.status.state == 2);
    // No click where the two captures meet, on the pass that replays them.
    const float normal = 0.4f * 220.0f * 120.0f / 60.0f / 48000.0f;
    for (std::size_t i = from + 4800; i < host.left.size(); ++i)
        assert(std::fabs(host.left[i] - host.left[i - 1]) < normal * 2.5f);
}

void testLoopSurvivesTempoChanges()
{
    // Follow keeps the recording and moves it with the tempo.
    Host host;
    setLoop(host, 4);
    host.renderQuarters(4.0, clickAt(3.0));
    host.renderQuarters(2.0, silence);
    for (const double bpm : {90.0, 150.0, 121.5, 120.0}) {
        host.bpm = bpm;
        const double start = host.song;
        const std::size_t from = host.left.size();
        host.renderQuarters(8.0, silence);
        assert(host.status.state == 2);
        const double wanted = std::ceil((start + 0.5 - 3.0) / 4.0) * 4.0 + 3.0;
        assert(std::fabs(frameError(host, host.peakFrame(wanted - 0.4, wanted + 0.4, from), wanted)) < 3.0);
    }
    // Renew keeps pitch instead: the old loop plays on until the next bar.
    host.parameters.values[kTempoChange] = 1.0f;
    host.song = 100.5;
    host.bpm = 100.0;
    host.renderQuarters(1.0, silence);
    assert(host.status.state == 3);
    host.renderQuarters(3.0, silence);
    assert(host.status.state == 1);
}

void testRepeatedTimeControllerKeepsTheLoop()
{
    Host host;
    setLoop(host, 4);
    MidiControlEvent sameLength;
    sameLength.data = {0xb0, kTimeController, 85}; // rounds to one bar
    host.renderQuarters(4.0, clickAt(1.0));
    host.renderQuarters(1.0, silence);
    for (int repeat = 0; repeat < 4; ++repeat)
        host.render(9000, silence, {sameLength});
    assert(host.status.timeMidi && host.status.state == 2);
    releaseMidiTakeover(host.state);
    host.render(256, silence);
    assert(host.status.state == 2);
}

void testLoopWrapIsSmoothAndKeepsItsLevel()
{
    Host host;
    host.bpm = 121.0;
    setLoop(host, 2);
    // A tone that does not fit the loop a whole number of times.
    const auto tone = [](const double song) { return static_cast<float>(0.7 * std::sin(song * 271.3)); };
    host.parameters.values[kCaptureStart] = 1.0f;
    host.song = 0.7; // sounding before the capture begins
    host.renderQuarters(1.4, tone);
    host.renderQuarters(0.2, silence);
    const std::size_t from = host.left.size();
    host.renderQuarters(32.0, silence);
    const float normal = 0.7f * 271.3f * 121.0f / 60.0f / 48000.0f;
    float early = 0.0f;
    float late = 0.0f;
    for (std::size_t i = from; i < host.left.size(); ++i) {
        assert(std::fabs(host.left[i] - host.left[i - 1]) < normal * 1.6f);
        if (i < from + 24000)
            early = std::max(early, std::fabs(host.left[i]));
        if (i + 24000 > host.left.size())
            late = std::max(late, std::fabs(host.left[i]));
    }
    assert(early > 0.6f && late > early * 0.98f);
}

// Whatever the tempo does, what was played at one song position echoes exactly
// one length later in the song.
void testEchoKeepsItsPlaceThroughTempoChanges()
{
    for (const int kind : {0, 1, 2}) {
        for (const float tone : {1.0f, 0.4f}) {
            Host host;
            host.block = 128;
            host.parameters.values[kSyncLength] = 3.0f; // two beats
            host.parameters.values[kFeedback] = 0.0f;
            host.parameters.values[kTone] = tone;
            const auto click = clickAt(4.0, 8.0e-4);
            for (int block = 0; block < 4000 && host.song < 8.0; ++block) {
                if (kind == 0) host.bpm = host.song < 5.0 ? 120.0 : 87.0;
                if (kind == 1) host.bpm = host.song < 5.0 ? 100.0 : 163.0;
                if (kind == 2) host.bpm = 90.0 + 12.0 * std::max(0.0, host.song - 1.0);
                host.render(host.block, click);
            }
            const std::size_t peak = host.peakFrame(5.0, 7.5);
            assert(std::fabs(frameError(host, peak, 6.0)) < 4.0);
        }
    }
}

void testEchoTimeIsExactAndChangesWithoutWarbling()
{
    // The old smoothing stalled up to 30 samples short on long times.
    for (const int length : {0, 2, 4, 6}) {
        Host host;
        host.parameters.values[kFeedback] = 0.0f;
        host.parameters.values[kSyncLength] = 1.0f;
        host.render(20000, silence);
        host.parameters.values[kSyncLength] = static_cast<float>(length);
        host.render(48000, silence);
        const double at = host.song + 0.5;
        const double quarters = std::array {0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0}[static_cast<std::size_t>(length)];
        const std::size_t from = host.left.size();
        host.renderQuarters(quarters + 1.0, clickAt(at));
        assert(std::fabs(frameError(host, host.peakFrame(at, at + quarters + 0.4, from), at + quarters)) < 1.5);
    }
    // Changing length must never play faster than the tone that went in.
    Host host;
    const auto tone = [](const double song) { return static_cast<float>(0.4 * std::sin(song * 900.0)); };
    host.parameters.values[kFeedback] = 0.0f;
    host.render(96000, tone);
    const float normal = 0.4f * 900.0f * 2.0f / 48000.0f;
    for (const int length : {4, 1, 3, 0, 2}) {
        const std::size_t from = host.left.size();
        host.parameters.values[kSyncLength] = static_cast<float>(length);
        host.render(120000, tone);
        for (std::size_t i = from; i < host.left.size(); ++i)
            assert(std::fabs(host.left[i] - host.left[i - 1]) < normal * 1.6f);
    }
}

void testFeelAndLongLengthsStayMusical()
{
    State state;
    Parameters parameters;
    parameters.values[kSyncLength] = 2.0f;
    parameters.values[kFeel] = 1.0f;
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt()) - 750.0f) < 0.01f);
    parameters.values[kFeel] = 2.0f;
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt()) - 1000.0f / 3.0f) < 0.01f);
    parameters.values[kFeel] = 0.0f;
    parameters.values[kSyncLength] = 6.0f;
    // Four bars at 40 BPM used to be cut to an unmusical 16 s.
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt(40.0)) - 24000.0f) < 0.01f);
    assert(std::fabs(effectiveDelayMilliseconds(state, parameters, transportAt(25.0)) - 19200.0f) < 0.01f);
    for (double bpm = 10.0; bpm < 400.0; bpm += 7.0)
        for (int length = 0; length < kSyncChoiceCount; ++length)
            for (int feel = 0; feel < 3; ++feel) {
                parameters.values[kSyncLength] = static_cast<float>(length);
                parameters.values[kFeel] = static_cast<float>(feel);
                assert(effectiveDelayMilliseconds(state, parameters, transportAt(bpm, 7.0, 4.0))
                       <= kMaximumDelaySeconds * 1000.0f + 0.1f);
            }
}

// What DPF's VST3 bridge makes of a song position (DistrhoPluginVST3.cpp).
Transport dpfVst3Position(const double quarters, const int beats, const int type)
{
    Transport t = transportAt(120.0, beats, type);
    const int perBar = beats * 4 / type;
    t.bar = static_cast<double>(static_cast<int>(quarters) / perBar);
    t.barBeat = std::fmod(quarters, perBar) / perBar * beats;
    return t;
}

void testOddMetersReportedByVst3()
{
    for (const auto& [beats, type] : {std::pair {7, 8}, std::pair {5, 8}, std::pair {9, 8}, std::pair {4, 4},
                                      std::pair {6, 8}, std::pair {15, 16}})
        for (double quarters = 0.0; quarters < 40.0; quarters += 0.173) {
            const Transport fixed = correctVst3Meter(dpfVst3Position(quarters, beats, type));
            assert(std::fabs(downspout::generative::absoluteQuarter(fixed) - quarters) < 1.0e-6);
            assert(fixed.barBeat >= 0.0 && fixed.barBeat < beats);
        }
}

float loudest(const Host& host, const std::size_t from)
{
    float size = 0.0f;
    for (std::size_t i = from; i < host.left.size(); ++i)
        size = std::max(size, std::fabs(host.left[i]));
    return size;
}

void testStopClearLowCutAndDuck()
{
    const auto tone = [](const double song) { return static_cast<float>(0.3 * std::sin(song * 300.0)); };
    // On stop: ring on, or fall silent and come back in place.
    for (const int mode : {0, 1})
        for (const int onStop : {0, 1}) {
            Host host;
            setLoop(host, 2);
            host.parameters.values[kMode] = static_cast<float>(mode);
            host.parameters.values[kFeedback] = 0.95f;
            host.parameters.values[kOnStop] = static_cast<float>(onStop);
            host.renderQuarters(5.0, tone);
            host.playing = false;
            host.render(4800, silence);
            const std::size_t from = host.left.size();
            host.render(24000, silence);
            assert(onStop == 0 ? loudest(host, from) > 0.1f : loudest(host, from) < 0.005f);
            host.playing = true;
            const std::size_t again = host.left.size();
            host.renderQuarters(1.0, silence);
            assert((loudest(host, again) > 0.1f) == (mode == 1 || onStop == 0));
        }
    // Clear empties the echoes, and drops the loop.
    for (const int mode : {0, 1}) {
        Host host;
        setLoop(host, 2);
        host.parameters.values[kMode] = static_cast<float>(mode);
        host.renderQuarters(4.5, tone);
        requestClear(host.state);
        host.render(4800, silence);
        const std::size_t from = host.left.size();
        host.renderQuarters(3.0, silence);
        assert(loudest(host, from) < 0.005f);
    }
    // Low cut thins low repeats and leaves high ones.
    const auto repeat = [](const double radians, const float lowCut) {
        Host host;
        host.parameters.values[kLowCut] = lowCut;
        host.parameters.values[kFeedback] = 0.0f;
        host.renderQuarters(2.0, [=](const double song) { return static_cast<float>(0.3 * std::sin(song * radians)); });
        const std::size_t from = host.left.size();
        host.renderQuarters(0.9, silence);
        return loudest(host, from);
    };
    assert(repeat(160.0, 600.0f) < repeat(160.0, 20.0f) * 0.4f);   // about 50 Hz
    assert(repeat(9000.0, 600.0f) > repeat(9000.0, 20.0f) * 0.9f); // about 2.9 kHz
    // Duck lowers repeats under the input and lets them back up after it.
    const auto ducked = [&](const float amount) {
        Host host;
        host.parameters.values[kTone] = 0.9f;
        host.parameters.values[kFeedback] = 0.9f;
        host.parameters.values[kDuck] = amount;
        host.renderQuarters(1.0, tone);
        const std::size_t playing = host.left.size();
        host.renderQuarters(2.0, tone);
        const float under = loudest(host, playing);
        host.renderQuarters(0.9, silence);
        return std::pair {under, std::fabs(host.left.back()) + loudest(host, host.left.size() - 4800)};
    };
    assert(ducked(1.0f).first < ducked(0.0f).first * 0.2f);
    assert(ducked(1.0f).second > ducked(0.0f).second * 0.5f);
}

void testBlockSizeDoesNotMatter()
{
    for (const int mode : {0, 1}) {
        std::vector<float> reference;
        for (const std::uint32_t block : {512u, 1u, 64u, 2048u}) {
            Host host(8000.0);
            setLoop(host, 4);
            host.parameters.values[kMode] = static_cast<float>(mode);
            host.parameters.values[kFeedback] = 0.7f;
            host.parameters.values[kOverdub] = 0.3f;
            host.block = block;
            host.renderQuarters(16.0, [](const double song) { return static_cast<float>(0.3 * std::sin(song * 77.7)); });
            if (reference.empty())
                reference = host.left;
            for (std::size_t i = 0; i < reference.size(); ++i)
                assert(std::fabs(reference[i] - host.left[i]) < 1.0e-4f);
        }
    }
}

void testRandomHostsStayBounded()
{
    std::mt19937 random(12345);
    const auto unit = [&] { return std::uniform_real_distribution<double>(0.0, 1.0)(random); };
    for (int run = 0; run < 12; ++run) {
        Host host(run % 2 == 0 ? 8000.0 : 44100.0);
        host.parameters.values[kMode] = run % 3 == 0 ? 0.0f : 1.0f;
        for (int step = 0; step < 250; ++step) {
            if (unit() < 0.15) host.bpm = 20.0 + unit() * 280.0;
            if (unit() < 0.1) host.song = unit() * 64.0;
            if (unit() < 0.1) host.playing = !host.playing;
            if (unit() < 0.05) { host.beatsPerBar = 1.0 + std::floor(unit() * 12.0); host.beatType = unit() < 0.5 ? 4.0 : 8.0; }
            if (unit() < 0.05) requestClear(host.state);
            if (unit() < 0.2) {
                const std::uint32_t index = static_cast<std::uint32_t>(unit() * static_cast<double>(kParameterCount));
                if (isSavedParameter(index) && (index != kMode || unit() < 0.3)) {
                    const auto& spec = kParameterSpecs[index];
                    host.parameters.values[index]
                        = static_cast<float>(spec.minimum + unit() * (spec.maximum - spec.minimum));
                }
            }
            host.block = 1u + static_cast<std::uint32_t>(unit() * 1500.0);
            MidiControlEvent event;
            event.frame = static_cast<std::uint32_t>(unit() * host.block);
            event.data = {0xb0, static_cast<std::uint8_t>(30 + (unit() < 0.5)), static_cast<std::uint8_t>(unit() * 127.0)};
            host.render(host.block, [&](double) { return static_cast<float>(unit() * 4.0 - 2.0); },
                        unit() < 0.1 ? std::vector {event} : std::vector<MidiControlEvent> {});
        }
        for (std::size_t i = 0; i < host.left.size(); ++i)
            assert(std::isfinite(host.left[i]) && std::fabs(host.left[i]) <= 1.0f && std::isfinite(host.right[i]));
    }
}

} // namespace

int main()
{
    testDefaultsClampingAndSerialization();
    testBbtSynchronization();
    testFreeDelayProducesARepeat();
    testMidiTimeAndFeedbackContract();
    testProducerLifecycleAndChannelIsolation();
    testMidiEventIsAppliedAtItsFrame();
    testTransportChangesAndRewindRemainStable();
    testDryPathIsTransparent();
    testLoopCapturesAndPlays();
    testPingPongAlternatesMonoRepeats();
    testPingPongZeroKeepsStereoSeparate();
    testPingPongDefaultChangesMonoOutput();
    testDenseFeedbackRemainsFiniteAndBounded();
    testLoopNeverDriftsFromTheSong();
    testCaptureWaitsForTheSong();
    testLoopFollowsStopRewindAndJump();
    testCycleShorterThanLoop();
    testLoopSurvivesTempoChanges();
    testRepeatedTimeControllerKeepsTheLoop();
    testLoopWrapIsSmoothAndKeepsItsLevel();
    testEchoKeepsItsPlaceThroughTempoChanges();
    testEchoTimeIsExactAndChangesWithoutWarbling();
    testFeelAndLongLengthsStayMusical();
    testOddMetersReportedByVst3();
    testStopClearLowCutAndDuck();
    testBlockSizeDoesNotMatter();
    testRandomHostsStayBounded();
    return 0;
}
