#include "skream_core.hpp"
#include "skream_presets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

static int gPassed = 0;
static int gFailed = 0;

static void check(const char* name, bool condition)
{
    if (condition) { ++gPassed; }
    else { std::printf("FAIL: %s\n", name); ++gFailed; }
}

static bool nearlyEqual(float a, float b, float eps = 1e-4f)
{
    return std::abs(a - b) <= eps;
}

// ── clampParameters ─────────────────────────────────────────────────────────

static void testClamp()
{
    using namespace downspout::skream;

    Parameters nan;
    nan.cutoff = std::numeric_limits<float>::quiet_NaN();
    nan.scream = -9999.0f;
    nan.resonance = 999.0f;
    const Parameters c = clampParameters(nan);

    check("clamp: NaN cutoff  → default",  nearlyEqual(c.cutoff,    85.0f));
    check("clamp: out-of-range scream",     nearlyEqual(c.scream,     0.0f));
    check("clamp: out-of-range resonance",  nearlyEqual(c.resonance, 100.0f));
    check("clamp: inputGain stays clamped", c.inputGain >= -24.0f && c.inputGain <= 24.0f);
    check("clamp: outputGain stays clamped", c.outputGain >= -24.0f && c.outputGain <= 0.0f);
    check("clamp: ccChannel min", nearlyEqual(c.ccChannel, 1.0f));
    check("clamp: track default", nearlyEqual(c.track, 0.0f));
}

// ── Silence passthrough ──────────────────────────────────────────────────────

static void testSilence()
{
    using namespace downspout::skream;

    constexpr uint32_t kFrames = 128;
    std::array<float, kFrames> inL{}, inR{}, outL{}, outR{};

    AudioBlock audio;
    audio.inputs[0]  = inL.data();
    audio.inputs[1]  = inR.data();
    audio.outputs[0] = outL.data();
    audio.outputs[1] = outR.data();

    Parameters p;
    EngineState state;

    processBlock(state, p, kFrames, 44100.0, audio, p.cutoff, p.scream);

    for (uint32_t n = 0; n < kFrames; ++n) {
        char name[64];
        std::snprintf(name, sizeof(name), "silence L[%u] finite", n);
        check(name, std::isfinite(outL[n]));
        std::snprintf(name, sizeof(name), "silence R[%u] finite", n);
        check(name, std::isfinite(outR[n]));
        std::snprintf(name, sizeof(name), "silence L[%u] ~0", n);
        check(name, nearlyEqual(outL[n], 0.0f, 1e-5f));
        std::snprintf(name, sizeof(name), "silence R[%u] ~0", n);
        check(name, nearlyEqual(outR[n], 0.0f, 1e-5f));
    }
}

// ── Serialization round-trip ─────────────────────────────────────────────────

static void testSerialize()
{
    using namespace downspout::skream;

    Parameters p;
    p.inputGain  =  6.5f;
    p.cutoff     = 72.3f;
    p.scream     = 55.0f;
    p.resonance  = 80.0f;
    p.mix        = 90.0f;
    p.outputGain = -9.0f;
    p.track      = 55.0f;
    p.ccCutoff   = 74.0f;
    p.ccScream   = 20.0f;
    p.ccChannel  =  3.0f;
    p.morph      = -42.5f;
    p.growl      = 33.0f;
    p.voice      = {12.0f, 34.0f, 3, 4, false, 56.0f, 78.0f, -9.0f, 21.0f};

    const std::string text = serializeParameters(p);
    const auto result = deserializeParameters(text);

    check("serialize: result present", result.has_value());
    if (!result) return;

    check("serialize: inputGain",  nearlyEqual(result->inputGain,  p.inputGain));
    check("serialize: cutoff",     nearlyEqual(result->cutoff,     p.cutoff));
    check("serialize: scream",     nearlyEqual(result->scream,     p.scream));
    check("serialize: resonance",  nearlyEqual(result->resonance,  p.resonance));
    check("serialize: mix",        nearlyEqual(result->mix,        p.mix));
    check("serialize: outputGain", nearlyEqual(result->outputGain, p.outputGain));
    check("serialize: track",      nearlyEqual(result->track,      p.track));
    check("serialize: ccCutoff",   nearlyEqual(result->ccCutoff,   p.ccCutoff));
    check("serialize: ccScream",   nearlyEqual(result->ccScream,   p.ccScream));
    check("serialize: ccChannel",  nearlyEqual(result->ccChannel,  p.ccChannel));
    check("serialize: morph",      nearlyEqual(result->morph,      p.morph));

    check("serialize: growl", nearlyEqual(result->growl, p.growl));
    check("serialize: voice", nearlyEqual(result->voice.from, 12.0f) && nearlyEqual(result->voice.to, 34.0f) &&
          result->voice.rate == 3 && result->voice.shape == 4 && !result->voice.perNote &&
          nearlyEqual(result->voice.throat, 56.0f) && nearlyEqual(result->voice.smash, 78.0f) &&
          nearlyEqual(result->voice.size, -9.0f) && nearlyEqual(result->voice.sub, 21.0f));

    // A project saved before Morph existed has no "morph" key: it must load as off.
    const auto legacy = deserializeParameters("version=1\ncutoff=60\nscream=30\n");
    check("serialize: legacy text loads", legacy.has_value());
    if (legacy) check("serialize: legacy morph is off", nearlyEqual(legacy->morph, 0.0f) && legacy->growl == 0.0f);
}

// ── Morph (LP -> HP shape follows the cutoff) ────────────────────────────────

// RMS of a sine run through the engine after a settling period.
static float sineRms(const downspout::skream::Parameters& params, float hz)
{
    using namespace downspout::skream;
    constexpr double kSr = 48000.0;
    constexpr uint32_t kFrames = 8192;
    std::vector<float> in(kFrames), out(kFrames);
    for (uint32_t n = 0; n < kFrames; ++n)
        in[n] = 0.1f * std::sin(2.0f * 3.14159265f * hz * static_cast<float>(n) / static_cast<float>(kSr));

    AudioBlock audio;
    audio.inputs  = { in.data(), in.data() };
    audio.outputs = { out.data(), out.data() };

    Parameters p = params;
    p.resonance  = 0.0f;   // keep the loop out of the way: this tests the forward filter
    p.outputGain = 0.0f;
    p.mix        = 100.0f;
    p.track      = 0.0f;
    p.growl      = 0.0f;
    EngineState state;
    processBlock(state, clampParameters(p), kFrames, kSr, audio, p.cutoff, p.scream);

    double sum = 0.0;
    for (uint32_t n = kFrames / 2; n < kFrames; ++n)
        sum += static_cast<double>(out[n]) * out[n];
    return static_cast<float>(std::sqrt(sum / (kFrames / 2)));
}

static void testMorph()
{
    using namespace downspout::skream;
    constexpr float kLow = 100.0f, kHigh = 8000.0f;

    // Cutoff 70 % is about 2.5 kHz: well between the two test tones.
    Parameters plain;
    plain.cutoff = 70.0f;
    const float plainRatio = sineRms(plain, kHigh) / sineRms(plain, kLow);
    check("morph: off is a low-pass (highs well below lows)", plainRatio < 0.2f);

    Parameters up = plain;
    up.morph = 100.0f;   // t = cutoff position = 0.7: mostly high-pass
    const float upRatio = sineRms(up, kHigh) / sineRms(up, kLow);
    check("morph: + at a high cutoff turns the filter towards high-pass", upRatio > 1.0f);

    // Positive morph at a very low cutoff stays low-pass: the shape follows the cutoff.
    Parameters upLow = up;
    upLow.cutoff = 5.0f;   // t = 0.05
    const float upLowRatio = sineRms(upLow, kHigh) / std::max(sineRms(upLow, kLow), 1.0e-9f);
    check("morph: + at a low cutoff is still essentially low-pass", upLowRatio < 0.2f || sineRms(upLow, kHigh) < 0.01f);

    // Negative morph is the mirror image: high-pass at a low cutoff. A high-pass passes
    // both 100 Hz and 8 kHz, so use a tone well below the (about 80 Hz) cutoff: it must
    // be removed, while the low-pass it replaces would have kept it.
    constexpr float kSub = 40.0f;
    Parameters down = plain;
    down.cutoff = 20.0f;   // about 80 Hz
    down.morph  = -100.0f; // t = 1 - 0.2 = 0.8
    Parameters downOff = down;
    downOff.morph = 0.0f;
    const float subOff  = sineRms(downOff, kSub);
    const float subDown = sineRms(down, kSub);
    check("morph: off keeps a tone below the cutoff", subOff > 0.05f);
    check("morph: - at a low cutoff removes a tone below it (high-pass)", subDown < 0.2f * subOff);
    check("morph: - at a low cutoff passes highs the low-pass blocked",
          sineRms(down, kHigh) > 10.0f * std::max(sineRms(downOff, kHigh), 1.0e-6f));

    // Continuity: a whisper of morph must not jump.
    Parameters tiny = plain;
    tiny.morph = 1.0f;
    const float a = sineRms(plain, 1000.0f);
    const float b = sineRms(tiny, 1000.0f);
    check("morph: continuous around zero", std::fabs(a - b) < 0.05f * std::max(a, 1.0e-6f) + 1.0e-4f);

    // Clamping.
    Parameters wild;
    wild.morph = 5000.0f;
    check("morph: clamps high", nearlyEqual(clampParameters(wild).morph, 100.0f));
    wild.morph = -5000.0f;
    check("morph: clamps low", nearlyEqual(clampParameters(wild).morph, -100.0f));
    wild.morph = std::numeric_limits<float>::quiet_NaN();
    check("morph: NaN falls back to off", nearlyEqual(clampParameters(wild).morph, 0.0f));

    // Extreme settings stay finite.
    Parameters extreme;
    extreme.morph = 100.0f;
    extreme.cutoff = 100.0f;
    extreme.resonance = 100.0f;
    check("morph: finite at extremes", std::isfinite(sineRms(extreme, 440.0f)));
}

// ── Preset count and validity ────────────────────────────────────────────────

static void testPresets()
{
    using namespace downspout::skream;

    check("presets: count == 16", kPresetCount == 16);

    for (int i = 0; i < kPresetCount; ++i) {
        const Parameters& p = kPresets[i].params;
        const Parameters  c = clampParameters(p);
        char name[64];
        std::snprintf(name, sizeof(name), "preset %d '%s' valid after clamp", i, kPresets[i].name);
        check(name,
              nearlyEqual(c.inputGain,  p.inputGain)  &&
              nearlyEqual(c.cutoff,     p.cutoff)      &&
              nearlyEqual(c.scream,     p.scream)      &&
              nearlyEqual(c.resonance,  p.resonance)   &&
              nearlyEqual(c.mix,        p.mix)         &&
              nearlyEqual(c.outputGain, p.outputGain)  &&
              nearlyEqual(c.track,      p.track)       &&
              nearlyEqual(c.growl,      p.growl)       &&
              serializeParameters(c) == serializeParameters(p));
    }
}

// ── Output bounded with tone input ──────────────────────────────────────────

static void testBounded()
{
    using namespace downspout::skream;

    constexpr uint32_t kFrames = 256;
    std::array<float, kFrames> inL, inR, outL{}, outR{};

    // Sine wave at 440Hz, 44100Hz sample rate, 0dBFS
    for (uint32_t i = 0; i < kFrames; ++i) {
        inL[i] = inR[i] = std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 44100.0f);
    }

    AudioBlock audio;
    audio.inputs[0]  = inL.data();
    audio.inputs[1]  = inR.data();
    audio.outputs[0] = outL.data();
    audio.outputs[1] = outR.data();

    // Test with max resonance and full track coupling (most aggressive settings)
    Parameters p;
    p.resonance = 100.0f;
    p.cutoff    = 50.0f;
    p.scream    = 50.0f;
    p.track     = 100.0f;
    EngineState state;

    // Process several blocks to let state settle
    for (int b = 0; b < 4; ++b)
        processBlock(state, p, kFrames, 44100.0, audio, p.cutoff, p.scream);

    for (uint32_t n = 0; n < kFrames; ++n) {
        char name[64];
        std::snprintf(name, sizeof(name), "bounded L[%u] finite", n);
        check(name, std::isfinite(outL[n]));
        std::snprintf(name, sizeof(name), "bounded R[%u] finite", n);
        check(name, std::isfinite(outR[n]));
    }
}

// ── Growl ────────────────────────────────────────────────────────────────────

namespace {

using namespace downspout::skream;

// A band-limited saw, the usual growl source.
std::vector<float> saw(const double hz, const int frames, const double sr = 48000.0, const float level = 0.25f)
{
    std::vector<float> x(static_cast<std::size_t>(frames));
    const int harmonics = std::min(150, static_cast<int>(sr / 2.0 / hz) - 1);
    for (int i = 0; i < frames; ++i) {
        double s = 0.0;
        for (int h = 1; h <= harmonics; ++h) s += std::sin(2.0 * 3.14159265358979 * hz * h * i / sr) / h;
        x[static_cast<std::size_t>(i)] = level * 0.6f * static_cast<float>(s);
    }
    return x;
}

std::vector<float> render(const Parameters& raw, const std::vector<float>& in, const uint32_t block = 256,
                          const double sr = 48000.0, const bool playing = true, const double bpm = 120.0)
{
    const Parameters p = clampParameters(raw);
    EngineState state;
    std::vector<float> l(in.size()), r(in.size());
    for (std::size_t i = 0; i < in.size(); i += block) {
        const auto n = static_cast<uint32_t>(std::min<std::size_t>(block, in.size() - i));
        AudioBlock audio;
        audio.inputs = {&in[i], &in[i]};
        audio.outputs = {&l[i], &r[i]};
        processBlock(state, p, n, sr, audio, p.cutoff, p.scream, {playing, static_cast<double>(i) / sr * bpm / 60.0, bpm});
    }
    return l;
}

// Energy in a band: the harmonics of hz that fall inside it, by Goertzel-style projection.
double bandEnergy(const std::vector<float>& x, const double hz, const double lo, const double hi, const std::size_t from,
                  const std::size_t count, const double sr = 48000.0)
{
    double total = 0.0;
    for (double f = hz; f < hi; f += hz) {
        if (f < lo) continue;
        double re = 0.0, im = 0.0;
        for (std::size_t i = 0; i < count; ++i) {
            const double w = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * static_cast<double>(i) / static_cast<double>(count));
            const double a = 2.0 * 3.14159265358979 * f * static_cast<double>(i) / sr;
            re += w * x[from + i] * std::cos(a);
            im += w * x[from + i] * std::sin(a);
        }
        total += re * re + im * im;
    }
    return total;
}

Parameters held(const float vowel)
{
    Parameters p;
    p.voice.from = p.voice.to = vowel;
    p.voice.throat = 0.0f;
    return p;
}

double rms(const std::vector<float>& x, const std::size_t from, const std::size_t count)
{
    double s = 0.0;
    for (std::size_t i = from; i < from + count; ++i) s += static_cast<double>(x[i]) * x[i];
    return std::sqrt(s / static_cast<double>(count));
}

}  // namespace

static void testGrowlOffIgnoresVoice()
{
    const auto in = saw(55.0, 24000);
    Parameters a;
    a.growl = 0.0f;
    Parameters b = a;
    b.voice = {90.0f, 10.0f, 1, 4, false, 100.0f, 0.0f, 12.0f, 0.0f};
    check("growl: off leaves the plain scream filter", render(a, in) == render(b, in));
    b.growl = 1.0f;
    check("growl: 1% is already different", render(a, in) != render(b, in));
}

static void testVowelsLandOnTheirFormants()
{
    const auto in = saw(50.0, 48000);
    const auto ratio = [&](const float vowel, double lo1, double hi1, double lo2, double hi2) {
        const auto y = render(held(vowel), in);
        return 10.0 * std::log10(bandEnergy(y, 50.0, lo1, hi1, 24000, 19200) / bandEnergy(y, 50.0, lo2, hi2, 24000, 19200));
    };
    // EE: the second formant (1750 Hz) towers over the 700-1200 Hz valley; AH is the other way round.
    check("vowel: EE peaks at 1.75 kHz over 0.7-1.2 kHz", ratio(100.0f, 1550, 1950, 700, 1200) > 6.0);
    check("vowel: AH holds 0.55-1.15 kHz over 1.4-2 kHz", ratio(50.0f, 550, 1150, 1400, 2000) > 6.0);
    check("vowel: OO holds 0.3-0.65 kHz over 1.4-2 kHz", ratio(0.0f, 300, 650, 1400, 2000) > 9.0);

    const auto lowEnd = growlFormants(1.0f, -12.0f), normal = growlFormants(1.0f, 0.0f);
    check("size: -12 halves every formant", nearlyEqual(lowEnd[0] * 2.0f, normal[0], 0.1f) && nearlyEqual(lowEnd[4] * 2.0f, normal[4], 0.1f));
}

static void testMouthMovesTheTone()
{
    // The reason the stage exists: on a steady note the tone must swing, where the scream filter alone stands still.
    const auto in = saw(50.0, 96000);
    const auto swing = [&](const Parameters& p) {
        const auto y = render(p, in);
        double lo = 1e9, hi = -1e9;
        for (std::size_t at = 48000; at + 2400 < 72000; at += 1200) {
            const double r = 10.0 * std::log10(bandEnergy(y, 50.0, 1400, 3500, at, 1920) / bandEnergy(y, 50.0, 300, 1200, at, 1920));
            lo = std::min(lo, r);
            hi = std::max(hi, r);
        }
        return hi - lo;
    };
    Parameters plain;
    plain.growl = 0.0f;
    check("movement: scream filter alone is static", swing(plain) < 0.5);
    check("movement: default growl swings > 10 dB", swing(Parameters {}) > 10.0);
}

static void testMovementClock()
{
    const std::vector<float> in = saw(55.0, 96000);
    std::array<float, 64> l {}, r {};
    const auto positionAt = [&](const Parameters& p, const double quarters, const bool note = false) {
        EngineState state;
        // Run up to the position so the smoothing has settled, at 120 bpm.
        const int blocks = 40;
        for (int b = 0; b <= blocks; ++b) {
            AudioBlock audio;
            audio.inputs = {&in[static_cast<std::size_t>(b) * 64], &in[static_cast<std::size_t>(b) * 64]};
            audio.outputs = {l.data(), r.data()};
            if (note && b == blocks) state.growl.noteOn = true;
            processBlock(state, p, 64, 48000.0, audio, p.cutoff, p.scream,
                         {true, quarters - (blocks - b + 1) * 64.0 / 24000.0, 120.0});
        }
        return state.growl.position;
    };
    Parameters p;
    p.voice.perNote = false;
    p.voice.rate = 3;   // a quarter note
    p.voice.shape = 1;  // opens from 0 to 1
    check("clock: quarter of the way", std::fabs(positionAt(p, 8.25) - 0.25f) < 0.03f);
    check("clock: three quarters of the way", std::fabs(positionAt(p, 8.75) - 0.75f) < 0.03f);
    p.voice.rate = 1;   // a half note: the same place is half as far on
    check("clock: half-note rate", std::fabs(positionAt(p, 8.75) - 0.375f) < 0.03f);
    for (int rate = 0; rate < kGrowlRateCount; ++rate)
        check("clock: rates get faster down the list", rate == 0 || kGrowlRateQuarters[static_cast<std::size_t>(rate)] < kGrowlRateQuarters[static_cast<std::size_t>(rate - 1)]);

    // Per note: a new note after a gap restarts the movement, and so does a MIDI note.
    Parameters n;
    n.voice.rate = 0;
    n.voice.shape = 1;
    std::vector<float> gap = in;
    for (std::size_t i = 36000; i < 48000; ++i) gap[i] = 0.0f;
    EngineState state;
    float before = 0.0f, after = 1.0f;
    for (std::size_t i = 0; i + 64 <= 50000; i += 64) {
        AudioBlock audio;
        audio.inputs = {&gap[i], &gap[i]};
        audio.outputs = {l.data(), r.data()};
        processBlock(state, n, 64, 48000.0, audio, n.cutoff, n.scream, {true, 0.0, 120.0});
        if (i < 48000) before = state.growl.position;
        after = state.growl.position;
    }
    check("per note: movement had advanced", before > 0.4f);
    check("per note: a new note restarts it", after < 0.1f);
    const double phase = state.growl.phase;
    state.growl.noteOn = true;
    AudioBlock audio;
    audio.inputs = {&gap[50000], &gap[50000]};
    audio.outputs = {l.data(), r.data()};
    processBlock(state, n, 16, 48000.0, audio, n.cutoff, n.scream, {true, 0.0, 120.0});
    check("per note: a MIDI note restarts it", state.growl.phase < phase && state.growl.phase == 0.0);

    check("blocks: 64 and 256 frames render the same", render(p, in, 64) == render(p, in, 256));
}

static void testRattleIsAnOctaveDown()
{
    // Harmonics of 40 Hz under an 80 Hz note appear only when Throat passes 50 %.
    const auto in = saw(80.0, 96000);
    const auto between = [&](const float throat) {
        Parameters p = held(50.0f);
        p.voice.throat = throat;
        const auto y = render(p, in);
        double odd = 0.0;
        for (double f = 440.0; f < 1200.0; f += 80.0) odd += bandEnergy(y, f, f - 1.0, f + 1.0, 48000, 24000);
        return 10.0 * std::log10(odd / bandEnergy(y, 80.0, 400, 1200, 48000, 24000) + 1e-12);
    };
    check("throat: below half stays on the note", between(50.0f) < -25.0);
    check("throat: full rattles an octave down", between(100.0f) > -10.0);
}

static void testEveryVoiceControlIsHeard()
{
    const auto in = saw(50.0, 48000);
    const auto base = render(Parameters {}, in);
    const auto differs = [&](const char* name, auto&& change) {
        Parameters p;
        change(p);
        const auto y = render(p, in);
        std::vector<float> d(y.size());
        for (std::size_t i = 0; i < y.size(); ++i) d[i] = y[i] - base[i];
        const double share = rms(d, 12000, 30000) / rms(base, 12000, 30000);
        if (!(share > 0.1)) std::printf("  %s changes %.3f\n", name, share);
        check(name, share > 0.1);
    };
    differs("heard: growl", [](Parameters& p) { p.growl = 40.0f; });
    differs("heard: from", [](Parameters& p) { p.voice.from = 60.0f; });
    differs("heard: to", [](Parameters& p) { p.voice.to = 40.0f; });
    differs("heard: rate", [](Parameters& p) { p.voice.rate = 3; });
    for (int s = 1; s < kGrowlShapeCount; ++s) differs("heard: shape", [s](Parameters& p) { p.voice.shape = s; });
    differs("heard: throat", [](Parameters& p) { p.voice.throat = 100.0f; });
    differs("heard: smash", [](Parameters& p) { p.voice.smash = 0.0f; });
    differs("heard: size", [](Parameters& p) { p.voice.size = -6.0f; });
    differs("heard: sub", [](Parameters& p) { p.voice.sub = 0.0f; });
    differs("heard: scream still matters under the growl", [](Parameters& p) { p.scream = 80.0f; });
    differs("heard: cutoff still matters under the growl", [](Parameters& p) { p.cutoff = 45.0f; });
    differs("heard: resonance still matters under the growl", [](Parameters& p) { p.resonance = 20.0f; });
}

static void testGrowlLevelAndSilence()
{
    auto in = saw(50.0, 144000);
    for (std::size_t i = 72000; i < in.size(); ++i) in[i] = 0.0f;
    for (const float smash : {0.0f, 70.0f, 100.0f}) {
        Parameters p;
        p.voice.smash = smash;
        const auto y = render(p, in);
        check("silence: the growl dies with the note", rms(y, 120000, 24000) < 1.0e-5);
    }
    // Smash evens out playing level: 24 dB quieter in is far less than 24 dB quieter out.
    Parameters p;
    p.voice.smash = 100.0f;
    p.voice.sub = 0.0f;
    const double loud = rms(render(p, saw(50.0, 48000)), 24000, 19200);
    const double soft = rms(render(p, saw(50.0, 48000, 48000.0, 0.25f / 16.0f)), 24000, 19200);
    check("smash: lifts quiet playing", soft > loud * 0.35);
    // Switching the stage on does not jump the level wildly.
    Parameters off;
    off.growl = 0.0f;
    const double change = 20.0 * std::log10(rms(render(Parameters {}, saw(50.0, 48000)), 24000, 19200) /
                                            rms(render(off, saw(50.0, 48000)), 24000, 19200));
    check("level: growl within 8 dB of the filter alone", std::fabs(change) < 8.0);
}

static void testGrowlStaysBounded()
{
    for (const double sr : {44100.0, 48000.0, 96000.0, 192000.0}) {
        const auto in = saw(41.2, static_cast<int>(sr / 3.0), sr, 1.5f);
        for (const float size : {-12.0f, 0.0f, 12.0f}) {
            for (const float extreme : {0.0f, 100.0f}) {
                Parameters p;
                p.inputGain = 24.0f;
                p.outputGain = 0.0f;
                p.track = extreme;
                p.voice = {100.0f, 0.0f, 9, 4, false, extreme, 100.0f, size, 0.0f};
                const auto y = render(p, in, 100, sr);
                bool ok = true;
                for (const float v : y) ok = ok && std::isfinite(v) && std::fabs(v) < 1.5f;
                check("bounded: extremes at every sample rate", ok);
            }
        }
    }
    GrowlParameters wild;
    wild.from = std::numeric_limits<float>::quiet_NaN();
    wild.rate = 99;
    wild.shape = -3;
    wild.size = 100.0f;
    const auto c = clampGrowl(wild);
    check("clamp: growl", c.from == 0.0f && c.rate == kGrowlRateCount - 1 && c.shape == 0 && c.size == 12.0f);
}

static void testPresetsSound()
{
    const auto in = saw(50.0, 72000);
    std::vector<std::vector<float>> all;
    for (const PresetDef& preset : kPresets) {
        all.push_back(render(preset.params, in));
        const double level = 20.0 * std::log10(rms(all.back(), 24000, 48000));
        float peak = 0.0f;
        for (const float v : all.back()) peak = std::max(peak, std::fabs(v));
        if (!(level > -36.0 && peak < 1.0f)) std::printf("  %s: %.1f dB, peak %.2f\n", preset.name, level, static_cast<double>(peak));
        check("presets: audible and below full scale", level > -36.0 && peak < 1.0f);
    }
    for (std::size_t a = 0; a < all.size(); ++a)
        for (std::size_t b = a + 1; b < all.size(); ++b) check("presets: all different", all[a] != all[b]);
}

// ── Main ─────────────────────────────────────────────────────────────────────

int main()
{
    testClamp();
    testSilence();
    testSerialize();
    testMorph();
    testPresets();
    testBounded();
    testGrowlOffIgnoresVoice();
    testVowelsLandOnTheirFormants();
    testMouthMovesTheTone();
    testMovementClock();
    testRattleIsAnOctaveDown();
    testEveryVoiceControlIsHeard();
    testGrowlLevelAndSilence();
    testGrowlStaysBounded();
    testPresetsSound();

    std::printf("%d passed, %d failed\n", gPassed, gFailed);
    return gFailed > 0 ? 1 : 0;
}
