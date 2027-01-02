#pragma once

// Singing with the Gecko voice: words laid on notes. Not in Geckospeach by Dan Brickley (danbri.org), whose score this
// stretches. See docs/gecko.md, "Singing a tune".

#include "gecko_core.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace downspout::sam::gecko {

// ── Offline singing ────────────────────────────────────────────────────────
//
// Sam plays Gecko one word to a key, at the speed of speech. Here every syllable has notes of its own. Each phrase is
// planned as Geckospeach would speak it, and then its tracks are stretched in time so that the start of each vowel
// falls on its note. The consonants keep their own length, just before the note they lead to, and the vowels fill the
// rest. The folds close at the pitch of the notes. It allocates and takes about a fifteenth of the time it lasts, so it
// is for rendering, not for the audio thread.

struct SungNote {
    double start = 0.0;   // s
    double length = 0.0;  // s
    double key = 60.0;    // MIDI
};

// More than one note: the syllable is held and moves from one to the next.
struct SungSyllable {
    std::vector<SungNote> notes;
};

struct SungWord {
    // As it is spelt, with a hyphen between syllables if the caller likes: "Grave-shift", "anvil,". Hyphens help a word that
    // is not in the dictionary, whose pieces may be. Any of , . ; : ? ! at the end closes a phrase.
    std::string text;
    std::vector<SungSyllable> syllables;
};

struct SingOptions {
    double rate = 0.8;  // of the speech that is stretched: a low one gives clear consonants, a high one short ones
    Head head;
};

// E2 to D4, inclusive. Inside it a speech recogniser misheard about one word in ten of a sung text, and more above it. The
// voice models one man.
inline constexpr int kLowestSungKey = 40;
inline constexpr int kHighestSungKey = 62;

// What Gecko will say for the word, one string a syllable it hears ("G R EY V"), by the same rules as sing().
struct Pronounced {
    std::vector<std::string> sounds;
    int vowels = 0;
    bool known = false;  // from the dictionary, not guessed from the letters
};
[[nodiscard]] Pronounced pronounce(const std::string& word);

// Whether a word can be sung on this many syllables: one for each vowel sound, or one fewer, which runs two together
// ("fire", "ev-ery"). Empty if it can, or else the reason.
[[nodiscard]] std::string cannotSing(const std::string& word, std::size_t syllables);

// Sings the words, in order of time, into `out`: mono, `seconds` long, added to silence. False with a reason, and `out`
// empty, if a word cannot be sung on its syllables or the notes are out of order.
[[nodiscard]] bool sing(const std::vector<SungWord>& words, const SingOptions& options, double fs, double seconds,
                        std::vector<float>& out, std::string& error);

}  // namespace downspout::sam::gecko
