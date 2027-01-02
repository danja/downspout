#pragma once

// Part of the C++ port of Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.

#include "gecko_core.hpp"

#include <string>
#include <vector>

namespace downspout::sam::gecko {

// ── From text to a Score: a port of geckospeach.js ─────────────────────────
//
//   1. Words            "$5" -> five dollars -> F AY V  D AA L ER Z
//   2. Times and pitch  how long each sound is, and the melody (small networks and examples)
//   3. The plan         by rules: where the lips and the tongue go
//   4. The network      corrects the plan: 29 values for each 10 ms
//   5. Filters          the fixed colours of this voice
//
// The text arrives as Sam's whitespace-separated tokens, and every word and sound remembers the token it came from, so
// the plugin can play one token's part of the score. The same tokens always give the same score.

struct Phone {
    std::string p;
    int stress = -1;  // 0, 1 or 2 for a vowel; -1 for a consonant
};

struct Word {
    std::string text;
    std::vector<Phone> phones;
    bool func = false;  // a small word ("the", "of" ...)
    std::string end;    // the mark after it in its sentence, or empty
    int token = -1;
};

struct Phrase {
    std::vector<Word> words;
    std::string end;  // "," "." "?" or "!"
};

// The words of the tokens, in phrases. phonetic: the tokens are Sam phoneme codes ("/HEH3LOW2"), read straight into
// sounds; otherwise English, as geckospeach.js readText() and spoken() read it (see docs/gecko.md for what of the
// number reading is ported).
[[nodiscard]] std::vector<Phrase> readTokens(const std::vector<std::string>& tokens, bool phonetic = false);

// What one token says, as geckospeach.js spoken() and sayNumbers() would turn it into words ("$5" -> "five dollars").
// previous and next are the tokens beside it, for "Dr. Smith" and "in 1984".
[[nodiscard]] std::string spokenToken(const std::string& token, const std::string& previous, const std::string& next,
                                      bool last);

// The sounds of one English word from the dictionary, or by the rules for its letters; empty if it has no sounds.
[[nodiscard]] std::string soundsOf(const std::string& lowerCaseWord);

// Whether the dictionary has the word, itself or with an ending ("cats"); otherwise soundsOf() guesses from its letters.
[[nodiscard]] bool inDictionary(const std::string& lowerCaseWord);

struct Segment {
    std::string p;
    double t0 = 0.0;
    double t1 = 0.0;
    int token = -1;
};

struct TokenSpan {
    bool spoken = false;
    double t0 = 0.0;  // the start of its first sound, s
    double t1 = 0.0;  // the end of its last sound, s
};

struct Spoken {
    Score score;
    // The slackness and the level of the pulses before the limits of each track (geckospeach.js Tracks.next()), one
    // for each step: a voice that makes its own pulses (sung at a key's pitch) reads them from here.
    std::vector<double> rawSlack, rawLevel;
    std::vector<Segment> segments;
    std::vector<TokenSpan> tokens;  // one for each token given
    double duration = 0.0;
};

// rate: 1 = the speed of the man of the recordings, more is faster. pitch: 1 is this voice's own. The geckospeach page
// uses rate 1.3 and pitch 0.8.
[[nodiscard]] Spoken speak(const std::vector<std::string>& tokens, bool phonetic, double rate, double pitch, double fs);

// The slackness, the level and the five curve weights of one pulse that closes at `time` (s), with `period` (s) to the
// next one: what geckospeach.js Tracks.next() and pulseWeights() give.
struct PulseValues {
    float slack = 0.0f;
    float level = -12.0f;
    float weights[5] {};
};
[[nodiscard]] PulseValues pulseAt(const Spoken& spoken, double time, double period) noexcept;

}  // namespace downspout::sam::gecko
