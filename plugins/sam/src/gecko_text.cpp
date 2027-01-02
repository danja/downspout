// Part of the C++ port of Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.
// geckospeach.js part 2, Words: text -> phrases of words with their sounds.

#include "gecko_internal.hpp"

#include <array>
#include <cctype>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>

namespace downspout::sam::gecko {
namespace detail {

std::string lower(std::string s)
{
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

Vec layer(const Matrix& m, const Vec& inputs)
{
    Vec out(static_cast<std::size_t>(m.rows));
    const double* w = m.values.data();
    const std::size_t cols = static_cast<std::size_t>(m.cols);
    for (std::size_t r = 0; r < out.size(); ++r) {
        double s = 0.0;
        for (std::size_t c = 0; c < cols; ++c)
            s += inputs[c] * w[r * cols + c];
        out[r] = s + m.bias[r];
    }
    return out;
}

Vec answer(const std::vector<Net>& nets, const Vec& x)
{
    std::vector<Vec> all;
    for (const Net& net : nets) {
        Vec h = layer(net.first, x);
        for (double& v : h)
            v = std::tanh(v);
        Vec more = layer(net.second, h);
        for (double& v : more)
            v = std::tanh(v);
        const Vec direct = layer(net.direct, x);
        Vec mixed(h.size());
        for (std::size_t i = 0; i < h.size(); ++i)
            mixed[i] = h[i] + more[i];
        Vec y = layer(net.last, mixed);
        for (std::size_t i = 0; i < y.size(); ++i)
            y[i] += direct[i];
        all.push_back(std::move(y));
    }
    Vec out(all[0].size());
    for (std::size_t i = 0; i < out.size(); ++i) {
        double s = 0.0;
        for (const Vec& y : all)
            s += y[i];
        out[i] = s / static_cast<double>(nets.size());
    }
    return out;
}

}  // namespace detail

using namespace detail;

namespace {

bool endsWith(std::string_view s, std::string_view e) { return s.size() >= e.size() && s.substr(s.size() - e.size()) == e; }
bool startsWith(std::string_view s, std::string_view e) { return s.size() >= e.size() && s.substr(0, e.size()) == e; }
bool isUpper(char c) { return c >= 'A' && c <= 'Z'; }
bool isLowerChar(char c) { return c >= 'a' && c <= 'z'; }
bool isLetter(char c) { return isUpper(c) || isLowerChar(c); }
bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isWordChar(char c) { return isLetter(c) || isDigit(c) || c == '_'; }

std::vector<std::string> split(std::string_view s, std::string_view by)
{
    std::vector<std::string> out;
    std::size_t at = 0;
    while (true) {
        const std::size_t found = s.find(by, at);
        if (found == std::string_view::npos) {
            out.emplace_back(s.substr(at));
            return out;
        }
        out.emplace_back(s.substr(at, found - at));
        at = found + by.size();
    }
}

// Removes the first digit, as "AH0".replace(/\d/, '').
std::string withoutDigit(std::string s)
{
    for (std::size_t i = 0; i < s.size(); ++i)
        if (isDigit(s[i])) {
            s.erase(i, 1);
            break;
        }
    return s;
}

// ---- The dictionary: one long text in the order of the alphabet, "cat K AE1 T +s". A number after a vowel is its
// stress.

std::string dictionaryLine(const std::string& word)
{
    const std::string_view text = model().dictionary;
    std::size_t from = 0;
    std::size_t to = text.size();
    while (from < to) {
        const std::size_t mid = (from + to) >> 1;
        std::size_t start = 0;
        if (mid >= 1) {
            const std::size_t found = text.rfind('\n', mid - 1);  // a line near the middle
            start = found == std::string_view::npos ? 0 : found + 1;
        } else if (!text.empty() && text[0] == '\n') {
            start = 1;
        }
        std::size_t stop = text.find('\n', start);
        if (stop == std::string_view::npos)
            stop = text.size();
        const std::string_view line = text.substr(start, stop - start);
        const std::string_view found = line.substr(0, line.find(' '));
        if (found == word)
            return std::string(line.substr(std::min(line.size(), found.size() + 1)));
        if (found < std::string_view(word))
            from = stop + 1;
        else
            to = start;
    }
    return {};
}

const std::array<const char*, 15> kEndings = {
    {"er's", "ness", "ers", "ing", "man", "'s", "s'", "es", "ed", "er", "rs", "ly", "s", "d", "r"}};

bool isOneOf(std::string_view p, std::initializer_list<std::string_view> list)
{
    return std::find(list.begin(), list.end(), p) != list.end();
}

std::string addEnding(const std::string& sounds, const std::string& ending)
{
    const std::string last = withoutDigit(split(sounds, " ").back());
    const bool quiet = isOneOf(last, {"P", "T", "K", "F", "TH", "S", "SH", "CH", "HH"});  // "cats" S, "dogs" Z
    if (isOneOf(ending, {"'s", "s'", "es", "s"}))
        return sounds + (isOneOf(last, {"S", "Z", "SH", "ZH", "CH", "JH"}) ? " IH Z" : quiet ? " S" : " Z");
    if (ending == "ed" || ending == "d")
        return sounds + (last == "T" || last == "D" ? " IH D" : quiet ? " T" : " D");
    static const std::map<std::string, std::string> others = {{"ing", " IH NG"}, {"ly", " L IY"}, {"ness", " N AH S"},
                                                              {"man", " M AH N"}, {"er", " ER"}, {"r", " ER"}};
    const auto found = others.find(ending);
    return sounds + (found != others.end() ? found->second : " ER Z");
}

// The sounds of a word, or "" for a word that is not here. "a / b": the noun and the verb.
std::string dictionarySounds(const std::string& word)
{
    const std::string own = dictionaryLine(word);
    if (!own.empty())
        return split(own, " +")[0];
    for (const char* e : kEndings) {
        if (!endsWith(word, e))
            continue;
        const std::vector<std::string> parts = split(dictionaryLine(word.substr(0, word.size() - std::string_view(e).size())), " +");
        if (std::find(parts.begin() + 1, parts.end(), e) != parts.end())
            return addEnding(parts[0], e);
    }
    return {};
}

// ---- A word that is not in the dictionary: by its letters, the longest group first. The first vowel gets the stress.

const std::vector<std::pair<std::string, std::string>>& letters()
{
    static const std::vector<std::pair<std::string, std::string>> table = {
        {"tion", "SH AH0 N"}, {"sion", "ZH AH0 N"}, {"ough", "AO"}, {"augh", "AO"}, {"igh", "AY"}, {"tch", "CH"},
        {"dge", "JH"}, {"sh", "SH"}, {"th", "TH"}, {"ph", "F"}, {"wh", "W"}, {"ng", "NG"}, {"qu", "K W"}, {"kn", "N"},
        {"wr", "R"}, {"ee", "IY"}, {"ea", "IY"}, {"oo", "UW"}, {"ou", "AW"}, {"ow", "OW"}, {"ai", "EY"}, {"ay", "EY"},
        {"oi", "OY"}, {"oy", "OY"}, {"au", "AO"}, {"aw", "AO"}, {"ie", "IY"}, {"ei", "EY"}, {"ey", "IY"}, {"ue", "UW"},
        {"ew", "UW"}, {"oa", "OW"}, {"ar", "AA R"}, {"er", "ER"}, {"ir", "ER"}, {"ur", "ER"}, {"or", "AO R"},
        {"b", "B"}, {"d", "D"}, {"f", "F"}, {"h", "HH"}, {"j", "JH"}, {"k", "K"}, {"l", "L"}, {"m", "M"}, {"n", "N"},
        {"p", "P"}, {"r", "R"}, {"s", "S"}, {"t", "T"}, {"v", "V"}, {"w", "W"}, {"x", "K S"}, {"z", "Z"},
    };
    return table;
}

std::string byLetters(const std::string& word)
{
    std::string w;
    for (const char c : word)
        if (isLowerChar(c))
            w += c;
    const auto shortVowel = [](char c) -> const char* {
        switch (c) {
        case 'a': return "AE"; case 'e': return "EH"; case 'i': return "IH";
        case 'o': return "AA"; case 'u': return "AH"; case 'y': return "IH";
        default: return nullptr;
        }
    };
    const auto longVowel = [](char c) -> const char* {
        switch (c) {
        case 'a': return "EY"; case 'e': return "IY"; case 'i': return "AY";
        case 'o': return "OW"; case 'u': return "UW"; case 'y': return "AY";
        default: return nullptr;
        }
    };
    const auto vowelLetter = [](char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y'; };
    const bool silentE = w.size() > 2 && w.back() == 'e' && !vowelLetter(w[w.size() - 2]);
    const std::size_t end = w.size() - (silentE ? 1 : 0);
    std::vector<std::string> out;
    for (std::size_t i = 0; i < end;) {
        const char c = w[i];
        const char next = i + 1 < w.size() ? w[i + 1] : '\0';
        std::string group(1, c);
        const std::string* sounds = nullptr;
        for (const auto& [g, s] : letters())
            if (w.compare(i, g.size(), g) == 0 && i + g.size() <= end) {
                group = g;
                sounds = &s;
                break;
            }
        if (c == 'c')
            out.push_back(next == '\0' || next == 'e' || next == 'i' || next == 'y' ? "S" : "K");
        else if (c == 'g')
            out.push_back(next == '\0' || next == 'e' || next == 'i' ? "JH" : "G");
        else if (sounds != nullptr)
            for (const std::string& s : split(*sounds, " "))
                out.push_back(s);
        else if (c == 'y' && i == 0)
            out.push_back("Y");
        else if (c == 'y' && i == end - 1)
            out.push_back("IY");
        else if (c != 'q') {
            const char* v = (silentE && i == end - 2) ? longVowel(c) : shortVowel(c);  // "made", "mad"
            if (v != nullptr)
                out.push_back(v);
        }
        i += group.size();
        if (group.size() == 1 && i < w.size() && w[i] == c && (c == 'g' || sounds != nullptr))
            ++i;  // "tt" is one sound
    }
    for (std::string& p : out)
        if (isVowel(p)) {
            p += '1';
            break;
        }
    std::string joined;
    for (std::size_t i = 0; i < out.size(); ++i)
        joined += (i ? " " : "") + out[i];
    return joined;
}

std::vector<Phone> phonesOf(const std::string& sounds)
{
    std::vector<Phone> out;
    for (const std::string& s : split(sounds, " ")) {
        Phone q;
        q.p = withoutDigit(s);
        if (isVowel(q.p)) {
            const std::string rest = s.substr(std::min(s.size(), q.p.size()));
            q.stress = rest.empty() ? 0 : std::atoi(rest.c_str());
        }
        out.push_back(q);
    }
    return out;
}

// ---- Some words change with the words beside them. By simple rules, so it is not always right.

const Words& beforeVerb()
{
    static const Words s = setOf("to will would can could shall should may might must do does did don't doesn't didn't "
                                 "won't can't couldn't wouldn't shouldn't i we you they please let's i'll we'll you'll "
                                 "they'll he'll she'll");
    return s;
}
const Words& beforeNoun()
{
    static const Words s = setOf("a an the this that these those my your his her its our their some any no every each of "
                                 "in on at by for with from into about without under over is was are were be been being "
                                 "am very so too more most quite");
    return s;
}
const Words& objectWords()
{
    static const Words s = setOf("the a an it them him her me us this that these those my your his our their");
    return s;
}
const Words& haveOrBe()
{
    static const Words s = setOf("have has had having was were been be is are being am i've we've you've they've widely well");
    return s;
}
const Words& smallWords()
{
    static const Words s = setOf("a an the and or but if of to in on at by for with from as is am are was were be been "
                                 "being it its this that these those he she they we you i me him her them us my your his "
                                 "our their not no do does did have has had will would can could shall should may might "
                                 "must so than then there here what which who whom whose when where why how some all any "
                                 "each up out over into");
    return s;
}

std::optional<std::string> twoWords(const std::string& word, const std::string& before, const std::string& after,
                                    const bool first)
{
    static const Words liveThing = setOf("music show broadcast wire coverage stream audience bait ammunition");
    static const Words leadThing = setOf("pipe pipes paint pencil pencils poisoning weight weights shot");
    static const Words tearWay = setOf("up down apart off open into out through it them");
    const bool verbHere = has(beforeVerb(), before) || first;
    if (word == "read")  // "Read this", "I read it"
        return verbHere ? "R IY1 D" : "R EH1 D";
    if (word == "live")
        return isOneOf(before, {"a", "an", "the", "is", "are", "was", "were", "be", "very"}) || has(liveThing, after)
                   ? "L AY1 V" : "L IH1 V";
    if (word == "lead")
        return before == "of" || has(leadThing, after) ? "L EH1 D" : "L IY1 D";
    if (word == "wind")
        return verbHere && (has(objectWords(), after) || after == "up") ? "W AY1 N D" : "W IH1 N D";
    if (word == "tear")
        return verbHere || has(tearWay, after) ? "T EH1 R" : "T IH1 R";
    if (word == "close") {
        if (after == "to" || after == "by" ||
            isOneOf(before, {"is", "are", "was", "were", "be", "very", "so", "too", "quite", "more", "most"}))
            return "K L OW1 S";
        return verbHere || has(objectWords(), after) || before == "the" ? "K L OW1 Z" : "K L OW1 S";
    }
    if (word == "use")
        return has(beforeNoun(), before) && !has(haveOrBe(), before) ? "Y UW1 S" : "Y UW1 Z";
    return std::nullopt;
}

// Small words get weak in running speech (Roach, English Phonetics and Phonology, 2009, chapter 12).
struct Weak {
    std::string sounds;         // or, with a vowel after it, `beforeVowel`
    std::string beforeVowel;    // empty: the same
    int only = 0;               // 0: always; else one of the tests below
};
enum : int { kAlways, kThat, kThere, kSome, kPerfect, kSubject };

const std::map<std::string, Weak>& weakForms()
{
    static const std::map<std::string, Weak> table = {
        {"a", {"AH", "", kAlways}}, {"an", {"AH N", "", kAlways}}, {"the", {"DH AH", "DH IY", kAlways}},
        {"but", {"B AH T", "", kAlways}}, {"than", {"DH AH N", "", kAlways}}, {"his", {"HH IH Z", "", kAlways}},
        {"him", {"HH IH M", "", kAlways}}, {"them", {"DH AH M", "", kAlways}}, {"us", {"AH S", "", kAlways}},
        {"at", {"AH T", "", kAlways}}, {"from", {"F R AH M", "", kAlways}}, {"of", {"AH V", "", kAlways}},
        {"as", {"AH Z", "", kAlways}}, {"can", {"K AH N", "", kAlways}}, {"could", {"K AH D", "", kAlways}},
        {"shall", {"SH AH L", "", kAlways}}, {"should", {"SH AH D", "", kAlways}},
        {"must", {"M AH S", "M AH S T", kAlways}}, {"am", {"AH M", "", kAlways}}, {"was", {"W AH Z", "", kAlways}},
        {"that", {"DH AH T", "", kThat}}, {"there", {"DH ER", "", kThere}}, {"some", {"S AH M", "", kSome}},
        {"have", {"HH AH V", "", kPerfect}}, {"has", {"HH AH Z", "", kPerfect}}, {"had", {"HH AH D", "", kPerfect}},
        {"do", {"D AH", "D UW", kSubject}}, {"does", {"D AH Z", "", kSubject}},
    };
    return table;
}

bool weakTest(const int only, const std::string& after, const std::size_t i)
{
    static const Words perfect = setOf("been got made said come become run put had left lost found heard kept told sent "
                                       "brought bought thought taught caught sold built held won read cut set let hit "
                                       "not never just already always also ever");
    static const Words clause = setOf("the a an he she it they we i you there his her my our their this these those some no");
    static const Words exists = setOf("is are was were will would can could may might must should has have had seems seem be");
    switch (only) {
    case kThat: return i > 0 && has(clause, after);
    case kThere: return has(exists, after);
    case kSome: return i > 0 && !isOneOf(after, {"of", "one", "more", "other", "others"});
    case kPerfect:
        return endsWith(after, "ed") || endsWith(after, "en") || endsWith(after, "wn") || endsWith(after, "ne") ||
               has(perfect, after);
    case kSubject: return isOneOf(after, {"i", "you", "we", "they", "he", "she", "not"});
    default: return true;
    }
}

struct RawWord {
    std::string text;
    std::string lower;
    std::string sounds;
    bool known = false;
    bool func = false;
    int token = -1;
};

// The words of one phrase with their final sounds.
std::vector<Word> inContext(std::vector<RawWord>& words)
{
    for (std::size_t i = 0; i < words.size(); ++i) {
        RawWord& w = words[i];
        if (!w.known)
            continue;
        const std::string before = i > 0 ? words[i - 1].lower : std::string();
        const std::string after = i + 1 < words.size() ? words[i + 1].lower : std::string();
        const std::vector<std::string> forms = split(w.sounds, " / ");
        if (const auto two = twoWords(w.lower, before, after, i == 0)) {
            w.sounds = *two;
        } else if (forms.size() > 1 && !forms[1].empty()) {
            bool isVerb = has(objectWords(), after) && i > 0;
            if (has(beforeNoun(), before))
                isVerb = w.lower == "content" && has(haveOrBe(), before);  // "I am content"
            if (has(beforeVerb(), before))
                isVerb = true;
            w.sounds = isVerb ? forms[1] : forms[0];
        }
    }
    for (std::size_t i = 0; i < words.size(); ++i) {
        RawWord& w = words[i];
        const auto found = weakForms().find(w.lower);
        if (found == weakForms().end() || i + 1 >= words.size())
            continue;  // the last word of a phrase is strong
        const RawWord& after = words[i + 1];
        bool allUpper = w.text.size() > 1;
        for (const char c : w.text)
            if (std::toupper(static_cast<unsigned char>(c)) != static_cast<unsigned char>(c))
                allUpper = false;
        if (allUpper)
            continue;  // "it WAS"
        if ((i > 0 && isOneOf(words[i - 1].lower, {"a", "an", "the"})) || isOneOf(after.lower, {"and", "or"}))
            continue;  // "a can", "to and from"
        const Weak& weak = found->second;
        if (weak.only != kAlways && !weakTest(weak.only, after.lower, i))
            continue;
        if (!weak.beforeVowel.empty())
            w.sounds = isVowel(withoutDigit(split(after.sounds, " ")[0])) ? weak.beforeVowel : weak.sounds;
        else
            w.sounds = weak.sounds;
    }
    std::vector<Word> out;
    for (const RawWord& w : words) {
        Word word;
        word.text = w.text;
        word.phones = phonesOf(w.sounds);
        word.func = w.func;
        word.token = w.token;
        out.push_back(std::move(word));
    }
    return out;
}

// ---- Numbers (geckospeach.js sayNumbers(), the forms that fit in one token)

const std::array<const char*, 20> kOnes = {{"zero", "one", "two", "three", "four", "five", "six", "seven", "eight",
                                            "nine", "ten", "eleven", "twelve", "thirteen", "fourteen", "fifteen",
                                            "sixteen", "seventeen", "eighteen", "nineteen"}};
const std::array<const char*, 10> kTens = {{"-", "-", "twenty", "thirty", "forty", "fifty", "sixty", "seventy",
                                            "eighty", "ninety"}};

std::string digitsOf(std::string_view s)
{
    std::string out;
    for (const char c : s)
        if (isDigit(c))
            out += (out.empty() ? "" : " ") + std::string(kOnes[static_cast<std::size_t>(c - '0')]);
    return out;
}

std::string under100(const long long x)
{
    if (x < 20)
        return kOnes[static_cast<std::size_t>(x)];
    return std::string(kTens[static_cast<std::size_t>(x / 10)]) + (x % 10 ? std::string(" ") + kOnes[static_cast<std::size_t>(x % 10)] : "");
}

std::string under1000(const long long x)
{
    if (x < 100)
        return under100(x);
    return std::string(kOnes[static_cast<std::size_t>(x / 100)]) + " hundred" + (x % 100 ? " and " + under100(x % 100) : "");
}

// "1,234" -> one thousand two hundred and thirty four. A very long number: digit by digit.
std::string whole(const std::string& s)
{
    std::string n;
    for (const char c : s)
        if (c != ',')
            n += c;
    if (n.size() > (n == s ? 9u : 15u))
        return digitsOf(n);
    long long rest = std::atoll(n.c_str());
    std::vector<std::string> out;
    const std::pair<long long, const char*> sizes[] = {
        {1000000000000LL, "trillion"}, {1000000000LL, "billion"}, {1000000LL, "million"}, {1000LL, "thousand"}};
    for (const auto& [size, name] : sizes) {
        if (rest >= size) {
            out.push_back(under1000(rest / size));
            out.emplace_back(name);
        }
        rest %= size;
    }
    if (rest != 0 || out.empty())
        out.push_back(under1000(rest));
    std::string joined;
    for (std::size_t i = 0; i < out.size(); ++i)
        joined += (i ? " " : "") + out[i];
    return joined;
}

std::string decimal(const std::string& s)
{
    const std::size_t dot = s.find('.');
    const std::string a = s.substr(0, dot);
    const std::string b = dot == std::string::npos ? std::string() : s.substr(dot + 1);
    return (a.empty() ? std::string("zero") : whole(a)) + (b.empty() ? std::string() : " point " + digitsOf(b));
}

std::string plural(const std::string& s)
{
    std::string p = s + "s";
    if (endsWith(p, "ys"))
        p = p.substr(0, p.size() - 2) + "ies";
    else if (endsWith(p, "xs"))
        p = p.substr(0, p.size() - 2) + "xes";
    return p;
}

std::string ordinal(const std::string& n)
{
    std::string w = whole(n);
    std::size_t start = w.size();
    while (start > 0 && isLowerChar(w[start - 1]))
        --start;
    std::string last = w.substr(start);
    static const std::map<std::string, std::string> special = {{"one", "first"}, {"two", "second"}, {"three", "third"},
                                                               {"five", "fifth"}, {"eight", "eighth"}, {"nine", "ninth"},
                                                               {"twelve", "twelfth"}};
    const auto found = special.find(last);
    if (found != special.end()) {
        last = found->second;
    } else {
        if (endsWith(last, "y"))
            last = last.substr(0, last.size() - 1) + "ie";
        if (endsWith(last, "t"))
            last.pop_back();
        last += "th";
    }
    return w.substr(0, start) + last;
}

std::string year(const std::string& s)
{
    const int a = std::atoi(s.substr(0, 2).c_str());
    const int b = std::atoi(s.substr(2).c_str());
    if ((a == 20 || a == 10) && b < 10)
        return whole(s);
    return whole(std::to_string(a)) + " " + (b == 0 ? std::string("hundred") : b < 10 ? std::string("oh ") + kOnes[static_cast<std::size_t>(b)] : whole(std::to_string(b)));
}

// "$2.50": a = 2, b = .50; times: k, million ...
std::string money(const std::string& a, const std::string& b, const std::string& times)
{
    static const std::map<std::string, std::string> timesWords = {
        {"k", "thousand"}, {"m", "million"}, {"bn", "billion"}, {"b", "billion"}, {"tn", "trillion"}};
    if (!times.empty()) {
        const auto found = timesWords.find(lower(times));
        return decimal(a + b) + " " + (found != timesWords.end() ? found->second : lower(times)) + " dollars";
    }
    if (!b.empty() && b.size() != 3)
        return decimal(a + b) + " dollars";
    const int cents = b.empty() ? 0 : std::atoi(b.substr(1).c_str());
    const std::string small = cents ? whole(std::to_string(cents)) + (cents == 1 ? " cent" : " cents") : std::string();
    std::string digits;
    for (const char c : a)
        if (c != ',')
            digits += c;
    const long long n = std::atoll(digits.c_str());
    if (n == 0 && cents)
        return small;
    return whole(a) + (n == 1 ? " dollar" : " dollars") + (small.empty() ? std::string() : " and " + small);
}

const Words& monthNames()
{
    static const Words s = setOf("january february march april may june july august september october november december");
    return s;
}

std::string cleanWord(const std::string& token)
{
    std::string out;
    for (const char c : token)
        if (isLetter(c))
            out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// A number that starts at `at` in `t`: NUMBER = \d+(,\d{3})*, then an optional decimal part.
std::size_t numberEnd(const std::string& t, std::size_t at, bool& commas)
{
    commas = false;
    std::size_t i = at;
    while (i < t.size() && isDigit(t[i]))
        ++i;
    while (i + 3 < t.size() + 0 && t[i] == ',' && isDigit(t[i + 1]) && isDigit(t[i + 2]) && isDigit(t[i + 3]) &&
           (i + 4 >= t.size() || !isDigit(t[i + 4]))) {
        i += 4;
        commas = true;
    }
    return i;
}

std::string sayNumbers(const std::string& t, const std::string& previous, const std::string& next)
{
    bool any = false;
    for (const char c : t)
        any = any || isDigit(c);
    if (!any)
        return t;
    static const Words counted = setOf("percent degrees metre metres gram grams litre litres hertz kilometre kilometres "
                                       "centimetre centimetres millimetre millimetres kilogram kilograms milligram "
                                       "milligrams millilitre millilitres megabyte megabytes gigabyte gigabytes kilobyte "
                                       "kilobytes byte bytes miles feet pound pounds ounce ounces hour hours minute "
                                       "minutes second seconds people men women children dollar dollars euro euros yen "
                                       "times hundred thousand million billion");
    static const Words beforeYear = setOf("in since by until till from before after around circa of during year years "
                                          "early late spring summer autumn fall winter between");
    static const Words notPlural = setOf("was has his this its does goes says yes always perhaps sometimes besides "
                                         "across towards afterwards marks sees looks seems makes begins comes remains");
    static const std::map<std::string, std::pair<std::string, bool>> units = {
        // unit -> words, and whether it takes an s
        {"km", {"kilometre", true}}, {"cm", {"centimetre", true}}, {"mm", {"millimetre", true}}, {"m", {"metre", true}},
        {"kg", {"kilogram", true}}, {"g", {"gram", true}}, {"mg", {"milligram", true}}, {"ml", {"millilitre", true}},
        {"l", {"litre", true}}, {"lb", {"pound", true}}, {"lbs", {"pound", true}}, {"oz", {"ounce", true}},
        {"mb", {"megabyte", true}}, {"gb", {"gigabyte", true}}, {"kb", {"kilobyte", true}}, {"hr", {"hour", true}},
        {"hrs", {"hour", true}}, {"min", {"minute", true}}, {"mins", {"minute", true}}, {"sec", {"second", true}},
        {"secs", {"second", true}}, {"km/h", {"kilometres per hour", false}}, {"m/s", {"metres per second", false}},
        {"mph", {"miles per hour", false}}, {"ft", {"feet", false}}, {"khz", {"kilohertz", false}}, {"hz", {"hertz", false}},
    };

    const std::string nextWord = cleanWord(next);
    const std::string previousWord = cleanWord(previous);
    std::string out;
    // New words never touch a letter or a digit.
    const auto put = [&out](const std::string& words) {
        if (!out.empty() && isWordChar(out.back()) && !words.empty() && isWordChar(words.front()))
            out += ' ';
        out += words;
    };
    for (std::size_t i = 0; i < t.size();) {
        const char c = t[i];
        const bool signStart = (c == '-' || c == '+') && (i == 0 || t[i - 1] == '(' || t[i - 1] == '=') &&
                               i + 1 < t.size() && (isDigit(t[i + 1]) || t[i + 1] == '.' || t[i + 1] == '$');
        if (signStart) {
            put(c == '-' ? "minus " : "plus ");
            ++i;
            continue;
        }
        if (c == '$' && i + 1 < t.size() && (isDigit(t[i + 1]) || t[i + 1] == '.')) {
            bool commas = false;
            const std::size_t aEnd = numberEnd(t, i + 1, commas);
            std::string a = t.substr(i + 1, aEnd - i - 1);
            std::size_t j = aEnd;
            std::string b;
            if (j + 1 < t.size() && t[j] == '.' && isDigit(t[j + 1])) {
                std::size_t k = j + 1;
                while (k < t.size() && isDigit(t[k]))
                    ++k;
                b = t.substr(j, k - j);
                j = k;
            }
            std::string times;
            for (const char* suffix : {"bn", "tn", "k", "m", "b"}) {
                const std::string_view s(suffix);
                if (t.compare(j, s.size(), s) == 0 && (j + s.size() >= t.size() || !isLetter(t[j + s.size()]))) {
                    times = suffix;
                    j += s.size();
                    break;
                }
            }
            if (times.empty() && (nextWord == "thousand" || nextWord == "million" || nextWord == "billion" || nextWord == "trillion")) {
                // "$2 million": the next token says the size; this one says the number only.
                put(decimal((a.empty() ? "0" : a) + b));
                i = j;
                continue;
            }
            put(money(a.empty() ? "0" : a, b, times));
            i = j;
            continue;
        }
        if (c == '.' && i + 1 < t.size() && isDigit(t[i + 1]) && (i == 0 || !isDigit(t[i - 1]))) {
            put("point");
            ++i;
            std::size_t k = i;
            while (k < t.size() && isDigit(t[k]))
                ++k;
            put(digitsOf(t.substr(i, k - i)));
            i = k;
            continue;
        }
        if (!isDigit(c)) {
            if (c == '%' && !out.empty()) {
                put(" percent");
                ++i;
                continue;
            }
            out += c;
            ++i;
            continue;
        }

        bool commas = false;
        const std::size_t end = numberEnd(t, i, commas);
        const std::string n = t.substr(i, end - i);
        std::size_t j = end;

        // 7:05, 12:30pm
        if (!commas && n.size() <= 2 && j + 2 < t.size() + 0 && t[j] == ':' && isDigit(t[j + 1]) && isDigit(t[j + 2]) &&
            (j + 3 >= t.size() || !isDigit(t[j + 3]))) {
            const std::string minutes = t.substr(j + 1, 2);
            j += 3;
            std::string half;
            const std::string rest = lower(t.substr(j));
            if (startsWith(rest, "am") || startsWith(rest, "a.m.")) {
                half = " ay M";
                j += startsWith(rest, "am") ? 2 : 4;
            } else if (startsWith(rest, "pm") || startsWith(rest, "p.m.")) {
                half = " P M";
                j += startsWith(rest, "pm") ? 2 : 4;
            }
            const int h = std::atoi(n.c_str());
            const int min = std::atoi(minutes.c_str());
            std::string past = " " + (min < 10 ? std::string("oh ") + kOnes[static_cast<std::size_t>(min)] : whole(minutes));
            if (minutes == "00")
                past = !half.empty() ? std::string() : (h > 12 || h == 0) ? std::string(" hundred") : std::string(" o'clock");
            put(whole(n) + past + half);
            i = j;
            continue;
        }
        // 2.5, 1.2.3
        if (j + 1 < t.size() && t[j] == '.' && isDigit(t[j + 1])) {
            std::vector<std::string> parts = {n};
            while (j + 1 < t.size() && t[j] == '.' && isDigit(t[j + 1])) {
                std::size_t k = j + 1;
                while (k < t.size() && isDigit(t[k]))
                    ++k;
                parts.push_back(t.substr(j + 1, k - j - 1));
                j = k;
            }
            if (parts.size() > 2) {
                std::string joined;
                for (std::size_t k = 0; k < parts.size(); ++k)
                    joined += (k ? " point " : "") + whole(parts[k]);
                put(joined);
            } else {
                put(decimal(parts[0] + "." + parts[1]));
            }
            i = j;
            continue;
        }
        const std::string rest = lower(t.substr(j));
        // 21st
        bool ordinalSuffix = false;
        for (const char* s : {"st", "nd", "rd", "th"})
            if (startsWith(rest, s) && (rest.size() == 2 || !isLetter(rest[2])))
                ordinalSuffix = true;
        if (ordinalSuffix) {
            put(ordinal(n));
            i = j + 2;
            continue;
        }
        const bool isYearShape = !commas && n.size() == 4 && (n[0] == '1' || (n[0] == '2' && n[1] == '0'));
        // 1990s, 1990's, 5s
        const bool pluralS = startsWith(rest, "s") && (rest.size() == 1 || !isLetter(rest[1]));
        const bool pluralApostrophe = startsWith(rest, "'s") && (rest.size() == 2 || !isLetter(rest[2]));
        if (pluralS || pluralApostrophe) {
            put(plural(isYearShape ? year(n) : whole(n)));
            i = j + (pluralS ? 1 : 2);
            continue;
        }
        // 5kg, 10km/h
        std::string unit;
        for (std::size_t k = j; k < t.size() && (isLetter(t[k]) || t[k] == '/'); ++k)
            unit += t[k];
        const auto foundUnit = units.find(lower(unit));
        if (!unit.empty() && foundUnit != units.end() && !(unit.size() == 1 && isUpper(unit[0]))) {
            const auto& [words, takesS] = foundUnit->second;
            const bool single = n == "1";
            std::string said = words;
            if (!takesS && single && said == "feet")
                said = "foot";
            if (takesS && !single)
                said += "s";
            put(whole(n) + " " + said);
            i = j + unit.size();
            continue;
        }
        // 007
        if (n.size() > 1 && n[0] == '0' && !commas) {
            put(digitsOf(n));
            i = j;
            continue;
        }
        // in 1984
        if (isYearShape) {
            const int y = std::atoi(n.c_str());
            const bool known = has(beforeYear, previousWord) || has(monthNames(), previousWord);
            const bool countedAfter = has(counted, nextWord);
            const bool things = nextWord.size() >= 4 && nextWord.back() == 's' && next == lower(next) &&
                                !has(notPlural, nextWord);  // "1984 trees"
            if (!countedAfter && !(y < 1100 && !known) && !(!known && things)) {
                put(year(n));
                i = j;
                continue;
            }
        }
        put(whole(n));
        i = j;
    }
    return out;
}

std::string spell(const std::string& s)
{
    std::string out;
    for (const char c : s) {
        if (!out.empty())
            out += ' ';
        const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        out += u == 'A' ? std::string("ay") : std::string(1, u);
    }
    return out;
}

std::string replaceAll(std::string s, std::string_view from, std::string_view to)
{
    std::size_t at = 0;
    while ((at = s.find(from, at)) != std::string::npos) {
        s.replace(at, from.size(), to);
        at += to.size();
    }
    return s;
}

}  // namespace

std::string soundsOf(const std::string& word)
{
    const std::string known = dictionarySounds(word);
    return known.empty() ? byLetters(word) : known;
}

bool inDictionary(const std::string& word) { return !dictionarySounds(word).empty(); }

std::string spokenToken(const std::string& token, const std::string& previous, const std::string& next, const bool last)
{
    std::string t = token;
    for (char& c : t) {
        if (c == '`')
            c = '\'';
        else if (c == '"')
            c = ' ';
    }
    t = sayNumbers(t, previous, next);
    const bool nextCapital = !next.empty() && isUpper(next[0]);

    // brackets and dashes make a short pause
    bool dashes = !t.empty();
    for (const char c : t)
        dashes = dashes && c == '-';
    if (dashes)
        return ",";
    std::string bracketed;
    for (const char c : t)
        bracketed += (c == '(' || c == ')' || c == '[' || c == ']' || c == '{' || c == '}') ? std::string(" , ") : std::string(1, c);
    t = bracketed;

    // The point of a short form is not the end of a sentence.
    static const std::pair<const char*, const char*> shortForms[] = {
        {"e.g.", "for example"}, {"i.e.", "that is"}, {"etc.", "etcetera"}, {"vs.", "versus"},
        {"approx.", "approximately"}, {"dept.", "department"}, {"ave.", "avenue"}, {"blvd.", "boulevard"}, {"rd.", "road"}};
    for (const auto& [shortForm, longForm] : shortForms) {
        const std::string lowered = lower(t);
        const std::size_t at = lowered.find(shortForm);
        if (at == std::string::npos || (at > 0 && isLetter(t[at - 1])))
            continue;
        const std::size_t after = at + std::string_view(shortForm).size();
        const bool ends = after == t.size() && (nextCapital || last);
        t = t.substr(0, at) + longForm + (ends && std::string_view(shortForm) == "etc." ? "." : "") + t.substr(after);
    }

    // Titles before a name; "St." after a word in lower case.
    static const std::map<std::string, std::string> titles = {
        {"dr", "Doctor"}, {"mr", "Mister"}, {"mrs", "Missus"}, {"ms", "Miz"}, {"prof", "Professor"}, {"sr", "Senior"},
        {"jr", "Junior"}, {"st", "Saint"}, {"capt", "Captain"}, {"lt", "Lieutenant"}, {"sgt", "Sergeant"},
        {"rev", "Reverend"}, {"gen", "General"}, {"hon", "Honourable"}};
    const auto lastWordStart = [&t](const std::size_t end) {
        std::size_t s = end;
        while (s > 0 && isLetter(t[s - 1]))
            --s;
        return s;
    };
    if (nextCapital && !t.empty()) {
        if (t.back() == '.') {
            const std::size_t s = lastWordStart(t.size() - 1);
            const std::string word = t.substr(s, t.size() - 1 - s);
            const auto found = titles.find(lower(word));
            if (!word.empty() && isUpper(word[0]) && found != titles.end())
                t = t.substr(0, s) + found->second;
            else if (word.size() == 1 && isUpper(word[0]) && word[0] != 'I' && next.size() > 1 &&
                     (next[1] == '.' || isLowerChar(next[1])))
                t = t.substr(0, s) + (word == "A" ? std::string("ay") : word);  // "J. Smith"
        } else {
            const std::size_t s = lastWordStart(t.size());
            const std::string word = t.substr(s);
            if (word == "Dr" || word == "Mr" || word == "Mrs" || word == "Ms" || word == "Prof")
                t = t.substr(0, s) + titles.at(lower(word));
        }
    }
    if (startsWith(t, "St.") && !previous.empty() && isLowerChar(previous.back()))
        t = "Street" + t.substr(3);

    t = replaceAll(t, "&", " and ");
    if (t == "+")
        t = "plus";
    else if (t == "=")
        t = "equals";
    for (std::size_t at = 1; at + 1 < t.size(); ++at)
        if (t[at] == '@' && t[at - 1] != ' ' && t[at + 1] != ' ')
            t = t.substr(0, at) + " at " + t.substr(at + 1);

    // U.S., BBC: letter by letter, if it is not a word in capitals.
    for (std::size_t at = 0; at < t.size(); ++at) {
        if (at > 0 && isWordChar(t[at - 1]))
            continue;
        std::size_t k = at;
        std::string letters;
        while (k + 1 < t.size() && isLetter(t[k]) && t[k + 1] == '.') {
            letters += t[k];
            k += 2;
        }
        if (letters.size() < 2)
            continue;
        const bool ends = k == t.size() && last;
        const std::string spelled = spell(letters) + (ends ? "." : "");
        t = t.substr(0, at) + spelled + t.substr(k);
        at += spelled.size();
    }
    for (std::size_t at = 0; at < t.size(); ++at) {
        if (!isUpper(t[at]) || (at > 0 && isWordChar(t[at - 1])))
            continue;
        std::size_t k = at;
        while (k < t.size() && isUpper(t[k]))
            ++k;
        if (k - at < 2 || k - at > 5 || (k < t.size() && isWordChar(t[k]))) {
            at = k;
            continue;
        }
        const std::string word = t.substr(at, k - at);
        const bool keep = !dictionarySounds(lower(word)).empty() &&
                          !isOneOf(word, {"US", "UK", "EU", "TV", "PC", "ID", "AI", "GP", "MP"});
        if (!keep) {
            const std::string spelled = spell(word);
            t = t.substr(0, at) + spelled + t.substr(k);
            k = at + spelled.size();
        }
        at = k;
    }
    return t;
}

namespace {

// ---- Sam's phoneme codes -> the sounds of this voice

struct SamPhoneme {
    const char* code;
    const char* sounds;
};
// Two letters before one, so "SH" is not read as S and H.
const std::array<SamPhoneme, 52> kSamPhonemes = {{
    {"IY", "IY"}, {"IH", "IH"}, {"EH", "EH"}, {"AE", "AE"}, {"AA", "AA"}, {"AH", "AH"}, {"AO", "AO"}, {"UH", "UH"},
    {"AX", "AH"}, {"IX", "IH"}, {"ER", "ER"}, {"UX", "UW"}, {"OH", "AO"}, {"RX", "R"}, {"LX", "L"}, {"WX", "W"},
    {"YX", "Y"}, {"WH", "W"}, {"NX", "NG"}, {"DX", "DX"}, {"SH", "SH"}, {"TH", "TH"}, {"/H", "HH"}, {"/X", "HH"},
    {"ZH", "ZH"}, {"DH", "DH"}, {"CH", "CH"}, {"EY", "EY"}, {"AY", "AY"}, {"OY", "OY"}, {"AW", "AW"}, {"OW", "OW"},
    {"UW", "UW"}, {"UL", "AH L"}, {"UM", "AH M"}, {"UN", "AH N"},
    {"R", "R"}, {"L", "L"}, {"W", "W"}, {"Y", "Y"}, {"M", "M"}, {"N", "N"}, {"S", "S"}, {"F", "F"}, {"Z", "Z"},
    {"V", "V"}, {"J", "JH"}, {"B", "B"}, {"D", "D"}, {"G", "G"}, {"P", "P"}, {"T", "T"},
}};

// "/HEH3LOW2" -> HH EH1 L OW1. Sam's stress digits: 1-5 strong, 6-8 a weaker stress, none unstressed. K is its own
// code too; Q (a glottal stop) has no sound here.
std::vector<Phone> samPhones(const std::string& token)
{
    std::vector<Phone> out;
    std::string t;
    for (const char c : token)
        t += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (std::size_t i = 0; i < t.size();) {
        if (t[i] == 'K') {
            out.push_back({"K", -1});
            ++i;
            continue;
        }
        if (isDigit(t[i])) {
            if (!out.empty() && isVowel(out.back().p))
                out.back().stress = t[i] >= '6' ? 2 : 1;
            ++i;
            continue;
        }
        const SamPhoneme* match = nullptr;
        for (const SamPhoneme& s : kSamPhonemes) {
            const std::string_view code(s.code);
            if (t.compare(i, code.size(), code) == 0) {
                match = &s;
                break;
            }
        }
        if (match == nullptr) {
            ++i;  // Q, punctuation and anything Sam would not read
            continue;
        }
        for (const std::string& p : split(match->sounds, " "))
            out.push_back({p, isVowel(p) ? 0 : -1});
        i += std::string_view(match->code).size();
    }
    return out;
}

}  // namespace

std::vector<Phrase> readTokens(const std::vector<std::string>& tokens, const bool phonetic)
{
    std::vector<Phrase> phrases;
    std::vector<RawWord> words;
    std::vector<Word> spokenWords;  // phonetic
    const auto close = [&](const std::string& mark) {
        const std::string end = (mark == ";" || mark == ":") ? "," : mark;
        if (phonetic) {
            if (!spokenWords.empty())
                phrases.push_back({std::move(spokenWords), end});
            spokenWords.clear();
            return;
        }
        if (!words.empty())
            phrases.push_back({inContext(words), end});
        words.clear();
    };

    // The pieces of all tokens: words and marks, each with its token.
    struct Piece {
        std::string text;
        int token;
        bool mark;
    };
    std::vector<Piece> pieces;
    for (std::size_t k = 0; k < tokens.size(); ++k) {
        const std::string& token = tokens[k];
        const int index = static_cast<int>(k);
        if (phonetic) {
            // A phonetic token is one word; marks around it still end a phrase.
            std::string codes;
            std::string marks;
            for (const char c : token) {
                if (c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?')
                    marks += c;
                else
                    codes += c;
            }
            if (!codes.empty())
                pieces.push_back({codes, index, false});
            for (const char c : marks)
                pieces.push_back({std::string(1, c), index, true});
            continue;
        }
        const std::string& previous = k > 0 ? tokens[k - 1] : std::string();
        const std::string& next = k + 1 < tokens.size() ? tokens[k + 1] : std::string();
        const std::string said = spokenToken(token, previous, next, k + 1 == tokens.size());
        for (std::size_t i = 0; i < said.size();) {
            const char c = said[i];
            if (c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?') {
                pieces.push_back({std::string(1, c), index, true});
                ++i;
            } else if (isLetter(c) || c == '\'') {
                std::size_t j = i;
                while (j < said.size() && (isLetter(said[j]) || said[j] == '\''))
                    ++j;
                pieces.push_back({said.substr(i, j - i), index, false});
                i = j;
            } else {
                ++i;
            }
        }
    }

    for (std::size_t i = 0; i < pieces.size(); ++i) {
        const Piece& piece = pieces[i];
        if (piece.mark) {
            // spoken(): no comma before a full stop, and one comma for many
            if (i + 1 < pieces.size() && pieces[i + 1].mark) {
                const char now = piece.text[0];
                const char then = pieces[i + 1].text[0];
                if ((now == ',' || now == ';' || now == ':') && (then == '.' || then == '!' || then == '?' || then == ','))
                    continue;
            }
            close(piece.text);
            continue;
        }
        if (phonetic) {
            Word w;
            w.text = piece.text;
            w.phones = samPhones(piece.text);
            w.token = piece.token;
            if (!w.phones.empty())
                spokenWords.push_back(std::move(w));
            continue;
        }
        std::string word = piece.text;
        while (!word.empty() && word.front() == '\'')
            word.erase(0, 1);
        while (!word.empty() && word.back() == '\'')
            word.pop_back();
        const std::string lowered = lower(word);
        bool letter = false;
        for (const char c : lowered)
            letter = letter || isLowerChar(c);
        if (!letter)
            continue;
        const std::string known = dictionarySounds(lowered);
        const std::string sounds = known.empty() ? byLetters(lowered) : known;
        if (!sounds.empty())
            words.push_back({word, lowered, sounds, !known.empty(), has(smallWords(), lowered), piece.token});
    }
    close(".");
    return phrases;
}

}  // namespace downspout::sam::gecko
