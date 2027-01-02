// Singing with the Gecko voice: words laid on notes. See gecko_sing.hpp and docs/gecko.md.

#include "gecko_sing.hpp"

#include "gecko_internal.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace downspout::sam::gecko {
namespace {

constexpr double kBefore = 0.10;          // s of the score before the first sound: the mouth is already moving
constexpr double kAfter = 0.12;           // s after the last one: the tube rings
constexpr double kPhraseGap = 0.40;       // s of rest between two words that starts a new phrase
constexpr double kMostConsonant = 0.5;    // of the time between two notes, for the consonants there
constexpr double kVowelEdge = 0.05;       // s at each end of a vowel that is not stretched: the way in and out of it
constexpr double kShortestVowel = 0.06;   // s, when the next phrase comes too soon
constexpr double kGlide = 0.018;          // s, the time constant from one note to the next
constexpr double kVibratoAfter = 0.25, kVibratoGrows = 0.3, kVibratoHz = 5.5, kVibratoDepth = 0.25;  // s, s, Hz, semitones
constexpr double kLevelHz = 100.0;        // as in gecko_voices.cpp: 6 dB an octave is taken out above this
constexpr double kSpeechPitch = 0.8;      // of the melody that the notes replace
constexpr double kSungGain = 2.4;         // full-range singing peaks near 0.7 (testSungLevelStaysInRange)

double hertz(const double key) { return 440.0 * std::exp2((key - 69.0) / 12.0); }

bool endsPhrase(const std::string& text)
{
    return !text.empty() && std::string_view(",.;:?!").find(text.back()) != std::string_view::npos;
}

// Lower case, without the marks around the word.
std::string bare(const std::string& text)
{
    std::string out;
    for (const char c : detail::lower(text))
        if ((c >= 'a' && c <= 'z') || c == '\'' || c == '-')
            out += c;
    while (!out.empty() && (out.back() == '-' || out.back() == '\''))
        out.pop_back();
    while (!out.empty() && out.front() == '-')
        out.erase(0, 1);
    return out;
}

std::string without(const std::string& text, const char c)
{
    std::string out = text;
    out.erase(std::remove(out.begin(), out.end(), c), out.end());
    return out;
}

// How the word is best given to the reader, which has a dictionary and otherwise guesses from the letters.
std::string spelling(const std::string& text, bool& known)
{
    const std::string word = bare(text);
    const std::string joined = without(word, '-');
    known = true;
    if (inDictionary(joined))
        return joined;
    // "kettle's": the dictionary has the plural, which sounds the same.
    if (const std::string plural = without(joined, '\''); plural != joined && inDictionary(plural))
        return plural;
    if (word != joined) {  // "grave-shift": two words it knows
        bool all = true;
        std::size_t at = 0;
        while (at <= word.size()) {
            const std::size_t dash = std::min(word.find('-', at), word.size());
            all = all && dash > at + 1 && inDictionary(word.substr(at, dash - at));
            at = dash + 1;
        }
        if (all)
            return word;
    }
    known = false;
    return joined;
}

struct Planned {
    Spoken spoken;
    std::vector<std::size_t> vowels;       // the segment of each syllable
    std::vector<const SungSyllable*> sung;  // as many
    double start = 0.0;                    // of its first sound in the song, s
    double end = 0.0;                      // of its last note
};

using TimeMap = std::vector<std::pair<double, double>>;  // (in the song, in the score), rising

double read(const TimeMap& map, const double x, const bool toScore)
{
    const auto from = [&](const std::size_t i) { return toScore ? map[i].first : map[i].second; };
    const auto to = [&](const std::size_t i) { return toScore ? map[i].second : map[i].first; };
    if (x <= from(0))
        return to(0) + (x - from(0));
    const std::size_t last = map.size() - 1;
    if (x >= from(last))
        return to(last) + (x - from(last));
    std::size_t low = 0;
    std::size_t high = last;
    while (high - low > 1) {
        const std::size_t mid = (low + high) / 2;
        (from(mid) < x ? low : high) = mid;
    }
    const double wide = from(high) - from(low);
    return wide <= 0.0 ? to(high) : to(low) + (to(high) - to(low)) * (x - from(low)) / wide;
}

double onset(const Planned& p, const std::size_t k) { return p.sung[k]->notes.front().start; }

TimeMap mapOf(const Planned& p)
{
    const std::vector<Segment>& sounds = p.spoken.segments;
    TimeMap map {{p.start, sounds.front().t0}};
    double t = p.start;
    for (std::size_t i = 0; i < p.vowels[0]; ++i) {  // before the first vowel; a pause between two sounds is skipped
        map.emplace_back(t, sounds[i].t0);
        t += sounds[i].t1 - sounds[i].t0;
        map.emplace_back(t, sounds[i].t1);
    }
    for (std::size_t k = 0; k < p.vowels.size(); ++k) {
        const bool more = k + 1 < p.vowels.size();
        const std::size_t next = more ? p.vowels[k + 1] : sounds.size();
        const double on = onset(p, k);
        const double off = more ? onset(p, k + 1) : p.end;
        double length = 0.0;
        for (std::size_t i = p.vowels[k] + 1; i < next; ++i)
            length += sounds[i].t1 - sounds[i].t0;
        const double scale = length > 0.0 ? std::min(1.0, kMostConsonant * (off - on) / length) : 1.0;
        const Segment& vowel = sounds[p.vowels[k]];
        t = off - length * scale;
        const double edge = std::min({kVowelEdge, (vowel.t1 - vowel.t0) / 2.0, (t - on) / 2.0});
        map.emplace_back(on, vowel.t0);
        map.emplace_back(on + edge, vowel.t0 + edge);
        map.emplace_back(t - edge, vowel.t1 - edge);
        map.emplace_back(t, vowel.t1);
        for (std::size_t i = p.vowels[k] + 1; i < next; ++i) {
            map.emplace_back(t, sounds[i].t0);
            t += (sounds[i].t1 - sounds[i].t0) * scale;
            map.emplace_back(t, sounds[i].t1);
        }
    }
    return map;
}

// The values of a track at each step of the song, read from the score through the map.
template <class T>
std::vector<T> stretched(const std::vector<T>& track, const TimeMap& map, const double from, const int steps)
{
    std::vector<T> out(static_cast<std::size_t>(steps));
    const double last = static_cast<double>(track.size() - 1);
    for (int i = 0; i < steps; ++i) {
        const double x = std::clamp(read(map, from + i * kStep, true) / kStep, 0.0, last);
        const std::size_t a = std::min(static_cast<std::size_t>(x), track.size() - 2);
        out[static_cast<std::size_t>(i)] = static_cast<T>(track[a] + (x - static_cast<double>(a)) * (track[a + 1] - track[a]));
    }
    return out;
}

void render(const Planned& p, const SingOptions& options, const double fs, std::vector<float>& out)
{
    const TimeMap map = mapOf(p);
    const double from = p.start - kBefore;
    const double seconds = p.end + kAfter - from;
    const int steps = static_cast<int>(std::ceil(seconds / kStep)) + 2;

    Spoken s = p.spoken;
    s.score.steps = steps;
    for (std::size_t t = 0; t < s.score.tracks.size(); ++t)
        s.score.tracks[t] = stretched(p.spoken.score.tracks[t], map, from, steps);
    s.rawSlack = stretched(p.spoken.rawSlack, map, from, steps);
    s.rawLevel = stretched(p.spoken.rawLevel, map, from, steps);
    for (Stop& stop : s.score.stops) {
        stop.from = read(map, stop.from, false) - from;
        stop.open = read(map, stop.open, false) - from;
    }

    // The closings of the folds at the pitch of the notes.
    std::vector<const SungNote*> notes;
    for (const SungSyllable* syllable : p.sung)
        for (const SungNote& note : syllable->notes)
            notes.push_back(&note);
    std::vector<double> times, levels;
    std::vector<float> slack, level, weights;
    std::size_t at = 0;
    double key = notes.front()->key;
    double begun = notes.front()->start;
    for (double t = 0.0; t < seconds;) {
        const double now = from + t;
        while (at + 1 < notes.size() && now >= notes[at + 1]->start - kGlide) {
            ++at;
            begun = notes[at]->start;
        }
        const double held = now - begun;
        const double vibrato = held > kVibratoAfter
            ? kVibratoDepth * std::min(1.0, (held - kVibratoAfter) / kVibratoGrows) * std::sin(2.0 * 3.14159265358979323846 * kVibratoHz * (held - kVibratoAfter))
            : 0.0;
        const double period = 1.0 / hertz(key + vibrato);
        const PulseValues v = pulseAt(s, t, period);
        times.push_back(t);
        slack.push_back(v.slack);
        level.push_back(v.level);
        weights.insert(weights.end(), v.weights, v.weights + 5);
        levels.push_back(std::min(1.0, kLevelHz * period));
        key += (notes[at]->key - key) * (1.0 - std::exp(-period / kGlide));
        t += period;
    }

    Synth synth;
    synth.prepare(fs, static_cast<int>(std::ceil(s.score.slices * std::max(1.0, options.head.length))) + 1);
    synth.start(s.score, {times.data(), slack.data(), level.data(), weights.data(), times.size()}, 0, options.head);
    const auto count = static_cast<std::int64_t>(seconds * fs);
    const auto first = static_cast<std::int64_t>(std::llround(from * fs));
    const double fadeIn = 0.008 * fs;
    const double fadeOut = 0.04 * fs;
    std::size_t pulse = 0;
    for (std::int64_t i = 0; i < count; ++i) {
        const double y = synth.nextSample();
        while (pulse + 1 < times.size() && times[pulse + 1] * fs <= static_cast<double>(i))
            ++pulse;
        const std::int64_t to = first + i;
        if (to < 0 || to >= static_cast<std::int64_t>(out.size()))
            continue;
        const double fade = std::min({1.0, static_cast<double>(i) / fadeIn, static_cast<double>(count - i) / fadeOut});
        out[static_cast<std::size_t>(to)] += static_cast<float>(kSungGain * levels[pulse] * fade * y);
    }
}

}  // namespace

Pronounced pronounce(const std::string& word)
{
    Pronounced out;
    const std::string spelt = spelling(word, out.known);
    for (const Phrase& phrase : readTokens({spelt}))
        for (const Word& w : phrase.words)
            for (const Phone& phone : w.phones) {
                const bool vowel = detail::isVowel(phone.p);
                if (out.sounds.empty() || (vowel && out.vowels > 0))
                    out.sounds.emplace_back();
                out.sounds.back() += (out.sounds.back().empty() ? "" : " ") + phone.p;
                out.vowels += vowel ? 1 : 0;
            }
    return out;
}

std::string cannotSing(const std::string& word, const std::size_t syllables)
{
    const Pronounced said = pronounce(word);
    const auto vowels = static_cast<std::size_t>(said.vowels);
    if (vowels > 0 && syllables > 0 && (syllables == vowels || syllables + 1 == vowels))
        return {};
    std::string sounds;
    for (const std::string& s : said.sounds)
        sounds += (sounds.empty() ? "" : " | ") + s;
    return "'" + word + "' is given " + std::to_string(syllables) + (syllables == 1 ? " syllable" : " syllables")
         + " and is said with " + std::to_string(vowels) + (sounds.empty() ? std::string() : " (" + sounds + ")");
}

bool sing(const std::vector<SungWord>& words, const SingOptions& options, const double fs, const double seconds,
          std::vector<float>& out, std::string& error)
{
    out.clear();
    double before = -1.0e9;
    for (const SungWord& word : words) {
        if (error = cannotSing(word.text, word.syllables.size()); !error.empty())
            return false;
        for (const SungSyllable& syllable : word.syllables) {
            if (syllable.notes.empty()) {
                error = "'" + word.text + "' has a syllable with no note";
                return false;
            }
            for (const SungNote& note : syllable.notes) {
                if (!(note.start > before) || !(note.length > 0.0)) {
                    error = "the notes of '" + word.text + "' are not one after another";
                    return false;
                }
                before = note.start;
            }
        }
    }

    // Phrases: to a mark, or to a rest.
    std::vector<Planned> phrases;
    std::size_t taken = 0;
    while (taken < words.size()) {
        std::size_t last = taken;
        while (last + 1 < words.size() && !endsPhrase(words[last].text)) {
            const SungNote& end = words[last].syllables.back().notes.back();
            if (words[last + 1].syllables.front().notes.front().start - (end.start + end.length) >= kPhraseGap)
                break;
            ++last;
        }
        Planned p;
        std::vector<std::string> tokens;
        for (std::size_t i = taken; i <= last; ++i) {
            bool known = false;
            tokens.push_back(spelling(words[i].text, known));
        }
        p.spoken = speak(tokens, false, options.rate, kSpeechPitch, fs);
        for (std::size_t i = taken; i <= last; ++i) {
            std::vector<std::size_t> vowels;
            for (std::size_t k = 0; k < p.spoken.segments.size(); ++k)
                if (p.spoken.segments[k].token == static_cast<int>(i - taken) && detail::isVowel(p.spoken.segments[k].p))
                    vowels.push_back(k);
            // A word may be read differently among others than alone ("the", "every").
            if (vowels.size() < words[i].syllables.size()) {
                error = "'" + words[i].text + "' has " + std::to_string(words[i].syllables.size()) + " syllables and is said with "
                      + std::to_string(vowels.size()) + " in its phrase";
                out.clear();
                return false;
            }
            for (std::size_t k = 0; k < words[i].syllables.size(); ++k) {
                p.vowels.push_back(vowels[k]);
                p.sung.push_back(&words[i].syllables[k]);
            }
        }
        p.start = onset(p, 0);
        for (std::size_t i = 0; i < p.vowels[0]; ++i)
            p.start -= p.spoken.segments[i].t1 - p.spoken.segments[i].t0;
        const SungNote& end = p.sung.back()->notes.back();
        p.end = end.start + end.length;
        // One mouth: the phrase before ends where this one's first consonant starts.
        if (!phrases.empty())
            phrases.back().end = std::max(phrases.back().sung.back()->notes.back().start + kShortestVowel,
                                          std::min(phrases.back().end, p.start));
        phrases.push_back(std::move(p));
        taken = last + 1;
    }

    out.assign(static_cast<std::size_t>(std::max(0.0, seconds) * fs), 0.0f);
    for (const Planned& p : phrases)
        render(p, options, fs, out);
    return true;
}

}  // namespace downspout::sam::gecko
