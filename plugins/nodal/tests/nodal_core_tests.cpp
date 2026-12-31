#include "downspout/test_assert.h"

#include "nodal_engine.hpp"
#include "nodal_kits.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <set>
#include <string>
#include <vector>

// Counts every allocation, to show that playing makes none.
static std::atomic<long> allocations {0};
#if !defined(__SANITIZE_ADDRESS__)        // the sanitizer keeps its own books
#if defined(__GNUC__)
#define KEEP_APART __attribute__((noinline))
#else
#define KEEP_APART
#endif
KEEP_APART void* operator new(const std::size_t n)
{
    ++allocations;
    if (void* p = std::malloc(n)) return p;
    throw std::bad_alloc();
}
KEEP_APART void operator delete(void* p) noexcept { std::free(p); }
KEEP_APART void operator delete(void* p, std::size_t) noexcept { std::free(p); }
#endif

using namespace downspout::nodal;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kRate = 48000.0;

struct Audio { std::vector<float> l, r; };
struct Event { double seconds; MidiMessage message; };

Event note(const double at, const int number, const int velocity = 95) { return {at, {0, 0x99, static_cast<std::uint8_t>(number), static_cast<std::uint8_t>(velocity)}}; }
Event cc(const double at, const int number, const int value) { return {at, {0, 0xB9, static_cast<std::uint8_t>(number), static_cast<std::uint8_t>(value)}}; }
Event pressure(const double at, const int number, const int value) { return {at, {0, 0xA9, static_cast<std::uint8_t>(number), static_cast<std::uint8_t>(value)}}; }

int P(const int piece, const int control) { return pieceIndex(piece, control); }
int G(const int g) { return globalIndex(g); }

// Close microphones only, nothing left to chance.
std::unique_ptr<Engine> dry(const double rate = kRate)
{
    auto e = std::make_unique<Engine>();
    for (const int g : {kRoomMix, kMics, kWander, kRingTogether}) e->setParameter(G(g), 0.0f);
    e->prepare(rate);
    return e;
}

Audio play(Engine& e, const double seconds, const std::vector<Event>& events = {}, const int block = 256, const double rate = kRate)
{
    const int frames = static_cast<int>(seconds * rate);
    Audio a {std::vector<float>(static_cast<std::size_t>(frames)), std::vector<float>(static_cast<std::size_t>(frames))};
    for (int at = 0; at < frames; at += block) {
        const int n = std::min(block, frames - at);
        std::vector<MidiMessage> now;
        for (const Event& ev : events) {
            const int f = static_cast<int>(std::lround(ev.seconds * rate));
            if (f >= at && f < at + n) { now.push_back(ev.message); now.back().frame = static_cast<std::uint32_t>(f - at); }
        }
        e.process(a.l.data() + at, a.r.data() + at, static_cast<std::uint32_t>(n), now.data(), static_cast<int>(now.size()));
    }
    return a;
}

double level(const std::vector<float>& x, const double from, const double to, const double rate = kRate)
{
    double sum = 0.0;
    const auto a = static_cast<std::size_t>(from * rate), b = std::min(x.size(), static_cast<std::size_t>(to * rate));
    for (std::size_t i = a; i < b; ++i) sum += static_cast<double>(x[i]) * x[i];
    return std::sqrt(sum / static_cast<double>(b - a));
}
double peak(const Audio& a)
{
    double p = 0.0;
    for (const auto* x : {&a.l, &a.r})
        for (const float s : *x) { assert(std::isfinite(s)); p = std::max(p, static_cast<double>(std::fabs(s))); }
    return p;
}
double difference(const Audio& a, const Audio& b)
{
    assert(a.l.size() == b.l.size());
    double d = 0.0;
    peak(a);                                                        // both have to be sound: std::max would lose a NaN
    peak(b);
    for (std::size_t i = 0; i < a.l.size(); ++i) d = std::max({d, std::fabs(static_cast<double>(a.l[i]) - b.l[i]), std::fabs(static_cast<double>(a.r[i]) - b.r[i])});
    return d;
}

double magnitude(const std::vector<float>& x, const double from, const double to, const double hz, const double rate = kRate)
{
    const auto a = static_cast<std::size_t>(from * rate), n = static_cast<std::size_t>((to - from) * rate);
    std::complex<double> sum = 0.0;
    double weight = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double h = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / static_cast<double>(n));
        sum += static_cast<double>(x[a + i]) * h * std::polar(1.0, -2.0 * kPi * hz * static_cast<double>(i) / rate);
        weight += h;
    }
    return 2.0 * std::abs(sum) / weight;
}
double strongest(const std::vector<float>& x, const double from, const double to, double low, double high, const double rate = kRate)
{
    double best = low;
    for (int pass = 0; pass < 3; ++pass) {
        const double step = (high - low) / 60.0;
        double top = -1.0;
        for (int i = 0; i <= 60; ++i) {
            const double m = magnitude(x, from, to, low + i * step, rate);
            if (m > top) { top = m; best = low + i * step; }
        }
        low = best - 1.5 * step;
        high = best + 1.5 * step;
    }
    return best;
}
double db(const double x) { return 20.0 * std::log10(x + 1.0e-30); }
double above(const std::vector<float>& x, const double from, const double to, const double hz)
{
    // Eight one-pole high-passes in a row: steep enough to keep bass out of the measurement.
    std::vector<float> y(x);
    const double c = std::exp(-2.0 * kPi * hz / kRate);
    for (int pass = 0; pass < 8; ++pass) {
        double low = 0.0;
        for (float& s : y) {
            low = c * low + (1.0 - c) * s;
            s = static_cast<float>(s - low);
        }
    }
    return level(y, from, to);
}

// The first pattern with these lines and rings in which the struck head leads.
int modeOf(const Model& m, const int across, const int rings)
{
    for (int i = 0; i < m.listed; ++i)
        if (m.across[static_cast<std::size_t>(i)] == across && m.rings[static_cast<std::size_t>(i)] == rings) return i;
    assert(false);
    return -1;
}

// ── Physics ─────────────────────────────────────────────────────────────────

void testShapesMatchPublishedFigures()
{
    // Zeros of the Bessel functions, from any table.
    const std::vector<std::array<double, 3>> zeros {{0, 1, 2.4048}, {1, 1, 3.8317}, {2, 1, 5.1356}, {0, 2, 5.5201}, {3, 1, 6.3802}, {1, 2, 7.0156}, {4, 1, 7.5883}, {2, 2, 8.4172}, {0, 3, 8.6537}};
    for (const auto& z : zeros) assert(std::fabs(skinZero(static_cast<int>(z[0]), static_cast<int>(z[1])) - z[2]) < 2.0e-4);
    assert(std::fabs(besselJ(0, 10.0) + 0.2459358) < 1.0e-4);
    assert(std::fabs(besselJ(5, 20.0) - 0.1511698) < 1.0e-4);
    // Past the table the settled form has to agree with the exact one.
    assert(std::fabs(besselJ(0, 60.0) + 0.0914718) < 1.0e-3);
    assert(std::fabs(besselJ(10, 50.0) + 0.1138478) < 3.0e-3);

    for (int m = 1; m < 90; ++m) assert(std::fabs(besselJ(m, 0.0)) < 1.0e-5);

    // Free round plate, Leissa's table for a Poisson's ratio of 0.33: number squared.
    const std::vector<std::array<double, 3>> plates {{2, 0, 5.253}, {0, 1, 9.084}, {3, 0, 12.23}, {1, 1, 20.52}, {4, 0, 21.6}, {5, 0, 33.1}, {2, 1, 35.25}, {0, 2, 38.55}, {1, 2, 59.86}};
    for (const auto& p : plates) {
        const double n = plateNumber(static_cast<int>(p[0]), static_cast<int>(p[1]));
        assert(std::fabs(n * n / p[2] - 1.0) < 0.09);
    }
}

void testDrumsAreTunedLikeDrums()
{
    auto m = std::make_unique<Model>();
    const auto pitch = [&](const std::vector<std::pair<int, float>>& changes) {
        std::array<float, kPieceParams> v;
        for (int c = 0; c < kPieceParams; ++c) v[static_cast<std::size_t>(c)] = defaultValue(P(kTom1, c));
        for (const auto& [c, x] : changes) v[static_cast<std::size_t>(c)] = x;
        buildModel(kTom1, v.data(), kRate, *m);
        return m->pitch;
    };
    // Sizes and pitches of ordinary drums.
    buildModel(kKick, defaultValues().data() + P(kKick, 0), kRate, *m);
    assert(m->pitch > 35.0 && m->pitch < 75.0);
    buildModel(kSnare, defaultValues().data() + P(kSnare, 0), kRate, *m);
    assert(m->pitch > 160.0 && m->pitch < 240.0);
    assert(pitch({}) > 130.0 && pitch({}) < 200.0);

    // A skin in a vacuum would be higher: the air weighs on it.
    const double a = 0.127, vacuum = 2.4048 / (2.0 * kPi * a) * std::sqrt(1150.0 / 0.32);
    assert(pitch({{kShell, 2.0f}}) < 0.92 * vacuum);
    assert(pitch({{kShell, 2.0f}}) > 0.60 * vacuum);
    // Four times the tension is an octave when nothing else pushes back.
    const double low = pitch({{kShell, 2.0f}, {kTension, 1000.0f}}), high = pitch({{kShell, 2.0f}, {kTension, 4000.0f}});
    assert(std::fabs(high / low - 2.0) < 0.02);
    // Bigger is lower, tighter is higher, and a tighter lower head lifts the pair.
    assert(pitch({{kSize, 40.0f}}) < 0.75 * pitch({}));
    assert(pitch({{kLowerHead, 3.0f}}) > 1.05 * pitch({{kLowerHead, 0.5f}}));

    // A kettledrum: air loading pulls the patterns with lines towards whole-number ratios, 1 : 1.5 : 2 (Rossing).
    std::array<float, kPieceParams> v;
    Values orchestra = defaultValues();
    applyKit(5, orchestra);
    for (int c = 0; c < kPieceParams; ++c) v[static_cast<std::size_t>(c)] = orchestra[static_cast<std::size_t>(P(kFloor, c))];
    buildModel(kFloor, v.data(), kRate, *m);
    const auto hz = [&](const int across) { return static_cast<double>(m->hz[static_cast<std::size_t>(modeOf(*m, across, 1))]); };
    assert(std::fabs(hz(2) / hz(1) - 1.5) < 0.06);
    assert(std::fabs(hz(3) / hz(1) - 2.0) < 0.10);
}

void testRenderedPitchIsTheModelsPitch()
{
    for (const double rate : {44100.0, 48000.0, 96000.0})
        for (const int p : {kKick, kSnare, kTom1, kTom2, kFloor}) {
            auto e = dry(rate);
            e->setParameter(P(p, kDrop), 0.0f);
            e->setParameter(P(p, kWires), 0.0f);
            e->setParameter(P(p, kDamping), 0.0f);
            e->setParameter(P(p, kSpot), 0.0f);
            const Audio a = play(*e, 0.6, {note(0.01, static_cast<int>(defaultValue(P(p, kNote))))}, 256, rate);
            const double hz = e->model(p).pitch;
            assert(std::fabs(1200.0 * std::log2(strongest(a.l, 0.03, 0.5, 0.94 * hz, 1.06 * hz, rate) / hz)) < 4.0);
        }
}

// ── Where it is hit ─────────────────────────────────────────────────────────

void testTheSpotChoosesThePatterns()
{
    auto m = std::make_unique<Model>();
    buildModel(kTom1, defaultValues().data() + P(kTom1, 0), kRate, *m);
    std::vector<float> g(kMaxModes);
    const auto moved = [&](const int across, const int rings) { return std::fabs(static_cast<double>(g[static_cast<std::size_t>(modeOf(*m, across, rings))])); };
    strikeAt(kTom1, *m, 0.0, 0.6, 0.004, g.data());
    for (int across = 1; across < 6; ++across) assert(moved(across, 1) < 1.0e-6 * moved(0, 1));      // every line passes through the middle
    strikeAt(kTom1, *m, 2.4048 / 5.5201, 0.6, 0.004, g.data());
    assert(moved(0, 2) < 0.002 * moved(0, 1));                                                        // on that pattern's own ring
    strikeAt(kTom1, *m, 0.6, m->axis[static_cast<std::size_t>(modeOf(*m, 1, 1))] + 0.5 * kPi, 0.004, g.data());
    assert(moved(1, 1) < 1.0e-6 * moved(0, 1));                                                       // on its line

    // And in the sound: further out, the lines take over from the rings.
    const auto lean = [&](const float spot) {
        auto e = dry();
        e->setParameter(P(kTom1, kSpot), spot);
        e->setParameter(P(kTom1, kDrop), 0.0f);
        const Audio a = play(*e, 0.4, {note(0.0, 48)});
        const Model& t = e->model(kTom1);
        return db(magnitude(a.l, 0.01, 0.2, t.hz[static_cast<std::size_t>(modeOf(t, 1, 1))])) - db(magnitude(a.l, 0.01, 0.2, t.hz[static_cast<std::size_t>(modeOf(t, 0, 1))]));
    };
    assert(lean(0.7f) > lean(0.0f) + 12.0);
}

void testNodeLevels()
{
    for (int n = 0; n < kNodes - 1; ++n) {
        const auto s = static_cast<std::size_t>(n);
        const auto render = [&](const float amount) {
            auto e = dry();
            for (int i = 0; i < kNodes; ++i) e->setParameter(P(kTom2, kNode1 + i), i == n ? amount : 0.0f);
            e->setParameter(P(kTom2, kDrop), 0.0f);
            e->setParameter(P(kTom2, kSpot), 0.5f);
            const Audio a = play(*e, 0.5, {note(0.0, 45)});
            const Model& m = e->model(kTom2);
            return std::pair {magnitude(a.l, 0.02, 0.3, m.hz[static_cast<std::size_t>(modeOf(m, kSkinNodes[s][0], kSkinNodes[s][1]))]), level(a.l, 0.0, 0.5)};
        };
        const auto on = render(1.0f), half = render(0.5f), off = render(0.0f);
        assert(on.first > 1.0e-5);
        assert(off.first < 0.05 * on.first);
        assert(std::fabs(half.first / on.first - 0.5) < 0.12);             // the stick itself is always there
    }
    // A metal's levels are for bands.
    auto quiet = dry(), full = dry();
    quiet->setParameter(P(kCrash, kNode1 + 6), 0.0f);
    quiet->setParameter(P(kCrash, kNode1 + 7), 0.0f);
    assert(above(play(*quiet, 1.0, {note(0.0, 49)}).l, 0.1, 1.0, 9000.0) < 0.7 * above(play(*full, 1.0, {note(0.0, 49)}).l, 0.1, 1.0, 9000.0));
}

// ── Behaviour ───────────────────────────────────────────────────────────────

void testHardHitsStartSharpAndFall()
{
    const auto start = [&](const float drop, const int velocity) {
        auto e = dry();
        e->setParameter(P(kFloor, kDrop), drop);
        e->setParameter(P(kFloor, kSpot), 0.0f);
        e->setParameter(G(kDynamics), 1.0f);
        const Audio a = play(*e, 0.5, {note(0.0, 41, velocity)});
        const double hz = e->model(kFloor).pitch;
        return 1200.0 * std::log2(strongest(a.l, 0.01, 0.09, 0.8 * hz, 1.6 * hz) / hz);
    };
    assert(start(0.7f, 127) > start(0.0f, 127) + 60.0);
    assert(start(0.7f, 127) > start(0.7f, 30) + 60.0);
}

void testCymbalsBloom()
{
    const auto climb = [&](const float bloom, const int velocity) {
        auto e = dry();
        e->setParameter(P(kCrash, kBloom), bloom);
        e->setParameter(P(kCrash, kBeater), 0.15f);
        e->setParameter(G(kDynamics), 1.0f);
        const Audio a = play(*e, 1.0, {note(0.0, 49, velocity)});
        return db(above(a.l, 0.15, 0.4, 4000.0)) - db(level(a.l, 0.0, 0.05));
    };
    assert(climb(1.0f, 110) > climb(0.0f, 110) + 6.0);          // energy arrives up there after the hit
    assert(climb(1.0f, 120) > climb(1.0f, 30) + 6.0);           // and much more of it when hit hard
}

void testRollsBuildAndRingingSoundsCanBeBent()
{
    auto once = dry(), roll = dry();
    std::vector<Event> hits;
    for (int i = 0; i < 24; ++i) hits.push_back(note(0.05 * i, 49, 50));
    assert(level(play(*roll, 1.3, hits).l, 1.2, 1.3) > 2.0 * level(play(*once, 1.3, {note(1.15, 49, 50)}).l, 1.2, 1.3));

    // Turning Tension while the drum rings moves the sound that is there, without a click.
    auto e = dry();
    e->setParameter(P(kTom1, kRing), 4.0f);
    e->setParameter(P(kTom1, kDamping), 0.0f);
    e->setParameter(P(kTom1, kSpot), 0.0f);
    e->setParameter(P(kTom1, kDrop), 0.0f);
    play(*e, 0.25, {note(0.0, 48)});
    const double before = e->model(kTom1).pitch;
    const float tension = e->parameter(P(kTom1, kTension));
    float last = 0.0f;
    double jump = 0.0;
    for (int i = 0; i < 100; ++i) {
        e->setParameter(P(kTom1, kTension), tension * (1.0f + 0.01f * static_cast<float>(i + 1)));
        const Audio a = play(*e, 128.0 / kRate, {}, 128);
        for (const float s : a.l) { jump = std::max(jump, static_cast<double>(std::fabs(s - last))); last = s; }
    }
    const Audio a = play(*e, 0.4);
    const double after = e->model(kTom1).pitch, now = level(a.l, 0.0, 0.1);
    assert(std::fabs(after / before - std::sqrt(2.0)) < 0.02);   // twice the tension
    assert(now > 1.0e-3);
    assert(std::fabs(1200.0 * std::log2(strongest(a.l, 0.02, 0.38, 0.95 * after, 1.05 * after) / after)) < 5.0);
    assert(jump < 0.12);                                         // a sine this loud at 1 kHz moves about that much a sample
}

void testPiecesSetEachOtherRinging()
{
    const auto ring = [&](const float sympathy, const int hit) {
        auto e = dry();
        e->setParameter(G(kRingTogether), sympathy);
        e->setParameter(P(kKick, kLevel), -40.0f);
        e->setParameter(P(kFloor, kLevel), 12.0f);
        for (const int p : {kSnare, kTom1, kTom2}) e->setParameter(P(p, kLevel), -40.0f);
        return level(play(*e, 1.0, {note(0.0, hit)}).l, 0.1, 0.6);
    };
    assert(ring(0.0f, 36) == 0.0);
    assert(ring(0.5f, 36) > 1.0e-4);
    assert(ring(1.0f, 36) > 1.5 * ring(0.5f, 36));
}

// However it is set, nothing may run away: after the last hit every kit has to die down.
void testNothingRunsAway()
{
    for (int k = 0; k < kitCount(); ++k)
        for (const bool extreme : {false, true}) {
            Values v = defaultValues();
            applyKit(k, v);
            auto e = std::make_unique<Engine>();
            for (int i = 0; i < kValueCount; ++i) e->setParameter(i, v[static_cast<std::size_t>(i)]);
            e->setParameter(G(kRingTogether), 1.0f);
            if (extreme)
                for (int p = 0; p < kPieces; ++p) {
                    e->setParameter(P(p, kDamping), 0.0f);
                    e->setParameter(P(p, kRing), 4.0f);
                    e->setParameter(P(p, isSkin(p) ? static_cast<int>(kDrop) : static_cast<int>(kBloom)), 1.0f);
                    e->setParameter(P(p, isSkin(p) ? static_cast<int>(kWires) : static_cast<int>(kRivets)), 1.0f);
                    for (int n = 0; n < kNodes; ++n) e->setParameter(P(p, kNode1 + n), 2.0f);
                    if (isSkin(p)) e->setParameter(P(p, kTension), 2000.0f);       // drums tuned alike answer each other most
                    if (isSkin(p)) e->setParameter(P(p, kSize), 45.0f);
                }
            e->prepare(kRate);
            std::vector<Event> hits;
            for (int i = 0; i < 60; ++i) hits.push_back(note(0.03 * i, static_cast<int>(defaultValue(P(i % kPieces, kNote))), 127));
            const Audio loud = play(*e, 2.0, hits);
            assert(peak(loud) <= 1.0);
            assert(level(loud.l, 0.2, 1.8) > 0.01);
            const auto energy = [&] { double sum = 0.0; for (int p = 0; p < kPieces; ++p) sum += e->parameter(kStatusStart + kStatusActivity + p); return sum; };
            const double then = energy();
            play(*e, 3.0);
            const double later = energy();
            play(*e, 9.0);
            // At the extremes a metal's low patterns go on feeding its high ones for seconds, so the middle reading may be the top.
            assert(energy() < 0.35 * std::max(then, later));
            for (int p = 0; p < kSkins; ++p) assert(e->parameter(kStatusStart + kStatusActivity + p) < 0.01f);   // the only ones that hear the rest
        }
}

void testHatPedalAndChokes()
{
    const auto tail = [&](const std::vector<Event>& events) { auto e = dry(); return level(play(*e, 1.2, events).l, 0.7, 1.1); };
    const double open = tail({note(0.0, 46)});
    assert(tail({note(0.0, 42)}) < 0.02 * open);                       // closed
    assert(tail({note(0.0, 46), note(0.4, 44, 60)}) < 0.05 * open);    // the foot closes an open one
    assert(tail({cc(0.0, 4, 1), note(0.01, 42)}) > 0.3 * open);        // with a pedal, the pedal decides, not the note
    assert(tail({cc(0.0, 4, 127), note(0.01, 46)}) < 0.02 * open);
    assert(tail({cc(0.0, 4, 1), note(0.01, 46), cc(0.4, 4, 127)}) < 0.05 * open);
    assert(tail({cc(0.0, 4, 0), note(0.01, 46)}) > 0.9 * open);        // a pedal that only ever says 0 is not there

    const double crash = tail({note(0.0, 49)});
    assert(tail({note(0.0, 49), pressure(0.3, 49, 127)}) < 0.02 * crash);
    assert(tail({note(0.0, 49), pressure(0.3, 49, 127), pressure(0.31, 49, 0)}) > 0.15 * crash);   // only touched
    assert(tail({note(0.0, 49), cc(0.3, 123, 0)}) == 0.0);
}

void testNoteMap()
{
    auto e = dry();
    // The General MIDI drum notes, written out here on purpose rather than read from the code.
    const std::vector<std::pair<int, int>> general {{35, kKick}, {36, kKick}, {37, kSnare}, {38, kSnare}, {40, kSnare}, {41, kFloor}, {43, kFloor}, {45, kTom2}, {47, kTom2},
        {48, kTom1}, {50, kTom1}, {42, kHat}, {44, kHat}, {46, kHat}, {49, kCrash}, {57, kCrash}, {51, kRide}, {53, kRide}, {59, kRide}, {52, kSpare}, {55, kSpare}};
    std::set<int> used;
    for (const auto& [n, piece] : general) {
        assert(e->targetOf(n).piece == piece);
        used.insert(n);
        e->reset();
        assert(level(play(*e, 0.1, {note(0.0, n)}).l, 0.0, 0.1) > 1.0e-3);
    }
    for (const int n : {39, 54, 56, 60, 75, 0, 127}) {
        assert(used.count(n) == 0 && e->targetOf(n).piece == -1);
        e->reset();
        assert(peak(play(*e, 0.1, {note(0.0, n)})) == 0.0);
    }
    e->setParameter(P(kTom1, kNote), 60.0f);
    assert(e->targetOf(60).piece == kTom1);
    e->setParameter(G(kNoteMap), 1.0f);
    assert(e->targetOf(60).piece == kTom1);
    assert(e->targetOf(35).piece == -1);
    // The parts of one piece sound different.
    const auto hit = [&](const int n) { auto x = dry(); return play(*x, 0.4, {note(0.0, n)}); };
    assert(difference(hit(38), hit(40)) > 0.02);
    assert(difference(hit(38), hit(37)) > 0.02);
    assert(difference(hit(51), hit(53)) > 0.005);
    assert(difference(hit(51), hit(59)) > 0.005);
}

void testPlaceFromAnElectronicKit()
{
    const auto spot = [&](const std::vector<Event>& events, const int piece) { auto e = dry(); play(*e, 0.1, events); return e->parameter(kStatusStart + kStatusSpot + piece); };
    assert(std::fabs(spot({note(0.01, 38)}, kSnare) - defaultValue(P(kSnare, kSpot))) < 1.0e-6);
    assert(spot({cc(0.0, 16, 127), note(0.01, 38)}, kSnare) > 0.9f);
    assert(std::fabs(spot({cc(0.0, 17, 127), note(0.01, 38)}, kSnare) - defaultValue(P(kSnare, kSpot))) < 1.0e-6);
    assert(spot({cc(0.0, 17, 127), note(0.01, 51)}, kRide) > 0.9f);
    assert(spot({cc(0.0, 18, 127), note(0.01, 41)}, kFloor) > 0.9f);
}

void testDynamicsAndWander()
{
    const auto loud = [&](const float dynamics, const int velocity) { auto e = dry(); e->setParameter(G(kDynamics), dynamics); return level(play(*e, 0.3, {note(0.0, 45, velocity)}).l, 0.0, 0.3); };
    double last = 0.0;
    for (const int v : {10, 40, 70, 100, 127}) { const double l = loud(1.0f, v); assert(l > 1.2 * last); last = l; }
    assert(std::fabs(loud(0.0f, 20) / loud(0.0f, 127) - 1.0) < 1.0e-4);

    const auto pair = [&](const float wander) {
        auto e = dry();
        e->setParameter(G(kWander), wander);
        const Audio a = play(*e, 6.0, {note(0.0, 48), note(3.0, 48)});
        double d = 0.0;
        for (int i = 0; i < 9600; ++i) d = std::max(d, std::fabs(static_cast<double>(a.l[static_cast<std::size_t>(i)]) - a.l[static_cast<std::size_t>(i + 144000)]));
        return d;
    };
    assert(pair(0.0f) < 1.0e-3);
    assert(pair(0.5f) > 0.02);
}

// Every control has to be heard, on every piece.
void testEveryControlChangesTheSound()
{
    const auto render = [&](const int piece, const int changed, const float value) {
        auto e = std::make_unique<Engine>();
        e->setParameter(G(kWander), 0.0f);
        e->setParameter(G(kRoomMix), 0.3f);
        if (piece == kHat) e->setParameter(P(kHat, kOpen), 0.6f);
        // An ordinary setting in which each control has something to do.
        if (isSkin(piece)) e->setParameter(P(piece, kWires), 0.3f);
        else e->setParameter(P(piece, kRivets), 0.3f);
        if (changed >= 0) e->setParameter(changed, value);
        e->prepare(kRate);
        const int n = piece == kHat ? 46 : static_cast<int>(e->parameter(P(piece, kNote)));
        return play(*e, 0.35, {note(0.0, n, 110)});
    };
    for (int p = 0; p < kPieces; ++p) {
        const Audio plain = render(p, -1, 0.0f);
        for (int c = 0; c < kPieceParams; ++c) {
            if (c == kNote) continue;                                   // testNoteMap
            const ControlSpec& s = valueSpec(P(p, c));
            const float now = p == kHat && c == kOpen ? 0.6f : defaultValue(P(p, c));
            const float other = std::fabs(toNormalized(s, now) - 1.0f) > 0.4f ? s.maximum : s.minimum;
            // A two-headed shell is the only one with a lower head, so both ends are tried.
            const double d = std::max(difference(plain, render(p, P(p, c), other)), difference(plain, render(p, P(p, c), s.minimum)));
            const bool single = c == kLowerHead && isSkin(p) && defaultValue(P(p, kShell)) != 0.0f;
            if (!single && d < 1.0e-4) { std::printf("%s does nothing (%g)\n", valueName(P(p, c)).c_str(), d); assert(false); }
        }
    }
    for (int g = 0; g < kGlobalCount; ++g) {
        if (g == kNoteMap) continue;
        const ControlSpec& s = kGlobalSpecs[static_cast<std::size_t>(g)];
        const Audio plain = render(kFloor, -1, 0.0f);
        assert(std::max(difference(plain, render(kFloor, G(g), s.minimum)), difference(plain, render(kFloor, G(g), s.maximum))) > 1.0e-4);
    }
}

void testExtremesStayFinite()
{
    // Every place on every piece, the exact middle and the exact edge included.
    for (int p = 0; p < kPieces; ++p) {
        auto e = dry();
        for (const float spot : {0.0f, 1.0e-6f, 0.5f, 1.0f}) {
            e->setParameter(P(p, kSpot), spot);
            assert(peak(play(*e, 0.05, {note(0.0, p == kHat ? 46 : static_cast<int>(defaultValue(P(p, kNote))))})) > 0.01);
        }
    }
    std::uint32_t r = 99;
    const auto random = [&] { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return static_cast<float>(r % 10001) / 10000.0f; };
    for (int round = 0; round < 14; ++round) {
        const double rate = std::array<double, 7> {{8000, 22050, 44100, 48000, 88200, 96000, 192000}}[static_cast<std::size_t>(round % 7)];
        auto e = std::make_unique<Engine>();
        for (int i = 0; i < kGlobalStart; ++i) {
            if (i % kPieceParams == kNote) continue;
            const float n = round < 7 ? random() : std::round(random());        // second time round, only the ends
            e->setParameter(i, fromNormalized(valueSpec(i), n));
        }
        e->setParameter(G(kRoomSize), round % 2 == 0 ? 2.0f : 40.0f);
        e->setParameter(G(kWalls), 1.0f);
        e->setParameter(G(kRoomMix), 1.0f);
        e->setParameter(G(kRingTogether), 1.0f);
        e->prepare(rate);
        std::vector<Event> hits;
        for (int i = 0; i < 18; ++i) hits.push_back(note(0.02 * i, static_cast<int>(defaultValue(P(i % kPieces, kNote))), 127));
        for (int sweep = 0; sweep < 8; ++sweep) {
            for (int k = 0; k < 20; ++k) {
                const int i = static_cast<int>(random() * static_cast<float>(kGlobalStart - 1));
                if (i % kPieceParams != kNote) e->setParameter(i, fromNormalized(valueSpec(i), random()));
            }
            assert(peak(play(*e, 0.05, sweep == 0 ? hits : std::vector<Event> {}, 64, rate)) <= 1.0);
        }
    }
    auto e = dry();
    e->setParameter(P(kKick, kSize), NAN);
    e->setParameter(P(kKick, kTension), INFINITY);
    e->setParameter(-1, 1.0f);
    e->setParameter(kParameterCount + 5, 1.0f);
    assert(e->parameter(P(kKick, kSize)) == kSkinSpecs[kSize].defaultValue);
    peak(play(*e, 0.1, {note(0.0, 36)}));
}

// ── Living in a host ────────────────────────────────────────────────────────

void testBufferSizeAndRepeatsChangeNothing()
{
    const std::vector<Event> tune {note(0.0, 36), note(0.0011, 42), note(0.1003, 38, 120), note(0.21, 46), note(0.3177, 49), note(0.35, 44), note(0.4, 51), cc(0.5, 4, 40)};
    for (const bool room : {false, true}) {
        const auto render = [&](const int block) {
            auto e = std::make_unique<Engine>();
            if (!room) { e->setParameter(G(kRoomMix), 0.0f); e->setParameter(G(kMics), 0.0f); }
            e->prepare(kRate);
            return play(*e, 0.8, tune, block);
        };
        const Audio a = render(256);
        // The pieces match to the last bit. In the room, echoes add up in another order, which moves the last bit only.
        for (const int block : {1, 17, 64, 1024}) assert(difference(a, render(block)) <= (room ? 1.0e-6 : 0.0));
    }
    // Reset and start again: the same again.
    auto e = std::make_unique<Engine>();
    e->prepare(kRate);
    const Audio first = play(*e, 0.8, tune);
    e->reset();
    assert(difference(first, play(*e, 0.8, tune)) == 0.0);
}

void testHostActivationKeepsTheKit()
{
    auto e = std::make_unique<Engine>();
    e->prepare(kRate);
    Values v = defaultValues();
    applyKit(4, v);
    for (int i = 0; i < kValueCount; ++i) e->setParameter(i, v[static_cast<std::size_t>(i)]);
    e->reset();
    e->prepare(96000.0);
    e->prepare(kRate);
    for (int i = 0; i < kValueCount; ++i) assert(e->parameter(i) == clampValue(valueSpec(i), v[static_cast<std::size_t>(i)]));
}

void testPanelHits()
{
    auto e = dry();
    e->setParameter(kStrikeStart + kTom1, 7.0f);                      // a count that came back with the project
    assert(peak(play(*e, 0.1)) == 0.0);
    e->setParameter(kPanelStart + kPanelSpot, 0.8f);
    e->setParameter(kPanelStart + kPanelForce, 0.9f);
    e->setParameter(kStrikeStart + kTom1, 8.0f);
    assert(peak(play(*e, 0.1)) > 0.05);
    assert(std::fabs(e->parameter(kStatusStart + kStatusSpot + kTom1) - 0.8f) < 1.0e-6f);
    assert(e->parameter(kStatusStart + kStatusActivity + kTom1) > 0.0f);
    assert(e->parameter(kStatusStart + kStatusActivity + kSnare) == 0.0f);
    e->setParameter(kDampAll, 0.0f);
    play(*e, 0.01);
    e->setParameter(kDampAll, 1.0f);
    assert(peak(play(*e, 0.1)) == 0.0);
}

// A host that reopens a project while audio runs sends every setting, the old hit counts among them.
void testRestoringIntoARunningPluginPlaysNothing()
{
    auto e = dry();
    play(*e, 0.1);
    for (int i = 0; i < kGlobalStart; ++i) e->setParameter(i, defaultValue(i));
    play(*e, 0.02);                                                    // the counts may arrive a few blocks later
    for (int p = 0; p < kPieces; ++p) e->setParameter(kStrikeStart + p, 5.0f);
    assert(peak(play(*e, 0.3)) == 0.0);
    e->setParameter(kStrikeStart + kSnare, 6.0f);                      // and the next press is a press
    assert(peak(play(*e, 0.1)) > 0.05);
}

void testParametersAndKits()
{
    std::set<std::string> symbols, names;
    for (int i = 0; i < kValueCount; ++i) {
        const ControlSpec& s = valueSpec(i);
        assert(symbols.insert(valueSymbol(i)).second);
        assert(names.insert(valueName(i)).second);
        assert(s.minimum < s.maximum);
        assert(defaultValue(i) >= s.minimum && defaultValue(i) <= s.maximum);
        assert(!valueText(i, defaultValue(i)).empty());
        for (const float n : {0.0f, 0.3f, 1.0f}) assert(std::fabs(toNormalized(s, fromNormalized(s, n)) - n) < (s.curve == Curve::Integer ? 0.51f : 1.0e-4f));
    }
    assert(kValueCount == 208 && kParameterCount == 252);              // saved projects count on these

    // Each kit is its own, and no piece in it is silent or out of proportion.
    std::vector<Audio> kits;
    for (int k = 0; k < kitCount(); ++k) {
        Values v = defaultValues();
        v[static_cast<std::size_t>(P(kKick, kNote))] = 60.0f;
        applyKit(k, v);
        assert(v[static_cast<std::size_t>(P(kKick, kNote))] == 60.0f); // a kit never moves the notes
        auto e = dry();
        for (int i = 0; i < kGlobalStart; ++i)
            if (i % kPieceParams != kNote) e->setParameter(i, v[static_cast<std::size_t>(i)]);
        e->prepare(kRate);
        for (int p = 0; p < kPieces; ++p) {
            e->reset();
            const double top = peak(play(*e, 1.5, {note(0.0, p == kHat ? 46 : static_cast<int>(defaultValue(P(p, kNote))))}));
            if (!(top > 0.10 && top < 0.80)) { std::printf("%s %s peak %.3f\n", kitName(k), kPieceNames[static_cast<std::size_t>(p)], top); assert(false); }
        }
        e->reset();
        kits.push_back(play(*e, 0.5, {note(0.0, 36), note(0.1, 38), note(0.2, 49)}));
        for (int other = 0; other < k; ++other) assert(difference(kits[static_cast<std::size_t>(other)], kits.back()) > 0.02);
    }
}

void testPlayingAllocatesNothing()
{
    auto e = std::make_unique<Engine>();
    e->prepare(kRate);
    std::vector<float> l(512), r(512);
    std::vector<MidiMessage> all;
    for (int p = 0; p < kPieces; ++p) all.push_back({static_cast<std::uint32_t>(p * 40), 0x99, static_cast<std::uint8_t>(defaultValue(P(p, kNote))), 110});
    Values v = defaultValues();
    applyKit(8, v);
    const long before = allocations.load();
    for (int i = 0; i < 40; ++i) {
        if (i == 10) for (int k = 0; k < kValueCount; ++k) e->setParameter(k, v[static_cast<std::size_t>(k)]);
        e->process(l.data(), r.data(), 512, all.data(), i % 10 == 0 ? kPieces : 0);
    }
    assert(allocations.load() == before);
}

void testCostIncludingTheTail()
{
    const auto cost = [](Engine& e, const double seconds, const std::vector<MidiMessage>& hits, const int every) {
        std::vector<float> l(256), r(256);
        const int blocks = static_cast<int>(seconds * kRate / 256.0);
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < blocks; ++i) e.process(l.data(), r.data(), 256, hits.data(), every > 0 && i % every == 0 ? static_cast<int>(hits.size()) : 0);
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / (blocks * 256.0 / kRate);
    };
    std::vector<MidiMessage> all;
    for (int p = 0; p < kPieces; ++p) all.push_back({0, 0x99, static_cast<std::uint8_t>(defaultValue(P(p, kNote))), 120});
    auto e = std::make_unique<Engine>();
    e->prepare(kRate);
    const double busy = cost(*e, 4.0, all, 40), dying = cost(*e, 20.0, all, 0);
    play(*e, 40.0);
    const double idle = cost(*e, 4.0, all, 0);
    std::printf("cost: busy %.1f %%, dying away %.1f %%, silent %.2f %% of real time\n", 100.0 * busy, 100.0 * dying, 100.0 * idle);
    assert(e->awakeModes() == 0);
    assert(dying < 1.3 * busy);
    assert(idle < 0.25 * busy);
#if defined(__OPTIMIZE__) && !defined(__SANITIZE_ADDRESS__)
    assert(busy < 0.6);
#endif
}

}  // namespace

int main(int argc, char** argv)
{
    const std::string only = argc > 1 ? argv[1] : "";                  // name one test to run it alone
    int ran = 0;
    std::setvbuf(stdout, nullptr, _IOLBF, 0);                          // so a failed assert does not swallow the lines before it
    prepareTables();
#define RUN(test) do { if (only.empty() || only == #test) { test(); ++ran; std::printf("ok %s\n", #test); } } while (false)
    RUN(testShapesMatchPublishedFigures);
    RUN(testDrumsAreTunedLikeDrums);
    RUN(testRenderedPitchIsTheModelsPitch);
    RUN(testTheSpotChoosesThePatterns);
    RUN(testNodeLevels);
    RUN(testHardHitsStartSharpAndFall);
    RUN(testCymbalsBloom);
    RUN(testRollsBuildAndRingingSoundsCanBeBent);
    RUN(testPiecesSetEachOtherRinging);
    RUN(testNothingRunsAway);
    RUN(testHatPedalAndChokes);
    RUN(testNoteMap);
    RUN(testPlaceFromAnElectronicKit);
    RUN(testDynamicsAndWander);
    RUN(testEveryControlChangesTheSound);
    RUN(testExtremesStayFinite);
    RUN(testBufferSizeAndRepeatsChangeNothing);
    RUN(testHostActivationKeepsTheKit);
    RUN(testPanelHits);
    RUN(testRestoringIntoARunningPluginPlaysNothing);
    RUN(testParametersAndKits);
    RUN(testPlayingAllocatesNothing);
    RUN(testCostIncludingTheTail);
    assert(ran > 0);
    std::puts("nodal core tests passed");
    return 0;
}
