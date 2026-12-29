#include "downspout/test_assert.h"

#include "gaspipe_engine.hpp"
#include "gaspipe_midimix.hpp"
#include "gaspipe_patches.hpp"
#include "gaspipe_processor.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <set>
#include <vector>

using namespace downspout::gaspipe;

namespace {

constexpr double kPi = 3.14159265358979323846;

struct Audio { std::vector<float> l, r; };

double magnitude(const std::vector<float>& x, const std::size_t from, const std::size_t n, const double hz, const double rate)
{
    std::complex<double> sum = 0.0;
    double weight = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(n));
        sum += static_cast<double>(x[from + i]) * h * std::polar(1.0, -2.0 * kPi * hz * static_cast<double>(i) / rate);
        weight += h;
    }
    return 2.0 * std::abs(sum) / weight;
}

// The strongest frequency within `cents` of hz, to about a tenth of a cent.
double strongestNear(const std::vector<float>& x, const std::size_t from, const std::size_t n, const double hz, const double rate, const double cents)
{
    double low = -cents, high = cents, best = 0.0;
    for (int pass = 0; pass < 4; ++pass) {
        double top = -1.0;
        const double step = (high - low) / 40.0;
        for (int i = 0; i <= 40; ++i) {
            const double c = low + i * step, m = magnitude(x, from, n, hz * std::exp2(c / 1200.0), rate);
            if (m > top) { top = m; best = c; }
        }
        low = best - 1.5 * step;
        high = best + 1.5 * step;
    }
    return best;
}

double peak(const std::vector<float>& x, const std::size_t from = 0, std::size_t to = 0)
{
    double p = 0.0;
    for (std::size_t i = from; i < (to != 0 ? to : x.size()); ++i) p = std::max(p, static_cast<double>(std::fabs(x[i])));
    return p;
}

bool finite(const Audio& a)
{
    for (std::size_t i = 0; i < a.l.size(); ++i)
        if (!std::isfinite(a.l[i]) || !std::isfinite(a.r[i])) return false;
    return true;
}

float& at(Values& v, const int index) { return v[static_cast<std::size_t>(index)]; }

// One pipe, dry and steady, as a new instance sets it, but untransposed.
Values onePipe(const int pipe)
{
    Values v = defaultValues();
    for (int p = 0; p < kPipes; ++p) at(v, pipeIndex(p, kPipeOn)) = p == pipe ? 1.0f : 0.0f;
    at(v, pipeIndex(pipe, kTune)) = 0.0f;
    at(v, pipeIndex(pipe, kPipeLevel)) = 0.7f;
    at(v, lfoIndex(0, kLfoDepth)) = 0.0f;
    at(v, globalIndex(kDrift)) = 0.0f;
    at(v, globalIndex(kSpace)) = 0.0f;
    return v;
}

Audio play(const Values& v, const double rate, const int note, const double seconds, const std::uint32_t block = 512)
{
    const auto e = std::make_unique<Engine>();
    e->setTargets(v);
    e->prepare(rate);
    Audio a;
    const auto n = static_cast<std::size_t>(rate * seconds);
    a.l.resize(n);
    a.r.resize(n);
    e->noteOn(note, 110, 0);
    for (std::size_t i = 0; i < n; i += block)
        e->render(nullptr, nullptr, a.l.data() + i, a.r.data() + i, static_cast<std::uint32_t>(std::min<std::size_t>(block, n - i)));
    return a;
}

double noteHz(const int note) { return 440.0 * std::exp2((note - 69) / 12.0); }

// ── Table ──────────────────────────────────────────────────────────────────────────────────────────────────

void testParameterTable()
{
    std::set<std::string> symbols, names;
    for (int i = 0; i < kValueCount; ++i) {
        const ControlSpec& s = valueSpec(i);
        assert(s.minimum < s.maximum);
        assert(defaultValue(i) >= s.minimum && defaultValue(i) <= s.maximum);
        assert(symbols.insert(valueSymbol(i)).second);
        assert(names.insert(valueName(i)).second);
        for (const float n : {0.0f, 0.25f, 1.0f}) {
            const float v = fromNormalized(s, n);
            assert(v >= s.minimum - 1.0e-4f * s.maximum && v <= s.maximum * 1.0001f);
            if (s.curve != Curve::Integer) assert(std::fabs(toNormalized(s, v) - n) < 1.0e-4f);
        }
        assert(clampValue(s, NAN) == s.defaultValue);
        assert(clampValue(s, 1.0e9f) == s.maximum);
    }
    // Saved projects depend on these. Append only.
    assert(kValueCount == 186 && kLfoStart == 108 && kGlobalStart == 140 && kRequestStart == 186 && kPatchIndex == 198 && kParameterCount == 215);
    // Every knob on every page is a different parameter, and no page repeats a fader.
    std::set<int> seen;
    for (const Page page : {Page::Pipe, Page::Motion, Page::Space})
        for (int c = 0; c < kColumns; ++c)
            for (int r = 0; r < kRows; ++r) assert(seen.insert(knobParameter(page, c, r, 0)).second);
    for (int f = 0; f <= kColumns; ++f) assert(seen.insert(faderParameter(f)).second);
    assert(faderParameter(8) == globalIndex(kVolume));
}

// ── Sound ──────────────────────────────────────────────────────────────────────────────────────────────────

void testEveryMouthIsInTune()
{
    double worst = 0.0;
    for (const double rate : {44100.0, 48000.0, 96000.0})
        for (int m = 0; m < 4; ++m)
            for (int note = 36; note <= 84; note += 6) {
                const Audio a = play(onePipe(m), rate, note, 2.6);
                const auto n = static_cast<std::size_t>(rate);
                const double cents = strongestNear(a.l, a.l.size() - n, n, noteHz(note), rate, 60.0);
                if (std::fabs(cents) > std::fabs(worst)) worst = cents;
                if (std::fabs(cents) > 5.0) std::printf("%s note %d at %.0f: %+.1f cents\n", kMouthNames[static_cast<std::size_t>(m)], note, rate, cents);
                assert(std::fabs(cents) <= 5.0);
                assert(peak(a.l, a.l.size() / 2) > 0.02);
            }
    std::printf("  worst tuning error %+.1f cents\n", worst);
}

void testBoreFadesEvenHarmonics()
{
    const auto evenToOdd = [](const float bore) {
        Values v = onePipe(0);
        at(v, kBore) = bore;
        const Audio a = play(v, 48000.0, 48, 2.0);
        const double f = noteHz(48);
        const auto band = [&](const double hz) { return magnitude(a.l, 48000, 48000, hz * std::exp2(strongestNear(a.l, 48000, 48000, hz, 48000.0, 12.0) / 1200.0), 48000.0); };
        return band(2.0 * f) / band(f);
    };
    const double open = evenToOdd(0.0f), stopped = evenToOdd(1.0f);
    assert(open > 0.1);
    assert(stopped < 0.1 * open);
}

void testOverblowClimbsThePartials()
{
    // Flue and lip jump to the second partial past a third of the travel, and to the third past three quarters.
    for (const int m : {1, 3})
        for (const auto& [overblow, partial] : {std::pair {0.0f, 1}, std::pair {0.55f, 2}, std::pair {0.9f, 3}}) {
            Values v = onePipe(m);
            at(v, globalIndex(kOverblow)) = overblow;
            const Audio a = play(v, 48000.0, 48, 2.0);
            std::array<double, 4> size {};
            for (int h = 1; h <= 3; ++h) {
                const double hz = noteHz(48) * h;
                size[static_cast<std::size_t>(h)] = magnitude(a.l, 48000, 48000, hz * std::exp2(strongestNear(a.l, 48000, 48000, hz, 48000.0, 25.0) / 1200.0), 48000.0);
            }
            assert(std::max_element(size.begin(), size.end()) - size.begin() == partial);
        }
}

void testSplitMovesPartialsAndAddsNoEnergy()
{
    // The loop closes at the note whatever the split, and elsewhere only when unsplit.
    for (const double split : {0.0, 0.3, 0.7, 1.0})
        for (const double point : {0.05, 0.31, 0.5, 0.95}) {
            LoopControls c;
            c.split = split;
            c.splitPoint = point;
            c.highpassOct = -4.0;
            c.lowpassOct = 8.0;
            c.pressure = 0.0;
            const LoopTuning t = tuneLoop(110.0, c, 96000.0);
            assert(std::fabs(loopCycles(t, 110.0, 96000.0) - 1.0) < 0.02);
            const double second = loopCycles(t, 220.0, 96000.0);
            if (split == 0.0) assert(std::fabs(second - 2.0) < 0.02);
            if (split == 1.0 && point == 0.31) assert(std::fabs(second - 2.0) > 0.1);
        }
    // Struck, with the longest ring: it must fall, never grow.
    for (const float split : {0.0f, 0.5f, 1.0f}) {
        Values v = onePipe(0);
        at(v, kSplit) = split;
        at(v, kLoopDecay) = 30.0f;   // a struck pipe rings for Loop Decay
        const auto e = std::make_unique<Engine>();
        e->setTargets(v);
        e->prepare(48000.0);
        e->strike();
        std::vector<float> l(48000 * 4), r(l.size());
        e->render(nullptr, nullptr, l.data(), r.data(), static_cast<std::uint32_t>(l.size()));
        const double first = peak(l, 4800, 48000), last = peak(l, 48000 * 3);
        if (!(last < first && last > 0.0)) std::printf("split %.1f: %.4f then %.4f\n", split, first, last);
        assert(first > 0.02);          // the blow is heard, though it needs one trip round the pipe first
        assert(last < first && last > 0.0);
    }
}

void testCoupledPipesLock()
{
    const auto difference = [](const float couple) {
        Values v = onePipe(0);
        for (int k = 0; k < kPipeParamCount; ++k) at(v, pipeIndex(1, k)) = at(v, pipeIndex(0, k));
        at(v, pipeIndex(0, kFine)) = -10.0f;
        at(v, pipeIndex(1, kFine)) = 10.0f;
        at(v, globalIndex(kCouple)) = couple;
        const auto e = std::make_unique<Engine>();
        e->setTargets(v);
        e->prepare(48000.0);
        e->noteOn(60, 110, 0);
        std::vector<float> l(48000 * 3), r(l.size());
        e->render(nullptr, nullptr, l.data(), r.data(), static_cast<std::uint32_t>(l.size()));
        // Readings are against each pipe's own tuning, 20 cents apart: locked pipes read 20 apart.
        return e->pipeCents(0) + -10.0f - (e->pipeCents(1) + 10.0f);
    };
    assert(difference(0.0f) < -18.0f);
    assert(std::fabs(difference(0.7f)) < 2.0f);
}

void testEveryControlIsHeard()
{
    // Each control, moved from a setting where it has something to act on, changes the output.
    Values base = defaultValues();
    for (int p = 0; p < kPipes; ++p) at(base, pipeIndex(p, kPipeOn)) = 1.0f;
    at(base, pipeIndex(0, kSplit)) = 0.4f;
    at(base, globalIndex(kCouple)) = 0.3f;
    at(base, globalIndex(kExtMix)) = 0.3f;
    at(base, globalIndex(kChop)) = 0.4f;
    at(base, globalIndex(kSpace)) = 0.5f;
    at(base, globalIndex(kGlide)) = 0.05f;
    at(base, globalIndex(kReverbDecay)) = 1.0f;
    for (int l = 0; l < kLfos; ++l) {
        at(base, lfoIndex(l, kLfoDepth)) = 0.3f;
        at(base, lfoIndex(l, kLfoDest)) = static_cast<float>(kGain + 1);
        at(base, lfoIndex(l, kLfoTarget)) = static_cast<float>(l + 1);
        at(base, lfoIndex(l, kLfoRate)) = 5.0f;
    }
    const auto render = [](const Values& v) {
        const auto e = std::make_unique<Engine>();
        e->setTargets(v);
        e->prepare(48000.0);
        const std::size_t n = 48000;
        std::vector<float> in(n), l(n), r(n);
        for (std::size_t i = 0; i < n; ++i) in[i] = 0.4f * static_cast<float>(std::sin(static_cast<double>(i) * 0.05)) * (i % 9600 < 4800 ? 1.0f : 0.2f);
        const auto run = [&](const std::size_t from, const std::size_t to) {
            e->render(in.data() + from, in.data() + from, l.data() + from, r.data() + from, static_cast<std::uint32_t>(to - from));
        };
        e->noteOn(48, 60, 0); run(0, 12000);
        e->noteOn(55, 120, 0); run(12000, 26000);
        e->noteOff(48, 0); e->noteOff(55, 0); run(26000, 36000);
        e->strike(); run(36000, n);
        l.insert(l.end(), r.begin(), r.end());
        return l;
    };
    const std::vector<float> reference = render(base);
    const auto distance = [&](const std::vector<float>& x) {
        double d = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i) d = std::max(d, static_cast<double>(std::fabs(x[i] - reference[i])));
        return d;
    };
    assert(distance(render(base)) == 0.0);
    // These act elsewhere: morphing, Vary, the panel and the controller, or need the mode or pipe they belong to.
    const std::set<int> elsewhere {kMorphTime, kVaryAmount, kPage, kEditMask, kControllerCh, kPickup, kLeds, kBendRange, kLegato, kDrone};
    for (int i = 0; i < kValueCount; ++i) {
        if (i >= kGlobalStart && elsewhere.count(i - kGlobalStart) != 0) continue;
        if (i < kLfoStart && i / kPipeParamCount != 0) continue;   // the pipes share one code path; pipe 1 stands for all
        Values v = base;
        const ControlSpec& s = valueSpec(i);
        const float n = toNormalized(s, at(v, i));
        at(v, i) = s.curve == Curve::Integer ? (at(v, i) == s.maximum ? s.minimum : at(v, i) + 1.0f) : fromNormalized(s, n > 0.5f ? n - 0.4f : n + 0.4f);
        if (i == pipeIndex(0, kEmbouchure)) at(v, pipeIndex(0, kMouth)) = at(base, pipeIndex(0, kMouth));
        const double d = distance(render(v));
        if (d < 1.0e-4) std::printf("%s changes nothing\n", valueName(i).c_str());
        assert(d >= 1.0e-4);
    }
}

void testRandomPatchesStayBounded()
{
    std::uint32_t seed = 1;
    const auto random = [&] { seed = seed * 1664525u + 1013904223u; return static_cast<float>(seed >> 8) / 16777216.0f; };
    for (int trial = 0; trial < 160; ++trial) {
        const double rate = std::array<double, 4> {44100.0, 48000.0, 96000.0, 192000.0}[static_cast<std::size_t>(trial & 3)];
        Values a {}, b {};
        for (int i = 0; i < kValueCount; ++i) { at(a, i) = fromNormalized(valueSpec(i), random()); at(b, i) = fromNormalized(valueSpec(i), random()); }
        const auto e = std::make_unique<Engine>();
        e->setTargets(a);
        e->prepare(rate);
        Audio out {std::vector<float>(9600), std::vector<float>(9600)};
        std::vector<float> in(9600);
        for (float& x : in) x = random() * 2.0f - 1.0f;
        for (int n = 0; n < 6; ++n) e->noteOn(static_cast<int>(random() * 127.0f), 100, n);
        e->strike();
        e->render(in.data(), in.data(), out.l.data(), out.r.data(), 4800);
        e->setTargets(b, 0.05f);
        e->render(in.data(), nullptr, out.l.data() + 4800, out.r.data() + 4800, 4800);
        assert(finite(out));
        assert(peak(out.l) <= 1.0 && peak(out.r) <= 1.0);
    }
}

void testVoicesFallAsleepAndBlocksAgree()
{
    const auto e = std::make_unique<Engine>();
    e->setTargets(defaultValues());
    e->prepare(48000.0);
    std::vector<float> l(48000 * 4), r(l.size());
    e->noteOn(60, 100, 0);
    e->render(nullptr, nullptr, l.data(), r.data(), 24000);
    assert(e->activeVoices() == 1);
    e->noteOff(60, 0);
    e->render(nullptr, nullptr, l.data(), r.data(), static_cast<std::uint32_t>(l.size()));
    assert(e->activeVoices() == 0);

    // The host's block size must not change a single sample.
    const Audio a = play(defaultValues(), 48000.0, 57, 0.5, 512), b = play(defaultValues(), 48000.0, 57, 0.5, 37);
    assert(a.l == b.l && a.r == b.r);
}

void testVoiceModes()
{
    const auto make = [](const int mode, const bool legato) {
        auto e = std::make_unique<Engine>();
        Values v = defaultValues();
        at(v, globalIndex(kVoiceMode)) = static_cast<float>(mode);
        at(v, globalIndex(kLegato)) = legato ? 1.0f : 0.0f;
        e->setTargets(v);
        e->prepare(48000.0);
        return e;
    };
    std::vector<float> l(4800), r(4800);
    const auto run = [&](Engine& e) { e.render(nullptr, nullptr, l.data(), r.data(), 4800); };
    auto poly = make(0, false);
    for (int n = 0; n < 12; ++n) poly->noteOn(40 + n, 100, 0);
    run(*poly);
    assert(poly->activeVoices() == kVoices);
    auto mono = make(1, true);
    mono->noteOn(50, 100, 0); mono->noteOn(57, 100, 0); run(*mono);
    assert(mono->activeVoices() == 1 && mono->lastNote() == 57);
    mono->noteOff(57, 0);
    assert(mono->lastNote() == 50);   // back to the key still held
    auto unison = make(2, false);
    unison->noteOn(50, 100, 0); run(*unison);
    assert(unison->activeVoices() == kVoices);
}

void testDroneNeedsNoKeyboard()
{
    const auto e = std::make_unique<Engine>();
    Values v = defaultValues();
    e->setTargets(v);
    e->prepare(48000.0);
    std::vector<float> l(48000), r(48000);
    at(v, globalIndex(kDrone)) = 1.0f;
    e->setTargets(v);
    e->render(nullptr, nullptr, l.data(), r.data(), 48000);
    assert(e->activeVoices() == 1 && peak(l, 24000) > 0.02);
    at(v, globalIndex(kDrone)) = 0.0f;
    e->setTargets(v);
    for (int i = 0; i < 4; ++i) e->render(nullptr, nullptr, l.data(), r.data(), 48000);
    assert(e->activeVoices() == 0);
}

// ── MIDImix ────────────────────────────────────────────────────────────────────────────────────────────────

struct Desk {
    Values values = defaultValues();
    MidiMix::Changed changed {};
    unsigned requests = 0;
    MidiMix mix {};
    bool cc(const int number, const int value) { return mix.handle({0xb0, static_cast<std::uint8_t>(number), static_cast<std::uint8_t>(value)}, values, changed, requests); }
    bool press(const int note) { return mix.handle({0x90, static_cast<std::uint8_t>(note), 127}, values, changed, requests); }
    bool release(const int note) { return mix.handle({0x80, static_cast<std::uint8_t>(note), 0}, values, changed, requests); }
    void tap(const int note) { press(note); release(note); }
    float value(const int index) const { return values[static_cast<std::size_t>(index)]; }
};

void testFactoryMap()
{
    // Written out from the published factory map, not from the plugin's tables.
    constexpr std::array<int, 33> cc {{16, 17, 18, 20, 21, 22, 24, 25, 26, 28, 29, 30, 46, 47, 48, 50, 51, 52, 54, 55, 56, 58, 59, 60, 19, 23, 27, 31, 49, 53, 57, 61, 62}};
    for (int c = 0; c < 33; ++c) assert(controlForCc(cc[static_cast<std::size_t>(c)]) == c);
    assert(controlForCc(1) == -1 && controlForCc(64) == -1 && controlForCc(32) == -1);
    constexpr std::array<int, kLedCount> notes {{1, 4, 7, 10, 13, 16, 19, 22, 3, 6, 9, 12, 15, 18, 21, 24, 25, 26}};
    for (int l = 0; l < kLedCount; ++l) assert(ledNote(l) == notes[static_cast<std::size_t>(l)]);
}

void testEveryControlOnEveryPage()
{
    for (int page = 0; page < 3; ++page)
        for (int c = 0; c < kControlCount; ++c) {
            Desk d;
            at(d.values, globalIndex(kPage)) = static_cast<float>(page);
            at(d.values, globalIndex(kPickup)) = 0.0f;
            const int cc = c < kKnobs ? kKnobCc[static_cast<std::size_t>(c % 3)][static_cast<std::size_t>(c / 3)] : c < kKnobs + 8 ? kFaderCc[static_cast<std::size_t>(c - kKnobs)] : kMasterCc;
            const int parameter = c < kKnobs ? knobParameter(static_cast<Page>(page), c / 3, c % 3, 0) : faderParameter(c - kKnobs);
            const ControlSpec& s = valueSpec(parameter);
            assert(d.cc(cc, 0) && d.value(parameter) == s.minimum);
            assert(d.cc(cc, 127) && std::fabs(d.value(parameter) - s.maximum) <= 1.0e-4f * s.maximum);
            for (int i = 0; i < kValueCount; ++i)
                if (i != parameter) assert(d.value(i) == (i == globalIndex(kPage) ? static_cast<float>(page) : i == globalIndex(kPickup) ? 0.0f : defaultValue(i)));
        }
}

void testPickup()
{
    const int cutoff = pipeIndex(0, kCutoff);
    const float target = toNormalized(valueSpec(cutoff), defaultValue(cutoff)) * 127.0f;
    for (const bool fromBelow : {true, false}) {
        Desk d;
        const int start = fromBelow ? 0 : 127, step = fromBelow ? 1 : -1;
        int moved = -1;
        for (int p = start; p >= 0 && p <= 127; p += step) {
            const float before = d.value(cutoff);
            d.cc(17, p);
            if (d.value(cutoff) != before) { moved = p; break; }
            assert(d.mix.guide() == 1 * 2 + (fromBelow ? 1 : 0));   // control 1, "turn up" from below
        }
        assert(std::fabs(static_cast<float>(moved) - target) < 3.0f);
        assert(d.mix.guide() == -1);
        d.cc(17, 5);
        assert(std::fabs(toNormalized(valueSpec(cutoff), d.value(cutoff)) - 5.0f / 127.0f) < 1.0e-3f);   // owned now: any jump follows
        at(d.values, cutoff) = 9000.0f;                                                                  // moved on screen
        d.cc(17, 6);
        assert(d.value(cutoff) == 9000.0f);
        // SOLO held skips pickup, so SOLO + SEND ALL makes the sound match the panel.
        d.press(kNoteSolo);
        d.cc(17, 7);
        assert(d.value(cutoff) != 9000.0f);
    }
    // A fast sweep that jumps over the value still catches it.
    Desk d;
    d.cc(17, 0);
    d.cc(17, 127);
    assert(d.value(cutoff) == valueSpec(cutoff).maximum);
    // A host that hands the value back slightly rounded does not break the grip.
    at(d.values, cutoff) *= 0.9999f;
    d.cc(17, 20);
    assert(d.value(cutoff) < 1000.0f);
}

void testButtons()
{
    Desk d;
    d.tap(1);
    assert(d.value(pipeIndex(0, kPipeOn)) == 0.0f);
    d.tap(13); assert(d.value(globalIndex(kDrone)) == 1.0f);
    d.press(16); assert(d.value(globalIndex(kGust)) == 1.0f);
    d.release(16); assert(d.value(globalIndex(kGust)) == 0.0f);
    d.press(19); d.press(kNoteSolo); d.release(20);   // SOLO went down while Choke was held: the other note lets it go
    assert(d.value(globalIndex(kChoke)) == 0.0f);
    d.release(kNoteSolo);
    d.tap(22); assert(d.value(globalIndex(kFreeze)) == 1.0f);

    d.press(kNoteSolo);
    d.tap(5); assert(d.value(globalIndex(kSolo2)) == 1.0f);
    for (const auto& [note, request] : {std::pair {14, 0}, {17, 1}, {20, 2}, {23, 3}, {3, 4}, {6, 5}, {9, 6}, {12, 7}, {15, 8}, {18, 9}, {21, 10}, {24, 11}}) {
        d.requests = 0;
        d.tap(note);
        assert(d.requests == 1u << request);
    }
    d.release(kNoteSolo);

    // One button picks a pipe; a second pressed while the first is down joins it.
    d.tap(6);
    assert(d.value(globalIndex(kEditMask)) == 2.0f);
    d.press(3); d.tap(9); d.release(3);
    assert(d.value(globalIndex(kEditMask)) == 5.0f);
    d.tap(18);
    assert(d.value(pipeIndex(0, kMouth)) == 1.0f && d.value(pipeIndex(2, kMouth)) == 1.0f && d.value(pipeIndex(1, kMouth)) == 1.0f && d.value(pipeIndex(3, kMouth)) == 3.0f);
    at(d.values, globalIndex(kPickup)) = 0.0f;
    d.cc(28, 0);   // Gain, on both edited pipes and no other
    assert(d.value(pipeIndex(0, kGain)) == 0.0f && d.value(pipeIndex(2, kGain)) == 0.0f && d.value(pipeIndex(1, kGain)) == 1.0f);

    d.tap(25); assert(d.value(globalIndex(kPage)) == 1.0f);
    d.tap(6); assert(d.value(lfoIndex(1, kLfoSync)) == 1.0f);
    d.tap(18); assert(d.value(lfoIndex(1, kLfoRetrig)) == 1.0f);
    d.tap(26); assert(d.value(globalIndex(kPage)) == 2.0f);
    d.tap(12); assert(d.value(globalIndex(kTopology)) == 3.0f);
    d.tap(18); assert(d.value(globalIndex(kVoiceMode)) == 1.0f);
    d.tap(24); assert(d.value(globalIndex(kLegato)) == 1.0f);
    d.tap(26); assert(d.value(globalIndex(kPage)) == 0.0f);

    // Other channels, and the controller switched off, leave low notes and CCs alone.
    assert(!d.mix.handle({0x91, 1, 127}, d.values, d.changed, d.requests));
    assert(!d.press(28));
    at(d.values, globalIndex(kControllerCh)) = 0.0f;
    assert(!d.press(1) && !d.cc(17, 3));
}

std::uint32_t bits(const std::initializer_list<int> leds) { std::uint32_t b = 0; for (const int l : leds) b |= 1u << l; return b; }

void testLights()
{
    Desk d;
    LedInputs in;
    assert(d.mix.leds(d.values, in) == bits({0, 1, kLedRec + 0, kLedRec + 4}));   // pipes 1 and 2 on; pipe 1 selected, Steam
    d.tap(8);                                                                     // SOLO + MUTE 3
    assert((d.mix.leds(d.values, in) & 0xfu) == 0u);                              // pipe 3 is off, so nothing is heard
    d.tap(8);
    d.tap(25);
    in.lfoPhase = {0.1f, 0.6f, 0.49f, 0.51f};
    assert(d.mix.leds(d.values, in) == bits({0, 1, kLedRec + 0, kLedRec + 2, kLedBankLeft}));
    d.tap(26);
    assert(d.mix.leds(d.values, in) == bits({0, 1, kLedRec + 1, kLedRec + 4, kLedBankRight}));   // Ring, Poly
    d.press(kNoteSolo);
    in.scene = 2;
    in.storedScenes = 0b1000;
    assert(d.mix.leds(d.values, in) == bits({kLedRec + 1, kLedRec + 7, kLedBankRight}));
    d.release(kNoteSolo);
    d.tap(26);

    // Pickup guide: the column's MUTE light blinks for "turn up", its REC light for "turn down".
    for (const bool up : {true, false}) {
        Desk g;
        at(g.values, pipeIndex(0, kSplit)) = 0.5f;
        g.cc(51, up ? 0 : 127);
        const int blinking = (up ? kLedMute : kLedRec) + 5, dark = (up ? kLedRec : kLedMute) + 5;
        int lit = 0, unlit = 0;
        for (int i = 0; i < 70; ++i) {
            const std::uint32_t now = g.mix.leds(g.values, in);
            (((now >> blinking) & 1u) != 0 ? lit : unlit)++;
            assert(((now >> dark) & 1u) == 0);
            g.mix.advance(0.01);
        }
        assert(lit > 20 && unlit > 20);
        g.mix.advance(1.0);
        assert(((g.mix.leds(g.values, in) >> blinking) & 1u) == 0);
    }
}

void testLightMessages()
{
    MidiMix mix;
    ShortMessage m;
    std::uint32_t lit = 0, heard = 0;
    int sent = 0;
    const auto run = [&](const std::uint32_t wanted, const bool enabled, const double seconds) {
        sent = 0;
        for (double t = 0.0; t < seconds; t += 0.001) {
            mix.advance(0.001);
            while (mix.nextLed(wanted, enabled, 3, m)) {
                ++sent;
                assert(m.status == 0x92 && (m.data2 == 0 || m.data2 == 127));
                for (int l = 0; l < kLedCount; ++l)
                    if (ledNote(l) == m.data1) { heard |= 1u << l; lit = m.data2 != 0 ? lit | (1u << l) : lit & ~(1u << l); }
            }
        }
    };
    run(0x155u, true, 0.1);
    assert(lit == 0x155u && heard == (1u << kLedCount) - 1u);   // every light is set at the start, on or off
    run(0x154u, true, 0.01);
    assert(lit == 0x154u && sent <= 2);                          // a change sends itself, not the whole desk
    lit = 0;                                                     // the MIDImix was unplugged and came back dark
    run(0x154u, true, 2.6);
    assert(lit == 0x154u);
    assert(sent < 30);                                           // the refresh stays slow
    run(0x3ffffu, true, 0.1);
    run(0x3ffffu, false, 0.1);
    assert(lit == 0u && sent == kLedCount);
    run(0x3ffffu, false, 1.0);
    assert(sent == 0);
}

// ── Processor ──────────────────────────────────────────────────────────────────────────────────────────────

struct Rig {
    std::unique_ptr<Processor> p = std::make_unique<Processor>();
    std::vector<float> l, r;
    std::array<TimedMessage, Processor::kMaxOutput> out {};
    int sent = 0;
    Rig() { p->prepare(48000.0); }
    void run(const std::vector<TimedMessage>& in = {}, const std::uint32_t frames = 512)
    {
        l.assign(frames, 0.0f);
        r.assign(frames, 0.0f);
        sent = p->process(nullptr, nullptr, l.data(), r.data(), frames, {}, in.data(), static_cast<int>(in.size()), out);
    }
    float value(const int i) const { return p->parameter(i); }
    void press(const int request) { p->setParameter(kRequestStart + request, downspout::RequestCounter::next(p->parameter(kRequestStart + request))); run(); }
};

void testScenesUndoAndRequests()
{
    Rig g;
    g.run();
    const int gain = pipeIndex(0, kGain);
    static_cast<void>(g.p->takeChanged());
    g.p->setParameter(gain, 1.5f);
    g.p->setParameter(globalIndex(kVolume), 0.33f);
    g.press(kStore1 + 1);
    assert(g.value(kStatusStart + kStatusScenes) == 2.0f && g.value(kStatusStart + kStatusScene) == 2.0f);
    g.p->setParameter(gain, 0.2f);
    g.press(kRecall1 + 1);
    assert(g.value(gain) == 1.5f && g.value(globalIndex(kVolume)) == 0.33f);
    assert(g.p->takeChanged().test(static_cast<std::size_t>(gain)));   // the host is told
    g.press(kUndo);
    assert(g.value(gain) == 0.2f);
    g.run();
    assert(g.value(gain) == 0.2f);   // one press, one action

    const Values before = g.p->values();
    g.press(kVary);
    int moved = 0;
    for (int i = 0; i < kValueCount; ++i) {
        if (g.value(i) == before[static_cast<std::size_t>(i)]) continue;
        ++moved;
        assert(i < kKnobs && i != kTune && i != kFine);   // PIPE page, pipe 1, nothing that detunes it
    }
    assert(moved > 12);
    g.press(kUndo);
    assert(g.p->values() == before);
    for (int i = 0; i < 3; ++i) g.press(kUndo);   // an empty stack is harmless

    // A patch from the panel: number first, then values. Undo goes back to before it.
    const Values sound = g.p->values();
    Values patch = sound;
    applyPatch(4, patch);
    g.p->setParameter(kPatchIndex, 5.0f);
    for (int i = 0; i < kSoundCount; ++i) g.p->setParameter(i, at(patch, i));
    g.run();
    assert(g.p->values() == patch);
    g.press(kUndo);
    assert(g.p->values() == sound);

    // Panic silences at once and lets go of every latch.
    g.run({{0, {0x90, 60, 100}}}, 24000);
    g.p->setParameter(globalIndex(kFreeze), 1.0f);
    g.run();
    g.press(kPanic);
    g.run({}, 4800);
    assert(g.value(globalIndex(kFreeze)) == 0.0f && peak(g.l, 1000) == 0.0);
}

void testStateRoundTrip()
{
    Rig a;
    a.run();
    a.p->setParameter(pipeIndex(3, kEmbouchure), 0.123456f);
    a.press(kStore1 + 2);
    const std::string text = a.p->serializeScenes();
    Rig b;
    assert(b.p->deserializeScenes(text));
    assert(b.p->serializeScenes() == text);
    b.run({}, 24000);   // past the settling window
    b.press(kRecall1 + 2);
    assert(b.value(pipeIndex(3, kEmbouchure)) == 0.123456f);
    // Damage of any kind changes nothing.
    for (const std::string& bad : {std::string(), std::string("nonsense"), text.substr(0, text.size() / 2), std::string("gaspipe 9\nend\n"), std::string("gaspipe 1\nscene 7 1\nend\n"),
                                   std::string("gaspipe 1\nscene 1 1\np1_gain banana\nend\n")}) {
        assert(!b.p->deserializeScenes(bad));
        assert(b.p->serializeScenes() == text);
    }
    // Out-of-range and unknown entries are tolerated: clamped, or skipped.
    assert(b.p->deserializeScenes("gaspipe 1\nscene 1 1\np1_gain 99\nfuture_knob 3\nend\n"));
    b.run({}, 24000);
    b.press(kRecall1);
    assert(b.value(pipeIndex(0, kGain)) == 2.0f);
}

void testRestoringIntoARunningPluginPressesNothing()
{
    Rig saved;
    saved.run();
    saved.p->setParameter(kPatchIndex, 10.0f);
    saved.p->setParameter(pipeIndex(0, kGain), 1.25f);
    for (int r = 0; r < kRequestCount; ++r) saved.press(r);   // every count is now 1
    saved.p->setParameter(pipeIndex(0, kGain), 1.25f);
    saved.p->setParameter(pipeIndex(1, kPipeOn), 0.0f);
    const std::string scenes = saved.p->serializeScenes();

    Rig g;
    g.run({}, 48000);
    const auto restore = [&] {
        assert(g.p->deserializeScenes(scenes));
        for (int i = 0; i < kInputCount; ++i) {
            g.p->setParameter(i, saved.value(i));
            if (i % 40 == 0) g.run();   // audio keeps going while the host works through the list
        }
        g.run({}, 4800);
        for (int i = 0; i < kInputCount; ++i) assert(g.value(i) == saved.value(i));
        assert(g.p->serializeScenes() == scenes);
    };
    restore();
    g.run({}, 48000);
    g.press(kVary);   // and afterwards the buttons work again
    assert(g.p->values() != saved.p->values());
    restore();
}

void testHostActivationKeepsThePatch()
{
    Rig g;
    g.p->setParameter(pipeIndex(0, kCutoff), 777.0f);
    g.run();
    g.press(kStore1);
    const std::string scenes = g.p->serializeScenes();
    g.p->reset();
    g.p->prepare(96000.0);
    assert(g.value(pipeIndex(0, kCutoff)) == 777.0f && g.p->serializeScenes() == scenes);
}

void testMidiReachesTheSound()
{
    // The desk's buttons are on the controller channel; the same low note on another channel is just a note.
    Rig g;
    g.run({{0, {0x90, 1, 127}}});
    assert(g.value(pipeIndex(0, kPipeOn)) == 0.0f && g.value(kStatusStart + kStatusVoices) == 0.0f);
    g.run({{0, {0x91, 20, 100}}, {100, {0x90, 60, 100}}});
    assert(g.value(kStatusStart + kStatusVoices) == 2.0f);

    // An event lands on its frame: nothing sounds before it.
    Rig late;
    late.run();
    late.run({{4000, {0x90, 72, 127}}}, 24000);
    assert(peak(late.l, 0, 4000) == 0.0 && peak(late.l, 4000) > 0.001);

    // Lights go out as notes on the controller channel, and match the read-out the panel draws.
    Rig lit;
    std::uint32_t desk = 0;
    for (int i = 0; i < 60; ++i) {
        lit.run();
        for (int m = 0; m < lit.sent; ++m) {
            const ShortMessage& s = lit.out[static_cast<std::size_t>(m)].message;
            assert(s.status == 0x90);
            for (int l = 0; l < kLedCount; ++l)
                if (ledNote(l) == s.data1) desk = s.data2 != 0 ? desk | (1u << l) : desk & ~(1u << l);
        }
    }
    assert(static_cast<float>(desk) == lit.value(kStatusStart + kStatusLeds) && desk != 0);
}

// ── Patches ────────────────────────────────────────────────────────────────────────────────────────────────

double loudness(const std::vector<float>& l, const std::vector<float>& r)
{
    // The loudest 200 ms, mean square of both sides.
    double best = 0.0;
    for (std::size_t from = 0; from + 9600 <= l.size(); from += 4800) {
        double sum = 0.0;
        for (std::size_t i = from; i < from + 9600; ++i) sum += static_cast<double>(l[i]) * l[i] + static_cast<double>(r[i]) * r[i];
        best = std::max(best, sum / 9600.0);
    }
    return 10.0 * std::log10(best + 1.0e-12);
}

void testPatchesAreLevelMatched()
{
    std::set<std::string> names;
    double quietest = 100.0, loudest = -100.0;
    bool cleanest = true;
    for (int patch = 0; patch < kPatchCount; ++patch) {
        assert(names.insert(patchName(patch)).second);
        Values v = defaultValues();
        applyPatch(patch, v);
        const auto e = std::make_unique<Engine>();
        e->setTargets(v);
        e->prepare(48000.0);
        std::vector<float> in(48000 * 4), l(in.size()), r(in.size());
        std::uint32_t seed = 7;
        for (std::size_t i = 0; i < in.size(); ++i) { seed = seed * 1664525u + 1013904223u; in[i] = 0.25f * (static_cast<float>(seed >> 8) / 8388608.0f - 1.0f); }
        for (const int n : {48, 55, 64}) e->noteOn(n, 100, 0);
        e->render(in.data(), in.data(), l.data(), r.data(), static_cast<std::uint32_t>(l.size()));
        const double level = loudness(l, r);
        std::printf("  %-16s %6.1f dB, peak %.2f\n", patchName(patch), level, peak(l));
        if (patch >= 6 && patch <= 8) {   // struck: short, so judged by peak
            assert(peak(l) > 0.45);
            continue;
        }
        quietest = std::min(quietest, level);
        loudest = std::max(loudest, level);
        cleanest = cleanest && peak(l) < 0.9;
    }
    std::printf("  spread %.1f dB\n", loudest - quietest);
    assert(cleanest);
    assert(loudest - quietest < 3.0);
}

// Held notes that have died away used to run on denormal numbers, at many times the cost of a loud one.
void testDyingNotesStayCheap()
{
    Values v = defaultValues();
    applyPatch(8, v);   // Iron String: struck, so its envelope falls towards zero while the key is down
    const auto e = std::make_unique<Engine>();
    e->setTargets(v);
    e->prepare(48000.0);
    for (int n = 0; n < kVoices; ++n) e->noteOn(36 + 5 * n, 100, 0);
    std::vector<float> l(12000), r(l.size());
    double early = 1.0e9, late = 1.0e9;   // the fastest quarter second of each half
    for (int i = 0; i < 24; ++i) {
        const auto start = std::chrono::steady_clock::now();
        e->render(nullptr, nullptr, l.data(), r.data(), static_cast<std::uint32_t>(l.size()));
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        double& best = i < 4 ? early : late;
        if (i < 4 || i >= 12) best = std::min(best, took);
    }
    std::printf("  dying notes cost %.1f times sounding ones\n", late / early);
    assert(late < 2.5 * early);
}

// Changing the mouth of a sounding pipe bends the wave; it must not tear it.
void testMouthChangesDoNotClick()
{
    Values v = defaultValues();
    for (int p = 0; p < kPipes; ++p) { at(v, pipeIndex(p, kAirNoise)) = 0.0f; at(v, pipeIndex(p, kPipeOn)) = p == 0 ? 1.0f : 0.0f; }
    at(v, globalIndex(kSpace)) = 0.0f;
    const auto e = std::make_unique<Engine>();
    e->setTargets(v);
    e->prepare(48000.0);
    e->noteOn(48, 100, 0);
    std::vector<float> l(24000), r(l.size());
    const auto roughest = [&](const int from, const int to) {
        float worst = 0.0f;
        for (int i = std::max(from, 2); i < to; ++i) {
            const auto s = static_cast<std::size_t>(i);
            worst = std::max(worst, std::fabs(l[s] - 2.0f * l[s - 1] + l[s - 2]));
        }
        return worst;
    };
    e->render(nullptr, nullptr, l.data(), r.data(), 24000);
    for (int mouth = 1; mouth <= 4; ++mouth) {
        const float before = roughest(12000, 24000);
        at(v, pipeIndex(0, kMouth)) = static_cast<float>(mouth % 4);
        e->setTargets(v);
        e->render(nullptr, nullptr, l.data(), r.data(), 24000);
        const float after = roughest(12000, 24000), during = roughest(0, 2400);
        std::printf("  to %s: roughness %.4f, %.4f while changing, %.4f\n", kMouthNames[static_cast<std::size_t>(mouth % 4)], before, during, after);
        assert(during < 4.0f * std::max(before, after));
    }
}

void testFasterThanRealTime()
{
    Values v = defaultValues();
    for (int p = 0; p < kPipes; ++p) { at(v, pipeIndex(p, kPipeOn)) = 1.0f; at(v, pipeIndex(p, kSplit)) = 0.3f; at(v, pipeIndex(p, kHarmonics)) = 0.3f; at(v, pipeIndex(p, kBore)) = 0.5f; }
    at(v, globalIndex(kCouple)) = 0.5f;
    const auto e = std::make_unique<Engine>();
    e->setTargets(v);
    e->prepare(48000.0);
    for (int n = 0; n < kVoices; ++n) e->noteOn(40 + 4 * n, 100, 0);
    std::vector<float> l(48000 * 2), r(l.size());
    const auto start = std::chrono::steady_clock::now();
    e->render(nullptr, nullptr, l.data(), r.data(), static_cast<std::uint32_t>(l.size()));
    const double share = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() / 2.0;
    std::printf("  32 pipes at 48 kHz: %.0f%% of one core\n", 100.0 * share);
    assert(share < 0.8);
}

}  // namespace

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // so a failing case keeps its last lines
    const auto run = [](const char* name, void (*test)()) { std::printf("%s\n", name); test(); };
    run("parameter table", testParameterTable);
    run("tuning", testEveryMouthIsInTune);
    run("bore", testBoreFadesEvenHarmonics);
    run("overblow", testOverblowClimbsThePartials);
    run("split", testSplitMovesPartialsAndAddsNoEnergy);
    run("coupling", testCoupledPipesLock);
    run("random patches", testRandomPatchesStayBounded);
    run("sleep and block size", testVoicesFallAsleepAndBlocksAgree);
    run("voice modes", testVoiceModes);
    run("drone", testDroneNeedsNoKeyboard);
    run("factory map", testFactoryMap);
    run("controls on every page", testEveryControlOnEveryPage);
    run("pickup", testPickup);
    run("buttons", testButtons);
    run("lights", testLights);
    run("light messages", testLightMessages);
    run("scenes, undo, requests", testScenesUndoAndRequests);
    run("state", testStateRoundTrip);
    run("restore while running", testRestoringIntoARunningPluginPressesNothing);
    run("activation", testHostActivationKeepsThePatch);
    run("midi", testMidiReachesTheSound);
    run("every control is heard", testEveryControlIsHeard);
    run("dying notes", testDyingNotesStayCheap);
    run("mouth changes", testMouthChangesDoNotClick);
    run("speed", testFasterThanRealTime);
    run("patch levels", testPatchesAreLevelMatched);
    std::printf("gaspipe core tests passed\n");
    return 0;
}
