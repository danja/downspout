#include "downspout/test_assert.h"
#include "paddy.hpp"
#include <cassert>
#include <chrono>
#include <numeric>
#include <iostream>

using namespace paddy;
using Audio = std::vector<float>;

Audio render(Engine& engine, int frames, int block = 256)
{
    Audio l(frames), r(frames);
    for (int i = 0; i < frames; i += block)
        engine.render(l.data() + i, r.data() + i, std::min(frames - i, block));
    for (auto& channel : {&l, &r})
        for (float sample : *channel)
            assert(std::isfinite(sample) && std::abs(sample) <= 1);
    return l;
}

double energy(const Audio& x)
{
    return std::inner_product(x.begin(), x.end(), x.begin(), 0.);
}

void mirror(int sr)
{
    Engine e;
    e.set(Rise, .5);
    e.set(Ring, .5);
    e.set(Strike, 0);
    e.set(Space, 0);
    e.prepare(sr);
    e.midi(144, 69, 100);
    e.midi(128, 69, 0);
    auto a = render(e, sr, 37);
    assert(std::abs(a[sr / 2]) > .1);
    for (int i = sr / 100; i < sr / 2; ++i)
        assert(std::abs(a[i] - a[sr - i]) < .00002);
    e.reset();
    e.midi(144, 69, 100);
    assert(a == render(e, sr, 1024));
}

void pitchAndDecay()
{
    Engine e;
    for (unsigned i = HumLevel; i < Audition; i += 3)
        e.set(i, i == PrimeLevel ? 100 : 0);
    e.set(Width, 100);
    e.set(Rise, 0);
    e.set(Ring, 1);
    e.set(Space, 0);
    e.set(Strike, 0);
    e.set(Focus, 100);
    e.prepare(48000);
    e.midi(144, 69, 127);
    const auto x = render(e, 24000);
    // Hard left is the lower prime. Check every sample of its measured free response.
    const double hz = 440 * 2891.8 / 2894.95;
    for (unsigned j = 0; j < x.size(); ++j) {
        const double seconds = j / 48000.;
        const double decay = std::pow(.001, seconds * 2891.8 * 3 / (1487.6 * 2));
        const double expected = std::tanh(.5 * std::pow(10., -.6) * decay
                                         * std::cos(2 * std::acos(-1.) * hz * seconds));
        assert(std::abs(x[j] - expected) < .00002);
    }
}

void controls()
{
    auto sound = [](unsigned id, float value) {
        Engine e;
        e.set(Rise, .05);
        e.set(Ring, .7);
        e.set(id, value);
        e.prepare(48000);
        e.midi(144, 63, 66);
        return render(e, 24000);
    };
    const auto reference = sound(Output, specs[Output].initial);
    for (unsigned i = 0; i < Audition; ++i) {
        if (i == Gate || i == Release)
            continue;
        const auto& s = specs[i];
        assert(sound(i, s.initial == s.maximum ? s.minimum : s.maximum) != reference);
        assert(sanitize(i, NAN) == specs[i].initial);
        assert(sanitize(i, -1e6f) == specs[i].minimum);
    }
}

void heldNotes()
{
    Engine e;
    e.set(Gate, 1);
    e.set(Rise, .1);
    e.set(Space, 0);
    e.set(Release, .01);
    e.prepare(48000);
    e.midi(144, 60, 110);
    render(e, 2400);
    e.midi(144, 60, 0);
    render(e, 1200);
    assert(energy(render(e, 4800)) == 0);
    e.midi(176, 64, 127);
    e.midi(144, 60, 110);
    e.midi(144, 60, 110);
    e.midi(128, 60, 0);
    assert(energy(render(e, 5000)) > .1 && e.get(Voices) == 2);
    e.midi(176, 64, 0);
    render(e, 1500);
    assert(e.get(Voices) == 1);
    e.midi(176, 123, 0);
    render(e, 1500);
    assert(e.get(Voices) == 0);
}

void longDecay()
{
    Engine e;
    e.prepare(48000);
    e.set(Rise, 0);
    e.set(Ring, 30);
    for (int key = 48; key < 64; ++key)
        e.midi(144, key, 100);
    auto start = std::chrono::steady_clock::now();
    const auto chord = render(e, 48000 * 4);
    auto elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start);
    assert(e.get(Voices) == 16 && energy(chord) > 1);
    std::cout << "16 voices, 4 seconds at 48 kHz rendered in " << elapsed.count() << " s\n";

    e.reset();
    e.set(Ring, .1f);
    e.audition();
    assert(energy(render(e, 24000)) > 0);
    for (int i = 0; i < 30; ++i)
        render(e, 48000);
    assert(e.get(Voices) == 0 && energy(render(e, 48000)) == 0);
}

void extremes()
{
    Engine e;
    for (int rate : {44100, 48000, 96000}) {
        for (unsigned i = 0; i < Audition; ++i)
            e.set(i, specs[i].maximum);
        e.set(Rise, .01);
        e.prepare(rate);
        for (int key = 0; key < 128; ++key) {
            e.set(Transpose, key % 2 ? -48 : 48);
            e.set(Beating, key * 1200.f / 127);
            e.midi(144, key, 127);
            render(e, 257);
        }
        assert(e.get(Voices) <= 16 && energy(render(e, rate)) > 0);
        e.midi(176, 120, 0);
        assert(energy(render(e, rate)) == 0 && e.get(Ring) == 90);
        e.set(Space, 0);
        e.set(Strike, 0);
        e.set(Transpose, 48);
        e.reset();
        e.midi(144, 127, 127);
        assert(energy(render(e, rate / 4)) == 0);
    }
}

int main()
{
    for (int rate : {44100, 48000, 96000})
        mirror(rate);
    pitchAndDecay();
    controls();
    heldNotes();
    extremes();
    longDecay();
    std::cout << "Paddy synthesis, controls, MIDI and extremes passed\n";
}
