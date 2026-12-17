#include "downspout/test_assert.h"

#include "energise_analysis.hpp"
#include "energise_core.hpp"
#include "energise_demo.hpp"
#include "energise_params.hpp"
#include "energise_quantise.hpp"
#include "energise_render.hpp"
#include "energise_serialization.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <vector>

namespace {

using namespace downspout::energise;

constexpr int kSr = 48000;

// Expected labels are held independently of the generator in energise_demo.cpp.
struct ExpectedHit {
    double time;
    DrumClass cls;
    bool ghost = false;
};

const std::vector<ExpectedHit>& expectedHits()
{
    static const std::vector<ExpectedHit> hits = {
        {0.000, DrumClass::Kick}, {0.250, DrumClass::ClosedHat},
        {0.500, DrumClass::Snare}, {0.750, DrumClass::ClosedHat},
        {1.000, DrumClass::Kick}, {1.250, DrumClass::ClosedHat},
        {1.420, DrumClass::Snare, true}, {1.500, DrumClass::Snare},
        {1.750, DrumClass::ClosedHat},
        {2.000, DrumClass::Kick}, {2.000, DrumClass::ClosedHat},
        {2.500, DrumClass::Snare}, {2.750, DrumClass::ClosedHat},
        {3.000, DrumClass::Kick}, {3.000, DrumClass::Crash},
        {3.250, DrumClass::LowTom}, {3.500, DrumClass::Snare},
        {3.750, DrumClass::ClosedHat},
        {4.000, DrumClass::Kick}, {4.250, DrumClass::ClosedHat},
        {4.500, DrumClass::Snare}, {4.750, DrumClass::ClosedHat},
        {5.000, DrumClass::Kick}, {5.500, DrumClass::Snare},
    };
    return hits;
}

[[nodiscard]] double energy(const std::vector<float>& signal, const std::size_t from, const std::size_t to)
{
    double sum = 0.0;
    const std::size_t last = std::min(to, signal.size());
    for (std::size_t i = from; i < last; ++i)
        sum += static_cast<double>(signal[i]) * signal[i];
    return sum;
}

[[nodiscard]] double peak(const std::vector<float>& signal)
{
    double result = 0.0;
    for (const float sample : signal)
        result = std::max(result, static_cast<double>(std::fabs(sample)));
    return result;
}

[[nodiscard]] bool finite(const RenderedBuffer& buffer)
{
    for (const float sample : buffer.left)
        if (!std::isfinite(sample))
            return false;
    for (const float sample : buffer.right)
        if (!std::isfinite(sample))
            return false;
    return true;
}

[[nodiscard]] DrumEvent makeEvent(const std::uint32_t id, const double time, const DrumClass cls,
                                  const float velocity = 0.9f)
{
    DrumEvent event {};
    event.id = id;
    event.sourceTime = time;
    event.quantisedTime = time;
    event.primary = cls;
    event.velocity = velocity;
    event.confidence = 0.8f;
    return event;
}

[[nodiscard]] Processor analysedProcessor()
{
    Processor processor {};
    assert(processor.makeDemo(kSr, 1789u));
    assert(processor.analyse());
    return processor;
}

void testDefaultsAndParameterClamping()
{
    for (const ParamSpec& spec : kParameterSpecs) {
        assert(spec.minimum <= spec.maximum);
        assert(spec.defaultValue >= spec.minimum && spec.defaultValue <= spec.maximum);
        assert(spec.symbol != nullptr && spec.name != nullptr);
    }
    Processor processor {};
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::captureBars)) == 2.0f);
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::audioOut)) == 0.0f);
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::midiOut)) == 1.0f);
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::bbtLoop)) == 1.0f);
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::bbtValid)) == 0.0f);
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::clickTone)) == 0.5f);
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::bodyTune)) == 0.0f);
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::snapBalance)) == 0.5f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::quantiseStrength), 4.0f);
    assert(std::fabs(processor.parameter(static_cast<std::uint32_t>(ParamId::quantiseStrength)) - 1.0f) < 1e-6f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::quantiseStrength), -4.0f);
    assert(std::fabs(processor.parameter(static_cast<std::uint32_t>(ParamId::quantiseStrength))) < 1e-6f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::status), 3.0f);
    assert(processor.state() == ProcessorState::Idle);
}

void testStateMachineAndRequestCounters()
{
    Processor processor {};
    assert(!processor.render());
    assert(processor.state() == ProcessorState::Error);

    Processor fresh {};
    fresh.setParameter(static_cast<std::uint32_t>(ParamId::renderRequest), 1.0f);
    const auto actions = fresh.takeRequests();
    assert(actions.render);
    const auto repeated = fresh.takeRequests();
    assert(!repeated.render);
    assert(fresh.parameter(static_cast<std::uint32_t>(ParamId::renderRequest)) == 1.0f);
}

void testCaptureClampsToEightSeconds()
{
    CaptureBuffer longCapture {};
    longCapture.sampleRate = kSr;
    longCapture.left.assign(static_cast<std::size_t>(kSr * 12), 0.001f);
    longCapture.right.assign(longCapture.left.size(), -0.001f);
    Processor processor {};
    assert(processor.capture(longCapture));
    assert(processor.captureBuffer().left.size() == static_cast<std::size_t>(kSr * kMaxCaptureSeconds));
    assert(processor.state() == ProcessorState::Captured);
}

void testBbtCaptureMath()
{
    HostPosition position {};
    position.valid = true;
    position.playing = true;
    position.bar = 1;
    position.beat = 1;
    position.tick = 0.0;
    position.beatsPerBar = 4.0f;
    position.beatType = 4.0f;
    position.bpm = 120.0;

    assert(std::fabs(beatSeconds(position) - 0.5) < 1e-12);
    assert(std::fabs(barSeconds(position) - 2.0) < 1e-12);
    assert(std::fabs(secondsToNextBar(position) - 2.0) < 1e-12);
    assert(captureFramesForBars(kSr, position, 4) == static_cast<std::size_t>(kSr * 8));
    assert(effectiveCaptureBars(position, 4) == 4);

    position.beat = 3;
    position.tick = 960.0;
    assert(std::fabs(beatInBar(position) - 2.5) < 1e-12);
    assert(std::fabs(secondsToNextBar(position) - 0.75) < 1e-12);
    assert(std::fabs(absoluteBeats(position) - 2.5) < 1e-12);
    assert(std::fabs(barStartBeats(position) - 0.0) < 1e-12);
    assert(std::fabs(nextBarBeats(position) - 4.0) < 1e-12);

    position.bar = 6;
    assert(std::fabs(absoluteBeats(position) - 22.5) < 1e-12);
    assert(std::fabs(barStartBeats(position) - 20.0) < 1e-12);
    assert(std::fabs(nextBarBeats(position) - 24.0) < 1e-12);
    position.bar = 1;

    position.beat = 1;
    position.tick = 0.0;
    position.bpm = 60.0;  // two whole bars fit under the eight-second cap
    assert(effectiveCaptureBars(position, 4) == 2);
    assert(captureFramesForBars(kSr, position, 4) == static_cast<std::size_t>(kSr * 8));

    position.bpm = 30.0;  // one bar is exactly 8 s; hard cap wins
    assert(effectiveCaptureBars(position, 4) == 1);
    assert(captureFramesForBars(kSr, position, 4) == static_cast<std::size_t>(kSr * 8));

    position.beatType = 8.0f;
    position.bpm = 120.0;
    assert(std::fabs(beatSeconds(position) - 0.25) < 1e-12);
}

void testHostLockedAnalysis()
{
    const CaptureBuffer demo = makeDemoBreak(kSr, 1789u);
    Processor processor {};
    processor.setHostBbtValid(true);
    processor.setHostGrid(137.5, 0.0);
    assert(processor.capture(demo));
    assert(processor.analyse());
    assert(std::fabs(processor.groove().bpm - 137.5) < 1e-9);
    assert(std::fabs(processor.groove().phaseSec) < 1e-12);
    assert(processor.groove().drift.empty());
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::bbtValid)) == 1.0f);

    assert(processor.quantise());
    assert(processor.render());
    const std::string text = processor.serialize();
    Processor reopened {};
    assert(reopened.deserialize(text));
    assert(std::fabs(reopened.groove().bpm - 137.5) < 1e-9);
}

void testDemoIsDeterministic()
{
    const CaptureBuffer a = makeDemoBreak(kSr, 1789u);
    const CaptureBuffer b = makeDemoBreak(kSr, 1789u);
    assert(a.left.size() == static_cast<std::size_t>(kSr * 6));
    assert(a.left == b.left && a.right == b.right);
    assert(peak(a.left) > 0.1);
}

void testOnsetsMatchSyntheticBreak()
{
    const CaptureBuffer capture = makeDemoBreak(kSr, 1789u);
    const auto onsets = detectOnsets(capture);
    std::size_t matched = 0;
    for (const ExpectedHit& expected : expectedHits()) {
        const bool found = std::any_of(onsets.begin(), onsets.end(), [&](const DetectedOnset& onset) {
            return std::fabs(onset.timeSec - expected.time) <= 0.030;
        });
        if (found)
            ++matched;
    }
    const double recall = static_cast<double>(matched) / static_cast<double>(expectedHits().size());
    std::size_t useful = 0;
    for (const DetectedOnset& onset : onsets) {
        if (std::any_of(expectedHits().begin(), expectedHits().end(), [&](const ExpectedHit& expected) {
                return std::fabs(onset.timeSec - expected.time) <= 0.030;
            }))
            ++useful;
    }
    const double precision = onsets.empty() ? 0.0 : static_cast<double>(useful) / static_cast<double>(onsets.size());
    std::cout << "onsets=" << onsets.size() << " recall=" << recall << " precision=" << precision << '\n';
    assert(!onsets.empty());
    assert(onsets.front().timeSec <= 0.008);  // the downbeat hit must survive
    assert(recall >= 0.85);
    assert(precision >= 0.85);

    Processor processor = analysedProcessor();
    assert(!processor.events().empty());
    assert(processor.events().front().sourceTime <= 0.008);
    assert(processor.events().front().primary == DrumClass::Kick);
}

void testSimultaneousHitStaysOneMultiLabelEvent()
{
    Processor processor = analysedProcessor();
    const auto& events = processor.events();
    std::size_t overlaps = 0;
    for (const DrumEvent& event : events) {
        if (std::fabs(event.sourceTime - 2.0) <= 0.030) {
            ++overlaps;
            assert(event.scores[static_cast<std::size_t>(DrumClass::Kick)] > 0.5f);
            assert(event.scores[static_cast<std::size_t>(DrumClass::ClosedHat)] > 0.3f);
        }
    }
    assert(overlaps == 1);
}

void testTempoAndGridFit()
{
    Processor processor = analysedProcessor();
    assert(std::fabs(processor.groove().bpm - 120.0) <= 2.4);
    const double step = gridStepSeconds(processor.groove());
    const double phaseError = std::fabs(std::fmod(processor.groove().phaseSec + step * 0.5, step) - step * 0.5);
    std::cout << "bpm=" << processor.groove().bpm << " phase=" << processor.groove().phaseSec
              << " step=" << step << '\n';
    assert(phaseError <= 0.020);
    assert(processor.groove().confidence > 0.4f);
}

void testClassificationAndGhostFlag()
{
    Processor processor = analysedProcessor();
    const auto& events = processor.events();
    std::size_t correct = 0;
    std::size_t compared = 0;
    for (const DrumEvent& event : events) {
        const ExpectedHit* nearest = nullptr;
        double bestDistance = 0.030;
        for (const ExpectedHit& expected : expectedHits()) {
            const double distance = std::fabs(event.sourceTime - expected.time);
            if (distance < bestDistance) {
                bestDistance = distance;
                nearest = &expected;
            }
        }
        if (nearest == nullptr)
            continue;
        ++compared;
        if (event.primary == nearest->cls)
            ++correct;
    }
    const double accuracy = compared == 0 ? 0.0 : static_cast<double>(correct) / static_cast<double>(compared);
    std::cout << "class accuracy=" << accuracy << " over " << compared << " events\n";
    assert(accuracy >= 0.80);

    bool ghostFound = false;
    for (const DrumEvent& event : events)
        if (event.ghost && std::fabs(event.sourceTime - 1.42) < 0.030)
            ghostFound = true;
    assert(ghostFound);
}

void testSilentCaptureProducesNoEvents()
{
    CaptureBuffer silent {};
    silent.sampleRate = kSr;
    silent.left.assign(static_cast<std::size_t>(kSr), 0.0f);
    silent.right.assign(silent.left.size(), 0.0f);
    GrooveMap groove {};
    std::vector<DrumEvent> events {};
    assert(analyseCapture(silent, 4, 0.25f, groove, events));
    assert(events.empty());
    assert(std::isfinite(groove.confidence));
}

void testQuantisationStrengthAndGhostStrength()
{
    GrooveMap groove {};
    groove.bpm = 120.0;
    groove.phaseSec = 0.0;
    groove.gridDivisionsPerBeat = 4;
    RenderSettings settings {};

    std::vector<DrumEvent> events = {makeEvent(1, 0.060, DrumClass::Kick)};
    settings.quantiseStrength = 0.0f;
    quantiseEvents(events, groove, settings, 1u, 4.0);
    assert(std::fabs(events[0].quantisedTime - 0.060) < 1e-9);

    settings.quantiseStrength = 1.0f;
    quantiseEvents(events, groove, settings, 1u, 4.0);
    assert(std::fabs(events[0].quantisedTime) < 1e-9);

    settings.quantiseStrength = 0.8f;
    settings.ghostStrength = 0.25f;
    events = {makeEvent(2, 0.060, DrumClass::Kick), makeEvent(3, 0.060, DrumClass::Snare)};
    events[1].ghost = true;
    quantiseEvents(events, groove, settings, 1u, 4.0);
    assert(std::fabs(events[0].quantisedTime - 0.012) < 1e-6);
    assert(std::fabs(events[1].quantisedTime - 0.045) < 1e-6);
    assert(std::fabs(events[0].sourceTime - 0.060) < 1e-9);

    // A hit quantised to 4.0 s in a 4 s loop belongs at frame 0 of the next pass.
    settings.quantiseStrength = 1.0f;
    events = {makeEvent(4, 3.99, DrumClass::Kick)};
    quantiseEvents(events, groove, settings, 1u, 4.0);
    assert(std::fabs(events[0].quantisedTime) < 1e-9);
    assert(std::fabs(events[0].sourceTime - 3.99) < 1e-9);
}

void testSwingOffsetsAndPerClassOffsets()
{
    GrooveMap groove {};
    groove.bpm = 120.0;
    groove.gridDivisionsPerBeat = 4;
    RenderSettings settings {};
    settings.quantiseStrength = 1.0f;
    settings.swing = 0.5f;
    std::vector<DrumEvent> events = {makeEvent(1, 0.0, DrumClass::Kick), makeEvent(2, 0.130, DrumClass::Snare)};
    quantiseEvents(events, groove, settings, 1u, 4.0);
    assert(std::fabs(events[0].quantisedTime) < 1e-9);
    assert(std::fabs(events[1].quantisedTime - 0.15625) < 1e-6);

    settings.swing = 0.0f;
    settings.classOffsetsMs[static_cast<std::size_t>(DrumClass::Snare)] = 20.0f;
    quantiseEvents(events, groove, settings, 1u, 4.0);
    assert(std::fabs(events[0].quantisedTime) < 1e-9);
    assert(std::fabs(events[1].quantisedTime - 0.145) < 1e-6);

    settings.humanise = 1.0f;
    for (int seed = 1; seed <= 16; ++seed) {
        quantiseEvents(events, groove, settings, static_cast<std::uint32_t>(seed), 4.0);
        assert(events[1].quantisedTime >= 0.0 && events[1].quantisedTime <= 4.0);
    }
}

void testMidiExport()
{
    Processor processor = analysedProcessor();
    const auto messages = processor.exportMidi();
    assert(!messages.empty());

    std::size_t noteOnCount = 0;
    std::size_t noteOffCount = 0;
    std::array<std::vector<std::uint32_t>, 128> onFrames {};
    std::array<std::vector<std::uint32_t>, 128> offFrames {};
    bool kick = false;
    bool snare = false;
    bool hat = false;
    for (const MidiMessage& message : messages) {
        assert((message.status & 0x0f) == 9);  // GM drums on channel 10
        assert(message.note != 0);
        if (message.status == 0x99) {
            ++noteOnCount;
            assert(message.velocity >= 1 && message.velocity <= 127);
            onFrames[message.note].push_back(message.frame);
            kick |= message.note == 36;
            snare |= message.note == 38;
            hat |= message.note == 42;
        } else {
            assert(message.status == 0x89);
            ++noteOffCount;
            assert(message.velocity == 0);
            offFrames[message.note].push_back(message.frame);
        }
    }
    assert(noteOnCount > 0 && noteOnCount == noteOffCount);
    for (std::size_t note = 0; note < onFrames.size(); ++note) {
        assert(onFrames[note].size() == offFrames[note].size());
        for (std::size_t i = 0; i < onFrames[note].size(); ++i)
            assert(offFrames[note][i] >= onFrames[note][i]);
    }
    assert(kick && snare && hat);
}

void testRendererIsFiniteDeterministicAndVelocitySensitive()
{
    RenderSettings settings {};
    DrumEvent quiet = makeEvent(1, 0.0, DrumClass::Kick, 0.2f);
    DrumEvent loud = makeEvent(1, 0.0, DrumClass::Kick, 0.95f);
    const auto a = renderVoice(loud, settings, 17u, kSr);
    const auto b = renderVoice(loud, settings, 17u, kSr);
    const auto soft = renderVoice(quiet, settings, 17u, kSr);
    assert(finite(a) && finite(soft));
    assert(a.left == b.left && a.right == b.right);
    assert(peak(a.left) > peak(soft.left) * 1.5);

    for (std::size_t cls = 0; cls < kClassCount; ++cls) {
        DrumEvent event = makeEvent(static_cast<std::uint32_t>(cls + 1), 0.0, classFromIndex(static_cast<int>(cls)));
        const auto voice = renderVoice(event, settings, 7u, kSr);
        assert(finite(voice));
        const double tail = tailSeconds(event.primary);
        const std::size_t window = static_cast<std::size_t>(tail * kSr * 0.10);
        const std::size_t from = voice.left.size() > window ? voice.left.size() - window : voice.left.size() - 1;
        const double tailEnergy = energy(voice.left, from, voice.left.size());
        const double attackEnergy = energy(voice.left, 0, window);
        std::cout << "tail " << className(event.primary) << " ratio="
                  << (attackEnergy > 0.0 ? tailEnergy / attackEnergy : 0.0) << '\n';
        assert(tailEnergy < attackEnergy * 0.01);
    }
}

void testResidualAndSaturation()
{
    CaptureBuffer capture {};
    capture.sampleRate = kSr;
    capture.left.assign(static_cast<std::size_t>(kSr), 0.0f);
    capture.right.assign(capture.left.size(), 0.0f);
    for (std::size_t i = 0; i < capture.left.size(); ++i)
        capture.left[i] = capture.right[i] = std::sin(static_cast<double>(i) * 0.03) * 0.4f;

    RenderSettings settings {};
    settings.bodyLevel = 0.0f;
    settings.transientLevel = 0.0f;
    settings.saturation = 0.0f;
    settings.residualLevel = 0.0f;
    const std::vector<DrumEvent> events = {makeEvent(1, 0.1, DrumClass::Kick)};
    const RenderedBuffer dry = renderBreak(capture, events, settings, 3u, 0u, 0u, 0.5f);
    settings.residualLevel = 1.0f;
    const RenderedBuffer wet = renderBreak(capture, events, settings, 3u, 0u, 0u, 0.5f);
    assert(finite(dry) && finite(wet));
    assert(energy(dry.left, static_cast<std::size_t>(0.1 * kSr), static_cast<std::size_t>(0.13 * kSr)) < 1e-9);
    assert(energy(wet.left, static_cast<std::size_t>(0.1 * kSr), static_cast<std::size_t>(0.13 * kSr)) > 0.01);

    settings.bodyLevel = 0.8f;
    settings.transientLevel = 0.6f;
    settings.saturation = 1.0f;
    settings.residualLevel = 0.35f;
    const RenderedBuffer hot = renderBreak(capture, events, settings, 3u, 0u, 0u, 1.0f);
    assert(finite(hot));
    assert(peak(hot.left) <= 1.0001);
    const std::size_t eventFrame = static_cast<std::size_t>(0.1 * kSr);
    const std::size_t window = static_cast<std::size_t>(0.05 * kSr);
    const std::size_t from = hot.left.size() - window;
    const double hotTail = energy(hot.left, from, hot.left.size());
    const double hotAttack = energy(hot.left, eventFrame, eventFrame + window);
    assert(hotAttack > 0.0);
    assert(hotTail < hotAttack * 0.1);
}

void testRenderBreakDeterminismAndMute()
{
    Processor processor = analysedProcessor();
    assert(processor.render());
    const RenderedBuffer first = processor.renderBuffer();
    assert(processor.render());
    assert(first.left == processor.renderBuffer().left);
    assert(first.right == processor.renderBuffer().right);

    Processor muted = analysedProcessor();
    muted.setParameter(static_cast<std::uint32_t>(ParamId::muteMask), 8191.0f);
    assert(muted.render());
    assert(peak(muted.renderBuffer().left) < 1e-6);
}

void testTimbreControls()
{
    const RenderSettings defaults {};
    assert(std::fabs(defaults.clickTone - 0.5f) < 1e-6f);
    assert(std::fabs(defaults.bodyTune) < 1e-6f);
    assert(std::fabs(defaults.snapBalance - 0.5f) < 1e-6f);

    const auto crossings = [](const std::vector<float>& signal, const std::size_t count) {
        int result = 0;
        for (std::size_t i = 1; i < count && i < signal.size(); ++i)
            if ((signal[i - 1] < 0.0f) != (signal[i] < 0.0f))
                ++result;
        return result;
    };
    const auto roughness = [](const std::vector<float>& signal, const std::size_t count) {
        double difference = 0.0;
        double total = 0.0;
        for (std::size_t i = 1; i < count && i < signal.size(); ++i) {
            const double delta = static_cast<double>(signal[i]) - signal[i - 1];
            difference += delta * delta;
            total += static_cast<double>(signal[i]) * signal[i];
        }
        return total > 0.0 ? difference / total : 0.0;
    };
    const std::size_t clickFrames = static_cast<std::size_t>(0.003 * kSr);
    DrumEvent kick = makeEvent(1, 0.0, DrumClass::Kick);
    kick.velocity = 1.0f;

    RenderSettings clickSettings {};
    clickSettings.transientLevel = 1.0f;
    clickSettings.bodyLevel = 0.01f;  // small but nonzero: the click shares this scale
    clickSettings.residualLevel = 0.0f;
    clickSettings.saturation = 0.0f;
    clickSettings.variation = 0.0f;
    clickSettings.clickTone = 0.0f;
    const RenderedBuffer dark = renderVoice(kick, clickSettings, 7u, kSr);
    clickSettings.clickTone = 1.0f;
    const RenderedBuffer bright = renderVoice(kick, clickSettings, 7u, kSr);
    assert(finite(dark) && finite(bright));
    assert(roughness(bright.left, clickFrames) > roughness(dark.left, clickFrames));

    RenderSettings tuneSettings {};
    tuneSettings.transientLevel = 0.0f;
    tuneSettings.bodyLevel = 1.0f;
    tuneSettings.residualLevel = 0.0f;
    tuneSettings.saturation = 0.0f;
    tuneSettings.variation = 0.0f;
    const RenderedBuffer base = renderVoice(kick, tuneSettings, 7u, kSr);
    tuneSettings.bodyTune = 12.0f;
    const RenderedBuffer up = renderVoice(kick, tuneSettings, 7u, kSr);
    assert(finite(base) && finite(up));
    const std::size_t tuneWindow = static_cast<std::size_t>(0.10 * kSr);
    const double ratio = static_cast<double>(crossings(up.left, tuneWindow))
                       / std::max(1, crossings(base.left, tuneWindow));
    assert(ratio > 1.6 && ratio < 2.4);

    RenderSettings balanceSettings {};
    balanceSettings.transientLevel = 1.0f;
    balanceSettings.bodyLevel = 1.0f;
    balanceSettings.residualLevel = 0.0f;
    balanceSettings.saturation = 0.0f;
    balanceSettings.variation = 0.0f;
    DrumEvent snare = makeEvent(2, 0.0, DrumClass::Snare);
    snare.velocity = 1.0f;
    balanceSettings.snapBalance = 0.25f;
    const RenderedBuffer snapHeavy = renderVoice(snare, balanceSettings, 7u, kSr);
    balanceSettings.snapBalance = 0.75f;
    const RenderedBuffer bodyHeavy = renderVoice(snare, balanceSettings, 7u, kSr);
    assert(finite(snapHeavy) && finite(bodyHeavy));
    const std::size_t bodyFrom = static_cast<std::size_t>(0.02 * kSr);
    const std::size_t bodyTo = static_cast<std::size_t>(0.05 * kSr);
    assert(energy(snapHeavy.left, 0, clickFrames) > energy(bodyHeavy.left, 0, clickFrames));
    assert(energy(snapHeavy.left, bodyFrom, bodyTo) < energy(bodyHeavy.left, bodyFrom, bodyTo));
}

void testVoiceControlsRebuildRender()
{
    Processor processor = analysedProcessor();
    assert(processor.render());
    const std::vector<float> before = processor.renderBuffer().left;
    assert(!processor.renderIfDirty());  // an explicit render leaves nothing pending

    processor.setParameter(static_cast<std::uint32_t>(ParamId::bodyTune), 12.0f);
    assert(processor.renderIfDirty());
    assert(!processor.renderIfDirty());  // one rebuild per change

    const std::vector<float>& after = processor.renderBuffer().left;
    assert(after.size() == before.size());
    double difference = 0.0;
    for (std::size_t i = 0; i < before.size(); ++i)
        difference += std::fabs(static_cast<double>(after[i]) - before[i]);
    assert(difference > 0.0);

    processor.setParameter(static_cast<std::uint32_t>(ParamId::audioOut), 1.0f);
    assert(!processor.renderIfDirty());  // routing is not a voice change

    Processor empty {};
    empty.setParameter(static_cast<std::uint32_t>(ParamId::clickTone), 0.9f);
    assert(!empty.renderIfDirty());  // no patch, nothing to rebuild
}

void testRenderDownbeatAndTailFold()
{
    const std::size_t loopFrames = static_cast<std::size_t>(0.08 * kSr);
    CaptureBuffer capture {};
    capture.sampleRate = kSr;
    capture.left.assign(loopFrames, 0.0f);
    capture.right.assign(loopFrames, 0.0f);

    RenderSettings settings {};
    settings.transientLevel = 1.0f;
    settings.bodyLevel = 1.0f;
    settings.residualLevel = 0.0f;  // no source fragment can pollute the loop start
    settings.saturation = 0.0f;
    const std::size_t first = static_cast<std::size_t>(0.005 * kSr);

    // A hit quantised to frame zero must sound at the start of every pass.
    const std::vector<DrumEvent> downbeat = {makeEvent(1, 0.0, DrumClass::Kick)};
    const RenderedBuffer atStart = renderBreak(capture, downbeat, settings, 7u, 0u, 0u, 1.0f);
    assert(energy(atStart.left, 0, first) > 0.0);

    // A hit near the end of a short loop has a body tail that crosses the
    // boundary. That tail must be folded back, not truncated.
    const std::vector<DrumEvent> late = {makeEvent(2, 0.075, DrumClass::Ride)};
    const RenderedBuffer folded = renderBreak(capture, late, settings, 7u, 0u, 0u, 1.0f);
    assert(energy(folded.left, 0, first) > 0.0);

    // With only the 3 ms click there is no tail to wrap, so the loop start
    // stays silent. This proves the energy above comes from the fold itself.
    RenderSettings clickOnly = settings;
    clickOnly.bodyLevel = 0.0f;
    const RenderedBuffer noTail = renderBreak(capture, late, clickOnly, 7u, 0u, 0u, 1.0f);
    assert(energy(noTail.left, 0, first) < 1e-9);
}

void testSerializationAndHostLifecycle()
{
    Processor processor = analysedProcessor();
    assert(processor.setEvent(processor.events()[0].id, makeEvent(processor.events()[0].id, 0.02, DrumClass::Clap)));
    assert(processor.render());
    const std::string text = processor.serialize();
    Processor reopened {};
    assert(reopened.deserialize(text));
    assert(reopened.events().size() == processor.events().size());
    assert(reopened.events()[0].id == processor.events()[0].id);
    assert(reopened.events()[0].primary == DrumClass::Clap);
    assert(reopened.renderBuffer().left == processor.renderBuffer().left);
    assert(reopened.state() == ProcessorState::Rendered);

    reopened.activate(44100);
    assert(reopened.events().size() == processor.events().size());
    assert(reopened.state() == ProcessorState::Rendered);

    assert(!Processor{}.deserialize("version=99\nstate=0\n"));
}

void testUndoRedoAndABSwap()
{
    Processor processor = analysedProcessor();
    const auto original = processor.events()[0];
    DrumEvent edited = original;
    edited.primary = DrumClass::Rim;
    assert(processor.setEvent(original.id, edited));
    assert(processor.events()[0].primary == DrumClass::Rim);
    assert(processor.undo());
    assert(processor.events()[0].primary == original.primary);
    assert(processor.redo());
    assert(processor.events()[0].primary == DrumClass::Rim);

    assert(processor.render());
    assert(!processor.showingRender());
    processor.setAbSide(true);
    assert(processor.showingRender());
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::abSide)) == 1.0f);
    assert(processor.events()[0].primary == DrumClass::Rim);
}

void testEventEditsThroughRequestParameters()
{
    Processor processor = analysedProcessor();
    processor.setParameter(static_cast<std::uint32_t>(ParamId::selectedEvent), 1.0f);
    assert(processor.selectedEvent() == 1);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::selectedEvent), 0.0f);
    assert(processor.selectedEvent() == 0);
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::selectedEvent)) == 0.0f);
    const DrumEvent before = processor.events()[0];

    processor.setParameter(static_cast<std::uint32_t>(ParamId::editClass),
                           static_cast<float>(static_cast<int>(DrumClass::Snare)));
    processor.setParameter(static_cast<std::uint32_t>(ParamId::editTime), 0.031f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::editVelocity), 0.42f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::editGhost), 1.0f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::eventEditRequest), 1.0f);
    assert(processor.takeRequests().eventEdit);
    assert(!processor.takeRequests().eventEdit);

    const DrumEvent& edited = processor.events()[0];
    assert(before.id == edited.id);
    assert(std::fabs(edited.sourceTime - before.sourceTime) < 1e-12);
    assert(edited.primary == DrumClass::Snare);
    assert(std::fabs(edited.quantisedTime - 0.031) < 1e-6);
    assert(std::fabs(edited.velocity - 0.42f) < 1e-6f);
    assert(edited.ghost);

    assert(processor.undo());
    assert(processor.events()[0].primary == before.primary);
    assert(processor.events()[0].ghost == before.ghost);
}

void testOutputSwitchSemantics()
{
    assert(audioOutMode(0.0f) == AudioOutMode::Off);
    assert(audioOutMode(0.4f) == AudioOutMode::Off);
    assert(audioOutMode(1.0f) == AudioOutMode::Pass);
    assert(audioOutMode(1.4f) == AudioOutMode::Pass);
    assert(audioOutMode(1.6f) == AudioOutMode::Render);
    assert(audioOutMode(2.0f) == AudioOutMode::Render);
    assert(!midiOutEnabled(0.0f));
    assert(midiOutEnabled(1.0f));
    assert(!bbtLoopEnabled(0.0f));
    assert(bbtLoopEnabled(1.0f));

    Processor processor {};
    processor.setHostBbtValid(true);
    assert(processor.parameter(static_cast<std::uint32_t>(ParamId::bbtValid)) == 1.0f);
    processor.setHostGrid(96.0, 0.0);
    assert(std::fabs(processor.parameter(static_cast<std::uint32_t>(ParamId::tempoBpm)) - 96.0f) < 1e-6f);
    processor.setHostBbtValid(false);
    assert(std::fabs(processor.parameter(static_cast<std::uint32_t>(ParamId::tempoBpm)) - 120.0f) < 1e-6f);
}

void testSerializationRestoresControlsAndIdleProjects()
{
    Processor processor = analysedProcessor();
    processor.setParameter(static_cast<std::uint32_t>(ParamId::grid), 2.0f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::quantiseStrength), 0.11f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::residualLevel), 0.91f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::audioOut), 2.0f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::muteMask), 9.0f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::clickTone), 0.9f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::bodyTune), 3.0f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::snapBalance), 0.2f);
    processor.setParameter(static_cast<std::uint32_t>(ParamId::captureRequest), 1.0f);
    assert(processor.render());

    // Reopening into a fresh processor proves the custom state does not depend
    // on default parameters surviving the host's restore order.
    Processor reopened {};
    assert(reopened.deserialize(processor.serialize()));
    assert(reopened.parameter(static_cast<std::uint32_t>(ParamId::grid)) == 2.0f);
    assert(std::fabs(reopened.parameter(static_cast<std::uint32_t>(ParamId::quantiseStrength)) - 0.11f) < 1e-6f);
    assert(std::fabs(reopened.parameter(static_cast<std::uint32_t>(ParamId::residualLevel)) - 0.91f) < 1e-6f);
    assert(reopened.parameter(static_cast<std::uint32_t>(ParamId::audioOut)) == 2.0f);
    assert(reopened.parameter(static_cast<std::uint32_t>(ParamId::muteMask)) == 9.0f);
    assert(std::fabs(reopened.parameter(static_cast<std::uint32_t>(ParamId::clickTone)) - 0.9f) < 1e-6f);
    assert(reopened.parameter(static_cast<std::uint32_t>(ParamId::bodyTune)) == 3.0f);
    assert(std::fabs(reopened.parameter(static_cast<std::uint32_t>(ParamId::snapBalance)) - 0.2f) < 1e-6f);
    assert(reopened.state() == ProcessorState::Rendered);
    assert(!reopened.takeRequests().capture);  // request counters are not project actions

    Processor idle {};
    Processor idleReopened {};
    assert(idleReopened.deserialize(idle.serialize()));
    assert(idleReopened.state() == ProcessorState::Idle);
    assert(idleReopened.events().empty());
}

}  // namespace


// Overwrites stack and freed heap, so a symbol or name that points into either reads back as garbage.
[[gnu::noinline]] static void scribbleMemory()
{
    volatile char stack[16384];
    for (std::size_t i = 0; i < sizeof(stack); ++i) stack[i] = '\x7f';
    std::vector<std::string> heap;
    for (int i = 0; i < 4096; ++i) heap.emplace_back(48, '\x7f');
}

// Hosts read every name and symbol long after the table is built; generated ones used to dangle.
template <typename Specs>
static void checkSymbolsAndNames(const Specs& specs)
{
    scribbleMemory();
    std::set<std::string> seen;
    for (const auto& spec : specs) {
        const std::string symbol = spec.symbol, name = spec.name;
        assert(!symbol.empty() && !name.empty());
        assert(std::all_of(symbol.begin(), symbol.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }));
        assert(std::all_of(name.begin(), name.end(), [](char c) { return c >= ' ' && c < 0x7f; }));
        assert(seen.insert(symbol).second);
    }
}

int main()
{
    checkSymbolsAndNames(downspout::energise::kParameterSpecs);
    testDefaultsAndParameterClamping();
    testStateMachineAndRequestCounters();
    testCaptureClampsToEightSeconds();
    testBbtCaptureMath();
    testHostLockedAnalysis();
    testOutputSwitchSemantics();
    testDemoIsDeterministic();
    testOnsetsMatchSyntheticBreak();
    testSimultaneousHitStaysOneMultiLabelEvent();
    testTempoAndGridFit();
    testClassificationAndGhostFlag();
    testSilentCaptureProducesNoEvents();
    testQuantisationStrengthAndGhostStrength();
    testSwingOffsetsAndPerClassOffsets();
    testMidiExport();
    testRendererIsFiniteDeterministicAndVelocitySensitive();
    testResidualAndSaturation();
    testRenderBreakDeterminismAndMute();
    testTimbreControls();
    testVoiceControlsRebuildRender();
    testRenderDownbeatAndTailFold();
    testSerializationAndHostLifecycle();
    testSerializationRestoresControlsAndIdleProjects();
    testUndoRedoAndABSwap();
    testEventEditsThroughRequestParameters();
    std::cout << "energise core tests passed\n";
    return 0;
}
