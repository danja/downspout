#include "downspout/test_assert.h"

#include "dapple_engine.hpp"
#include "dapple_fft.hpp"
#include "dapple_golden.hpp"
#include "dapple_params.hpp"
#include "dapple_pattern.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <new>
#include <random>
#include <string>
#include <vector>

using namespace downspout::dapple;

namespace {
bool gCounting = false;
int gAllocations = 0;
}  // namespace

// GCC sees through the replacement and takes free() for a mismatch.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

void* operator new(const std::size_t size)
{
    if (gCounting) ++gAllocations;
    if (void* p = std::malloc(size)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace {

constexpr double kPi = 3.14159265358979323846;
using Audio = std::vector<float>;

MidiEvent on(const std::uint32_t frame, const int note, const int velocity = 127, const int channel = 0)
{
    return {frame, MidiEvent::Type::NoteOn, static_cast<std::uint8_t>(note), static_cast<std::uint8_t>(velocity), static_cast<std::uint8_t>(channel), 0};
}
MidiEvent off(const std::uint32_t frame, const int note, const int channel = 0)
{
    return {frame, MidiEvent::Type::NoteOff, static_cast<std::uint8_t>(note), 0, static_cast<std::uint8_t>(channel), 0};
}
MidiEvent cc(const std::uint32_t frame, const int number, const int value)
{
    return {frame, MidiEvent::Type::Controller, static_cast<std::uint8_t>(number), static_cast<std::uint8_t>(value), 0, 0};
}
MidiEvent bend(const std::uint32_t frame, const int amount, const int channel = 0)
{
    return {frame, MidiEvent::Type::PitchBend, 0, 0, static_cast<std::uint8_t>(channel), amount};
}

void setAll(Engine& e, const Controls& c)
{
    for (std::uint32_t i = 0; i < kControlCount; ++i) e.setControl(i, c[i]);
}

Audio run(Engine& e, const std::uint32_t total, const std::vector<MidiEvent>& events, const std::uint32_t block = 256)
{
    Audio left(total), right(total);
    std::size_t next = 0;
    for (std::uint32_t at = 0; at < total;) {
        const std::uint32_t n = std::min(block, total - at);
        std::vector<MidiEvent> here;
        while (next < events.size() && events[next].frame < at + n) {
            here.push_back(events[next++]);
            here.back().frame -= at;
        }
        e.process(left.data() + at, right.data() + at, n, here.data(), static_cast<std::uint32_t>(here.size()));
        at += n;
    }
    assert(left == right);
    return left;
}

double rms(const Audio& a, const std::size_t from, const std::size_t to)
{
    double s = 0.0;
    for (std::size_t i = from; i < to; ++i) s += static_cast<double>(a[i]) * a[i];
    return std::sqrt(s / static_cast<double>(to - from));
}
double peak(const Audio& a)
{
    double p = 0.0;
    for (const float x : a) {
        assert(std::isfinite(x));
        p = std::max(p, std::fabs(static_cast<double>(x)));
    }
    return p;
}

// Hann-windowed amplitude at one frequency.
double amplitude(const Audio& a, const std::size_t from, const std::size_t n, const double hz, const double rate = 48000.0)
{
    std::complex<double> s {};
    for (std::size_t i = 0; i < n; ++i)
        s += static_cast<double>(a[from + i]) * (0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(n))) *
             std::polar(1.0, -2.0 * kPi * hz * static_cast<double>(i) / rate);
    return 4.0 * std::abs(s) / static_cast<double>(n);
}

// A pattern that has stopped moving, so that its harmonics are steady lines.
Controls frozen()
{
    Controls c = defaultControls();
    c[kUnrest] = 0.0f;
    c[kRate] = 100.0f;
    c[kSustain] = 1.0f;
    return c;
}

Settings golden(const golden::Case& c)
{
    return {c.harmonic, c.drive, c.width, c.asymmetry, c.rate, c.drift, c.focus, c.edge, c.unrest};
}

double distance(const Spectrum& a, const Spectrum& b)
{
    double worst = 0.0, top = 0.0;
    for (std::size_t h = 1; h <= kHarmonics; ++h) {
        worst = std::max(worst, std::abs(a[h] - b[h]));
        top = std::max(top, std::abs(b[h]));
    }
    return worst / top;
}

// ── The solver ──────────────────────────────────────────────────────────────

void testTransformAgreesWithItsDefinition()
{
    constexpr std::size_t n = 32;
    const RealFft<n> fft;
    std::array<std::complex<double>, 16> x {}, back {};
    std::mt19937 rng(1);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    x[0] = u(rng);
    for (std::size_t k = 1; k < 16; ++k) x[k] = {u(rng), u(rng)};
    std::array<double, n> y {};
    fft.inverse(x.data(), x.size(), y.data());
    for (std::size_t i = 0; i < n; ++i) {
        double expected = x[0].real();
        for (std::size_t k = 1; k < 16; ++k) expected += 2.0 * (x[k] * std::polar(1.0, 2.0 * kPi * static_cast<double>(k * i) / n)).real();
        assert(std::fabs(y[i] - expected) < 1e-12);
    }
    fft.forward(y.data(), back.data(), back.size());
    for (std::size_t k = 0; k < 16; ++k) assert(std::abs(back[k] - x[k]) < 1e-13);
}

void testMatchesThePrototype()
{
    for (const auto& c : golden::kCases) {
        Pattern p;
        p.start(c.seed, c.seedLevel);
        for (int i = 0; i < golden::kFrames; ++i) p.advance(golden(c), 1.0 / 400.0, golden::kSubsteps);
        double worst = 0.0, top = 0.0;
        for (std::size_t h = 0; h < c.spectrum.size(); ++h) {
            worst = std::max(worst, std::abs(p.spectrum()[h + 1] - c.spectrum[h]));
            top = std::max(top, std::abs(c.spectrum[h]));
        }
        assert(worst < 1e-9 * top);
    }
}

void testChosenStepIsAccurate()
{
    for (const auto& c : golden::kCases) {
        const Settings s = golden(c);
        Pattern coarse, fine;
        coarse.start(c.seed, c.seedLevel);
        fine.start(c.seed, c.seedLevel);
        const int n = substepsFor(s, 1.0 / 400.0);
        for (int i = 0; i < 200; ++i) {
            coarse.advance(s, 1.0 / 400.0, n);
            fine.advance(s, 1.0 / 400.0, 8 * n);
        }
        assert(distance(coarse.spectrum(), fine.spectrum()) < 0.02);
    }
}

// While a pattern is tiny each harmonic grows as exp(rate L(h) t): the instability Turing described.
void testSmallPatternsGrowAtTheirOwnRates()
{
    Settings s;
    s.focus = 0.0;
    s.edge = 1.0;
    s.rate = 10.0;
    Pattern p;
    p.start(3, 1e-6);
    const Spectrum before = p.spectrum();
    for (int i = 0; i < 40; ++i) p.advance(s, 1.0 / 400.0, 1);
    for (std::size_t h = 1; h <= 12; ++h) {
        const double measured = std::log(std::abs(p.spectrum()[h]) / std::abs(before[h])) / 0.1;
        assert(std::fabs(measured - 10.0 * growth(s, h).real()) < 0.01);
    }
    assert(growth(s, 5).real() > 0.0 && growth(s, 1).real() < 0.0 && growth(s, 12).real() < 0.0);
}

void testHarmonicChoosesTheStripes()
{
    for (const int h : {2, 5, 9, 14}) {
        Settings s;
        s.harmonic = h;
        s.focus = 0.2;
        Pattern p;
        p.start(1, 0.05);
        for (int i = 0; i < 1200; ++i) p.advance(s, 1.0 / 400.0, 2);
        std::size_t best = 1;
        for (std::size_t k = 1; k <= kHarmonics; ++k)
            if (std::abs(p.spectrum()[k]) > std::abs(p.spectrum()[best])) best = k;
        assert(std::abs(static_cast<int>(best) - h) <= 1);
    }
}

void testFocusRestoresTheFundamental()
{
    const auto fundamental = [](const double focus) {
        Settings s;
        s.focus = focus;
        Pattern p;
        p.start(1, 0.05);
        for (int i = 0; i < 1600; ++i) p.advance(s, 1.0 / 400.0, 2);
        return std::abs(p.spectrum()[1]) / std::abs(p.spectrum()[5]);
    };
    assert(fundamental(0.0) < 1e-5);
    assert(fundamental(1.2) > 0.1);
}

double movement(const Settings& s, const std::uint64_t seed)
{
    Pattern p;
    p.start(seed, 0.05);
    const int n = substepsFor(s, 1.0 / 400.0);
    for (int i = 0; i < 4000; ++i) p.advance(s, 1.0 / 400.0, n);
    double travel = 0.0;
    Spectrum last = p.spectrum();
    for (int i = 0; i < 400; ++i) {
        p.advance(s, 1.0 / 400.0, n);
        double d = 0.0;
        for (std::size_t h = 1; h <= kHarmonics; ++h) d += std::pow(std::abs(p.spectrum()[h]) - std::abs(last[h]), 2);
        travel += std::sqrt(2.0 * d) / p.level();
        last = p.spectrum();
    }
    return travel;
}

void testUnrestKeepsItMoving()
{
    // How it moves can depend on the starting pattern (see docs/design.md); that it moves must not.
    Settings s = golden(golden::kCases[1]);
    for (const std::uint64_t seed : {1u, 2u, 3u, 5u, 6u, 8u}) {
        s.unrest = 2.4;
        assert(movement(s, seed) > 0.4);
        s.unrest = 0.0;
        assert(movement(s, seed) < 0.1);
    }
    s.unrest = 2.4;
    assert(movement(s, 6) > 5.0);
}

void testNoSettingBlowsUp()
{
    std::mt19937 rng(7);
    const auto pick = [&](const std::uint32_t i) {
        // An end of the range one time in four each way, otherwise anywhere in it.
        const auto& r = kParameterSpecs[i];
        const double x = std::uniform_real_distribution<double>(-0.5, 1.5)(rng);
        return static_cast<float>(r.minimum + std::clamp(x, 0.0, 1.0) * (r.maximum - r.minimum));
    };
    for (int k = 0; k < 250; ++k) {
        Controls c = defaultControls();
        for (std::uint32_t i = kHarmonic; i <= kDrift; ++i) c[i] = pick(i);
        c[kDrive] = std::max(c[kDrive], 0.3f);   // below this it may rightly die away
        c[kEnvDrive] = std::max(0.0f, pick(kEnvDrive));
        const Settings s = settingsFor(c, 1.0);
        Pattern p;
        p.start(static_cast<std::uint64_t>(k), 1.0);
        const int n = substepsFor(s, 1.0 / 400.0);
        for (int i = 0; i < 400; ++i) p.advance(s, 1.0 / 400.0, n);
        // advance() clears a pattern that blew up, so silence is the failure here.
        assert(p.level() > 0.05 && p.level() < 5.0);
    }
}

// ── The instrument ──────────────────────────────────────────────────────────

void testPlaysInTune()
{
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        Engine e;
        e.setSampleRate(rate);
        Controls c = frozen();
        c[kRate] = 200.0f;   // a new pattern slides round to where Focus is strongest; wait until it has arrived
        setAll(e, c);
        run(e, static_cast<std::uint32_t>(rate * 4), {on(0, 57)});
        const auto n = static_cast<std::uint32_t>(rate * 2);
        const Audio a = run(e, n, {});   // A3, 220 Hz
        const std::size_t from = n / 2;
        // Every line sits on a multiple of 220 Hz, and the spaces between are empty.
        double lines = 0.0, gaps = 0.0;
        for (int h = 1; h <= 12; ++h) {
            lines = std::max(lines, amplitude(a, from, from, 220.0 * h, rate));
            gaps = std::max(gaps, amplitude(a, from, from, 220.0 * (h + 0.5), rate));
        }
        assert(lines > 0.02 && gaps < 1e-3 * lines);
        // Half a cent sharp or flat of the strongest harmonic would show as a slow change of phase; check it is still.
        const auto phaseAt = [&](const std::size_t start) {
            std::complex<double> s {};
            const auto len = static_cast<std::size_t>(rate / 220.0 * 40.0);
            for (std::size_t i = start; i < start + len; ++i) s += static_cast<double>(a[i]) * std::polar(1.0, -2.0 * kPi * 1100.0 * static_cast<double>(i) / rate);
            return std::arg(s);
        };
        const double turned = std::remainder(phaseAt(from + static_cast<std::size_t>(rate * 0.5)) - phaseAt(from), 2.0 * kPi);
        assert(std::fabs(turned) < 0.05);
    }
}

void testBendFollowsItsChannelAndRange()
{
    Engine e;
    Controls c = frozen();
    c[kBendRange] = 12.0f;
    setAll(e, c);
    const Audio a = run(e, 96000, {bend(0, 8191, 0), bend(0, -8192, 1), on(0, 57, 127, 0)});
    assert(amplitude(a, 48000, 48000, 5 * 440.0) + amplitude(a, 48000, 48000, 440.0) > 0.01);
    assert(amplitude(a, 48000, 48000, 5 * 220.0) < 1e-3);
}

void testHighNotesDoNotAlias()
{
    Controls c = frozen();
    c[kEdge] = 6.0f;
    c[kDrive] = 1.0f;
    for (const int note : {60, 84, 100, 108, 115, 127}) {
        Engine e;
        setAll(e, c);
        const Audio a = run(e, 96000, {on(0, note)});
        const double f = 440.0 * std::exp2((note - 69) / 12.0);
        double lines = 0.0, stray = 0.0;
        for (int h = 1; h * f < 23000.0; ++h) lines = std::max(lines, amplitude(a, 48000, 48000, h * f));
        // Folded harmonics would land on sample rate - k f.
        for (int k = 1; k <= 63; ++k) {
            const double folded = std::fabs(std::remainder(k * f, 48000.0));
            if (std::fabs(std::remainder(folded, f)) > 20.0) stray = std::max(stray, amplitude(a, 48000, 48000, folded));
        }
        assert(lines > 0.01 && stray < 1e-3 * lines);
    }
}

void testEnvelopeTimes()
{
    Engine e;
    e.setControl(kAttack, 100.0f);
    e.setControl(kDecay, 200.0f);
    e.setControl(kSustain, 0.5f);
    e.setControl(kRelease, 300.0f);
    Envelope env;
    const auto fall = [](const double ms) { return std::pow(10.0, -3.0 / (ms * 48.0)); };
    const Envelope::Rates r {1.0 / 4800.0, fall(200.0), 0.5, fall(300.0)};
    env.start();
    for (int i = 0; i < 2400; ++i) env.next(r);
    assert(std::fabs(env.value() - 0.5) < 0.01);
    for (int i = 0; i < 2410; ++i) env.next(r);
    assert(env.value() > 0.98 && env.stage() == Envelope::Stage::Decay);
    for (int i = 0; i < 9600; ++i) env.next(r);
    assert(std::fabs(env.value() - 0.5) < 0.001);
    env.release();
    for (int i = 0; i < 14400; ++i) env.next(r);
    assert(env.value() < 0.0006);

    // The engine follows the same times: the voice is still sounding after a third of the release and gone after 1.5 of it.
    run(e, 48000, {on(0, 48), off(24000, 48)});
    assert(e.activeVoices() == 0);
    run(e, 28800, {on(0, 48), off(24000, 48)});
    assert(e.activeVoices() == 1);
}

void testAttackIsFreeOfRate()
{
    // The point of the envelope: a slow pattern can still speak at once.
    Controls c = defaultControls();
    c[kRate] = 1.0f;
    c[kBloom] = 0.0f;
    c[kAttack] = 2.0f;
    Engine e;
    setAll(e, c);
    const Audio a = run(e, 96000, {on(0, 48)});
    assert(rms(a, 480, 4800) > 0.4 * rms(a, 48000, 96000));
}

void testEveryNoteEnds()
{
    for (const auto& preset : kPresets) {
        Controls c = preset.values;
        c[kDrive] = 3.0f;   // the pattern itself never would
        c[kFocus] = 2.0f;
        Engine e;
        setAll(e, c);
        const auto tail = static_cast<std::uint32_t>(c[kRelease] * 48.0f * 1.5f) + 1000;
        const Audio a = run(e, 24000 + tail, {on(0, 48), off(24000, 48)});
        assert(e.activeVoices() == 0 && a.back() == 0.0f);
    }
}

void testEnvelopeDissolvesThePattern()
{
    // With Drive below zero and the envelope holding it up, a release loses its upper harmonics as it fades.
    const auto brightness = [](const float drive, const float amount) {
        Controls c = defaultControls();
        c[kUnrest] = c[kFocus] = 0.0f;
        c[kHarmonic] = 2.0f;
        c[kWidth] = 6.0f;
        c[kSustain] = 1.0f;
        c[kRelease] = 1500.0f;
        c[kRate] = 15.0f;
        c[kDrive] = drive;
        c[kEnvDrive] = amount;
        Engine e;
        setAll(e, c);
        run(e, 72000, {on(0, 45), off(48000, 45)});
        const Spectrum& u = e.shownSpectrum();
        double high = 0.0, all = 0.0;
        for (std::size_t h = 1; h <= kHarmonics; ++h) {
            all += std::norm(u[h]);
            if (h > 4) high += std::norm(u[h]);
        }
        return std::pair {std::sqrt(high / all), std::sqrt(all)};
    };
    const auto steady = brightness(1.0f, 0.0f), dissolving = brightness(-1.0f, 2.0f);
    assert(dissolving.first < 0.5 * steady.first);
    assert(dissolving.second < 0.5 * steady.second);
}

void testVelocityAndBloomDelayThePattern()
{
    const auto levelAt = [](const float bloom, const int velocity) {
        Controls c = defaultControls();
        c[kBloom] = bloom;
        Engine e;
        setAll(e, c);
        run(e, 4800, {on(0, 48, velocity)});
        double s = 0.0;
        for (const auto& x : e.shownSpectrum()) s += std::norm(x);
        return std::sqrt(s);
    };
    assert(levelAt(0.0f, 127) > 1.5 * levelAt(0.4f, 127));
    assert(levelAt(0.4f, 127) > 3.0 * levelAt(0.9f, 127));
    assert(levelAt(0.6f, 127) > 1.5 * levelAt(0.6f, 30));

    const auto loudness = [](const float sensitivity, const int velocity) {
        Engine e;
        e.setControl(kVelocity, sensitivity);
        return rms(run(e, 96000, {on(0, 48, velocity)}), 48000, 96000);
    };
    assert(loudness(1.0f, 40) < 0.4 * loudness(1.0f, 127));
    assert(std::fabs(loudness(0.0f, 40) / loudness(0.0f, 127) - 1.0) < 1e-6);
}

void testSeed()
{
    const auto two = [](const float seed) {
        Engine e;
        e.setControl(kSeed, seed);
        const Audio first = run(e, 9600, {on(0, 48), off(4800, 48)});
        run(e, 48000, {});
        assert(e.activeVoices() == 0);
        const Audio second = run(e, 9600, {on(0, 48), off(4800, 48)});
        double d = 0.0;
        for (std::size_t i = 0; i < first.size(); ++i) d = std::max(d, std::fabs(static_cast<double>(first[i]) - second[i]));
        return d;
    };
    assert(two(7.0f) < 1e-6);
    assert(two(0.0f) > 0.01);
}

void testPedalPanicAndStealing()
{
    Engine e;
    e.setControl(kRelease, 20.0f);
    run(e, 9600, {cc(0, 64, 127), on(0, 48), on(10, 52), off(4800, 48), off(4800, 52)});
    assert(e.activeVoices() == 2);
    run(e, 4800, {cc(0, 64, 0)});
    assert(e.activeVoices() == 0);

    run(e, 4800, {on(0, 48), on(0, 52)});
    run(e, 4800, {cc(0, 123, 0)});
    assert(e.activeVoices() == 0);
    run(e, 4800, {on(0, 48)});
    run(e, 64, {cc(0, 120, 0)});
    assert(e.activeVoices() == 0);

    std::vector<MidiEvent> many;
    for (int i = 0; i < 12; ++i) many.push_back(on(static_cast<std::uint32_t>(i * 100), 40 + i));
    run(e, 4800, many);
    assert(e.activeVoices() == kVoices);
    // The four oldest were taken, so releasing them changes nothing; releasing the rest ends everything.
    std::vector<MidiEvent> up;
    for (int i = 0; i < 4; ++i) up.push_back(off(0, 40 + i));
    run(e, 4800, up);
    assert(e.activeVoices() == kVoices);
    up.clear();
    for (int i = 4; i < 12; ++i) up.push_back(off(0, 40 + i));
    run(e, 4800, up);
    assert(e.activeVoices() == 0);
}

void testTakingOverAVoiceDoesNotClick()
{
    Controls c = frozen();
    c[kAttack] = 20.0f;
    c[kHarmonic] = 2.0f;
    c[kEdge] = 0.0f;
    const auto largestStep = [&](const std::vector<MidiEvent>& events) {
        Engine e;
        setAll(e, c);
        const Audio a = run(e, 48000, events);
        double d = 0.0;
        for (std::size_t i = 1; i < a.size(); ++i) d = std::max(d, std::fabs(static_cast<double>(a[i]) - a[i - 1]));
        return d;
    };
    const double steady = largestStep({on(0, 40)});
    for (std::uint32_t at = 24000; at < 24600; at += 97) {
        assert(largestStep({on(0, 40), on(at, 40)}) < 1.5 * steady);
        assert(largestStep({on(0, 40), cc(at, 120, 0)}) < 1.5 * steady);
    }
}

void testBlockSizeDoesNotMatter()
{
    const std::vector<MidiEvent> events = {on(5, 48), on(777, 55, 80), bend(3000, 4000), off(9001, 48), cc(9500, 64, 127), off(12000, 55), cc(20000, 64, 0)};
    const auto with = [&](const std::uint32_t block) {
        Engine e;
        return run(e, 30000, events, block);
    };
    const Audio reference = with(30000);
    assert(rms(reference, 0, 9000) > 0.01);
    for (const std::uint32_t block : {1u, 37u, 64u, 512u}) assert(with(block) == reference);
}

void testEveryControlIsAudible()
{
    const std::vector<MidiEvent> events = {bend(0, 3000), on(0, 48, 70), off(30000, 48)};
    for (std::uint32_t i = 0; i < kControlCount; ++i) {
        const auto& s = kParameterSpecs[i];
        const auto with = [&](const float v) {
            Engine e;
            e.setControl(kEnvDrive, 0.3f);
            e.setControl(i, v);
            return run(e, 48000, events);
        };
        const Audio a = with(s.minimum), b = with(s.maximum);
        double d = 0.0;
        for (std::size_t k = 0; k < a.size(); ++k) d = std::max(d, std::fabs(static_cast<double>(a[k]) - b[k]));
        if (d <= 0.01) std::printf("no effect: %s\n", s.symbol);
        assert(d > 0.01);
    }
}

void testPresets()
{
    for (const auto& preset : kPresets) {
        for (std::uint32_t i = 0; i < kControlCount; ++i) assert(clampControl(i, preset.values[i]) == preset.values[i]);
        Engine e;
        setAll(e, preset.values);
        const Audio a = run(e, 144000, {on(0, 45, 110)});
        const double loud = std::max(rms(a, 0, 14400), rms(a, 48000, 72000)), top = peak(a);
        std::printf("  %-8s rms %.3f peak %.3f\n", preset.name, loud, top);
        assert(loud > 0.03 && loud < 0.25 && top < 0.7);
        Engine chord;
        setAll(chord, preset.values);
        std::vector<MidiEvent> notes;
        for (const int n : {40, 47, 52, 56, 59, 64}) notes.push_back(on(0, n, 100));
        assert(peak(run(chord, 96000, notes)) < 1.6);
    }
}

void testExtremesStayBounded()
{
    std::mt19937 rng(11);
    Engine e;
    for (int k = 0; k < 40; ++k) {
        for (std::uint32_t i = 0; i < kControlCount; ++i) {
            const auto& s = kParameterSpecs[i];
            e.setControl(i, rng() % 2 ? s.maximum : s.minimum);   // while notes sound
        }
        assert(peak(run(e, 4800, {on(0, 36 + k), off(2400, 36 + k)})) < 8.0);
    }
    for (std::uint32_t i = 0; i < kControlCount; ++i) {
        e.setControl(i, std::numeric_limits<float>::quiet_NaN());
        assert(e.control(i) == kParameterSpecs[i].defaultValue);
        e.setControl(i, 1e9f);
        assert(e.control(i) == kParameterSpecs[i].maximum);
    }
}

void testResetSilencesAndKeepsTheControls()
{
    Engine e;
    e.setControl(kHarmonic, 9.0f);
    run(e, 4800, {on(0, 48)});
    e.reset();
    assert(e.activeVoices() == 0 && e.control(kHarmonic) == 9.0f);
    assert(peak(run(e, 4800, {})) == 0.0);
    e.setSampleRate(96000.0);
    assert(e.control(kHarmonic) == 9.0f);
}

void testNoAllocationWhilePlaying()
{
    auto e = std::make_unique<Engine>();
    std::array<float, 512> l {}, r {};
    const std::array<MidiEvent, 3> events = {on(0, 40), on(100, 52), off(300, 40)};
    gAllocations = 0;
    gCounting = true;
    for (int i = 0; i < 50; ++i) e->process(l.data(), r.data(), 512, events.data(), 3);
    gCounting = false;
    assert(gAllocations == 0);
}

void testCost()
{
    const auto cost = [](const Controls& c) {
        Engine e;
        setAll(e, c);
        std::vector<MidiEvent> notes;
        for (int i = 0; i < kVoices; ++i) notes.push_back(on(0, 40 + 3 * i));
        const auto t = std::chrono::steady_clock::now();
        run(e, 96000, notes);
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count() / 2.0;
    };
    Controls worst = defaultControls();
    worst[kRate] = 200.0f;
    worst[kDrive] = 3.0f;
    worst[kFocus] = 2.0f;
    worst[kAsymmetry] = 3.0f;
    worst[kUnrest] = 4.0f;
    const double normal = cost(defaultControls()), most = cost(worst);
    std::printf("  eight voices: %.1f %% of real time by default, %.1f %% at the costliest settings\n", 100.0 * normal, 100.0 * most);
    assert(most < 1.0);
}

}  // namespace

#define RUN(test) do { if (index++ % parts == part) { test(); std::printf("ok %s\n", #test); } } while (false)

// No arguments runs everything; "k n" runs every n-th test from the k-th, to spread a slow (sanitised) run over n processes.
int main(int argc, char** argv)
{
    const int part = argc == 3 ? std::atoi(argv[1]) : 0, parts = argc == 3 ? std::max(1, std::atoi(argv[2])) : 1;
    int index = 0;
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    RUN(testTransformAgreesWithItsDefinition);
    RUN(testMatchesThePrototype);
    RUN(testChosenStepIsAccurate);
    RUN(testSmallPatternsGrowAtTheirOwnRates);
    RUN(testHarmonicChoosesTheStripes);
    RUN(testFocusRestoresTheFundamental);
    RUN(testUnrestKeepsItMoving);
    RUN(testNoSettingBlowsUp);
    RUN(testPlaysInTune);
    RUN(testBendFollowsItsChannelAndRange);
    RUN(testHighNotesDoNotAlias);
    RUN(testEnvelopeTimes);
    RUN(testAttackIsFreeOfRate);
    RUN(testEveryNoteEnds);
    RUN(testEnvelopeDissolvesThePattern);
    RUN(testVelocityAndBloomDelayThePattern);
    RUN(testSeed);
    RUN(testPedalPanicAndStealing);
    RUN(testTakingOverAVoiceDoesNotClick);
    RUN(testBlockSizeDoesNotMatter);
    RUN(testEveryControlIsAudible);
    RUN(testPresets);
    RUN(testExtremesStayBounded);
    RUN(testResetSilencesAndKeepsTheControls);
    RUN(testNoAllocationWhilePlaying);
    RUN(testCost);
    std::printf("dapple core tests passed\n");
    return 0;
}
