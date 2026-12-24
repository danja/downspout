// Part of the C++ port of Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.
// geckospeach.js part 4, How a mouth moves: the plan. The network starts from a plan made by rules: for each sound,
// where the lips, the tongue and the soft palate go, and when. The network learned with this plan as an input, so it
// must stay as it is; the numbers were fitted to recordings, and no reason is known for the exact value of many of them.

#include "gecko_internal.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <map>

namespace downspout::sam::gecko::detail {
namespace {

constexpr double kNone = std::numeric_limits<double>::quiet_NaN();  // an undefined number: equal to nothing

// A set of targets: some of the names, with their values ({ lipAp: 0.5 } in the original).
struct Targets {
    double v[kKeyCount] {};
    std::uint32_t mask = 0;

    Targets() = default;
    Targets(std::initializer_list<std::pair<Key, double>> list)
    {
        for (const auto& [k, value] : list)
            set(k, value);
    }
    void set(const Key k, const double value)
    {
        v[k] = value;
        mask |= 1u << k;
    }
    [[nodiscard]] bool has(const Key k) const { return (mask >> k) & 1u; }
    [[nodiscard]] double operator[](const Key k) const { return v[k]; }
    // { ...this, ...other }
    Targets& with(const Targets& other)
    {
        for (int k = 0; k < kKeyCount; ++k)
            if (other.has(static_cast<Key>(k)))
                set(static_cast<Key>(k), other.v[k]);
        return *this;
    }
};
Targets operator+(Targets a, const Targets& b) { return a.with(b); }

using Keys = std::vector<Key>;
const Keys kBend = {kQ0, kQ1, kQ2, kQ3};
const Keys kLips = {kLipAp, kLipLen};
const Keys kTip = {kTipPlace, kTipDeg};
const Keys kBody = {kBodyPlace, kBodyDeg};
Keys join(const Keys& a, const Keys& b)
{
    Keys out = a;
    out.insert(out.end(), b.begin(), b.end());
    return out;
}

Targets pick(const Targets& o, const Keys& keys)
{
    Targets out;
    for (const Key k : keys)
        out.set(k, o[k]);
    return out;
}
Targets pickAll(const Targets& o, const Targets& keysOf)
{
    Targets out;
    for (int k = 0; k < kKeyCount; ++k)
        if (keysOf.has(static_cast<Key>(k)))
            out.set(static_cast<Key>(k), o[static_cast<Key>(k)]);
    return out;
}
Targets mixed(const Targets& a, const Targets& b, const double share)
{
    Targets out;
    for (int k = 0; k < kKeyCount; ++k)
        if (a.has(static_cast<Key>(k)))
            out.set(static_cast<Key>(k), a.v[k] + (b.v[k] - a.v[k]) * share);
    return out;
}

const Targets& rest()
{
    static const Targets r = {{kQ0, 0}, {kQ1, 0}, {kQ2, 0}, {kQ3, 0}, {kLipAp, 1.4}, {kLipLen, 0.06},
                              {kTipPlace, 0.87}, {kTipDeg, 0}, {kBodyPlace, 0.63}, {kBodyDeg, 0}, {kVelum, 0}};
    return r;
}

// The consonants. at: place of the tongue. seconds: length. gain: loudness of the hiss (of the burst for a stop).
// hiss: corner Hz, peak Hz, peak dB. uses: what this sound moves, so the sound before it must not move it back.
struct Consonant {
    std::string kind;  // stop, both, hiss, nasal, open, breath
    std::string by;    // lips, lipTeeth, tip, body
    int voiced = 0;
    double seconds = 0.0;
    double gain = 0.0;
    std::array<double, 3> hiss {};
    double at = kNone;
    double after = 0.0;
    Keys uses;
    std::string like;
    Targets but;
};

const std::array<double, 3> kLipBurst = {1351.843536, 1275.263947, 0.6405};
const std::array<double, 3> kTipBurst = {7488.682565, 3335.375279, 12.627135};
const std::array<double, 3> kBackBurst = {3666.960458, 2955.440545, 3.368229};
const std::array<double, 3> kFrontBurst = {3666.960458, 2296.871488, 5.39148};  // K and G beside a front vowel
const std::array<double, 3> kShHiss = {3273.45963, 1722.000687, -8.654961};
const std::array<double, 3> kSHiss = {7488.682565, 3803.305442, 13.390862};
constexpr double kTeeth = 0.931914;
constexpr double kRidge = 0.872437;   // behind the teeth
constexpr double kBehind = 0.825714;  // behind the ridge
constexpr double kSoftPalate = 0.632145;

Keys usesOf(const std::string& by)
{
    if (by == "lips") return {kLipAp};
    if (by == "lipTeeth") return kLips;
    if (by == "tip") return kTip;
    if (by == "body") return kBody;
    return join(kTip, kLips);  // round
}

const std::map<std::string, Consonant>& consonants()
{
    static const std::map<std::string, Consonant> table = [] {
        std::map<std::string, Consonant> t;
        const auto noisy = [](const char* kind, const char* by, int voiced, double seconds, double gain,
                              std::array<double, 3> hiss, double at = kNone) {
            Consonant c;
            c.kind = kind;
            c.by = by;
            c.voiced = voiced;
            c.seconds = seconds;
            c.gain = gain;
            c.hiss = hiss;
            c.at = at;
            c.uses = usesOf(by);
            return c;
        };
        const auto nasal = [](const char* by, double seconds, double at = kNone) {
            Consonant c;
            c.kind = "nasal";
            c.by = by;
            c.voiced = 1;
            c.seconds = seconds;
            c.at = at;
            c.uses = usesOf(by);
            return c;
        };
        const Keys round = usesOf("round");
        t["P"] = noisy("stop", "lips", 0, 0.1010289888, 0.185517519843, kLipBurst);
        t["B"] = noisy("stop", "lips", 1, 0.0943271112, 0.444946288362, kLipBurst);
        t["T"] = noisy("stop", "tip", 0, 0.084630294, 1.31898873084, kTipBurst, kRidge);
        t["D"] = noisy("stop", "tip", 1, 0.082797516, 1.29850467044, kTipBurst, kRidge);
        t["DX"] = noisy("stop", "tip", 1, 0.025, 0, kTipBurst, kRidge);  // the short D of "and a"
        t["K"] = noisy("stop", "body", 0, 0.0905021376, 0.33041348209, kBackBurst, kSoftPalate);
        t["G"] = noisy("stop", "body", 1, 0.090426624, 0.3318224, kBackBurst, kSoftPalate);
        t["CH"] = noisy("both", "tip", 0, 0.146741783042, 0.9954672, kShHiss, kBehind);
        t["CH"].after = 0.557402351;
        t["CH"].uses = round;
        t["JH"] = noisy("both", "tip", 1, 0.122164288787, 0.9954672, kShHiss, kBehind);
        t["JH"].after = 1.48601;
        t["JH"].uses = round;
        t["F"] = noisy("hiss", "lipTeeth", 0, 0.138670742999, 0.337427037443, {7186.224006, 5644.339436, -0.16296});
        t["V"] = noisy("hiss", "lipTeeth", 1, 0.083235172117, 0.237763400846, {8242.756539, 5423.984366, 2.919401});
        t["TH"] = noisy("hiss", "tip", 0, 0.126395281115, 0.1539494418, {8242.756539, 6036.253626, 9.967222}, kTeeth);
        t["DH"] = noisy("hiss", "tip", 1, 0.0679911745441, 0.1578429, {8242.756539, 6036.253626, 10.150388}, kTeeth);
        t["S"] = noisy("hiss", "tip", 0, 0.151210349002, 0.452, kSHiss, kRidge);
        t["S"].uses = round;
        t["Z"] = noisy("hiss", "tip", 1, 0.103686759074, 0.7048, kSHiss, kRidge);
        t["Z"].uses = round;
        t["SH"] = noisy("hiss", "tip", 0, 0.157405660269, 0.8543, kShHiss, kBehind);
        t["SH"].uses = round;
        t["ZH"] = noisy("hiss", "tip", 1, 0.12651927, 0.8, kShHiss, kBehind);
        t["ZH"].uses = round;
        t["M"] = nasal("lips", 0.07787318);
        t["N"] = nasal("tip", 0.06734244, kRidge);
        t["NG"] = nasal("body", 0.094650424, kSoftPalate);
        Consonant l;
        l.kind = "open"; l.by = "tip"; l.voiced = 1; l.seconds = 0.096271724624; l.uses = join(kTip, kBody);
        t["L"] = l;
        Consonant r;
        r.kind = "open"; r.by = "tip"; r.voiced = 1; r.seconds = 0.06976284; r.uses = round;
        t["R"] = r;
        Consonant w;
        w.kind = "open"; w.by = "lips"; w.voiced = 1; w.seconds = 0.0910677440232; w.uses = join(kLips, kBody);
        w.like = "UW";
        w.but = {{kLipAp, 0.324696}, {kLipLen, 0.129535}, {kBodyPlace, 0.625051}, {kBodyDeg, 0.366344}};
        t["W"] = w;
        Consonant y;
        y.kind = "open"; y.by = "body"; y.voiced = 1; y.seconds = 0.0855112722984; y.uses = join(kLips, kBody);
        y.like = "IY";
        y.but = {{kBodyPlace, 0.750663}, {kBodyDeg, 0.611616}};
        t["Y"] = y;
        Consonant h;
        h.kind = "breath"; h.voiced = 0; h.seconds = 0.0657352758535;
        t["HH"] = h;
        return t;
    }();
    return table;
}

const Consonant* consonantOf(const std::string& p)
{
    const auto found = consonants().find(p);
    return found == consonants().end() ? nullptr : &found->second;
}

// Two vowels in one: first shape, last shape, and where in the vowel the move starts.
struct Glide {
    const char* first;
    const char* last;
    double start;
};
const Glide* glideOf(const std::string& p)
{
    static const Glide ay = {"AA", "IH", 0.157768}, aw = {"AA", "UH", 0.078736}, oy = {"AO", "IH", 0.350011};
    if (p == "AY") return &ay;
    if (p == "AW") return &aw;
    if (p == "OY") return &oy;
    return nullptr;
}
std::string lastShape(const std::string& p)
{
    if (p == "AY" || p == "OY") return "IH";
    if (p == "AW") return "UH";
    if (p == "EY") return "IY";
    if (p == "OW") return "UW";
    return p;
}
const Words& tense()
{
    static const Words s = setOf("IY EY AE AA AO OW UW ER AY AW OY");
    return s;
}
const Words& front()
{
    static const Words s = setOf("IY IH EY EH AE Y");
    return s;
}

// How long an articulator (a spring with speed w, rad/s) needs for a share of its way: (1 + u) exp(-u) = 1 - share.
double reachTime(const double w, const double share)
{
    double low = 0.0;
    double high = 20.0;
    for (int i = 0; i < 40; ++i) {
        const double u = (low + high) / 2.0;
        if ((1.0 + u) * std::exp(-u) > 1.0 - share)
            low = u;
        else
            high = u;
    }
    return low / w;
}
constexpr double kLipSpeed = 57.194378;
constexpr double kTipSpeed = 75.364225;
constexpr double kBodySpeed = 48.189531;
constexpr double kTipFactor = 0.9926261538461538;

bool oneOf(const std::string& p, std::initializer_list<const char*> list)
{
    for (const char* q : list)
        if (p == q)
            return true;
    return false;
}

struct Move {
    double t = 0.0;
    int rank = 0;
    Targets to;
    double was = 0.0;
};

struct Sound {
    std::string p;
    int stress = -1;
    int word = 0;    // in all words of the sentence
    int phrase = 0;
    bool begins = false;
    bool vowel = false;
    const Consonant* c = nullptr;
    int inside = -1;   // the sound before it and after it in the phrase
    int follows = -1;
    int prev = -1;     // ... and in the sentence
    int next = -1;
    double dur = 0.0, t0 = 0.0, t1 = 0.0;
    bool lastVowel = false;
    bool end = false;
    double breath = 0.0;  // 0: none
    bool beforeA = false;
};

class MouthPlan {
public:
    MouthPlan(const Model& m, const std::vector<Phrase>& phrases) : m_(m)
    {
        for (const Phrase& phrase : phrases)
            for (const Word& w : phrase.words)
                words_.push_back(&w);
    }

    // The shape of a vowel. weak: 0 = full, 1 = the tube at rest. toEe: how much of the rest shape goes to a short "i".
    Targets shape(const std::string& v, const double weak = 0.0, const bool late = false, const double toEe = 0.0) const
    {
        const VowelData& d = m_.vowels.at(v);
        const auto& p = late ? d.late : d.shape;
        const VowelData& ih = m_.vowels.at("IH");
        const VowelData& uw = m_.vowels.at("UW");
        Targets o;
        const Keys keys = join(kBend, kLips);
        for (std::size_t i = 0; i < keys.size(); ++i) {
            const double shortI = (ih.shape[i] + uw.shape[i]) / 2.0;
            const Key k = keys[i];
            o.set(k, p[i] * (1.0 - weak) + (rest()[k] + (shortI - rest()[k]) * toEe) * weak);
        }
        return o;
    }
    Targets first(const Sound& s, const double weak = 0.0) const
    {
        const Glide* g = glideOf(s.p);
        return shape(g != nullptr ? g->first : s.p, weak);
    }

    std::vector<Move> moves(const std::vector<Phrase>& phrases)
    {
        const double end = sounds(phrases);
        list_.clear();
        int firstVowel = -1;
        for (int i = 0; i < static_cast<int>(all_.size()) && firstVowel < 0; ++i)
            if (all_[static_cast<std::size_t>(i)].vowel)
                firstVowel = i;
        const Targets lips = firstVowel >= 0 ? pick(first(S(firstVowel)), kLips) : Targets {{kLipAp, 0.5}};
        go(0, 0, rest() + lips + Targets {{kVoicing, 0}, {kAspiration, 0}, {kAbduct, 0}, {kFricGain, 0}, {kRd, 0.662068}});
        for (int i = 0; i < static_cast<int>(all_.size()); ++i) {
            Sound& s = all_[static_cast<std::size_t>(i)];
            if (s.vowel) {
                sayVowel(i);
                continue;
            }
            const std::string& kind = s.c->kind;
            if (kind == "stop" || kind == "both")
                stop(i);
            else if (kind == "hiss")
                hiss(i);
            else if (kind == "nasal")
                nasal(i);
            else if (kind == "open")
                open(i);
            else
                breath(i);
        }
        strength();
        for (int i = 0; i < static_cast<int>(all_.size()); ++i)
            if (all_[static_cast<std::size_t>(i)].end)
                silence(i);
        go(end + 0.04, 6, {{kVoicing, 0}});
        return list_;
    }

    const std::vector<Sound>& all() const { return all_; }

private:
    const Model& m_;
    std::vector<const Word*> words_;
    std::vector<Sound> all_;
    std::vector<Move> list_;

    Sound& S(const int i) { return all_[static_cast<std::size_t>(i)]; }
    const Sound* at(const int i) const { return i >= 0 ? &all_[static_cast<std::size_t>(i)] : nullptr; }
    const Word& wordOf(const Sound& s) const { return *words_[static_cast<std::size_t>(s.word)]; }
    bool func(const Sound& s) const { return wordOf(s).func; }
    bool isA(const Sound* s) const
    {
        return s != nullptr && s->stress == 0 && func(*s) && lower(wordOf(*s).text) == "a";
    }
    bool voicedConsonant(const Sound* s) const { return s != nullptr && s->c != nullptr && s->c->voiced; }

    void go(const double t, const int rank, const Targets& to) { list_.push_back({std::max(0.0, t), rank, to, 0.0}); }

    // The sounds of a sentence with the lengths of the rules (s). Returns the end.
    double sounds(const std::vector<Phrase>& phrases)
    {
        all_.clear();
        double t = 0.06;
        int wordIndex = 0;
        for (int number = 0; number < static_cast<int>(phrases.size()); ++number) {
            const Phrase& phrase = phrases[static_cast<std::size_t>(number)];
            const int first = static_cast<int>(all_.size());
            for (const Word& w : phrase.words) {
                for (std::size_t i = 0; i < w.phones.size(); ++i) {
                    Sound s;
                    s.p = w.phones[i].p;
                    s.stress = w.phones[i].stress;
                    s.word = wordIndex;
                    s.phrase = number;
                    s.begins = i == 0;
                    s.vowel = isVowel(s.p);
                    s.c = consonantOf(s.p);
                    all_.push_back(s);
                }
                ++wordIndex;
            }
            const int last = static_cast<int>(all_.size());
            for (int i = first; i < last; ++i) {
                S(i).inside = i > first ? i - 1 : -1;
                S(i).follows = i + 1 < last ? i + 1 : -1;
            }
            for (int i = first; i < last; ++i) {
                Sound& s = S(i);
                const Sound* a = at(s.inside);
                const Sound* b = at(s.follows);
                const bool inAnd = s.p == "D" && a != nullptr && a->p == "N" && lower(wordOf(s).text) == "and";
                if (inAnd && b != nullptr && isA(b)) {
                    s.p = "DX";
                    s.c = consonantOf("DX");
                }
            }
            int lastVowel = -1;
            for (int i = first; i < last; ++i)
                if (S(i).vowel)
                    lastVowel = i;
            bool ending = false;  // the last vowel of a phrase and all after it are longer
            for (int i = first; i < last; ++i) {
                if (i == lastVowel)
                    ending = true;
                Sound& s = S(i);
                s.dur = (s.vowel ? vowelLength(i, ending) : consonantLength(i, ending)) / 0.98327;
                s.t0 = t;
                t += s.dur;
                s.t1 = t;
                s.lastVowel = i == lastVowel;
            }
            if (last > 0)
                all_.back().end = true;
            t += phrase.end == "," ? 0.2 : 0.38;
        }
        for (int i = 0; i < static_cast<int>(all_.size()); ++i) {
            S(i).prev = i - 1;
            S(i).next = i + 1 < static_cast<int>(all_.size()) ? i + 1 : -1;
        }
        return t;
    }

    double vowelLength(const int i, const bool ending)
    {
        const Sound& s = S(i);
        const Sound* a = at(s.inside);
        const Sound* b = at(s.follows);
        const bool strong = s.stress > 0 && !func(s);
        double d = m_.vowels.at(s.p).seconds[func(s) ? 1 : 0][std::clamp(s.stress, 0, 2)];
        if (isA(&s) && voicedConsonant(a))
            d *= 1.006885;
        if (ending)
            d *= 1.632614;
        if (strong && has(tense(), s.p))
            d *= 0.984477;
        if (b != nullptr && b->word == s.word && b->c != nullptr) {
            if (strong)
                d *= b->p == "L" ? 0.980425 : b->p == "R" ? 1.010497 : b->c->kind == "nasal" ? 0.99029 : 1.0;
            if (!b->c->voiced && b->c->kind != "breath")
                d *= 0.8998;  // "cap" is shorter than "cab"
        }
        return d * (ending ? 0.994474 : strong ? 0.88427248 : 1.05389235);
    }

    double consonantLength(const int i, const bool ending)
    {
        Sound& s = S(i);
        const Sound* a = at(s.inside);
        const Sound* b = at(s.follows);
        double d = s.c->seconds;
        if ((a != nullptr && a->c != nullptr) || (b != nullptr && b->c != nullptr))
            d *= 0.82;
        if (ending)
            d *= 1.294468;
        if ((s.p == "D" || s.p == "N") && b != nullptr && isA(b))
            d *= 0.535857;
        // The nose opens early in a word before "a": "and a", "in a".
        if (s.c->kind == "nasal") {
            int k = i;
            while (k >= 0 && S(k).word == s.word)
                k = S(k).follows;
            s.beforeA = k >= 0 && isA(&S(k)) && voicedConsonant(at(S(k).inside));
        }
        d *= ending ? 0.994474 : 1.016234;
        // P, T, K before a vowel: a short breath before the voice starts.
        const bool through = b != nullptr && oneOf(b->p, {"R", "L", "W", "Y"}) && b->word == s.word &&
                             b->follows >= 0 && S(b->follows).vowel;
        if (s.c->kind == "stop" && !s.c->voiced && ((b != nullptr && b->vowel) || through)) {
            const Sound& v = through ? S(b->follows) : *b;
            const bool longBreath = (s.begins || v.stress == 1) && !(a != nullptr && a->p == "S");
            const double place = s.p == "P" ? 0.7 : s.p == "T" ? 1.0 : 1.1;
            const double breath = (longBreath ? 0.050525 : 0.013965) * place * (through ? 1.55024 : 1.0);
            s.breath = breath / 0.98327;
            d += breath;
        }
        return d;
    }

    // How weak a vowel is: 0 = its full shape, 1 = the tube at rest.
    double weakness(const Sound& s) const
    {
        const bool f = func(s);
        const double er = s.p == "ER" ? 0.978844 : 1.0;
        if (s.stress != 0)
            return f ? 0.023297 * er : 0.0;
        if (isA(&s)) {
            const Sound* a = at(s.inside);
            return a == nullptr ? 0.606269 : voicedConsonant(a) ? 0.622767 : 0.555024;
        }
        if (f && s.p == "IH")
            return 0.131371;
        return (f ? 0.632561 : 0.176817) * er;
    }

    void sayVowel(const int index)
    {
        const Sound& s = S(index);
        const Sound* prev = at(s.prev);
        const Sound* next = at(s.next);
        const double weak = weakness(s);
        const Glide* glide = glideOf(s.p);
        const std::string name = glide != nullptr ? glide->first : s.p;
        // Vowels change beside some sounds: "all", "or", "well".
        const bool beforeL = next != nullptr && next->p == "L" && next->word == s.word && oneOf(name, {"IH", "EH", "AE"});
        std::string otherName;
        double otherShare = 0.0;
        if (beforeL) {
            otherName = "UH";
            otherShare = 0.44991;
        }
        if (name == "AA") {
            otherName = "AO";
            otherShare = 0.19914;
        }
        if (name == "AO" && next != nullptr && next->p == "R") {
            otherName = "OW";
            otherShare = 0.990364;
        }
        const double toEe = func(s) && s.stress == 0 ? 0.03114 : 0.0;
        const auto shapeOf = [&](const bool late) {
            const Targets x = shape(name, weak, late, toEe);
            if (otherName.empty())
                return x;
            const Targets y = mixed(x, shape(otherName, weak), otherShare);
            return beforeL ? y + pick(x, kLips) : y;
        };
        const Targets to = shapeOf(false);
        // The tongue starts before the vowel, the lips a little later; a consonant can hold them.
        double lead = 0.07;
        if (prev != nullptr && prev->p == "HH")
            lead = prev->dur + (prev->inside >= 0 ? 0.0 : 0.040944);
        else if (prev != nullptr && prev->c != nullptr && prev->c->kind == "open")
            lead = std::min(lead, prev->dur * (!prev->c->like.empty() ? 0.35482 : 0.4));
        else if (s.inside >= 0 && oneOf(prev->p, {"T", "D", "N", "S", "Z"}))
            lead = prev->breath;
        else if (prev != nullptr && prev->c != nullptr && prev->c->at == kSoftPalate && !has(front(), s.p))
            lead = 0.01;
        go(s.t0 - lead, 1, pick(to, kBend));
        const auto byLips = [](const Sound* q) {
            return q != nullptr && q->c != nullptr && (q->c->by == "lips" || q->c->by == "lipTeeth");
        };
        double lipTime = byLips(prev) ? s.t0 : s.t0 - 0.04;
        if (prev != nullptr && prev->p == "W")
            lipTime = std::max(s.t0, prev->t1 - 0.509216 * prev->dur + 0.070851);
        go(lipTime, 1, pick(to, kLips));
        if (glide != nullptr) {
            const Targets aim = shape(glide->last, std::max(weak, 0.002976));
            for (int j = 1; j <= 10; ++j) {
                const double part = glide->start + ((0.833378 - glide->start) * (j - 1)) / 10.0;
                go(s.t0 + part * s.dur, 1, mixed(to, aim, j / 10.0));
            }
        } else {
            const double change = 0.895294 * (oneOf(s.p, {"AA", "AO", "AH"}) ? 0.028692 : 1.0);
            const Targets late = mixed(to, shapeOf(true), change);
            go(s.t0 + 0.347904 * s.dur, 1, byLips(next) ? pick(late, kBend) : late);
        }
        const Targets breath = {{kAspiration, 0.00799656}, {kFricGain, 0}};
        if (s.inside >= 0) {
            go(s.t0, 1, Targets {{kVoicing, 1}} + breath);
            return;
        }
        const double rise = std::min(0.023441, 0.5 * s.dur);  // after a silence the voice starts softly
        go(s.t0, 1, Targets {{kVoicing, 0.3}} + breath);
        go(s.t0 + rise / 2.0, 1, {{kVoicing, 0.65}});
        go(s.t0 + rise, 1, {{kVoicing, 1}});
    }

    // ---- Parts that several consonants need

    // The shape that closes the mouth: degree 1 = it touches, more = it presses.
    Targets closed(const Sound& s, const Consonant& c, const double degree) const
    {
        if (c.by == "lips")
            return {{kLipAp, -0.35}};
        if (c.by == "lipTeeth")
            return {{kLipAp, 0.16}, {kLipLen, 0.05}};
        if (c.by == "tip")
            return {{kTipPlace, c.at}, {kTipDeg, degree}};
        // K, G, NG: further forward beside a front vowel; beside a back vowel the whole tongue moves.
        const Sound* v = beside(s);
        if (v == nullptr)
            return {{kBodyPlace, c.at}, {kBodyDeg, degree}};
        if (has(front(), v->p))
            return {{kBodyPlace, c.at + (0.731692 - kSoftPalate) * 0.976624}, {kBodyDeg, degree}};
        const Targets vowel = first(*v);
        Targets out = {{kBodyPlace, 0.675553}, {kBodyDeg, degree}};
        for (const Key k : kBend)
            out.set(k, vowel[k] * (1.0 - 0.642968));
        return out;
    }
    const Sound* beside(const Sound& s) const
    {
        const Sound* next = at(s.next);
        if (next != nullptr && (next->vowel || next->p == "Y"))
            return next;
        const Sound* prev = at(s.prev);
        return prev != nullptr && prev->vowel ? prev : nullptr;
    }
    // T, D, N, S, Z pull the tongue to the shape of a short "i".
    Targets pulled(const Sound& s) const
    {
        if (!oneOf(s.p, {"T", "D", "N", "S", "Z"}))
            return {};
        int v = s.follows;
        while (v >= 0 && !all_[static_cast<std::size_t>(v)].vowel)
            v = all_[static_cast<std::size_t>(v)].follows;
        if (v < 0)
            for (v = s.prev; v >= 0 && !all_[static_cast<std::size_t>(v)].vowel;)
                v = all_[static_cast<std::size_t>(v)].prev;
        if (v < 0)
            return {};
        const Sound& vowel = all_[static_cast<std::size_t>(v)];
        return pick(mixed(first(vowel, weakness(vowel)), shape("IH"), 0.62), kBend);
    }
    // The lips of the next vowel.
    Targets nextLips(const Sound& s) const
    {
        int v = s.next;
        while (v >= 0 && !all_[static_cast<std::size_t>(v)].vowel)
            v = all_[static_cast<std::size_t>(v)].next;
        if (v < 0)
            return {{kLipAp, 0.6}, {kLipLen, 0.06}};
        const Sound& vowel = all_[static_cast<std::size_t>(v)];
        return pick(first(vowel, vowel.stress == 0 ? 0.35 : 0.0), kLips);
    }
    // Leaves out what the next consonant moves already.
    Targets freeOf(const Sound& s, const Targets& to) const
    {
        const Sound* next = at(s.next);
        Keys uses;
        if (next != nullptr && next->c != nullptr)
            uses = s.c->at == kSoftPalate && next->p == "L" ? kTip : next->c->uses;
        Targets out = to;
        for (const Key k : uses)
            out.mask &= ~(1u << k);
        return out;
    }
    Targets opened(const Sound& s, const Consonant& c) const
    {
        if (c.by == "lips")
            return freeOf(s, pick(nextLips(s), {kLipAp}));
        if (c.by == "lipTeeth")
            return freeOf(s, nextLips(s));
        return freeOf(s, c.by == "tip" ? Targets {{kTipDeg, 0}} : Targets {{kBodyDeg, 0}});
    }
    // How long before a consonant its move starts: at most this share of the vowel before it.
    double shareOf(const Sound& v) const
    {
        return (v.stress == 0 || func(v) ? 0.604732 : 0.556975) * v.dur;
    }
    double leadOf(const Sound& s, const Consonant& c, const double degree) const
    {
        if (s.inside < 0)
            return 0.068;
        const Sound& v = all_[static_cast<std::size_t>(s.inside)];
        double need = 0.0;
        if (v.vowel) {
            const double lips = shape(lastShape(v.p))[kLipAp];
            if (c.by == "lips")
                need = 0.752844 * reachTime(kLipSpeed, std::min(0.95, lips / (lips + 0.35)));
            if (c.by == "tip")
                need = kTipFactor * reachTime(kTipSpeed, std::min(0.95, 1.0 / degree));
            if (c.by == "body")
                need = reachTime(kBodySpeed, std::min(0.95, 1.0 / degree));
            need = std::min(1.013191 * need, shareOf(v));
        }
        return std::max(0.0232926 * (c.by == "body" ? 1.5 : 1.0), need);
    }
    // How long a closed mouth needs to open.
    static double openTime(const Consonant& c, const double degree)
    {
        return c.by == "lips" ? 0.005 : reachTime(c.by == "body" ? kBodySpeed : kTipSpeed, 1.0 - 1.0 / degree);
    }
    // Time to come near for a sound that does not close the mouth.
    double nearTime(const Sound& s, const double speed, const double factor = 1.0) const
    {
        const Sound* inside = at(s.inside);
        return inside != nullptr && inside->vowel
                   ? std::min(1.013191 * factor * reachTime(speed, 0.793351), shareOf(*inside)) : 0.0;
    }
    // B, D, G after a nasal in a content word: the nose shuts hard.
    bool shutsNose(const Sound* s) const
    {
        return s != nullptr && s->c != nullptr && s->c->kind == "stop" && s->c->voiced && !func(*s);
    }

    // ---- The kinds of consonants

    // P, T, K, B, D, G; also the first part of CH and JH.
    void stop(const int index)
    {
        const Sound& s = S(index);
        const Consonant& c = *s.c;
        const Sound* next = at(s.next);
        const Sound* prev = at(s.prev);
        const double degree = s.p == "DX" ? 1.15 : 1.45;
        go(s.t0 - leadOf(s, c, degree), 2, closed(s, c, degree) + Targets {{kVelum, 0}} + pulled(s));

        const Sound* before = at(s.follows);  // the next sound in this phrase
        const bool lastInWord = before == nullptr || before->word != s.word;
        double gain = c.gain;
        if (prev != nullptr && prev->c != nullptr && prev->c->kind == "nasal" && shutsNose(&s))
            gain *= 0.308101;
        if ((s.p == "T" || s.p == "D") && lastInWord && !(before != nullptr && before->vowel))
            gain *= 0.895051;
        const Sound* v = beside(s);
        const std::array<double, 3>& burst = c.by == "body" && v != nullptr && has(front(), v->p) ? kFrontBurst : c.hiss;
        // At the end of a phrase P, T and K close the folds, so the burst is weak.
        const bool held = c.kind == "stop" && !c.voiced && before == nullptr;
        const bool wordStart = c.kind == "stop" && s.p != "DX" && !(prev != nullptr && prev->word == s.word);
        const double voicing = c.voiced ? (wordStart ? 0.5897 : 1.0) : 0.0;
        go(s.t0, 2, {{kVoicing, voicing}, {kAspiration, 0}, {kAbduct, c.voiced || held ? 0.0 : 1.0}, {kFricGain, gain},
                     {kFricFreq, burst[0]}, {kPkHz, burst[1]}, {kPkDb, burst[2]}});
        if (c.kind == "both")
            hissAfter(s, c);
        const double opens = s.t1 - s.breath;
        go(opens - openTime(c, degree), 2, opened(s, c));
        if (c.kind == "both") {
            hissEnds(s, c);
            return;
        }
        if (!c.voiced && ((next != nullptr && next->vowel) || s.breath != 0.0)) {
            const double breath = s.breath;
            go(opens, 3, {{kVoicing, 0}, {kAspiration, 0}, {kAbduct, 1}, {kFricGain, gain}});
            go(opens + breath * 0.697456, 3, {{kFricGain, 0}});
            go(opens + breath * 0.709614, 3, {{kAbduct, 0}});
            go(s.t1, 3, {{kVoicing, 1}, {kAspiration, 0.00799656}});
        } else if (c.voiced && next != nullptr && next->vowel) {
            go(s.t1, 3, {{kFricGain, gain * 0.647304 * 3.800553 * (s.p == "G" ? 0.907213 : 1.0)}, {kAbduct, 0}});
            go(s.t1 + 0.01304, 3, {{kFricGain, 0}});
        }
    }
    void hissAfter(const Sound& s, const Consonant& c)
    {
        const double t = s.t0 + s.dur * 0.251319;
        const Targets folds = c.voiced ? Targets {{kVoicing, 0.464283}, {kAbduct, 0.394152}}
                                       : Targets {{kVoicing, 0}, {kAbduct, 0.653486}};
        go(t, 2, Targets {{kTipPlace, c.at}, {kTipDeg, 0.874461}, {kLipAp, 0.9}, {kLipLen, 0.103771}, {kFricGain, c.after}} + folds);
    }
    void hissEnds(const Sound& s, const Consonant& c)
    {
        go(s.t1, 2, {{kFricGain, 0}});
        const Sound* next = at(s.next);
        if (!(next != nullptr && next->vowel))
            return;
        go(s.t1, 3, {{kFricGain, c.after}, {kAbduct, 0}});
        go(s.t1 + 0.022266, 3, {{kFricGain, 0}});
    }

    // S, Z, SH, ZH, F, V, TH, DH.
    void hiss(const int index)
    {
        const Sound& s = S(index);
        const Consonant& c = *s.c;
        const Sound* next = at(s.next);
        const Sound* inside = at(s.inside);
        const Targets lips = nextLips(s);
        const bool starts = inside == nullptr;
        const bool the = s.p == "DH" && !starts && (inside->vowel || voicedConsonant(inside));  // DH after a voiced sound
        double degree = 0.9;
        if (c.at == kTeeth)
            degree = the ? 0.991729 : 1.0021;
        Targets to = closed(s, c, degree);
        if (c.at == kBehind) {
            to.set(kLipAp, 0.9);
            to.set(kLipLen, 0.103771);
        } else if (c.at == kRidge) {
            to.set(kLipAp, std::max(lips[kLipAp], 0.901057));
        }
        const double gain = c.gain * (s.p != "DH" ? 1.0 : starts ? 0.697149 : 1.070112);
        const double voicing = !c.voiced ? 0.0 : the ? 0.457832 : s.p == "DH" && starts ? 0.511664 : 0.464283;
        const double abduct = !c.voiced ? 0.653486 : the ? 0.386415 : 0.394152;  // the folds are a little open

        const bool tip = c.by == "tip";
        const double need = nearTime(s, tip ? kTipSpeed : kLipSpeed, tip ? kTipFactor : 0.752844);
        const double lead = std::max({starts ? 0.068 : 0.0, c.at == kTeeth ? 0.045061 : 0.030309, need});
        go(s.t0 - lead, 2, to + Targets {{kVelum, 0}} + pulled(s));
        go(s.t0 - (starts ? 0.0 : 0.02), 2, {{kAbduct, abduct}});
        go(s.t0, 2, {{kVoicing, voicing}, {kAspiration, 0}, {kFricGain, gain}, {kFricFreq, c.hiss[0]}, {kPkHz, c.hiss[1]},
                     {kPkDb, c.hiss[2]}});
        go(s.t1, 2, opened(s, c) + (c.at == kBehind ? freeOf(s, lips) : Targets {}));
        if (next != nullptr && next->vowel) {
            go(s.t1, 3, {{kFricGain, gain}, {kAbduct, 0}});
            go(s.t1 + 0.012, 3, {{kFricGain, 0}});
        } else {
            const bool voicedNext = voicedConsonant(next);
            go(s.t1, 2, {{kFricGain, 0}, {kVoicing, voicedNext ? 1.0 : 0.0}, {kAbduct, voicedNext ? 0.0 : abduct}});
        }
    }

    // M, N, NG: the mouth is shut and the nose is open.
    void nasal(const int index)
    {
        const Sound& s = S(index);
        const Consonant& c = *s.c;
        const Sound* next = at(s.next);
        go(s.t0 - leadOf(s, c, 1.45), 2, closed(s, c, 1.45) + pulled(s));
        go(s.t0 - (s.beforeA ? 0.071443 : func(s) ? 0.066841 : 0.07), 2, {{kVelum, 1}});
        go(s.t0, 2, {{kVoicing, 1}, {kAspiration, 0.00799656}, {kFricGain, 0}, {kAbduct, 0}});
        go(s.t1 - openTime(c, 1.45), 2, opened(s, c));
        if (next != nullptr && next->c != nullptr && next->c->kind == "nasal")
            return;
        const bool hard = shutsNose(next);
        const bool needsAir = next != nullptr && next->c != nullptr && oneOf(next->c->kind, {"stop", "both", "hiss"});
        go(s.t1 - (hard ? -0.006256 : needsAir ? 0.029342 : 0.04), 2, {{kVelum, hard ? -1.593756 : 0.0}});
        if (hard)
            go(s.t1 + 0.03, 2, {{kVelum, 0}});
    }

    // L, R, W, Y: the mouth comes near and does not close.
    void open(const int index)
    {
        const Sound& s = S(index);
        const Consonant& c = *s.c;
        const Sound* next = at(s.next);
        const Sound* prev = at(s.prev);
        const double speed = s.p == "W" ? kLipSpeed : s.p == "Y" ? kBodySpeed : kTipSpeed;
        const auto lead = [&](const double least) { return std::max(least, nearTime(s, speed)); };
        go(s.t0, 2, {{kVoicing, 1}, {kAspiration, 0.00799656}, {kFricGain, 0}, {kAbduct, 0}});
        if (s.p == "L") {
            const Targets tip = {{kTipPlace, 0.87}, {kTipDeg, 0.856476}};
            const Targets body = Targets {{kBodyPlace, 0.499121}, {kBodyDeg, 0.748419}} + pick(shape("AO", 0.12909), kBend);
            const bool atEnd = !(next != nullptr && next->vowel && next->word == s.word);
            go(s.t0 - lead(0.041876), 2, tip + Targets {{kLateral, 0.50099 * (atEnd ? 1.116784 : 1.0)}});
            // After K or G the back of the tongue must first open.
            const bool afterBack = prev != nullptr && prev->c != nullptr && prev->c->at == kSoftPalate;
            go(afterBack ? s.t0 + 0.021019 : s.t0 - lead(0.041876), 2, body);
            go(s.t1, 2, freeOf(s, {{kTipDeg, 0}, {kBodyDeg, 0}}) + Targets {{kLateral, 0}});
        } else if (s.p == "R") {
            const Targets shapeR = shape("ER") + Targets {{kTipPlace, 0.728797}, {kTipDeg, 0.678412}, {kLipAp, 0.640773}, {kLipLen, 0.128122}};
            const Sound* inside = at(s.inside);
            go(s.t0 - std::max(lead(0.03), inside != nullptr ? inside->breath : 0.0), 2, shapeR + Targets {{kLateral, 0.062663}});
            go(s.t1, 2, freeOf(s, nextLips(s) + Targets {{kTipDeg, 0}}) + Targets {{kLateral, 0}});
        } else {
            const Targets shapeWY = shape(c.like) + c.but;
            const Targets after = freeOf(s, nextLips(s) + Targets {{kBodyDeg, 0}});
            go(s.t0 - lead(0.042353), 2, shapeWY);
            if (s.p == "Y" || !(next != nullptr && next->vowel)) {
                go(s.t1 - 0.027518 * s.dur, 2, after);
                return;
            }
            // W opens slowly into its vowel.
            const Targets from = pickAll(shapeWY, after);
            const double t = s.t1 - 0.509216 * s.dur;
            for (int j = 1; j <= 7; ++j)
                go(t + ((j - 1) * 0.070851) / 7.0, 2, mixed(from, after, j / 7.0));
        }
    }

    // H: open vocal folds. After a silence they open in 80 ms, so the noise grows evenly.
    void breath(const int index)
    {
        static const std::array<double, 8> hOpens = {0.0775896537292, 0.113036037706, 0.16243643166, 0.230529775945,
                                                     0.323654257714, 0.450344483233, 0.62212619225, 0.854576};
        const Sound& s = S(index);
        const Sound* a = at(s.inside);
        const Sound* next = at(s.next);
        const Targets quiet = {{kAspiration, 0}, {kFricGain, 0}};
        if (a != nullptr) {
            go(s.t0 - 0.01, 2, Targets {{kVoicing, a->vowel || voicedConsonant(a) ? 0.535229 : 0.0}} + quiet + Targets {{kAbduct, 0.854576}});
        } else {
            go(s.t0 - 0.040944, 2, Targets {{kVoicing, 0}} + quiet);
            for (std::size_t j = 0; j < hOpens.size(); ++j)
                go(s.t0 - 0.040944 + static_cast<double>(j) * 0.01025975, 2, {{kAbduct, hOpens[j]}});
        }
        if (next != nullptr && next->vowel)
            go(s.t1, 3, {{kAbduct, 0}});
    }

    // The strength of each syllable (dB against a stressed one); a phrase gets weaker to its end.
    void strength()
    {
        for (int i = 0; i < static_cast<int>(all_.size()); ++i) {
            const Sound& s = S(i);
            if (!s.vowel)
                continue;
            const double stressLevel[3] = {-2.558321, 0.0, -0.897021};
            const double E = func(s) ? -1.62931 : stressLevel[std::clamp(s.stress, 0, 2)];
            int o = i;
            while (S(o).prev >= 0 && S(S(o).prev).c != nullptr && S(S(o).prev).word == s.word)
                o = S(o).prev;
            double from = 0.0, to = 0.0;
            bool found = false;
            for (const Sound& q : all_)
                if (q.phrase == s.phrase && !found) {
                    from = q.t0;
                    found = true;
                }
            for (const Sound& q : all_)
                if (q.phrase == s.phrase && q.vowel)
                    to = q.t0;
            const double u = to > from ? std::min(1.0, std::max(0.0, (S(o).t0 - from) / (to - from))) : 1.0;
            const double falls = 0.208187 + (-1.596415 - 0.208187) * u + (s.lastVowel ? -0.802043 : 0.0);
            go(S(o).t0 - 0.02, 0, {{kEffort, std::pow(10.0, (E * (1.0 - 0.281358) + falls) / 20.0)},
                                   {kRd, 0.662068 * (1.0 - 0.094238 * E)}});
        }
    }

    // The end of a phrase. A last S or T keeps its hiss for 25 ms.
    void silence(const int index)
    {
        const Sound& s = S(index);
        const Consonant* c = s.c;
        const bool airy = c != nullptr && oneOf(c->kind, {"stop", "both", "hiss"});
        const double held = c != nullptr && c->kind == "stop" && !c->voiced ? 1.0 - 0.016407 : 1.0;
        const Targets folds = airy ? Targets {{kAbduct, (c->voiced ? 0.584243 / 2.0 : 0.584243) * held}}
                                   : Targets {{kFricGain, 0}, {kAbduct, 0}};
        go(s.t1, 4, Targets {{kVoicing, 0}, {kAspiration, 0}} + folds);
        if (airy)
            go(s.t1 + 0.024872, 4, {{kFricGain, 0}, {kAbduct, 0}});
        go(s.t1 + 0.04, 4, rest() + Targets {{kLipAp, 0.6}});
    }
};

}  // namespace

// The targets of the plan -> where everything is at each time. Lips and tongue are heavy: springs that do not swing
// (rad/s). The folds and the breath follow in a few ms (s). The colour of the hiss jumps.
struct Plan::Impl {
    std::vector<Move> list;
    std::size_t next = 0;
    double now = 0.0;
    State aim;
    State x;
    double speed[kKeyCount] {};
};

Plan::Plan(const Model& m, const std::vector<Phrase>& phrases, const std::vector<TimedPhone>& phones)
    : impl_(std::make_unique<Impl>())
{
    MouthPlan plan(m, phrases);
    std::vector<Move> list = plan.moves(phrases);
    const std::vector<Sound>& sounds = plan.all();
    // All times move to the times of part 3.
    Vec from, to;
    for (const Sound& s : sounds) {
        from.push_back(s.t0);
        from.push_back(s.t1);
    }
    for (const TimedPhone& s : phones) {
        to.push_back(s.t0);
        to.push_back(s.t1);
    }
    const std::size_t last = std::min(from.size(), to.size()) - 1;
    const auto moved = [&](const double t) {
        if (t <= from[0])
            return to[0] + t - from[0];
        if (t >= from[last])
            return to[last] + t - from[last];
        std::size_t i = 1;
        while (from[i] < t)
            ++i;
        if (from[i] - from[i - 1] < 1e-9)
            return to[i];
        return to[i - 1] + ((t - from[i - 1]) / (from[i] - from[i - 1])) * (to[i] - to[i - 1]);
    };
    for (Move& move : list) {
        move.was = move.t;
        move.t = std::max(0.0, moved(move.t));
    }
    std::stable_sort(list.begin(), list.end(), [](const Move& a, const Move& b) {
        if (a.t != b.t)
            return a.t < b.t;
        if (a.rank != b.rank)
            return a.rank < b.rank;
        return a.was < b.was;
    });
    impl_->list = std::move(list);

    State& aim = impl_->aim;
    for (int k = 0; k < kKeyCount; ++k)
        aim.v[k] = 0.0;
    for (int k = 0; k <= kVelum; ++k)
        aim.v[k] = rest()[static_cast<Key>(k)];
    aim.v[kEffort] = 1.0;
    aim.v[kRd] = 0.662068;
    aim.v[kFricFreq] = 5000.0;
    aim.v[kPkHz] = 4000.0;
    aim.v[kPkDb] = 0.0;
    impl_->x = aim;
}

Plan::Plan(Plan&&) noexcept = default;
Plan& Plan::operator=(Plan&&) noexcept = default;
Plan::~Plan() = default;

State Plan::at(const double t)
{
    static const double springs[kVelum + 1] = {29.352914 * 1.38, 31.342438 * 1.38, 29.089247 * 1.38, 30.366003 * 1.38,
                                               kLipSpeed, 40.135936, 84.775016, kTipSpeed, 60.873504, kBodySpeed, 26.709804};
    static const std::pair<Key, double> follow[] = {{kEffort, 0.02}, {kVoicing, 0.008}, {kAspiration, 0.008}, {kAbduct, 0.012},
                                                    {kFricGain, 0.006}, {kRd, 0.03}, {kLateral, 0.012}};
    constexpr double dt = 32.0 / 48000.0;  // s
    Impl& p = *impl_;
    while (p.now < t) {
        while (p.next < p.list.size() && p.list[p.next].t <= p.now) {
            const Targets& to = p.list[p.next++].to;
            for (int k = 0; k < kKeyCount; ++k)
                if (to.has(static_cast<Key>(k)))
                    p.aim.v[k] = to.v[k];
        }
        for (int half = 0; half < 2; ++half)
            for (int k = 0; k <= kVelum; ++k) {
                const double w = springs[k];
                p.speed[k] += (w * w * (p.aim.v[k] - p.x.v[k]) - 2.0 * w * p.speed[k]) * (dt / 2.0);
                p.x.v[k] += (p.speed[k] * dt) / 2.0;
            }
        for (const Key k : {kTipDeg, kBodyDeg, kLipAp, kVelum})
            p.x.v[k] = std::max(0.0, p.x.v[k]);
        for (const auto& [k, time] : follow)
            p.x.v[k] += (p.aim.v[k] - p.x.v[k]) * (1.0 - std::exp(-dt / time));
        p.now += dt;
    }
    State out = p.x;
    out.v[kFricFreq] = p.aim.v[kFricFreq];
    out.v[kPkHz] = p.aim.v[kPkHz];
    out.v[kPkDb] = p.aim.v[kPkDb];
    return out;
}

}  // namespace downspout::sam::gecko::detail
