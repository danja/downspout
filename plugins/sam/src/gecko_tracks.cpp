// Part of the C++ port of Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.
// geckospeach.js parts 5 and 6: the network that turns the plan into the numbers of the tube, the fixed colours of
// this voice, and Speaker.score() + Tracks, which put the sentences together.

#include "gecko_internal.hpp"

#include <array>
#include <deque>
#include <limits>

namespace downspout::sam::gecko {
namespace detail {
namespace {

constexpr double kPi = 3.14159265358979323846;

// Weights for a smooth mean of n steps.
template <int N>
std::array<double, N> softMean()
{
    std::array<double, N> w {};
    double total = 0.0;
    for (int i = 0; i < N; ++i) {
        w[static_cast<std::size_t>(i)] = 0.5 - 0.5 * std::cos((2.0 * kPi * (i + 1)) / (N + 1));
        total += w[static_cast<std::size_t>(i)];
    }
    for (double& x : w)
        x /= total;
    return w;
}
const std::array<double, 3> kMean3 = softMean<3>();
const std::array<double, 7> kMean7 = softMean<7>();

bool isConsonant(const std::string& p)
{
    static const Words c = setOf("B CH D DH DX F G HH JH K L M N NG P R S SH T TH V W Y Z ZH");
    return has(c, p);
}
bool isHissKind(const std::string& p)
{
    static const Words h = setOf("F V TH DH S Z SH ZH");
    return has(h, p);
}
int voicedConsonant(const std::string& p)
{
    static const Words v = setOf("B D G DX V DH Z ZH JH M N NG L R W Y");
    return has(v, p) ? 1 : 0;
}

struct NetSound {
    std::string p;
    double t0 = 0.0, t1 = 0.0;
    const std::array<double, 16>* code = nullptr;
    double stress = 0.0, first = 0.0, last = 0.0, small = 0.0, beforePause = 0.0;
};

// For each sound: the stress of its syllable, first or last of the word, a small word, the end of a phrase.
std::vector<NetSound> wordData(const std::vector<Phrase>& phrases)
{
    std::vector<NetSound> out;
    for (const Phrase& phrase : phrases) {
        for (std::size_t w = 0; w < phrase.words.size(); ++w) {
            const std::vector<Phone>& phones = phrase.words[w].phones;
            std::vector<std::size_t> vowels;
            for (std::size_t i = 0; i < phones.size(); ++i)
                if (isVowel(phones[i].p))
                    vowels.push_back(i);
            const std::size_t lastVowel = vowels.empty() ? 0 : vowels.back();
            for (std::size_t i = 0; i < phones.size(); ++i) {
                std::size_t v = lastVowel;
                for (const std::size_t j : vowels)
                    if (j >= i) {
                        v = j;
                        break;
                    }
                NetSound s;
                s.stress = one(phones[v].stress == 1);
                s.first = one(i == 0);
                s.last = one(i == phones.size() - 1);
                s.small = one(phrase.words[w].func);
                s.beforePause = one(w == phrase.words.size() - 1 && i >= lastVowel);
                out.push_back(s);
            }
        }
    }
    return out;
}

// When P, T, K, B, D, G, CH, JH open, and how hard they shut (dB): from a table of real ones with the same neighbours.
std::vector<Stop> stopsOf(const Model& m, const std::vector<NetSound>& sounds)
{
    const auto kind = [](const NetSound* s) -> char {
        if (s == nullptr || s->p == "_")
            return '_';
        const std::string& p = s->p;
        if (p == "M" || p == "N" || p == "NG")
            return 'N';
        if (p == "L" || p == "R" || p == "W" || p == "Y")
            return 'G';
        if (isConsonant(p))
            return isHissKind(p) || p == "HH" ? 'F' : 'S';
        return 'V';
    };
    std::vector<Stop> out;
    for (std::size_t i = 0; i < sounds.size(); ++i) {
        const NetSound& s = sounds[i];
        const auto row = m.releases.find(s.p);
        if (row == m.releases.end())
            continue;
        const NetSound* prev = i > 0 ? &sounds[i - 1] : nullptr;
        const NetSound* next = i + 1 < sounds.size() ? &sounds[i + 1] : nullptr;
        const bool glideBefore = prev != nullptr && (prev->p == "R" || prev->p == "W" || prev->p == "Y");
        const char before = glideBefore ? 'V' : kind(prev);
        const char after = kind(next);
        std::string key;
        key += before;
        key += after;
        key += std::to_string(static_cast<int>(s.stress));
        key += std::to_string(static_cast<int>(s.first));
        auto found = row->second.find(key);
        if (found == row->second.end())
            found = row->second.find(std::string(1, after));
        if (found == row->second.end())
            continue;
        const Release& r = found->second;
        if (r.depth < 6.0)
            continue;
        const double length = s.t1 - s.t0;
        const double open = s.t0 + std::min(std::max(r.a + r.b * length, 0.012), std::max(0.012, length - 0.002));
        out.push_back({s.t0, open, voicedConsonant(s.p), r.depth});
    }
    return out;
}

// The state of the plan -> what the network would give for it, in the order of its outputs.
Vec planInputs(const State& state, const std::vector<OutputSpec>& outputs)
{
    const auto round = [](const double v) { return roundJs(v * 1e4) / 1e4; };
    State s;
    for (int k = 0; k < kKeyCount; ++k)
        s.v[k] = round(state.v[k]);
    const double voice = round(state.v[kVoicing] * state.v[kEffort]);
    const auto ln = [](const double v) { return std::log(v + 1e-3); };
    const double lips = (1.4 - clip(s.v[kLipAp], 0.0, 1.4)) / 1.4;
    double place = s.v[kTipDeg] > s.v[kBodyDeg] ? s.v[kTipPlace] * 43.0 : s.v[kBodyPlace] * 43.0;  // the narrowest place
    if (lips > s.v[kTipDeg] && lips > s.v[kBodyDeg])
        place = 42.0;
    const double values[21] = {
        s.v[kQ0], s.v[kQ1], s.v[kQ2], s.v[kQ3], s.v[kLipAp], s.v[kLipLen], s.v[kTipPlace], s.v[kTipDeg],
        s.v[kBodyPlace], s.v[kBodyDeg], 1.2 * s.v[kVelum] * s.v[kVelum], s.v[kLateral],
        ln(0.6 * s.v[kAspiration] + 0.15 * s.v[kAbduct]), ln(0.03 * voice), ln(0.4 * s.v[kFricGain]),
        ln(0.05 * s.v[kFricGain]), place, s.v[kFricFreq], s.v[kPkHz], s.v[kPkDb], s.v[kRd]};
    Vec raw;
    for (std::size_t j = 0; j < 21; ++j) {
        const double low = outputs[j].low, high = outputs[j].high;
        const double part = clip((values[j] - low) / (high - low), 0.02, 0.98);
        raw.push_back(std::log(part / (1.0 - part)));
    }
    raw.push_back(std::log(0.25 * voice * (1.0 - 0.8 * std::min(s.v[kAbduct], 1.0)) + 3e-3));
    return raw;
}

// One sentence. Each step sees the sounds round it, their times, the pitch and the plan.
class MouthNetwork {
public:
    MouthNetwork(const Model& m, const Said& said)
        : m_(m), plan_(m, said.phrases, said.phones)
    {
        steps_ = static_cast<int>(std::floor(said.duration * 100.0)) + 2;
        // The sounds with the silences between them, without gaps.
        const std::vector<NetSound> data = wordData(said.phrases);
        NetSound silence;
        const auto codeOf = [&m](const std::string& p) {
            const auto found = m.phoneCodes.find(p);
            return found == m.phoneCodes.end() ? &m.phoneCodes.at("_") : &found->second;
        };
        const auto add = [&](const std::string& p, double t0, double t1, const NetSound& word) {
            NetSound s = word;
            s.p = p;
            s.t0 = t0;
            s.t1 = t1;
            s.code = codeOf(p);
            sounds_.push_back(s);
        };
        for (std::size_t i = 0; i < said.phones.size(); ++i) {
            const TimedPhone& q = said.phones[i];
            const double end = sounds_.empty() ? 0.0 : sounds_.back().t1;
            if (q.t0 - end > 0.02)
                add("_", end, q.t0, silence);
            else if (!sounds_.empty())
                sounds_.back().t1 = q.t0;
            add(q.p, q.t0, q.t1, data[i]);
        }
        const double end = said.phones.back().t1;
        if (said.duration - end > 0.02)
            add("_", end, said.duration, silence);
        for (std::size_t i = 0; i < sounds_.size(); ++i)
            sounds_[i].t1 = i + 1 < sounds_.size() ? sounds_[i + 1].t0 : std::max(said.duration + 0.02, sounds_[i].t1);
        stops_ = stopsOf(m, sounds_);
        pitchOf(said.closings);
    }

    [[nodiscard]] int steps() const { return steps_; }
    [[nodiscard]] const std::vector<Stop>& stops() const { return stops_; }

    // A mean over some steps: the mouth is slow (7 steps); the breath, the hiss and the pulses are quick (3).
    Vec smooth(const int i)
    {
        std::array<const Vec*, 7> slow {};
        for (int k = 0; k < 7; ++k)
            slow[static_cast<std::size_t>(k)] = &raw(i + k - 3);
        Vec out(m_.outputs.size());
        for (std::size_t j = 0; j < out.size(); ++j) {
            double s = 0.0;
            if (j < 12 || j > 26)
                for (std::size_t k = 0; k < 7; ++k)
                    s += kMean7[k] * (*slow[k])[j];
            else
                for (std::size_t k = 0; k < 3; ++k)
                    s += kMean3[k] * (*slow[k + 2])[j];
            out[j] = s;
        }
        return out;
    }

private:
    const Model& m_;
    Plan plan_;
    int steps_ = 0;
    std::vector<NetSound> sounds_;
    std::vector<Stop> stops_;
    Vec pitch_;
    std::deque<Vec> inputs_, plans_, firsts_, raws_;  // a deque keeps references when it grows

    // ln of the pitch at each step, less that of this man.
    void pitchOf(const Vec& closings)
    {
        const int last = static_cast<int>(closings.size()) - 2;
        const auto middle = [&](const int k) { return (closings[static_cast<std::size_t>(k)] + closings[static_cast<std::size_t>(k + 1)]) / 2.0; };
        const auto f0 = [&](const int k) { return 1.0 / (closings[static_cast<std::size_t>(k + 1)] - closings[static_cast<std::size_t>(k)]); };
        int k = 0;
        Vec raw(static_cast<std::size_t>(steps_));
        for (int i = 0; i < steps_; ++i) {
            const double t = i * kStep;
            while (k < last && middle(k + 1) <= t)
                ++k;
            if (t <= middle(0))
                raw[static_cast<std::size_t>(i)] = f0(0);
            else if (k >= last)
                raw[static_cast<std::size_t>(i)] = f0(last);
            else
                raw[static_cast<std::size_t>(i)] = f0(k) + ((f0(k + 1) - f0(k)) * (t - middle(k))) / (middle(k + 1) - middle(k));
        }
        pitch_.resize(raw.size());
        for (int i = 0; i < steps_; ++i) {
            double mean = 0.0;
            for (int j = 0; j < 7; ++j)
                mean += kMean7[static_cast<std::size_t>(j)] * raw[static_cast<std::size_t>(std::clamp(i + j - 3, 0, steps_ - 1))];
            pitch_[static_cast<std::size_t>(i)] = std::log(mean / 120.0) / 0.25 - m_.mouthMid;
        }
    }

    const Vec& planAt(const int i)
    {
        while (static_cast<int>(plans_.size()) <= i)
            plans_.push_back(planInputs(plan_.at(static_cast<double>(plans_.size()) * kStep), m_.outputs));
        return plans_[static_cast<std::size_t>(i)];
    }

    // The numbers that the network sees at one step. The order must be that of the training.
    const Vec& input(const int i)
    {
        if (static_cast<int>(inputs_.size()) <= i)
            inputs_.resize(static_cast<std::size_t>(i) + 1);
        Vec& x = inputs_[static_cast<std::size_t>(i)];
        if (!x.empty())
            return x;
        const double t = i * kStep;
        const int count = static_cast<int>(sounds_.size());
        int k = 0;
        for (int j = count - 1; j >= 0; --j)
            if (sounds_[static_cast<std::size_t>(j)].t0 <= t) {
                k = j;
                break;
            }
        const NetSound& s = sounds_[static_cast<std::size_t>(k)];
        const auto nearSound = [&](const int d) -> const NetSound& { return sounds_[static_cast<std::size_t>(std::clamp(k + d, 0, count - 1))]; };
        const auto& silent = m_.phoneCodes.at("_");
        for (int d = -2; d <= 2; ++d) {
            const auto* code = (k + d >= 0 && k + d < count) ? sounds_[static_cast<std::size_t>(k + d)].code : &silent;
            x.insert(x.end(), code->begin(), code->end());
        }
        const double since = t - s.t0;
        const double until = s.t1 - t;
        const double part = clip(since / (s.t1 - s.t0), 0.0, 1.0);
        for (int j = 0; j < 5; ++j)
            x.push_back(std::max(0.0, 1.0 - std::fabs(part * 4.0 - j)));
        for (const double time : {since, until}) {
            x.push_back(std::exp(-std::max(time, 0.0) / 0.015));
            x.push_back(std::exp(-std::max(time, 0.0) / 0.05));
        }
        for (int d = -1; d <= 1; ++d) {
            const bool there = k + d >= 0 && k + d < count;
            const double length = there ? sounds_[static_cast<std::size_t>(k + d)].t1 - sounds_[static_cast<std::size_t>(k + d)].t0 : 0.1;
            x.push_back(std::log(clip(length, 0.02, 0.5) / 0.08));
        }
        const int a = std::max(0, i - 1);
        const int b = std::min(steps_ - 1, i + 1);
        x.push_back(pitch_[static_cast<std::size_t>(i)]);
        x.push_back((5.0 * (pitch_[static_cast<std::size_t>(b)] - pitch_[static_cast<std::size_t>(a)])) / (b - a));
        append(x, {nearSound(-1).stress, s.stress, nearSound(1).stress, s.first, s.last, s.small, s.beforePause});
        x.push_back(std::min(t, 0.5) * 4.0);
        x.push_back(clip((steps_ - 1) * kStep - t, 0.0, 0.5) * 4.0);
        // How near the release of a P, T or K is, before and after it, and how hard the mouth is shut.
        double before = 0.0, after = 0.0, depth = 0.0;
        for (const Stop& q : stops_) {
            if (t >= q.open) {
                after = std::exp(-(t - q.open) / 0.03);
            } else if (t >= q.from) {
                before = std::exp(-(q.open - t) / 0.03);
                depth = q.depth / 40.0;
            }
        }
        append(x, {before, after, depth});
        for (const double v : planAt(i))
            x.push_back(0.4 * v);
        return x;
    }

    // Three layers. The second one also sees 40 ms before and 40 ms after.
    const Vec& firstLayer(int i)
    {
        i = std::max(0, i);
        if (static_cast<int>(firsts_.size()) <= i)
            firsts_.resize(static_cast<std::size_t>(i) + 1);
        Vec& h = firsts_[static_cast<std::size_t>(i)];
        if (h.empty()) {
            h = layer(m_.first, input(std::min(i, steps_ - 1)));
            for (double& v : h)
                v = std::tanh(v);
        }
        return h;
    }
    const Vec& raw(int i)
    {
        i = std::max(0, i);
        if (static_cast<int>(raws_.size()) <= i)
            raws_.resize(static_cast<std::size_t>(i) + 1);
        if (!raws_[static_cast<std::size_t>(i)].empty())
            return raws_[static_cast<std::size_t>(i)];
        const Vec now = firstLayer(i);
        Vec three = firstLayer(i - 4);
        append(three, now);
        append(three, firstLayer(i + 4));
        Vec h = layer(m_.around, three);
        for (std::size_t j = 0; j < h.size(); ++j)
            h[j] = now[j] + std::tanh(h[j]);
        const Vec more = layer(m_.second, h);
        const Vec plan = planAt(std::min(i, steps_ - 1));
        Vec mixed(h.size());
        for (std::size_t j = 0; j < h.size(); ++j)
            mixed[j] = h[j] + std::tanh(more[j]);
        Vec y = layer(m_.last, mixed);
        for (std::size_t j = 0; j < y.size(); ++j)
            y[j] += j < plan.size() ? plan[j] * m_.planGain[j] : 0.0;
        raws_[static_cast<std::size_t>(i)] = std::move(y);
        return raws_[static_cast<std::size_t>(i)];
    }
};

// The network gives any number; each track has its limits.
double valueOf(const OutputSpec& o, const double raw)
{
    if (o.hasRange)
        return o.low + (o.high - o.low) / (1.0 + std::exp(-raw));
    if (!o.name.empty() && o.name[0] == 'n')
        return clip(raw, -9.0, 2.0);  // ln of the size of a noise band
    return 0.5 * std::tanh(raw);      // q4, q5: small bends of the tongue, cm
}

// ---- Filters: the fixed colours of this voice

double mel(const double hz) { return 2595.0 * std::log10(1.0 + hz / 700.0); }  // the scale of the ear

constexpr int kN = 2048;  // frequencies from 0 to fs

const std::vector<double>& cosines()
{
    static const std::vector<double> c = [] {
        std::vector<double> v(kN);
        for (int i = 0; i < kN; ++i)
            v[static_cast<std::size_t>(i)] = std::cos((2.0 * kPi * i) / kN);
        return v;
    }();
    return c;
}

template <class Gain>
Vec lnGains(const Gain& gain, const double fs)
{
    Vec g(kN / 2 + 1);
    for (int i = 0; i <= kN / 2; ++i)
        g[static_cast<std::size_t>(i)] = gain(std::min(1.0, mel((i * fs) / kN) / mel(8000.0)));
    return g;
}

// The numbers of a filter with these gains: the sum of all cosines, at time q.
double atTime(const Vec& gains, const int q)
{
    const std::vector<double>& c = cosines();
    double s = 0.0;
    for (int i = 0; i <= kN / 2; ++i)
        s += gains[static_cast<std::size_t>(i)] * ((i % (kN / 2)) != 0 ? 2.0 : 1.0) *
             c[static_cast<std::size_t>((static_cast<long long>(i) * q) % kN)];
    return s / kN;
}

// The same delay for all frequencies.
template <class Gain>
std::vector<double> evenFilter(const Gain& gain, const double fs, const int taps)
{
    Vec gains = lnGains(gain, fs);
    for (double& g : gains)
        g = std::exp(g);
    std::vector<double> h(static_cast<std::size_t>(taps));
    for (int i = 0; i < taps; ++i) {
        const int q = std::abs(i - taps / 2);
        h[static_cast<std::size_t>(i)] = atTime(gains, q) * (0.5 + 0.5 * std::cos(kPi * std::max(0.0, (4.0 * q) / taps - 1.0)));
    }
    return h;
}

// No delay (minimum phase, by the cepstrum).
template <class Gain>
std::vector<double> quickFilter(const Gain& gain, const double fs, const int taps)
{
    const Vec gains = lnGains(gain, fs);
    Vec c(static_cast<std::size_t>(taps));
    for (int q = 0; q < taps; ++q)
        c[static_cast<std::size_t>(q)] = atTime(gains, q) * (q ? 2.0 : 1.0);
    std::vector<double> h(static_cast<std::size_t>(taps), 0.0);
    h[0] = std::exp(c[0]);
    for (int n = 1; n < taps; ++n)
        for (int k = 1; k <= n; ++k)
            h[static_cast<std::size_t>(n)] += (k * c[static_cast<std::size_t>(k)] * h[static_cast<std::size_t>(n - k)]) / n;
    return h;
}

}  // namespace

// Colours are sums of cosines over the mel scale up to 8000 Hz, in ln -> lists of numbers for the audio thread.
void colours(const Model& m, const double fs, Score& score)
{
    const auto wave = [](const std::array<double, 24>& sizes, const int first) {
        return [&sizes, first](const double x) {
            double s = 0.0;
            for (std::size_t k = 0; k < sizes.size(); ++k)
                s += sizes[k] * std::cos(kPi * (static_cast<double>(k) + first) * x);
            return clip(s, -3.0, 3.0);
        };
    };
    const auto band = [](const int k) {
        return [k](const double x) { return std::log(std::max(1e-9, 1.0 - std::fabs(x * 5.0 - 0.5 - k))); };
    };
    score.filters.microphone = evenFilter(wave(m.microphone, 1), fs, 512);
    score.filters.breath = quickFilter(wave(m.breath, 0), fs, 256);
    score.filters.hiss = quickFilter(wave(m.hiss, 0), fs, 128);
    score.filters.room = quickFilter(wave(m.room, 0), fs, 512);
    for (int k = 0; k < 5; ++k)
        score.filters.bands[static_cast<std::size_t>(k)] = evenFilter(band(k), fs, 256);
    // 24 harmonics -> one period of a pulse in 257 points
    const auto curve = [](const std::array<double, 48>& h, std::array<double, kPulseShapePoints>& out) {
        for (std::size_t i = 0; i < kPulseShapePoints; ++i) {
            double s = 0.0;
            for (int k = 1; k <= 24; ++k) {
                const double a = (2.0 * kPi * k * static_cast<double>(i)) / 256.0;
                s += (h[static_cast<std::size_t>(k - 1)] * std::cos(a) + h[static_cast<std::size_t>(k + 23)] * std::sin(a)) / std::sqrt(static_cast<double>(k));
            }
            out[i] = s;
        }
    };
    curve(m.pulseBase, score.pulseShapes[0]);
    for (std::size_t k = 0; k < 4; ++k)
        curve(m.pulseShapes[k], score.pulseShapes[k + 1]);
}

}  // namespace detail

using namespace detail;

namespace {

// How much of each stored pulse curve: from the slackness, the level and the period of this pulse.
void pulseWeights(const Model& m, const double Rd, const double logA, const double period, float* out)
{
    const double l = clip(logA, -6.0, 1.0) + 2.5;
    const double p = 3.0 * clip(std::log(std::max(period, 0.002) / 0.008), -1.0, 1.0);
    const double terms[9] = {Rd, l, p, Rd * Rd, l * l, p * p, Rd * l, Rd * p, l * p};
    const double size = std::exp(clip(logA, -12.0, 3.0));
    out[0] = static_cast<float>(size);
    for (std::size_t j = 0; j < 4; ++j) {
        double s = 0.0;
        for (std::size_t i = 0; i < 9; ++i)
            s += terms[i] * m.pulseWeights[i][j];
        out[j + 1] = static_cast<float>(size * s);
    }
}

}  // namespace

PulseValues pulseAt(const Spoken& spoken, const double time, const double period) noexcept
{
    PulseValues v;
    const int steps = static_cast<int>(spoken.rawSlack.size());
    if (steps == 0)
        return v;
    // The step that gives this pulse its values: the first whose time is not before it.
    int step = std::max(0, static_cast<int>(std::ceil(time / kStep)) - 1);
    while (step < steps - 1 && time > step * kStep)
        ++step;
    step = std::min(step, steps - 1);
    const std::size_t now = static_cast<std::size_t>(step);
    const std::size_t before = step > 0 ? now - 1 : now;
    const double f = clip(time / kStep - (step - 1), 0.0, 1.0);
    const double Rd = spoken.rawSlack[before] + f * (spoken.rawSlack[now] - spoken.rawSlack[before]);
    const double logA = spoken.rawLevel[before] + f * (spoken.rawLevel[now] - spoken.rawLevel[before]);
    const Model& m = model();
    v.slack = static_cast<float>(valueOf(m.outputs[20], Rd));
    v.level = static_cast<float>(logA);
    pulseWeights(m, Rd, logA, period, v.weights);
    return v;
}

Spoken speak(const std::vector<std::string>& tokens, const bool phonetic, const double rate, const double pitch,
             const double fs)
{
    const Model& m = model();
    Spoken out;
    out.tokens.assign(tokens.size(), TokenSpan {});
    std::vector<Phrase> phrases = readTokens(tokens, phonetic);

    // Speaker.score(): the sentences one after the other, 0.45 s between two.
    struct Sentence {
        int at = 0;  // in steps
        Said said;
    };
    std::vector<Sentence> sentences;
    Vec closings;
    int at = 0;
    std::size_t taken = 0;
    while (taken < phrases.size()) {
        std::size_t last = taken;
        while (last < phrases.size() && phrases[last].end == ",")
            ++last;
        if (last == phrases.size())
            --last;
        std::vector<Word> words;
        for (std::size_t p = taken; p <= last; ++p)
            for (std::size_t i = 0; i < phrases[p].words.size(); ++i) {
                Word w = phrases[p].words[i];
                w.end = i == phrases[p].words.size() - 1 ? phrases[p].end : std::string();
                words.push_back(std::move(w));
            }
        taken = last + 1;
        Said said = say(m, words, 1.0 / rate, 12.0 * std::log2(pitch * m.mouthPitch));
        const double start = at * kStep;
        // Between two sentences the pulses go on; the voice is silent there.
        if (!closings.empty()) {
            const double next = start + said.closings[0] - 0.004;
            for (double t = closings.back() + 0.01; t < next; t += 0.01)
                closings.push_back(t);
        }
        for (const double t : said.closings)
            if (start + t > (closings.empty() ? -1.0 : closings.back()) + 0.002)
                closings.push_back(start + t);
        for (const TimedPhone& q : said.phones) {
            const int token = words[static_cast<std::size_t>(q.word)].token;
            out.segments.push_back({q.p, start + q.t0, start + q.t1, token});
            if (token >= 0 && token < static_cast<int>(out.tokens.size())) {
                TokenSpan& span = out.tokens[static_cast<std::size_t>(token)];
                if (!span.spoken) {
                    span.spoken = true;
                    span.t0 = start + q.t0;
                }
                span.t1 = start + q.t1;
            }
        }
        out.duration = start + said.duration;
        const int sentenceAt = at;
        at += static_cast<int>(roundJs((said.phones.back().t1 + 0.45 - said.phones.front().t0) / kStep));
        sentences.push_back({sentenceAt, std::move(said)});
    }

    Score& score = out.score;
    score.fs = fs;
    score.slices = static_cast<int>(roundJs((m.slices * fs) / 48000.0));
    score.returnPhase = m.returnPhase;
    score.humLevel = m.humLevel;
    score.roomLevel = m.roomLevel;
    score.burst[0] = m.burst[0];
    score.burst[1] = m.burst[1];
    colours(m, fs, score);
    if (sentences.empty())
        return out;

    const int steps = static_cast<int>(std::ceil(out.duration * 100.0)) + 2;
    score.steps = steps;
    for (auto& track : score.tracks)
        track.assign(static_cast<std::size_t>(steps), 0.0f);
    score.times = closings;
    out.rawSlack.assign(static_cast<std::size_t>(steps), 0.0);
    out.rawLevel.assign(static_cast<std::size_t>(steps), 0.0);

    // Tracks: the network of each sentence, step by step; after a sentence the mouth stays where it is.
    std::vector<MouthNetwork> mouths;
    for (const Sentence& s : sentences) {
        mouths.emplace_back(m, s.said);
        for (const Stop& q : mouths.back().stops())
            score.stops.push_back({q.from + s.at * kStep, q.open + s.at * kStep, q.voiced, q.depth});
    }
    std::size_t sentence = 0;
    std::size_t pulse = 0;
    Vec last;
    for (int step = 0; step < steps; ++step) {
        if (sentence + 1 < sentences.size() && step >= sentences[sentence + 1].at)
            ++sentence;
        MouthNetwork& mouth = mouths[sentence];
        const int k = step - sentences[sentence].at;
        const Vec now = k >= mouth.steps() ? last : mouth.smooth(k);
        const Vec& before = last.empty() ? now : last;
        int row = 0;
        for (std::size_t j = 0; j < m.outputs.size(); ++j) {
            if (j == 20 || j == 21)
                continue;  // slackness and level go to the pulses
            double v = valueOf(m.outputs[j], now[j]);
            if (m.outputs[j].name == "place")
                v = (v + 0.5) / m.places;
            score.tracks[static_cast<std::size_t>(row++)][static_cast<std::size_t>(step)] = static_cast<float>(v);
        }
        out.rawSlack[static_cast<std::size_t>(step)] = now[20];
        out.rawLevel[static_cast<std::size_t>(step)] = now[21];
        while (pulse < closings.size() && (closings[pulse] <= step * kStep || step == steps - 1)) {
            const double f = clip(closings[pulse] / kStep - (step - 1), 0.0, 1.0);
            const double Rd = before[20] + f * (now[20] - before[20]);
            const double logA = before[21] + f * (now[21] - before[21]);
            const double period = pulse + 1 < closings.size() ? closings[pulse + 1] - closings[pulse] : 0.008;
            score.slack.push_back(static_cast<float>(valueOf(m.outputs[20], Rd)));
            score.level.push_back(static_cast<float>(logA));
            float w[5];
            pulseWeights(m, Rd, logA, period, w);
            score.weights.insert(score.weights.end(), w, w + 5);
            ++pulse;
        }
        last = now;
    }
    return out;
}

}  // namespace downspout::sam::gecko
