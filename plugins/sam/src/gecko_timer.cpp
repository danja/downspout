// Part of the C++ port of Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.
// geckospeach.js part 3, Times and pitch. Small networks give the usual pauses, lengths and pitch for a text. But the
// usual is flat. So the melody also takes the small deviations of a real sentence of this man with the same pattern of
// stress (the examples), and each consonant takes the small dip of the pitch of a real one.

#include "gecko_internal.hpp"

#include <array>
#include <functional>
#include <limits>
#include <map>

namespace downspout::sam::gecko::detail {
namespace {

const std::vector<Words>& groups()
{
    static const std::vector<Words> g = [] {
        std::vector<Words> out;
        for (const char* s : {"AA AE AO AW AY EY IY OW OY UW ER", "AW AY EY OW OY", "AA AE AO AW AY", "IY IH UW UH",
                              "P B T D K G DX", "F V TH DH S Z SH ZH HH", "CH JH", "M N NG", "W Y L R",
                              "B D G DX V DH Z ZH JH M N NG L R W Y", "S Z SH ZH CH JH", "P T K", "T D S Z N L DX"})
            out.push_back(setOf(s));
        return out;
    }();
    return g;
}
const Words& longVowels() { return groups()[0]; }

const std::vector<std::string>& phoneList()
{
    static const std::vector<std::string> list = {
        "AA", "AE", "AH", "AO", "AW", "AY", "EH", "ER", "EY", "IH", "IY", "OW", "OY", "UH", "UW",
        "B", "CH", "D", "DH", "DX", "F", "G", "HH", "JH", "K", "L", "M", "N", "NG", "P", "R", "S", "SH", "T", "TH",
        "V", "W", "Y", "Z", "ZH"};
    return list;
}

bool voicedPhone(std::string_view p) { return isVowel(p) || has(groups()[9], p); }

const Words& onsets()
{
    static const Words s = [] {
        Words out;
        const std::string all = "P L,P R,P Y,B L,B R,B Y,T R,T W,D R,D W,K L,K R,K W,K Y,G L,G R,G W,F L,F R,F Y,V Y,"
                                "TH R,TH W,SH R,S L,S W,S P,S T,S K,S M,S N,S P L,S P R,S T R,S K R,S K W,S K Y,M Y,N Y,"
                                "HH Y,HH W,S F,D Y,T Y";
        std::size_t at = 0;
        while (at <= all.size()) {
            const std::size_t comma = std::min(all.find(',', at), all.size());
            out.emplace(all.substr(at, comma - at));
            at = comma + 1;
        }
        return out;
    }();
    return s;
}

const std::vector<Words>& kindsOfWords()
{
    static const std::vector<Words> k = [] {
        std::vector<Words> out;
        for (const char* s : {
                 "the a an this that these those my your his her its our their no every some any each all another",
                 "of in on at to for with from by into over under through about after before between upon against "
                 "without toward towards along across behind beyond among down up out off",
                 "i you he she it we they me him us them himself herself itself myself themselves one there",
                 "is was are were be been being am have has had do does did will would can could shall should may might must",
                 "and or but nor",
                 "if when that as than because while though where which who what how until since so",
                 "not never no nothing"})
            out.push_back(setOf(s));
        return out;
    }();
    return k;
}

constexpr std::array<double, 4> kRime = {0.04, 0.35, 0.65, 0.96};
constexpr int kLongest = 18;            // syllables between two pauses; longer: a pause at the best place
constexpr int kLongestWithoutMark = 24;
constexpr std::array<int, 12> kPatternBits = {1, 1, 1, 1, 2, 2, 1, 1, 1, 1, 1, 1};
constexpr std::array<double, 12> kPatternCost = {3, 1.5, 1, 4, 0.7, 1, 2, 0.5, 0.5, 0.8, 0.8, 0.5};
const std::array<const char*, 7> kMelodyKinds = {{".", ",", "list", "yn", "wh", "tag", "say"}};

bool endsWith(std::string_view s, std::string_view e) { return s.size() >= e.size() && s.substr(s.size() - e.size()) == e; }

Vec wordKind(const Word& word)
{
    const std::string t = lower(word.text);
    Vec o;
    for (const Words& set : kindsOfWords())
        o.push_back(one(has(set, t)));
    if (endsWith(t, "n't"))
        o[6] = 1.0;
    const bool strong = !word.func;
    const bool clitic = endsWith(t, "'s") || endsWith(t, "'re") || endsWith(t, "'m") || endsWith(t, "'ll") ||
                        endsWith(t, "'ve") || endsWith(t, "'d");
    o.push_back(one(clitic));
    o.push_back(one(strong && endsWith(t, "ly")));
    o.push_back(one(strong && endsWith(t, "ing")));
    o.push_back(one(strong && endsWith(t, "ed")));
    o.push_back(one(strong));
    return o;
}
const Vec kNoWord(12, 0.0);

// p may be "" or absent (null): both give [1, 0, 0 ...].
Vec groupsOf(const std::string* p)
{
    Vec o;
    o.push_back(one(p == nullptr || p->empty()));
    for (const Words& g : groups())
        o.push_back(one(p != nullptr && has(g, *p)));
    return o;
}
Vec phoneCode(const std::string* p)
{
    Vec o;
    for (const std::string& q : phoneList())
        o.push_back(one(p != nullptr && q == *p));
    return o;
}
int syllableCount(const Word& word)
{
    int n = 0;
    for (const Phone& q : word.phones)
        n += isVowel(q.p) ? 1 : 0;
    return std::max(1, n);
}

int cheapest(const Vec& cost)
{
    int best = 0;
    for (int i = 1; i < static_cast<int>(cost.size()); ++i)
        if (cost[static_cast<std::size_t>(i)] < cost[static_cast<std::size_t>(best)])
            best = i;
    return best;
}

// ---- What the networks see: the text as numbers. The order must be that of the training.

struct Syllable {
    int word = 0;
    int k = 0;   // its number in the word
    int of = 1;
    std::vector<int> phones;
    int vowel = -1;
    int stress = 0;
    int phrase[2] {0, 0};
    int part[2] {0, 0};
    double accent = 0.0;
    double last = 0.0;
};

struct SentencePhone {
    std::string p;
    int syllable = 0;
    int role = 0;  // 0 before the vowel, 1 vowel, 2 after it
    int i = 0;     // place in the syllable
    int word = 0;
};

struct Sentence {
    const std::vector<Word>& words;
    const std::vector<int>& pauses;
    std::vector<Syllable> syllables;
    std::vector<SentencePhone> phones;
    std::vector<Vec> kinds;

    Sentence(const std::vector<Word>& w, const std::vector<int>& p) : words(w), pauses(p)
    {
        for (int word = 0; word < static_cast<int>(words.size()); ++word) {
            const std::vector<Phone>& list = words[static_cast<std::size_t>(word)].phones;
            std::vector<int> vowels;
            for (int i = 0; i < static_cast<int>(list.size()); ++i)
                if (isVowel(list[static_cast<std::size_t>(i)].p))
                    vowels.push_back(i);
            // A syllable starts with as many consonants as a word can start with.
            std::vector<int> starts = {0};
            for (std::size_t k = 1; k < vowels.size(); ++k) {
                const int v = vowels[k];
                const auto canStart = [&](const int a) {
                    if (a == v - 1)
                        return list[static_cast<std::size_t>(a)].p != "NG";
                    std::string from;
                    for (int j = a; j < v; ++j)
                        from += (j > a ? " " : "") + list[static_cast<std::size_t>(j)].p;
                    return has(onsets(), from);
                };
                int a = v;
                while (a - 1 > vowels[k - 1] && canStart(a - 1))
                    --a;
                starts.push_back(a);
            }
            for (std::size_t k = 0; k < starts.size(); ++k) {
                const int a = starts[k];
                const int v = k < vowels.size() ? vowels[k] : -1;
                Syllable syllable;
                syllable.word = word;
                syllable.k = static_cast<int>(k);
                syllable.of = static_cast<int>(starts.size());
                syllable.stress = v < 0 ? 0 : list[static_cast<std::size_t>(v)].stress;
                const int stop = k + 1 < starts.size() ? starts[k + 1] : static_cast<int>(list.size());
                for (int i = a; i < stop; ++i) {
                    if (i == v)
                        syllable.vowel = static_cast<int>(phones.size());
                    syllable.phones.push_back(static_cast<int>(phones.size()));
                    const int role = v < 0 || i < v ? 0 : i == v ? 1 : 2;
                    phones.push_back({list[static_cast<std::size_t>(i)].p, static_cast<int>(syllables.size()), role, i - a, word});
                }
                syllables.push_back(std::move(syllable));
            }
        }
        for (const Word& word : words)
            kinds.push_back(wordKind(word));
        // Each syllable: first and last syllable of its phrase, between pauses and between marks of the text.
        const auto parts = [this](auto cut, auto keep) {
            int from = 0;
            const int n = static_cast<int>(syllables.size());
            for (int i = 0; i < n; ++i) {
                const Syllable& s = syllables[static_cast<std::size_t>(i)];
                if (i < n - 1 && (syllables[static_cast<std::size_t>(i + 1)].word == s.word || !cut(s.word)))
                    continue;
                for (int j = from; j <= i; ++j)
                    keep(syllables[static_cast<std::size_t>(j)], from, i);
                from = i + 1;
            }
        };
        parts([this](int w) { return pauses[static_cast<std::size_t>(w)] != 0; },
              [](Syllable& s, int a, int b) { s.phrase[0] = a; s.phrase[1] = b; });
        parts([this](int w) { return !words[static_cast<std::size_t>(w)].end.empty(); },
              [](Syllable& s, int a, int b) { s.part[0] = a; s.part[1] = b; });
        for (Syllable& s : syllables) {
            s.accent = one(s.stress == 1 && !words[static_cast<std::size_t>(s.word)].func);
            s.last = one(s.k == s.of - 1 && (pauses[static_cast<std::size_t>(s.word)] != 0 ||
                                             s.word == static_cast<int>(words.size()) - 1));
        }
    }

    int syllablesSincePause(const int word) const
    {
        int n = 0;
        for (int w = word; w >= 0 && (w == word || pauses[static_cast<std::size_t>(w)] == 0); --w)
            for (const Syllable& s : syllables)
                n += s.word == w ? 1 : 0;
        return n;
    }

    const std::string* phoneAt(const int i) const
    {
        return i >= 0 && i < static_cast<int>(phones.size()) ? &phones[static_cast<std::size_t>(i)].p : nullptr;
    }

    Vec syllableInput(const int i) const
    {
        const int n = static_cast<int>(syllables.size());
        const Syllable& s = syllables[static_cast<std::size_t>(i)];
        Vec o;
        for (int d = -2; d <= 2; ++d) {
            if (i + d < 0 || i + d >= n) {
                append(o, {1, 0, 0, 0, 0, 0, 0});
                continue;
            }
            const Syllable& q = syllables[static_cast<std::size_t>(i + d)];
            const bool schwa = (q.vowel < 0 || phones[static_cast<std::size_t>(q.vowel)].p == "AH") && q.stress == 0;
            const double small = one(words[static_cast<std::size_t>(q.word)].func);
            append(o, {0, one(q.stress == 1), one(q.stress == 2), q.accent, small, q.last, one(schwa)});
        }
        const int a = s.phrase[0], b = s.phrase[1], c = s.part[0], d = s.part[1];
        const auto accents = [this](const int x, const int y) {
            double total = 0.0;
            for (int j = std::max(0, x); j <= y && j < static_cast<int>(syllables.size()); ++j)
                total += syllables[static_cast<std::size_t>(j)].accent;
            return total;
        };
        const double before = accents(a, i - 1);
        const double after = accents(i + 1, b);
        const std::string& markEnd = words[static_cast<std::size_t>(syllables[static_cast<std::size_t>(d)].word)].end;
        const std::string mark = markEnd.empty() ? "." : markEnd;
        const std::string lastMark = words.back().end.empty() ? "." : words.back().end;
        append(o, {cap(i - a, 4), cap(i - a, 12), cap(b - i, 4), cap(b - i, 12), cap(i, 4), cap(i, 16), cap(n - 1 - i, 4),
                   cap(n - 1 - i, 16), cap(i - c, 8), cap(d - i, 8), one(b == n - 1), one(a == 0), one(i == b), one(i == a)});
        append(o, {cap(before, 1), cap(before, 4), cap(after, 1), cap(after, 4),
                   static_cast<double>(i - a) / std::max(1, b - a), static_cast<double>(i) / std::max(1, n - 1),
                   cap(b - a, 16), cap(n, 24)});
        const std::string first = lower(words[0].text);
        const bool question = first == "who" || first == "what" || first == "where" || first == "when" ||
                              first == "why" || first == "how";
        append(o, {one(s.k == 0), one(s.k == s.of - 1), cap(s.of - 1, 3), one(mark == ","), one(mark == "?"),
                   one(lastMark == "?"), one(lastMark == "!"), one(question)});
        append(o, kinds[static_cast<std::size_t>(s.word)]);
        append(o, s.word + 1 < static_cast<int>(kinds.size()) ? kinds[static_cast<std::size_t>(s.word + 1)] : kNoWord);
        return o;
    }

    std::vector<Vec> phoneInputs() const
    {
        std::vector<Vec> ofSyllable;
        for (int i = 0; i < static_cast<int>(syllables.size()); ++i)
            ofSyllable.push_back(syllableInput(i));
        const int count = static_cast<int>(phones.size());
        const auto pauseAfter = [&](const int a) {
            return a >= 0 && a + 1 < count && phones[static_cast<std::size_t>(a)].word != phones[static_cast<std::size_t>(a + 1)].word &&
                   pauses[static_cast<std::size_t>(phones[static_cast<std::size_t>(a)].word)] != 0;
        };
        static const std::string empty;
        std::vector<Vec> out;
        for (int i = 0; i < count; ++i) {
            const SentencePhone& q = phones[static_cast<std::size_t>(i)];
            const Syllable& s = syllables[static_cast<std::size_t>(q.syllable)];
            const std::string* left = pauseAfter(i - 1) ? &empty : phoneAt(i - 1);
            const std::string* right = pauseAfter(i) ? &empty : phoneAt(i + 1);
            const auto countRole = [&](const int role) {
                int n = 0;
                for (const int j : s.phones)
                    n += phones[static_cast<std::size_t>(j)].role == role ? 1 : 0;
                return cap(n, 3);
            };
            // `left && phones[i - 2]?.p`: "" or null when there is no left
            const std::string* leftLeft = (left == nullptr || left->empty()) ? left : phoneAt(i - 2);
            const std::string* rightRight = (right == nullptr || right->empty()) ? right : phoneAt(i + 2);
            Vec x = phoneCode(&q.p);
            append(x, phoneCode(left));
            append(x, phoneCode(right));
            append(x, groupsOf(leftLeft));
            append(x, groupsOf(rightRight));
            append(x, {one(q.role == 0), one(q.role == 1), one(q.role == 2), countRole(2), countRole(0),
                       cap(static_cast<double>(s.phones.size()) - 1 - q.i, 3), cap(q.i, 3),
                       one(left != nullptr && *left == q.p), one(right != nullptr && *right == q.p)});
            append(x, ofSyllable[static_cast<std::size_t>(q.syllable)]);
            out.push_back(std::move(x));
        }
        return out;
    }

    // lengthOf: the length of each syllable, s.
    std::vector<Vec> pitchInputs(const Vec& lengthOf) const
    {
        const int n = static_cast<int>(syllables.size());
        const auto size = [&](const int i) {
            return i < 0 || i >= n ? 0.0 : std::log(std::max(0.03, lengthOf[static_cast<std::size_t>(i)]) / 0.18);
        };
        std::vector<Vec> out;
        for (int i = 0; i < n; ++i) {
            const Syllable& s = syllables[static_cast<std::size_t>(i)];
            const std::string* lastBefore = nullptr;
            const std::string* firstAfter = nullptr;
            for (const int j : s.phones) {
                const SentencePhone& q = phones[static_cast<std::size_t>(j)];
                if (q.role == 0)
                    lastBefore = &q.p;
                if (q.role == 2 && firstAfter == nullptr)
                    firstAfter = &q.p;
            }
            Vec x = groupsOf(lastBefore);
            append(x, groupsOf(s.vowel >= 0 ? &phones[static_cast<std::size_t>(s.vowel)].p : nullptr));
            append(x, groupsOf(firstAfter));
            append(x, {size(i), size(i - 1), size(i + 1)});
            append(x, syllableInput(i));
            out.push_back(std::move(x));
        }
        return out;
    }

    struct MelodyInput {
        Vec x;
        int part = 0;
        std::array<double, 4> at {};
        bool hasAt = false;
    };
    // Also: the kind of its part of the text, and the place round the strongest syllable of the part (its last accent).
    std::vector<MelodyInput> melodyInputs(const std::vector<Vec>& inputs, const std::vector<std::string>& kinds) const
    {
        std::vector<MelodyInput> out;
        int part = -1;
        for (int i = 0; i < static_cast<int>(syllables.size()); ++i) {
            const Syllable& s = syllables[static_cast<std::size_t>(i)];
            const int a = s.part[0], b = s.part[1];
            if (i == a)
                ++part;
            const auto lastWith = [&](auto test) {
                for (int j = b; j > a; --j)
                    if (test(syllables[static_cast<std::size_t>(j)]))
                        return j;
                return a;
            };
            int top = lastWith([](const Syllable& q) { return q.accent != 0.0; });
            if (syllables[static_cast<std::size_t>(top)].accent == 0.0)
                top = lastWith([](const Syllable& q) { return q.stress == 1; });
            MelodyInput m;
            m.x = inputs[static_cast<std::size_t>(i)];
            for (const char* k : kMelodyKinds)
                m.x.push_back(one(kinds[static_cast<std::size_t>(part)] == k));
            for (const char* k : kMelodyKinds)
                m.x.push_back(one(kinds.back() == k));
            append(m.x, {one(i == top), one(i > top), cap(std::max(0, i - top), 3), cap(std::max(0, top - i), 3),
                         cap(std::max(0, top - i), 10), cap(b - top, 4),
                         i > top ? static_cast<double>(i - top) / (b - top) : 0.0});
            m.part = part;
            m.hasAt = i >= top;
            for (int k = 0; k < 4; ++k)
                m.at[static_cast<std::size_t>(k)] = (static_cast<double>(4 * (i - top) + k) / (4 * (b - top) + 3)) * 8.0;
            out.push_back(std::move(m));
        }
        return out;
    }

    // What must agree between a syllable of the text and an example.
    std::vector<std::array<double, 12>> patterns() const
    {
        std::vector<std::array<double, 12>> out;
        const int n = static_cast<int>(syllables.size());
        for (int i = 0; i < n; ++i) {
            const Syllable& s = syllables[static_cast<std::size_t>(i)];
            const int a = s.phrase[0], b = s.phrase[1];
            const auto hasRole = [&](const int role) {
                for (const int j : s.phones)
                    if (phones[static_cast<std::size_t>(j)].role == role)
                        return 1.0;
                return 0.0;
            };
            out.push_back({s.accent, one(s.stress == 1), one(words[static_cast<std::size_t>(s.word)].func), s.last,
                           static_cast<double>(std::min(3, i - a)), static_cast<double>(std::min(3, b - i)),
                           one(i == n - 1), one(s.k == s.of - 1),
                           one(s.vowel >= 0 && has(longVowels(), phones[static_cast<std::size_t>(s.vowel)].p)),
                           hasRole(0), hasRole(2), one(a == 0)});
        }
        return out;
    }

    // The same for a consonant: six values from 0 to 3.
    std::array<double, 6> dipContext(const int i, const double length) const
    {
        const Syllable& s = syllables[static_cast<std::size_t>(phones[static_cast<std::size_t>(i)].syllable)];
        const auto voiced = [this](const int j) {
            const std::string* p = phoneAt(j);
            return 2.0 * one(p != nullptr && voicedPhone(*p));
        };
        return {2.0 * one(phones[static_cast<std::size_t>(i)].role == 0), one(s.stress == 1), voiced(i - 1), voiced(i + 1),
                one(length >= 0.045) + one(length >= 0.07) + one(length >= 0.1), s.last};
    }
};

// For each word but the last: is there a pause after it?
std::vector<Vec> pauseInputsOf(const std::vector<Word>& words)
{
    std::vector<Vec> kinds;
    std::vector<int> count;
    int total = 0;
    for (const Word& w : words) {
        kinds.push_back(wordKind(w));
        count.push_back(syllableCount(w));
        total += count.back();
    }
    int from = 0;  // syllables since the last mark
    int all = 0;
    std::vector<Vec> out;
    for (std::size_t i = 0; i + 1 < words.size(); ++i) {
        const Word& w = words[i];
        from += count[i];
        all += count[i];
        std::size_t next = words.size();
        for (std::size_t j = i + 1; j < words.size(); ++j)
            if (!words[j].end.empty()) {
                next = j;
                break;
            }
        int to = 0;
        for (std::size_t j = i + 1; j < (next == words.size() ? words.size() : next + 1); ++j)
            to += count[j];
        const bool mark = !w.end.empty();
        Vec x = {one(mark), one(w.end == ","), one(mark && w.end != ","), cap(from, 4), cap(from, 12), cap(to, 4),
                 cap(to, 12), cap(all, 16), cap(total - all, 16), cap(total, 24), cap(count[i], 4), cap(count[i + 1], 4)};
        append(x, kinds[i]);
        append(x, kinds[i + 1]);
        append(x, i + 2 < kinds.size() ? kinds[i + 2] : kNoWord);
        const Vec endGroups = groupsOf(&w.phones.back().p);
        const Vec startGroups = groupsOf(&words[i + 1].phones.front().p);
        x.insert(x.end(), endGroups.begin() + 1, endGroups.end());
        x.insert(x.end(), startGroups.begin() + 1, startGroups.end());
        if (mark)
            from = 0;
        out.push_back(std::move(x));
    }
    return out;
}

// The kind of each part between two marks: '.' statement, ',' it goes on, 'list' some short parts, 'yn' a question for
// yes or no, 'wh' a question with who, what ..., 'tag' "..., isn't it?", 'say' a statement with a question mark.
std::vector<std::string> kindsOfParts(const std::vector<Word>& words)
{
    static const Words wh = setOf("who whom whose what which where when why how");
    static const Words helpers = setOf("is are was were am do does did have has had can could will would shall should may "
                                       "might must ain");
    static const Words leaders = setOf("and but so then well oh now or yes no please");
    std::vector<std::string> text;
    for (const Word& w : words) {
        std::string t = lower(w.text);
        // .replace(/n?'.*/, ''): from the first apostrophe (and an n before it) to the end
        const std::size_t quote = t.find('\'');
        if (quote != std::string::npos)
            t = t.substr(0, quote > 0 && t[quote - 1] == 'n' ? quote - 1 : quote);
        text.push_back(t);
    }
    const auto textAt = [&text](const int i) { return i >= 0 && i < static_cast<int>(text.size()) ? text[static_cast<std::size_t>(i)] : std::string("\x01"); };
    std::vector<std::array<int, 2>> parts;  // first and last word
    int from = 0;
    for (int i = 0; i < static_cast<int>(words.size()); ++i) {
        if (words[static_cast<std::size_t>(i)].end.empty() && i < static_cast<int>(words.size()) - 1)
            continue;
        parts.push_back({from, i});
        from = i + 1;
    }
    const int m = static_cast<int>(parts.size()) - 1;
    const auto isShort = [&](const int j) { return j >= 0 && j < m && parts[static_cast<std::size_t>(j)][1] - parts[static_cast<std::size_t>(j)][0] < 3; };
    const auto inList = [&](const int j) {
        return m > 1 && isShort(j) && (j == 0 || isShort(j - 1) || j == m - 1) && (isShort(j + 1) || isShort(j - 1));
    };
    std::vector<std::string> kinds;
    for (int j = 0; j <= m; ++j)
        kinds.push_back(j == m ? "." : inList(j) ? "list" : ",");
    if (words.back().end != "?")
        return kinds;

    // The kind of a question by the first word of a part; '' = it does not start like a question.
    const auto start = [&](const std::array<int, 2>& p) -> std::string {
        int i = p[0];
        const int b = p[1];
        while (i < b && has(leaders, textAt(i)))
            ++i;
        const bool isPreposition = i < b && has(kindsOfWords()[1], lower(words[static_cast<std::size_t>(i)].text));
        if (has(wh, textAt(i)) || (isPreposition && has(wh, textAt(i + 1))))
            return "wh";  // "in which"
        return has(helpers, textAt(i)) ? "yn" : "";
    };
    const int c = parts[static_cast<std::size_t>(m)][0], d = parts[static_cast<std::size_t>(m)][1];
    const std::string first = start(parts[0]);
    bool isTag = m > 0 && d > c && has(helpers, textAt(c));
    for (int i = c + 1; isTag && i <= d; ++i) {
        static const Words tagWords = setOf("i you he she it we they there not");
        isTag = has(tagWords, textAt(i));
    }
    if (isTag && first != "yn") {
        kinds[static_cast<std::size_t>(m)] = "tag";
    } else if (m > 0 && textAt(c) == "or" && (first == "yn" || start(parts[static_cast<std::size_t>(m - 1)]) == "yn")) {
        std::fill(kinds.begin(), kinds.end(), "yn");  // "tea, or coffee?": up, then down
        kinds[static_cast<std::size_t>(m)] = "wh";
    } else if (first == "wh" && start(parts[static_cast<std::size_t>(m)]) == "yn" && !has(helpers, textAt(1))) {
        kinds[static_cast<std::size_t>(m)] = "yn";  // "When it rained, did you go?"
    } else {
        std::string k = first;
        if (k.empty())
            k = start(parts[static_cast<std::size_t>(m)]);
        for (std::size_t j = 0; k.empty() && j < parts.size(); ++j)
            k = start(parts[j]);
        kinds[static_cast<std::size_t>(m)] = k.empty() ? "say" : k;
    }
    return kinds;
}

struct Timer {
    const Model& m;
    std::vector<int> sentenceOf;
    std::vector<std::uint8_t> patterns;

    explicit Timer(const Model& model) : m(model)
    {
        for (std::size_t i = 0; i < m.exampleSentences.size(); ++i)
            for (int k = 0; k < m.exampleSentences[i]; ++k)
                sentenceOf.push_back(static_cast<int>(i));
        // The pattern of each example syllable: twelve small numbers, packed in 14 bits.
        for (std::size_t j = 0; j < sentenceOf.size(); ++j) {
            int bits = static_cast<int>(m.exampleSignature.values[2 * j]) |
                       (static_cast<int>(m.exampleSignature.values[2 * j + 1]) << 7);
            for (const int n : kPatternBits) {
                patterns.push_back(static_cast<std::uint8_t>(bits & ((1 << n) - 1)));
                bits >>= n;
            }
        }
    }

    double examplePitch(const std::size_t i) const { return m.examplePitch.values[i]; }

    // 1 for each word with a pause after it.
    std::vector<int> pausesOf(const std::vector<Word>& words) const
    {
        Vec wish;
        for (const Vec& x : pauseInputsOf(words))
            wish.push_back(answer(m.pause, x)[0]);
        const int n = static_cast<int>(words.size());
        std::vector<int> out(static_cast<std::size_t>(n), 0);
        for (int i = 0; i < n - 1; ++i)
            out[static_cast<std::size_t>(i)] = wish[static_cast<std::size_t>(i)] > -0.4 ? 1 : 0;
        std::vector<int> count;
        std::vector<Vec> kinds;
        for (const Word& w : words) {
            count.push_back(syllableCount(w));
            kinds.push_back(wordKind(w));
        }
        // A good place: a mark of the text, before "and" or "if", before a preposition; not after a small word.
        const auto place = [&](const int i) {
            const Vec& next = kinds[static_cast<std::size_t>(i + 1)];
            if (!words[static_cast<std::size_t>(i)].end.empty())
                return 100.0;
            if (words[static_cast<std::size_t>(i)].func || kinds[static_cast<std::size_t>(i)][0] != 0.0)
                return -100.0;
            return next[4] != 0.0 || next[5] != 0.0 ? 3.0 : next[1] != 0.0 ? 1.5 : next[8] != 0.0 || next[11] != 0.0 ? -1.0 : 0.0;
        };
        const auto syllablesIn = [&](const int a, const int b) {
            int s = 0;
            for (int i = a; i <= b; ++i)
                s += count[static_cast<std::size_t>(i)];
            return s;
        };
        std::function<void(int, int)> split;
        split = [&](const int a, const int b) {
            const int all = syllablesIn(a, b);
            bool marked = false;
            for (int i = a; i < b; ++i)
                marked = marked || !words[static_cast<std::size_t>(i)].end.empty();
            if (all <= kLongest || (all <= kLongestWithoutMark && !marked))
                return;
            int best = -1;
            double top = -std::numeric_limits<double>::infinity();
            for (int i = a; i < b; ++i) {
                const int left = syllablesIn(a, i);
                const int shorter = std::min(left, all - left);
                const double value = wish[static_cast<std::size_t>(i)] + place(i) - 0.15 * std::max(0.0, kLongest / 2.0 - shorter);
                if (shorter >= 4 && value > top) {
                    top = value;
                    best = i;
                }
            }
            if (top < -50.0)
                return;
            out[static_cast<std::size_t>(best)] = 1;
            split(a, best);
            split(best + 1, b);
        };
        int from = 0;
        for (int i = 0; i < n; ++i) {
            if (out[static_cast<std::size_t>(i)] == 0 && i < n - 1)
                continue;
            split(from, i);
            from = i + 1;
        }
        return out;
    }

    // For the pattern of each syllable the number of an example. The cheapest way through all examples: it goes on in
    // the same sentence where that fits, and jumps where another one fits better.
    std::vector<int> findExamples(const std::vector<std::array<double, 12>>& wanted, RandomFrom& random) const
    {
        const std::size_t count = sentenceOf.size();
        Vec luck;
        for (std::size_t i = 0; i < m.exampleSentences.size(); ++i)
            luck.push_back(random() * 3.0);
        std::vector<std::vector<int>> cameFrom;
        Vec cost;
        for (const auto& want : wanted) {
            Vec now(count);
            std::vector<int> from(count, 0);
            const int best = cost.empty() ? 0 : cheapest(cost);
            const double end = cost.empty() ? 0.0 : examplePitch(4 * static_cast<std::size_t>(best) + 3);
            for (std::size_t j = 0; j < count; ++j) {
                double c = luck[static_cast<std::size_t>(sentenceOf[j])];
                for (std::size_t k = 0; k < 12; ++k)
                    c += kPatternCost[k] * std::fabs(want[k] - patterns[12 * j + k]);
                if (!cost.empty()) {
                    const double goOn = j > 0 && sentenceOf[j - 1] == sentenceOf[j] ? cost[j - 1] : std::numeric_limits<double>::infinity();
                    const double step = std::fabs(end - examplePitch(4 * j));
                    const double jump = cost[static_cast<std::size_t>(best)] + (want[4] == 0.0 ? 0.5 : 3.0) + 1.5 * step;
                    from[j] = goOn <= jump ? static_cast<int>(j) - 1 : best;
                    c += std::min(goOn, jump);
                }
                now[j] = c;
            }
            cost = std::move(now);
            cameFrom.push_back(std::move(from));
        }
        std::vector<int> out(wanted.size());
        int j = cheapest(cost);
        for (std::size_t k = cameFrom.size(); k-- > 0;) {
            out[k] = j;
            j = cameFrom[k][static_cast<std::size_t>(j)];
        }
        return out;
    }

    // The melody of a part that ends with a comma or a question mark; empty for a statement.
    std::vector<Vec> melodyOf(const Sentence& s, const std::vector<Vec>& inputs, RandomFrom random) const
    {
        const std::vector<std::string> kinds = kindsOfParts(s.words);
        std::vector<int> ends;
        for (const std::string& kind : kinds) {
            const auto found = m.endShares.find(kind);
            if (found == m.endShares.end()) {
                ends.push_back(-1);
                continue;
            }
            const Vec& shares = found->second;
            double u = random() * sum(shares);
            std::size_t k = 0;
            while (k < shares.size() - 1 && (u -= shares[k]) > 0.0)
                ++k;
            ends.push_back(static_cast<int>(k));
        }
        std::vector<Vec> out;
        for (const auto& input : s.melodyInputs(inputs, kinds)) {
            const int e = ends[static_cast<std::size_t>(input.part)];
            if (e < 0 || e >= static_cast<int>(m.ends.size())) {
                out.emplace_back();
                continue;
            }
            const auto& end = m.ends[static_cast<std::size_t>(e)];
            // The value of this end at the four places: before the strongest syllable a level, then a line of nine points.
            Vec x = input.x;
            x.push_back(0.0);
            for (std::size_t k = 0; k < m.ends.size(); ++k)
                x.push_back(one(static_cast<int>(k) == e));
            for (const double u : input.at) {
                if (!input.hasAt) {
                    x.push_back(end[0] / 3.0);
                    continue;
                }
                const int k = std::min(7, static_cast<int>(std::floor(u)));
                x.push_back((end[static_cast<std::size_t>(k + 1)] + (end[static_cast<std::size_t>(k + 2)] - end[static_cast<std::size_t>(k + 1)]) * (u - k)) / 3.0);
            }
            out.push_back(answer(m.melody, x));
        }
        double total = 0.0;
        int said = 0;
        for (const Vec& y : out)
            if (!y.empty()) {
                total += sum(y);
                ++said;
            }
        const double middle = said ? total / said / 4.0 : 0.0;
        for (Vec& y : out)
            for (double& v : y)
                v = m.melodyMiddle + middle + m.melodyGain * (v - middle);
        return out;
    }

    // The pressure behind a closed mouth slows the vocal folds, so the pitch dips in a consonant. Each one takes the
    // dip of a real consonant with neighbours of the same kind.
    std::vector<std::array<double, 2>> withDips(const std::vector<std::array<double, 2>>& points, const Sentence& s,
                                                const std::vector<TimedPhone>& phones, RandomFrom random) const
    {
        const auto at = [&points](const double t) {
            std::size_t i = 1;
            while (i < points.size() - 1 && points[i][0] < t)
                ++i;
            const double ta = points[i - 1][0], a = points[i - 1][1], tb = points[i][0], b = points[i][1];
            return a + (b - a) * clip((t - ta) / std::max(1e-6, tb - ta), 0.0, 1.0);
        };
        std::vector<std::array<double, 2>> dips;
        std::vector<std::array<double, 2>> used;
        for (std::size_t i = 0; i < phones.size(); ++i) {
            const TimedPhone& q = phones[i];
            const auto found = m.dips.find(q.p);
            if (found == m.dips.end())
                continue;
            const Dip& real = found->second;
            const auto want = s.dipContext(static_cast<int>(i), q.t1 - q.t0);
            std::size_t best = 0;
            double top = std::numeric_limits<double>::infinity();
            for (std::size_t k = 0; k < real.contexts.size(); ++k) {
                double far = 1.5 * random();
                for (std::size_t j = 0; j < want.size(); ++j)
                    far += std::fabs(static_cast<double>((real.contexts[k] >> (2 * j)) & 3) - want[j]);
                if (far < top) {
                    top = far;
                    best = k;
                }
            }
            for (int j = 0; j < 5; ++j) {
                const double t = q.t0 + (q.t1 - q.t0) * (0.1 + 0.2 * j);
                dips.push_back({t, at(t) + real.values.values[5 * best + static_cast<std::size_t>(j)] * m.dipScale});
            }
            used.push_back({q.t0, q.t1});
        }
        std::vector<std::array<double, 2>> out;
        for (const auto& p : points) {
            bool inside = false;
            for (const auto& u : used)
                inside = inside || (p[0] >= u[0] && p[0] <= u[1]);
            if (!inside)
                out.push_back(p);
        }
        out.insert(out.end(), dips.begin(), dips.end());
        std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a[0] < b[0]; });
        return out;
    }

    // The times when the vocal folds close, from the pitch in semitones over 100 Hz. No two periods are equal: the
    // length wanders a little, more where the voice starts and stops.
    Vec closingsOf(const std::vector<TimedPhone>& phones, const std::vector<std::array<double, 2>>& points,
                   const double duration, RandomFrom& random) const
    {
        constexpr double H = 0.005;  // s, step of the smooth line
        const int n = static_cast<int>(std::ceil(duration / H)) + 12;
        Vec raw(static_cast<std::size_t>(n));
        std::size_t k = 0;
        for (int i = 0; i < n; ++i) {
            const double t = (i - 6) * H;
            while (k < points.size() - 1 && points[k + 1][0] < t)
                ++k;
            const double ta = points[k][0], a = points[k][1];
            const auto& pb = points[std::min(k + 1, points.size() - 1)];
            const double tb = pb[0], b = pb[1];
            if (t <= ta || tb <= ta)
                raw[static_cast<std::size_t>(i)] = a;
            else
                raw[static_cast<std::size_t>(i)] = t >= tb ? b : a + ((b - a) * (t - ta)) / (tb - ta);
        }
        std::array<double, 15> bell {};
        double bellSum = 0.0;
        for (int d = 0; d < 15; ++d) {
            const double x = ((d - 7) * H) / 0.006;
            bell[static_cast<std::size_t>(d)] = std::exp(-0.5 * x * x);
            bellSum += bell[static_cast<std::size_t>(d)];
        }
        Vec smooth(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) {
            double s = 0.0;
            for (int d = 0; d < 15; ++d)
                s += bell[static_cast<std::size_t>(d)] * raw[static_cast<std::size_t>(std::clamp(i + d - 7, 0, n - 1))];
            smooth[static_cast<std::size_t>(i)] = s / bellSum;
        }
        const auto pitchAt = [&](const double t) {
            const double x = clip(t / H + 6.0, 0.0, n - 2.0);
            const auto i = static_cast<std::size_t>(std::floor(x));
            return smooth[i] + (smooth[i + 1] - smooth[i]) * (x - static_cast<double>(i));
        };
        const auto normal = [&random]() {
            const double a = std::sqrt(-2.0 * std::log(1.0 - random()));
            return a * std::cos(2.0 * 3.14159265358979323846 * random());
        };
        const Wander& w = m.wander;
        struct Run {
            double from, to, size;
        };
        std::vector<Run> runs;  // parts with voice
        for (const TimedPhone& q : phones) {
            if (!voicedPhone(q.p))
                continue;
            if (!runs.empty() && q.t0 - runs.back().to < 0.01)
                runs.back().to = q.t1;
            else
                runs.push_back({q.t0, q.t1, 1.0});
        }
        for (Run& r : runs)
            r.size = std::exp(w.run * normal());
        Vec out = {-0.02};
        double drift = 0.0;
        k = 0;
        while (out.back() < duration + 0.02) {
            const double t = out.back();
            const double period = 0.01 * std::pow(2.0, -pitchAt(t) / 12.0);
            while (!runs.empty() && k < runs.size() - 1 && t > runs[k].to)
                ++k;
            const Run r = runs.empty() ? Run {0.0, 0.0, 1.0} : runs[k];
            drift *= w.keep;
            double jump = 0.0;
            if (t >= r.from - period && t <= r.to) {
                const double start = w.start * std::exp(-std::max(0.0, t - r.from) / period / w.nStart);
                const double end = w.end * std::exp(-std::max(0.0, r.to - t) / period / w.nEnd);
                const double c = r.size * (1.0 + start + end);
                drift += w.walk * c * normal();
                jump = w.white * c * normal();
            }
            out.push_back(t + period * std::exp(clip(drift + jump, -0.12, 0.12)));
        }
        return out;
    }
};

}  // namespace

Said say(const Model& m, const std::vector<Word>& words, const double slow, const double shift)
{
    static const Timer* timer = new Timer(m);  // built once; the model never changes
    std::string text;
    for (std::size_t i = 0; i < words.size(); ++i)
        text += (i ? " " : "") + words[i].text;
    RandomFrom random(text);
    const std::vector<int> pauses = timer->pausesOf(words);
    const Sentence s(words, pauses);
    const std::vector<int> examples = timer->findExamples(s.patterns(), random);

    // Lengths, s. A consonant takes half of a change of the speed.
    const std::vector<Vec> phoneInputs = s.phoneInputs();
    Vec lengths;
    for (std::size_t i = 0; i < phoneInputs.size(); ++i)
        lengths.push_back(0.08 * std::pow(slow, s.phones[i].role == 1 ? 1.0 : 0.5) *
                          std::exp(0.5 * answer(m.length, phoneInputs[i])[0]));
    const std::vector<Vec> pauseInputs = pauseInputsOf(words);
    double t = 0.0475;
    Said said;
    for (std::size_t i = 0; i < s.phones.size(); ++i) {
        const SentencePhone& q = s.phones[i];
        TimedPhone o;
        o.p = q.p;
        o.word = q.word;
        o.t0 = t;
        t += std::max(0.02, lengths[i]);
        o.t1 = t;
        if (pauses[static_cast<std::size_t>(q.word)] != 0 && i + 1 < s.phones.size() && s.phones[i + 1].word != q.word) {
            for (int k = 0; k < 3; ++k)
                (void)random();  // not used; without them closingsOf() would get other numbers
            const double usual = 0.1 * slow * std::exp(answer(m.pauseLength, pauseInputs[static_cast<std::size_t>(q.word)])[0]);
            const bool breath = s.syllables.size() > 28 && s.syllablesSincePause(q.word) > 10;
            t += std::max(breath ? 0.28 * slow : 0.05, usual);
        }
        said.phones.push_back(o);
    }
    said.duration = t + 0.0575;

    // Pitch: four values for each syllable, in units of three semitones.
    Vec lengthOf;
    for (const Syllable& y : s.syllables)
        lengthOf.push_back(said.phones[static_cast<std::size_t>(y.phones.back())].t1 - said.phones[static_cast<std::size_t>(y.phones.front())].t0);
    const std::vector<Vec> inputs = s.pitchInputs(lengthOf);
    std::vector<Vec> usual;
    double usualSum = 0.0;
    for (const Vec& x : inputs) {
        usual.push_back(answer(m.pitch, x));
        usualSum += sum(usual.back());
    }
    const double middle = usualSum / static_cast<double>(usual.size()) / 4.0;
    const std::vector<Vec> melody = timer->melodyOf(s, inputs, RandomFrom("tune " + text));
    std::vector<std::array<double, 2>> points;
    for (std::size_t k = 0; k < s.syllables.size(); ++k) {
        const Syllable& y = s.syllables[k];
        const int from = y.vowel >= 0 ? y.vowel : y.phones.front();
        int to = from;
        while (to < y.phones.back()) {
            const std::string& p = said.phones[static_cast<std::size_t>(to + 1)].p;
            if (p != "M" && p != "N" && p != "NG" && p != "L" && p != "R")
                break;
            ++to;
        }
        const double a = said.phones[static_cast<std::size_t>(from)].t0;
        const double b = said.phones[static_cast<std::size_t>(to)].t1;
        for (std::size_t j = 0; j < 4; ++j) {
            const double statement = middle + 1.3 * (usual[k][j] - middle) +
                                     0.6 * timer->examplePitch(4 * static_cast<std::size_t>(examples[k]) + j);
            const double v = !melody[k].empty() ? melody[k][j] : statement;
            points.push_back({a + (b - a) * kRime[j], shift + 3.0 * v});
        }
    }
    const auto line = timer->withDips(points, s, said.phones, RandomFrom("dips " + text));

    // The phrases as he says them: from pause to pause.
    const std::string mark = words.back().end.empty() ? "." : words.back().end;
    said.phrases.push_back({{}, mark});
    for (std::size_t i = 0; i < words.size(); ++i) {
        said.phrases.back().words.push_back(words[i]);
        if (pauses[i] == 0 || i == words.size() - 1)
            continue;
        said.phrases.back().end = ",";
        said.phrases.push_back({{}, mark});
    }
    said.closings = timer->closingsOf(said.phones, line, said.duration, random);
    return said;
}

}  // namespace downspout::sam::gecko::detail
