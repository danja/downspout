// Tests of the Gecko voice: the port of Geckospeach (by Dan Brickley, danbri.org) against the original JavaScript,
// and the voice in the engine.

#include "downspout/test_assert.h"
#include "gecko_golden.hpp"
#include "gecko_speaker.hpp"
#include "gecko_voices.hpp"
#include "sam_engine.hpp"
#include "sam_params.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace downspout::sam;

namespace {

constexpr double kSampleRate = 48000.0;

// Counts the allocations of one thread only: the Gecko worker allocates on its own thread, as it may.
thread_local bool tCountAllocations = false;
std::atomic<long> gAllocations {0};

}  // namespace

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

void* operator new(const std::size_t size)
{
    if (tCountAllocations)
        gAllocations.fetch_add(1);
    void* memory = std::malloc(size == 0 ? 1 : size);
    if (memory == nullptr)
        throw std::bad_alloc();
    return memory;
}

void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace {

void pass(const char* name) { std::printf("PASS %s\n", name); }

std::vector<std::string> split(const std::string& text)
{
    std::istringstream in(text);
    std::vector<std::string> out;
    for (std::string w; in >> w;)
        out.push_back(w);
    return out;
}

double rms(const std::vector<float>& x, std::size_t begin, std::size_t end)
{
    end = std::min(end, x.size());
    if (begin >= end)
        return 0.0;
    double sum = 0.0;
    for (std::size_t i = begin; i < end; ++i)
        sum += static_cast<double>(x[i]) * x[i];
    return std::sqrt(sum / static_cast<double>(end - begin));
}

bool allFinite(const std::vector<float>& x)
{
    return std::all_of(x.begin(), x.end(), [](const float v) { return std::isfinite(v) && std::fabs(v) <= 1.0f; });
}

// Pitch by autocorrelation near a guess, refined by a parabola.
double estimateF0(const std::vector<float>& x, const std::size_t begin, const std::size_t end, const double sr,
                  const double guessHz)
{
    const auto lagMin = static_cast<std::size_t>(sr / (guessHz * 1.4));
    const auto lagMax = static_cast<std::size_t>(sr / (guessHz / 1.4));
    std::vector<double> r(lagMax + 2, 0.0);
    for (std::size_t lag = lagMin; lag <= lagMax + 1; ++lag) {
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (std::size_t i = begin; i + lag < end; ++i) {
            ab += static_cast<double>(x[i]) * x[i + lag];
            aa += static_cast<double>(x[i]) * x[i];
            bb += static_cast<double>(x[i + lag]) * x[i + lag];
        }
        r[lag] = ab / std::sqrt(aa * bb + 1.0e-30);
    }
    std::size_t best = lagMin;
    for (std::size_t lag = lagMin; lag <= lagMax; ++lag)
        if (r[lag] > r[best])
            best = lag;
    const double a = r[best - 1], b = r[best], c = r[best + 1];
    const double denom = a - 2.0 * b + c;
    const double shift = denom != 0.0 ? 0.5 * (a - c) / denom : 0.0;
    return sr / (static_cast<double>(best) + shift);
}

// The engine as a host drives it, with Voice set to Gecko and its score made before the first block.
struct Rig {
    Engine engine;
    double sampleRate;

    explicit Rig(const std::string& text, const double sr = kSampleRate) : sampleRate(sr)
    {
        engine.activate(sr);
        set(ParamId::voice, 1.0f);
        set(ParamId::tone, 12000.0f);  // off: the tests measure the voice itself
        engine.setText(text);
        engine.waitForGecko();
    }

    void set(const ParamId id, const float value) { engine.setParameter(paramIndex(id), value); }

    std::vector<float> keys(const int note, const std::size_t on, const std::size_t frames, const std::size_t block = 256)
    {
        std::vector<float> out(frames, 0.0f), right(frames, 0.0f);
        for (std::size_t done = 0; done < frames; done += block) {
            const std::size_t n = std::min(block, frames - done);
            MidiEvent event;
            event.size = 3;
            event.data[0] = 0x90;
            event.data[1] = static_cast<std::uint8_t>(note);
            event.data[2] = 100;
            const bool here = on >= done && on < done + n;
            event.frame = static_cast<std::uint32_t>(here ? on - done : 0);
            engine.process(Transport {}, here ? &event : nullptr, here ? 1 : 0, static_cast<std::uint32_t>(n),
                           out.data() + done, right.data() + done);
        }
        return out;
    }

    std::vector<float> transport(const double bpm, const std::size_t frames, const std::size_t block = 256)
    {
        std::vector<float> out(frames, 0.0f), right(frames, 0.0f);
        const double beatsPerFrame = bpm / (60.0 * sampleRate);
        for (std::size_t done = 0; done < frames; done += block) {
            const std::size_t n = std::min(block, frames - done);
            const double beat = static_cast<double>(done) * beatsPerFrame;
            Transport t;
            t.valid = t.playing = true;
            t.bpm = bpm;
            t.bar = std::floor(beat / 4.0);
            t.barBeat = beat - t.bar * 4.0;
            engine.process(t, nullptr, 0, static_cast<std::uint32_t>(n), out.data() + done, right.data() + done);
        }
        return out;
    }
};

// ── The port against the original ──────────────────────────────────────────

void testWordsMatchTheOriginal()
{
    for (const GeckoGolden& g : geckoGoldens()) {
        std::string phones;
        for (const gecko::Phrase& phrase : gecko::readTokens(split(g.text)))
            for (const gecko::Word& w : phrase.words) {
                std::string one;
                for (const gecko::Phone& q : w.phones)
                    one += (one.empty() ? "" : " ") + q.p + (q.stress >= 0 ? std::to_string(q.stress) : "");
                phones += (phones.empty() ? "" : "|") + one;
            }
        if (phones != g.phones)
            std::printf("%s\n  c++ %s\n  js  %s\n", g.text, phones.c_str(), g.phones);
        assert(phones == g.phones);
    }
    pass("testWordsMatchTheOriginal");
}

void testSoundMatchesTheOriginal()
{
    for (const GeckoGolden& g : geckoGoldens()) {
        const gecko::Spoken spoken = gecko::speak(split(g.text), false, g.rate, g.pitch, g.fs);
        const gecko::Score& score = spoken.score;
        assert(std::fabs(spoken.duration - g.duration) < 1e-9);
        assert(score.times.size() == g.closings);
        assert(score.stops.size() == g.stops);

        gecko::Synth synth;
        synth.prepare(g.fs, score.slices);
        synth.start(score, score.pulses(), 0);
        std::vector<float> audio;
        while (synth.time() < score.end())
            audio.push_back(static_cast<float>(synth.nextSample()));
        assert(audio.size() == g.samples);

        // Each 10 ms within 1e-6 of the original (the port agrees to about 1e-12; the margin is for the float copy).
        const auto frame = static_cast<std::size_t>(std::lround(g.fs / 100.0));
        double worst = 0.0;
        for (std::size_t k = 0; k < g.rms.size(); ++k)
            worst = std::max(worst, std::fabs(rms(audio, k * frame, (k + 1) * frame) - g.rms[k]));
        if (worst > 1e-6)
            std::printf("%s: RMS differs by %.3g\n", g.text, worst);
        assert(worst < 1e-6);
    }
    pass("testSoundMatchesTheOriginal");
}

void testTheSameTextAlwaysSoundsTheSame()
{
    const auto render = [] {
        const gecko::Spoken spoken = gecko::speak(split("Hello world."), false, 1.3, 0.8, kSampleRate);
        gecko::Synth synth;
        synth.prepare(kSampleRate, spoken.score.slices);
        synth.start(spoken.score, spoken.score.pulses(), 0);
        std::vector<double> out;
        while (synth.time() < spoken.score.end())
            out.push_back(synth.nextSample());
        return out;
    };
    assert(render() == render());
    pass("testTheSameTextAlwaysSoundsTheSame");
}

// ── Tokens ─────────────────────────────────────────────────────────────────

void testEveryTokenKnowsItsTime()
{
    // "$5" says two words, "Dr." one, "_" (a rest) none; each token's sounds are inside its own span.
    const std::vector<std::string> tokens = split("Dr. Smith paid $5 _ today.");
    const gecko::Spoken s = gecko::speak(tokens, false, 1.3, 0.8, kSampleRate);
    assert(s.tokens.size() == tokens.size());
    for (const std::size_t k : {0u, 1u, 2u, 3u, 5u})
        assert(s.tokens[k].spoken && s.tokens[k].t1 > s.tokens[k].t0);
    for (std::size_t k = 1; k < tokens.size(); ++k)
        if (s.tokens[k].spoken && s.tokens[k - 1].spoken)
            assert(s.tokens[k].t0 >= s.tokens[k - 1].t1 - 1e-9);
    int dollars = 0;
    for (const gecko::Segment& seg : s.segments) {
        assert(seg.token >= 0);
        const gecko::TokenSpan& span = s.tokens[static_cast<std::size_t>(seg.token)];
        assert(seg.t0 >= span.t0 - 1e-9 && seg.t1 <= span.t1 + 1e-9);
        dollars += seg.token == 3 ? 1 : 0;
    }
    assert(dollars >= 8);  // F AY V  D AA L ER Z
    pass("testEveryTokenKnowsItsTime");
}

void testPhoneticTokensAreRead()
{
    // Sam's phoneme codes, as with the SAM voice's Phonetic switch.
    const std::vector<gecko::Phrase> p = gecko::readTokens(split("/HEH3LOW2 WERLD."), true);
    assert(p.size() == 1 && p[0].words.size() == 2);
    std::string first;
    for (const gecko::Phone& q : p[0].words[0].phones)
        first += q.p + " ";
    assert(first == "HH EH L OW ");
    pass("testPhoneticTokensAreRead");
}

// ── The voice in the engine ────────────────────────────────────────────────

void testSamIsStillTheDefault()
{
    Engine engine;
    engine.activate(kSampleRate);
    assert(engine.getParameter(paramIndex(ParamId::voice)) == 0.0f);
    assert(kParameterSpecs[paramIndex(ParamId::voice)].output == false);
    pass("testSamIsStillTheDefault");
}

void testGeckoSpeaksEachWordOnItsStep()
{
    // Three words, a quarter note each at 60 bpm: each one starts at its beat and ends before the next.
    Rig rig("one two three");
    rig.set(ParamId::mode, 1.0f);
    rig.set(ParamId::loop, 0.0f);
    const std::vector<float> out = rig.transport(60.0, 4 * 48000);
    assert(allFinite(out));
    for (int beat = 0; beat < 3; ++beat) {
        const std::size_t at = static_cast<std::size_t>(beat) * 48000;
        assert(rms(out, at, at + 24000) > 0.01);
        assert(rms(out, at + 40000, at + 48000) < 2e-3);  // done before the next beat
    }
    assert(rms(out, 3 * 48000, 4 * 48000) < 1e-4);  // Loop off: nothing after the text
    pass("testGeckoSpeaksEachWordOnItsStep");
}

void testGeckoSingsAtTheKey()
{
    for (const int note : {45, 52, 57, 64}) {
        Rig rig("away");
        const std::vector<float> out = rig.keys(note, 1000, 40000);
        const double target = 440.0 * std::pow(2.0, (note - 69) / 12.0);
        // The voiced middle of "away".
        const double f0 = estimateF0(out, 6000, 14000, kSampleRate, target);
        const double error = std::fabs(f0 - target) / target;
        if (error > 0.01)
            std::printf("note %d: wanted %.2f Hz, measured %.2f Hz\n", note, target, f0);
        assert(error < 0.01);
    }
    pass("testGeckoSingsAtTheKey");
}

void testTransposeAndBendMoveTheSungPitch()
{
    Rig rig("away");
    rig.set(ParamId::transpose, 12.0f);
    const std::vector<float> out = rig.keys(45, 1000, 20000);
    const double f0 = estimateF0(out, 6000, 14000, kSampleRate, 220.0);
    assert(std::fabs(f0 - 220.0) / 220.0 < 0.01);
    pass("testTransposeAndBendMoveTheSungPitch");
}

void testMonotoneSpeaksAtThePitchSetting()
{
    Rig rig("away");
    rig.set(ParamId::mode, 1.0f);
    rig.set(ParamId::monotone, 1.0f);
    rig.set(ParamId::pitch, 48.0f);
    const std::vector<float> out = rig.transport(60.0, 24000);
    const double target = kPitchConstant / 48.0;  // the same pitch the SAM voice sings at
    const double f0 = estimateF0(out, 5000, 13000, kSampleRate, target);
    assert(std::fabs(f0 - target) / target < 0.01);
    pass("testMonotoneSpeaksAtThePitchSetting");
}

void testSpeedAndPitchChangeTheScore()
{
    const auto make = [](const int speed, const int pitch) {
        return buildGeckoScore({"Hello there, how are you?", false, speed, pitch, kSampleRate});
    };
    const auto normal = make(72, 64), slow = make(120, 64), high = make(72, 40);
    assert(slow->spoken.duration > normal->spoken.duration * 1.3);
    // A lower Pitch value is a higher voice: more closings in the same words.
    const auto rate = [](const GeckoScore& s) { return static_cast<double>(s.spoken.score.times.size()) / s.spoken.duration; };
    assert(rate(*high) > rate(*normal) * 1.3);
    // Sam's defaults are what the geckospeach page uses.
    assert(geckoRate(72) == 1.3 && geckoPitch(64) == 0.8);
    pass("testSpeedAndPitchChangeTheScore");
}

void testEveryControlHasAnEffect()
{
    const auto render = [](const ParamId id, const float value, const int mode) {
        Rig rig("Hello there.");
        rig.set(ParamId::mode, static_cast<float>(mode));
        rig.set(id, value);
        rig.engine.waitForGecko();
        return mode == 0 ? rig.keys(57, 500, 30000) : rig.transport(120.0, 30000);
    };
    const auto differs = [&](const ParamId id, const float a, const float b, const int mode) {
        const std::vector<float> x = render(id, a, mode), y = render(id, b, mode);
        double d = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i)
            d += std::fabs(static_cast<double>(x[i]) - y[i]);
        return d > 1.0;
    };
    assert(differs(ParamId::speed, 72.0f, 110.0f, 1));
    assert(differs(ParamId::pitch, 64.0f, 40.0f, 1));
    assert(differs(ParamId::monotone, 0.0f, 1.0f, 1));
    for (const int mode : {0, 1}) {
        assert(differs(ParamId::mouth, 128.0f, 180.0f, mode));
        assert(differs(ParamId::throat, 128.0f, 180.0f, mode));
    }
    assert(differs(ParamId::level, 0.7f, 0.3f, 1));
    assert(differs(ParamId::tone, 12000.0f, 2000.0f, 1));
    assert(differs(ParamId::transpose, 0.0f, 5.0f, 0));
    assert(differs(ParamId::voice, 0.0f, 1.0f, 1));
    pass("testEveryControlHasAnEffect");
}

void testGeckoIsBlockSizeIndependent()
{
    Rig a("one two three"), b("one two three");
    for (Rig* rig : {&a, &b})
        rig->set(ParamId::mode, 1.0f);
    const std::vector<float> x = a.transport(140.0, 60000, 256), y = b.transport(140.0, 60000, 61);
    double worst = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i)
        worst = std::max(worst, std::fabs(static_cast<double>(x[i]) - y[i]));
    assert(rms(x, 0, x.size()) > 0.01);
    if (worst > 1e-6)
        std::printf("block sizes differ by %.3g\n", worst);
    assert(worst < 1e-6);
    pass("testGeckoIsBlockSizeIndependent");
}

void testGeckoLoudnessIsNearSam()
{
    // Switching voices should not need the Level knob. The peaks are matched; natural speech, with its breaths and soft
    // syllables, then has a lower RMS than SAM's even buzz, so that is allowed 8 dB.
    const auto loudness = [](const float voice) {
        Rig rig("Hello there, how are you today?");
        rig.set(ParamId::voice, voice);
        rig.set(ParamId::mode, 1.0f);
        rig.set(ParamId::step, 3.0f);  // a half note each
        rig.engine.waitForGecko();
        const std::vector<float> out = rig.transport(120.0, 6 * 48000);
        double top = 0.0;
        for (const float v : out)
            top = std::max(top, static_cast<double>(std::fabs(v)));
        std::printf("  voice %.0f: rms %.4f, peak %.3f\n", voice, rms(out, 0, out.size()), top);
        assert(top < 0.99);  // never clips at the default Level
        return rms(out, 0, out.size());
    };
    const double sam = loudness(0.0f), gecko = loudness(1.0f);
    const double ratio = gecko / sam;
    std::printf("  Gecko against SAM: %.1f dB\n", 20.0 * std::log10(ratio));
    assert(ratio > 0.4 && ratio < 1.6);
    pass("testGeckoLoudnessIsNearSam");
}

// Where the first resonance of a held vowel is, in Hz: the spectrum of the voice's own tube with its mouth held still,
// at 25 Hz steps.
double firstResonance(const char* vowel, const int mouth, const int throat)
{
    const auto made = buildGeckoScore({std::string("/H") + vowel + "5D", true, 120, 64, kSampleRate});
    gecko::Score score = made->spoken.score;
    double middle = 0.0;
    for (const gecko::Segment& s : made->spoken.segments)
        if (s.p == vowel)
            middle = 0.5 * (s.t0 + s.t1);
    assert(middle > 0.0);
    for (std::vector<float>& track : score.tracks)
        track.assign(100, std::vector<float>(track)[static_cast<std::size_t>(middle / gecko::kStep)]);
    score.steps = 100;
    score.stops.clear();
    score.times.clear();
    for (int k = 0; k < 40; ++k)
        score.times.push_back(0.04 * k);
    score.slack.assign(40, 0.5f);
    score.level.assign(40, gecko::pulseAt(made->spoken, middle, 0.02).level);
    score.weights.assign(200, 0.0f);
    gecko::Synth synth;
    synth.prepare(kSampleRate, 70);
    synth.start(score, score.pulses(), 0, geckoHead(mouth, throat));
    std::vector<double> x(38400);
    for (double& v : x)
        v = synth.nextSample();
    std::vector<double> sizes;
    for (int k = 8; k <= 48; ++k) {  // 200 to 1200 Hz
        double c = 0.0, s = 0.0;
        for (std::size_t i = 19200; i < x.size(); ++i) {
            const double a = 2.0 * 3.14159265358979 * 25.0 * k * static_cast<double>(i) / kSampleRate;
            c += x[i] * std::cos(a);
            s += x[i] * std::sin(a);
        }
        sizes.push_back(std::hypot(c, s));
    }
    // The first strong peak: with a long tube the second resonance can be the louder one.
    const double best = *std::max_element(sizes.begin(), sizes.end());
    for (std::size_t i = 1; i + 1 < sizes.size(); ++i)
        if (sizes[i] > 0.5 * best && sizes[i] >= sizes[i - 1] && sizes[i] > sizes[i + 1])
            return 25.0 * static_cast<double>(i + 8);
    return 0.0;
}

void testMouthAndThroatMoveTheResonances()
{
    assert(geckoHead(128, 128) == gecko::Head {});  // Sam's defaults are Geckospeach's own voice, untouched
    for (const char* vowel : {"AA", "EH"}) {
        const double shut = firstResonance(vowel, 0, 128), own = firstResonance(vowel, 128, 128);
        const double open = firstResonance(vowel, 255, 128);
        const double big = firstResonance(vowel, 128, 0), small = firstResonance(vowel, 128, 255);
        std::printf("  %s first resonance: %.0f Hz; Mouth 0/255 %.0f/%.0f; Throat 0/255 %.0f/%.0f\n", vowel, own, shut,
                    open, big, small);
        assert(shut < own * 0.9 && open > own * 1.04);
        assert(big < own * 0.85 && small > own * 1.2);
    }
    pass("testMouthAndThroatMoveTheResonances");
}

void testLevelIsEvenAndNeverClips()
{
    // Sung over the keyboard at full velocity, and spoken at the ends of Mouth, Throat and Pitch and by every preset.
    double low = 1e9, high = 0.0;
    const auto check = [&](const std::vector<float>& out, const char* what, const int value, const double floor) {
        double top = 0.0;
        for (const float v : out)
            top = std::max(top, static_cast<double>(std::fabs(v)));
        const double r = rms(out, 0, out.size());
        if (top >= 0.99 || r <= floor)
            std::printf("  %s %d: peak %.3f, rms %.4f\n", what, value, top, r);
        assert(top < 0.99 && r > floor);
        low = std::min(low, r);
        high = std::max(high, r);
    };
    const auto speak = [&](const VoicePreset& v) {
        Rig rig("Hello there, how are you today my friend?");
        rig.set(ParamId::mode, 1.0f);
        rig.set(ParamId::loop, 0.0f);
        rig.set(ParamId::speed, static_cast<float>(v.speed));
        rig.set(ParamId::pitch, static_cast<float>(v.pitch));
        rig.set(ParamId::throat, static_cast<float>(v.throat));
        rig.set(ParamId::mouth, static_cast<float>(v.mouth));
        rig.engine.waitForGecko();
        check(rig.transport(120.0, 4 * 48000), v.name, v.throat, 0.02);
    };
    for (const VoicePreset& v : kGeckoPresets)
        speak(v);
    for (const int throat : {0, 255})
        for (const int mouth : {0, 255})
            for (const int pitch : {16, 64, 255})
                speak({"corner", 72, pitch, throat, mouth});
    std::printf("  spoken: %.1f dB between the loudest and the quietest\n", 20.0 * std::log10(high / low));
    for (int note = 36; note <= 84; note += 6)
        for (const int throat : {0, 128, 240}) {
            Rig rig("Hello how are you");
            rig.set(ParamId::throat, static_cast<float>(throat));
            check(rig.keys(note, 0, 24000), "note", note, 0.005);  // a big head is thin far above its first resonance
        }
    pass("testLevelIsEvenAndNeverClips");
}

void testSampleRates()
{
    for (const double sr : {44100.0, 96000.0}) {
        Rig rig("Hello there.", sr);
        rig.set(ParamId::mode, 1.0f);
        rig.set(ParamId::throat, 0.0f);  // the longest tube
        const std::vector<float> out = rig.transport(120.0, static_cast<std::size_t>(sr));
        assert(allFinite(out));
        assert(rms(out, 0, out.size()) > 0.01);
    }
    pass("testSampleRates");
}

void testATextChangeIsPickedUp()
{
    Rig rig("Hello.");
    rig.set(ParamId::mode, 1.0f);
    rig.engine.setText("one two three four");
    rig.engine.waitForGecko();
    // The fourth word exists only in the new text.
    const std::vector<float> out = rig.transport(60.0, 4 * 48000);
    assert(rms(out, 3 * 48000, 3 * 48000 + 24000) > 0.01);
    pass("testATextChangeIsPickedUp");
}

void testSpeakWaitsForTheScore()
{
    // A say() right after a text change: the first word must not be lost while the score is made.
    Rig rig("Hello.");
    rig.engine.say("Wonderful day.");
    // Blocks at the pace of a host (5.3 ms of audio each), so the worker makes the score while they play.
    std::vector<float> out(2 * 48000), right(2 * 48000);
    for (std::size_t done = 0; done < out.size(); done += 256) {
        rig.engine.process(Transport {}, nullptr, 0, 256, out.data() + done, right.data() + done);
        std::this_thread::sleep_for(std::chrono::microseconds(2000));
    }
    // Both words must be heard: about 0.7 s of sound.
    std::size_t loud = 0;
    for (std::size_t k = 0; k + 480 <= out.size(); k += 480)
        loud += rms(out, k, k + 480) > 0.01 ? 1 : 0;
    if (loud <= 50)
        std::printf("  %zu loud frames of 10 ms\n", loud);
    assert(loud > 50);  // both words; without the wait only "day" is heard (about 26)
    pass("testSpeakWaitsForTheScore");
}

void testAudioPathDoesNotAllocate()
{
    Rig rig("Hello world, this is a longer sentence for the test.");
    std::vector<float> out(512), right(512);
    Transport t;
    t.valid = t.playing = true;
    t.bpm = 140.0;
    MidiEvent on;
    on.size = 3;
    on.data[0] = 0x90;
    on.data[1] = 60;
    on.data[2] = 100;
    rig.engine.process(Transport {}, &on, 1, 512, out.data(), right.data());
    gAllocations = 0;
    tCountAllocations = true;
    for (int block = 0; block < 400; ++block) {
        rig.set(ParamId::mode, block % 200 < 100 ? 0.0f : 1.0f);
        if (block == 150)
            rig.set(ParamId::speed, 90.0f);  // a new score arrives while words play
        rig.set(ParamId::throat, static_cast<float>(block * 37 % 256));  // another tube for nearly every word
        rig.set(ParamId::mouth, static_cast<float>(block * 53 % 256));
        t.barBeat = std::fmod(block * 0.04, 4.0);
        MidiEvent event = on;
        event.data[1] = static_cast<std::uint8_t>(40 + block % 30);
        rig.engine.process(t, block % 7 == 0 ? &event : nullptr, block % 7 == 0 ? 1 : 0, 512, out.data(), right.data());
    }
    tCountAllocations = false;
    if (gAllocations.load() != 0)
        std::printf("%ld allocations in process()\n", gAllocations.load());
    assert(gAllocations.load() == 0);
    pass("testAudioPathDoesNotAllocate");
}

void testFasterThanRealTime()
{
    // Making the score of the default text, then four voices at once in real time. Generous: a loaded machine is slow.
    const auto t0 = std::chrono::steady_clock::now();
    const auto score = buildGeckoScore({kDefaultText, false, 72, 64, kSampleRate});
    const double build = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    gecko::Synth synth;
    synth.prepare(kSampleRate, score->spoken.score.slices);
    synth.start(score->spoken.score, score->spoken.score.pulses(), 0);
    const auto t1 = std::chrono::steady_clock::now();
    double sink = 0.0;
    std::size_t n = 0;
    while (synth.time() < score->spoken.score.end()) {
        sink += synth.nextSample();
        ++n;
    }
    const double synthSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
    const double audioSeconds = static_cast<double>(n) / kSampleRate;
    std::printf("  score %.0f ms for %.2f s of speech; one voice at %.1f%% of real time\n", build * 1000.0, audioSeconds,
                100.0 * synthSeconds / audioSeconds);
    assert(std::isfinite(sink));
    assert(build < 2.0);
    assert(synthSeconds * 4.0 < audioSeconds);
    pass("testFasterThanRealTime");
}

}  // namespace

int main()
{
    testWordsMatchTheOriginal();
    testSoundMatchesTheOriginal();
    testTheSameTextAlwaysSoundsTheSame();
    testEveryTokenKnowsItsTime();
    testPhoneticTokensAreRead();
    testSamIsStillTheDefault();
    testGeckoSpeaksEachWordOnItsStep();
    testGeckoSingsAtTheKey();
    testTransposeAndBendMoveTheSungPitch();
    testMonotoneSpeaksAtThePitchSetting();
    testSpeedAndPitchChangeTheScore();
    testEveryControlHasAnEffect();
    testGeckoIsBlockSizeIndependent();
    testGeckoLoudnessIsNearSam();
    testMouthAndThroatMoveTheResonances();
    testLevelIsEvenAndNeverClips();
    testSampleRates();
    testATextChangeIsPickedUp();
    testSpeakWaitsForTheScore();
    testAudioPathDoesNotAllocate();
    testFasterThanRealTime();
    std::printf("All Gecko tests passed.\n");
    return 0;
}
