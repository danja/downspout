// Tests of singing with the Gecko voice: syllables on notes (gecko_sing.hpp).

#include "downspout/test_assert.h"
#include "gecko_sing.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace downspout::sam::gecko;

namespace {

constexpr double kFs = 48000.0;

void pass(const char* name) { std::printf("PASS %s\n", name); }

SungSyllable on(const double start, const double length, const double key) { return {{{start, length, key}}}; }

std::vector<float> sung(const std::vector<SungWord>& words, const double seconds, const double fs = kFs)
{
    std::vector<float> out;
    std::string error;
    const bool ok = sing(words, {}, fs, seconds, out, error);
    if (!ok)
        std::printf("%s\n", error.c_str());
    assert(ok);
    assert(out.size() == static_cast<std::size_t>(seconds * fs));
    return out;
}

double rms(const std::vector<float>& x, const double from, const double to, const double fs = kFs)
{
    double sum = 0.0;
    const auto a = static_cast<std::size_t>(from * fs), b = std::min(x.size(), static_cast<std::size_t>(to * fs));
    for (std::size_t i = a; i < b; ++i)
        sum += static_cast<double>(x[i]) * x[i];
    return std::sqrt(sum / static_cast<double>(b - a));
}

// The pitch by autocorrelation, within a fifth of what is expected.
double pitch(const std::vector<float>& x, const double from, const double to, const double expected, const double fs = kFs)
{
    const auto a = static_cast<std::size_t>(from * fs), b = static_cast<std::size_t>(to * fs);
    const auto least = static_cast<int>(fs / (expected * 1.5)), most = static_cast<int>(fs / (expected / 1.5));
    std::vector<double> r;
    for (int lag = least; lag <= most; ++lag) {
        double xy = 0.0, xx = 0.0, yy = 0.0;
        for (std::size_t i = a; i + static_cast<std::size_t>(lag) < b; ++i) {
            const double p = x[i], q = x[i + static_cast<std::size_t>(lag)];
            xy += p * q; xx += p * p; yy += q * q;
        }
        r.push_back(xy / std::sqrt(xx * yy + 1e-20));
    }
    const auto k = static_cast<std::size_t>(std::max_element(r.begin(), r.end()) - r.begin());
    double shift = 0.0;
    if (k > 0 && k + 1 < r.size())
        shift = 0.5 * (r[k - 1] - r[k + 1]) / (r[k - 1] - 2.0 * r[k] + r[k + 1]);
    return fs / (least + static_cast<double>(k) + shift);
}

double cents(const double hz, const double key) { return 1200.0 * std::log2(hz / (440.0 * std::exp2((key - 69.0) / 12.0))); }

void testWordsAreSaid()
{
    assert(pronounce("anvil").known && pronounce("anvil").vowels == 2);
    assert(pronounce("an-vil,").sounds == pronounce("Anvil").sounds);
    // Not in the dictionary as one word, and its pieces are; without the hyphen it is guessed.
    assert(pronounce("Grave-shift").known && pronounce("Grave-shift").vowels == 2);
    assert(!pronounce("Graveshift").known);
    assert(pronounce("Ket-tle's").known && pronounce("Ket-tle's").vowels == 2);
    assert(!pronounce("zorblat").known && pronounce("zorblat").vowels == 2);
    assert(pronounce("").vowels == 0);
    pass("testWordsAreSaid");
}

void testSyllablesAreChecked()
{
    assert(cannotSing("an-vil", 2).empty());
    assert(cannotSing("fire", 1).empty());    // F AY ER
    assert(cannotSing("fire", 2).empty());
    assert(cannotSing("ev-ery", 2).empty());  // EH V ER IY
    assert(cannotSing("loom", 2).find("'loom' is given 2 syllables and is said with 1") == 0);
    assert(!cannotSing("tomorrow", 1).empty());
    assert(!cannotSing("", 1).empty());
    assert(!cannotSing("loom", 0).empty());

    std::vector<float> out(3, 1.0f);
    std::string error;
    assert(!sing({{"loom", {on(0.5, 0.5, 52), on(1.0, 0.5, 54)}}}, {}, kFs, 2.0, out, error));
    assert(out.empty() && !error.empty());
    assert(!sing({{"heel", {on(1.0, 0.5, 52)}}, {"toe", {on(0.5, 0.5, 52)}}}, {}, kFs, 2.0, out, error));
    assert(!sing({{"heel", {on(1.0, 0.0, 52)}}}, {}, kFs, 2.0, out, error));
    assert(!sing({{"heel", {SungSyllable {}}}}, {}, kFs, 2.0, out, error));
    assert(sing({}, {}, kFs, 1.0, out, error) && out.size() == 48000 && rms(out, 0.0, 1.0) < 1e-9);
    pass("testSyllablesAreChecked");
}

// Each syllable is at the pitch of its note, over the whole range, and so is each note of a held one.
void testPitchFollowsTheNotes()
{
    for (int key = kLowestSungKey; key + 4 <= kHighestSungKey; key += 4) {
        const auto x = sung({{"an-vil", {on(0.5, 0.5, key), on(1.0, 0.5, key + 4)}},
                             {"loom", {{{{1.5, 0.5, key + 2.0}, {2.0, 0.5, key + 0.0}}}}}}, 3.0);
        for (const auto& [from, to, k] : {std::array<double, 3> {0.58, 0.72, key + 0.0}, {1.08, 1.25, key + 4.0},
                                          {1.60, 1.90, key + 2.0}, {2.10, 2.24, key + 0.0}}) {
            const double off = cents(pitch(x, from, to, 440.0 * std::exp2((k - 69.0) / 12.0)), k);
            if (std::fabs(off) > 20.0)
                std::printf("key %g: %.1f cents off\n", k, off);
            assert(std::fabs(off) <= 20.0);
        }
    }
    pass("testPitchFollowsTheNotes");
}

// "sea": the S comes before the note and the vowel starts on it, wherever the note is.
void testVowelsStartOnTheirNotes()
{
    for (const double at : {0.5, 0.737, 1.25}) {
        const auto x = sung({{"sea", {on(at, 0.6, 50)}}, {"saw", {on(at + 0.6, 0.6, 50)}}}, 3.0);
        for (const double note : {at, at + 0.6}) {
            // A low-pass leaves the voice and takes out most of the S.
            std::vector<float> low = x;
            for (int pass = 0; pass < 2; ++pass) {
                float y = 0.0f;
                for (float& v : low)
                    v = y += 0.05f * (v - y);
            }
            const double voice = rms(low, note + 0.1, note + 0.3);
            assert(rms(low, note - 0.07, note - 0.03) < 0.25 * voice);
            assert(rms(low, note + 0.02, note + 0.06) > 0.25 * voice);
            assert(rms(x, note - 0.07, note - 0.03) > 1e-3);  // the S is there
        }
    }
    pass("testVowelsStartOnTheirNotes");
}

void testLongNotesAreHeldAndRestsAreSilent()
{
    const auto x = sung({{"loom,", {on(0.5, 3.0, 52)}}, {"heel", {on(5.0, 0.5, 52)}}}, 6.0);
    for (double t = 0.6; t < 3.0; t += 0.2)
        assert(rms(x, t, t + 0.2) > 0.02);
    assert(rms(x, 3.9, 4.6) < 1e-3);
    assert(rms(x, 5.1, 5.3) > 0.02);
    assert(rms(x, 0.0, 0.2) < 1e-3);
    pass("testLongNotesAreHeldAndRestsAreSilent");
}

// The first sound before the song's start, and a last note past its end, are cut and nothing else moves.
void testTheEdgesOfTheSong()
{
    const auto x = sung({{"strikes", {on(0.0, 0.5, 52)}}, {"toe", {on(0.5, 2.0, 52)}}}, 1.0);
    assert(rms(x, 0.05, 0.2) > 0.02 && rms(x, 0.7, 0.9) > 0.02);
    pass("testTheEdgesOfTheSong");
}

// Fast words in every key of the range: finite, never near full scale, and even to within 9 dB.
void testSungLevelStaysInRange()
{
    double quietest = 1.0, loudest = 0.0;
    for (int key = kLowestSungKey; key <= kHighestSungKey; key += 3) {
        std::vector<SungWord> words;
        double t = 0.5;
        for (const char* w : {"sparks", "fly", "off", "the", "loom", "up", "high", "now"}) {
            words.push_back({w, {on(t, 0.25, key)}});
            t += 0.25;
        }
        const auto x = sung(words, 3.0);
        float peak = 0.0f;
        for (const float v : x) {
            assert(std::isfinite(v));
            peak = std::max(peak, std::fabs(v));
        }
        const double level = rms(x, 0.5, 2.5);
        std::printf("  key %d: peak %.2f, rms %.3f\n", key, static_cast<double>(peak), level);
        assert(peak > 0.1f && peak < 0.9f);
        quietest = std::min(quietest, level);
        loudest = std::max(loudest, level);
    }
    assert(loudest / quietest < 2.8);
    pass("testSungLevelStaysInRange");
}

void testSampleRatesAgreeAndItRepeats()
{
    const std::vector<SungWord> words {{"heel", {on(0.5, 0.5, 52)}}, {"and", {on(1.0, 0.25, 54)}}, {"toe", {on(1.25, 0.75, 47)}}};
    const auto x = sung(words, 2.5);
    assert(x == sung(words, 2.5));
    for (const double fs : {44100.0, 96000.0}) {
        const auto y = sung(words, 2.5, fs);
        assert(std::fabs(cents(pitch(y, 0.6, 0.75, 164.8, fs), 52.0)) < 20.0);
        const double ratio = rms(y, 0.5, 2.0, fs) / rms(x, 0.5, 2.0);
        assert(ratio > 0.75 && ratio < 1.33);
    }
    pass("testSampleRatesAgreeAndItRepeats");
}

}  // namespace

int main()
{
    testWordsAreSaid();
    testSyllablesAreChecked();
    testPitchFollowsTheNotes();
    testVowelsStartOnTheirNotes();
    testLongNotesAreHeldAndRestsAreSilent();
    testTheEdgesOfTheSong();
    testSungLevelStaysInRange();
    testSampleRatesAgreeAndItRepeats();
    std::printf("All Gecko singing tests passed.\n");
    return 0;
}
