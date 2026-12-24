#pragma once

// Part of the C++ port of Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.

// Helpers shared by the parts of the geckospeach.js port (gecko_text.cpp, gecko_timer.cpp, gecko_plan.cpp,
// gecko_tracks.cpp). Not a public header.

#include "gecko_model.hpp"
#include "gecko_speaker.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace downspout::sam::gecko::detail {

using Vec = std::vector<double>;
using Words = std::set<std::string, std::less<>>;

inline Words setOf(std::string_view text)
{
    Words out;
    std::size_t at = 0;
    while (at <= text.size()) {
        const std::size_t space = std::min(text.find(' ', at), text.size());
        if (space > at)
            out.emplace(text.substr(at, space - at));
        at = space + 1;
    }
    return out;
}

inline bool has(const Words& set, std::string_view key) { return set.find(key) != set.end(); }

inline double clip(const double x, const double low, const double high) { return std::min(high, std::max(low, x)); }
inline double one(const bool test) { return test ? 1.0 : 0.0; }
inline double cap(const double v, const double most) { return std::min(v, most) / most; }

// JavaScript's Math.round.
inline double roundJs(const double v) { return std::floor(v + 0.5); }

inline double sum(const Vec& v)
{
    double s = 0.0;
    for (const double x : v)
        s += x;
    return s;
}

inline void append(Vec& to, const Vec& more) { to.insert(to.end(), more.begin(), more.end()); }

inline const Words& vowels()
{
    static const Words v = setOf("AA AE AH AO AW AY EH ER EY IH IY OW OY UH UW");
    return v;
}
inline bool isVowel(std::string_view p) { return has(vowels(), p); }

std::string lower(std::string s);

// One layer of a network: each output is the sum of all inputs with their weights.
Vec layer(const Matrix& m, const Vec& inputs);
// The small networks of the timing part: two or more together, their mean counts.
Vec answer(const std::vector<Net>& nets, const Vec& x);

// The same text gives the same numbers from 0 to 1, so it always sounds the same.
class RandomFrom {
public:
    explicit RandomFrom(std::string_view text)
    {
        std::uint32_t s = 2166136261u;
        for (const char c : text)
            s = (s ^ static_cast<unsigned char>(c)) * 16777619u;
        s_ = s;
    }
    double operator()()
    {
        s_ = s_ + 0x6d2b79f5u;
        std::uint32_t t = (s_ ^ (s_ >> 15)) * (1u | s_);
        t = (t + (t ^ (t >> 7)) * (61u | t)) ^ t;
        return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
    }

private:
    std::uint32_t s_ = 0;
};

// ---- Times and pitch (gecko_timer.cpp)

struct TimedPhone {
    std::string p;
    double t0 = 0.0;
    double t1 = 0.0;
    int word = 0;  // in the sentence
};

struct Said {
    std::vector<TimedPhone> phones;
    double duration = 0.0;
    std::vector<Phrase> phrases;  // from pause to pause
    Vec closings;                 // s
};

// One sentence: words -> times of its sounds, its phrases and the closings of the vocal folds.
// slow: 1 = the speed of the man, less is faster; shift: semitones.
Said say(const Model& m, const std::vector<Word>& words, double slow, double shift);

// ---- The plan (gecko_plan.cpp)

// The names of the plan, in one array. The first eleven are the springs of the mouth.
enum Key : int {
    kQ0, kQ1, kQ2, kQ3, kLipAp, kLipLen, kTipPlace, kTipDeg, kBodyPlace, kBodyDeg, kVelum,
    kEffort, kVoicing, kAspiration, kAbduct, kFricGain, kRd, kLateral, kFricFreq, kPkHz, kPkDb,
    kKeyCount
};

struct State {
    double v[kKeyCount] {};
};

// The plan of one sentence at the phone times of part 3: a function of the time (s), called with rising times, that
// gives the state of the mouth.
class Plan {
public:
    Plan(const Model& m, const std::vector<Phrase>& phrases, const std::vector<TimedPhone>& phones);
    Plan(Plan&&) noexcept;
    Plan& operator=(Plan&&) noexcept;
    ~Plan();
    State at(double t);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// ---- Filters (gecko_tracks.cpp)

void colours(const Model& m, double fs, Score& score);

}  // namespace downspout::sam::gecko::detail
