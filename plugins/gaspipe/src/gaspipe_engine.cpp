#include "gaspipe_engine.hpp"

#include "gaspipe_denormals.hpp"

#include <algorithm>
#include <cmath>
#include <complex>

namespace downspout::gaspipe {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kMinLoopHz = 12.0;
constexpr float kDefaultBreath = 0.7f;   // the Breath position that leaves each pipe's Gain as set
constexpr float kSilence = 1.0e-5f;

using Cx = std::complex<double>;

// Only needed where NoDenormals cannot do the work.
inline float flush(const float v) noexcept
{
#if GASPIPE_FLUSHES_DENORMALS
    return v;
#else
    return std::fabs(v) < 1.0e-18f ? 0.0f : v;
#endif
}

inline double onePoleG(const double hz, const double rate) noexcept
{
    return std::tan(kPi * std::clamp(hz, 0.5, rate * 0.45) / rate);
}

// Phase lag in radians at angular frequency w (samples^-1) of the trapezoidal one-pole filters.
inline double lowpassLag(const double g, const double w) noexcept { return std::atan(std::tan(w * 0.5) / g); }
inline double highpassLag(const double g, const double w) noexcept { return std::atan(std::tan(w * 0.5) / g) - kPi * 0.5; }

// Phase lag of the first-order all-pass (c + z^-1) / (1 + c z^-1).
inline double allpassLag(const double c, const double w) noexcept
{
    return w + 2.0 * std::atan2(-c * std::sin(w), 1.0 + c * std::cos(w));
}

// Phase lag of the split delay's nested all-pass (z^-d - s) / (1 - s z^-d), where x = w d.
inline double splitLag(const double s, const double x) noexcept
{
    return x + 2.0 * std::atan2(s * std::sin(x), 1.0 - s * std::cos(x));
}

// Rounded tanh: within 0.02 of tanh and exactly +-1 from 3 up.
inline float softClip(const float x) noexcept
{
    if (x >= 3.0f) return 1.0f;
    if (x <= -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

inline float saturate(const float x, const float hard) noexcept
{
    const float s = softClip(x);
    return s + hard * (std::clamp(x, -1.0f, 1.0f) - s);
}

// The air jet's cubic, x - x^3/3 held at its turning points and scaled to +-1.
inline float jetCurve(const float x) noexcept
{
    if (x >= 1.0f) return 1.0f;
    if (x <= -1.0f) return -1.0f;
    return 1.5f * (x - x * x * x * (1.0f / 3.0f));
}

// Overblown jets and lips jump from partial to partial: 1, 2, then 3, with a short slide between.
inline double overblownPartial(const double overblow) noexcept
{
    const auto step = [&](const double from, const double to) {
        const double x = std::clamp((overblow - from) / (to - from), 0.0, 1.0);
        return x * x * (3.0 - 2.0 * x);
    };
    return 1.0 + step(0.33, 0.40) + step(0.72, 0.79);
}

inline double jetRatio(const LoopControls& c) noexcept
{
    // Half a period is the jet's strongest coupling to the fundamental, a quarter to the octave.
    if (c.mouth == Mouth::Steam) return 0.5;
    return 0.5 * std::exp2((0.5 - c.embouchure) * 0.6) / overblownPartial(c.overblow);
}

inline double lipRatio(const LoopControls& c) noexcept
{
    return 0.9 * std::exp2(c.embouchure * 0.28) * overblownPartial(c.overblow);
}

constexpr double kLipDamping = 0.35;   // 1/Q of the lip

inline Cx lipResponse(const double g, const double w) noexcept
{
    // Trapezoidal two-pole low-pass at s = j tan(w/2) / g.
    const Cx s(0.0, std::tan(w * 0.5) / g);
    return 1.0 / (1.0 + kLipDamping * s + s * s);
}

// The mouth adds a second path of phase `lag` to a loop whose linear gain is `linear`. At a steady level the
// total gain is `needed`; returns the total's phase lag, which the delay must make up for.
double mouthLag(const double linear, const double lag, const double needed) noexcept
{
    const double s = linear * std::sin(lag);
    const double under = needed * needed - s * s;
    if (under <= 0.0) return 0.0;
    const double g = std::max(0.0, -linear * std::cos(lag) + std::sqrt(under));
    return std::atan2(g * std::sin(lag), linear + g * std::cos(lag));
}

inline float readCubic(const std::vector<float>& b, const int mask, const int write, const double delay) noexcept
{
    const int whole = static_cast<int>(delay);
    const float f = static_cast<float>(delay - whole);
    const float* const p = b.data();
    const float xm1 = p[(write - whole + 1) & mask];
    const float x0 = p[(write - whole) & mask];
    const float x1 = p[(write - whole - 1) & mask];
    const float x2 = p[(write - whole - 2) & mask];
    const float fp1 = f + 1.0f, fm1 = f - 1.0f, fm2 = f - 2.0f;
    return -f * fm1 * fm2 * (1.0f / 6.0f) * xm1 + fp1 * fm1 * fm2 * 0.5f * x0 - fp1 * f * fm2 * 0.5f * x1 + fp1 * f * fm1 * (1.0f / 6.0f) * x2;
}

inline float readNearest(const std::vector<float>& b, const int mask, const int write, const double delay) noexcept
{
    const int whole = static_cast<int>(delay);
    const float f = static_cast<float>(delay - whole);
    const float a = b[static_cast<std::size_t>((write - whole) & mask)];
    return a + f * (b[static_cast<std::size_t>((write - whole - 1) & mask)] - a);
}

float lfoWave(const float shape, const float phase, const float random) noexcept
{
    const std::array<float, 5> w {{
        std::sin(static_cast<float>(kTwoPi) * phase),
        phase < 0.25f ? 4.0f * phase : phase < 0.75f ? 2.0f - 4.0f * phase : 4.0f * phase - 4.0f,
        phase < 0.5f ? 1.0f : -1.0f,
        1.0f - 2.0f * phase,
        random}};
    const float position = std::clamp(shape, 0.0f, 1.0f) * 4.0f;
    const auto i = static_cast<std::size_t>(std::min(static_cast<int>(position), 3));
    return w[i] + (position - static_cast<float>(i)) * (w[i + 1] - w[i]);
}

}  // namespace

LoopTuning tuneLoop(const double frequencyHz, const LoopControls& c, const double rate) noexcept
{
    LoopTuning t;
    const double f0 = std::clamp(frequencyHz, kMinLoopHz, rate / 14.0);
    const double w = kTwoPi * f0 / rate;
    t.period = rate / f0;

    // The high-pass leaves a mode below the note. With a dark low-pass it would win and the pipe would motorboat.
    const double hpHz = f0 * std::exp2(std::max(c.highpassOct, -4.0 + std::max(0.0, 2.0 - c.lowpassOct)));
    const double lpHz = f0 * std::exp2(c.lowpassOct);
    t.highpass = onePoleG(hpHz, rate);
    t.lowpass = onePoleG(lpHz, rate);

    // The filters weight the harmonics. The strongest one gets gain 1, so the loop never runs away on its own, and a high-pass
    // above the note hands the pipe over to its second or third harmonic: an overblown pipe.
    constexpr int kHarmonicsSeen = 12;
    std::array<double, kHarmonicsSeen + 1> gains {}, lags {};
    int seen = 0;
    for (int h = 1; h <= kHarmonicsSeen; ++h) {
        const double wh = w * h;
        if (wh >= kPi * 0.95) break;
        const double tn = std::tan(wh * 0.5);
        const double low = 1.0 / std::sqrt(1.0 + (tn / t.lowpass) * (tn / t.lowpass));
        const double r = tn / t.highpass;
        gains[static_cast<std::size_t>(h)] = low * r / std::sqrt(1.0 + r * r) * ((h & 1) != 0 ? 1.0 : std::max(0.0, 1.0 - 2.0 * c.bore));
        lags[static_cast<std::size_t>(h)] = (c.hpComp * (std::atan(tn / t.highpass) - kPi * 0.5) + c.lpComp * std::atan(tn / t.lowpass)) / h;
        seen = h;
    }
    double strongest = 1.0e-6;
    for (int h = 1; h <= std::min(seen, 6); ++h) strongest = std::max(strongest, gains[static_cast<std::size_t>(h)]);
    t.normalise = 1.0 / strongest;

    // A jet amplifies low harmonics best: it has a low-pass an octave above the note, and the delay leaves room for its lag.
    t.jetG = onePoleG(2.0 * f0, rate);
    const double jetLag = c.mouth == Mouth::Flue ? lowpassLag(t.jetG, w) / w : 0.0;
    t.jetDelay = std::max(2.0, jetRatio(c) * t.period - jetLag);
    t.lipG = onePoleG(f0 * lipRatio(c), rate);

    // Which harmonic speaks decides how far the filters and the mouth pull the pitch. Blend the corrections for the likely ones.
    double lag = 0.0, votes = 0.0;
    const double reedPower = 1.0 + 0.8 * std::clamp(c.highpassOct + 4.0, 0.0, 4.0);   // a brighter reed is closer to a sine
    for (int m = 1; m <= std::min(seen, 4); ++m) {
        const double g = gains[static_cast<std::size_t>(m)];
        double mouth = g / strongest;
        double mouthPhase = 0.0;
        if (c.mouth == Mouth::Flue) {
            const double roll = lowpassLag(t.jetG, w * m);
            mouthPhase = std::remainder(m * w * t.jetDelay + roll - kPi, kTwoPi);
            mouth *= 1.0 + 0.5 * c.pressure * (std::cos(mouthPhase) * std::cos(roll) - 1.0);
        } else if (c.mouth == Mouth::Lip) {
            const Cx lip = -lipResponse(t.lipG, w * m);
            mouthPhase = -std::arg(lip);
            mouth *= 1.0 + 0.5 * c.pressure * (std::abs(lip) * kLipDamping - 1.0);
        }
        double vote = std::max(0.0, mouth) * (1.0 - 0.02 * (m - 1));
        vote *= vote; vote *= vote; vote *= vote; vote *= vote; vote *= vote;   // to the 32nd
        if (vote < 1.0e-3) continue;
        // A saturated wave keeps time by its edges, so the filters count at every multiple of the speaking harmonic. How the
        // multiples weigh was measured for each mouth: see docs/design.md.
        double sum = 0.0, weights = 0.0;
        for (int k = 1; k * m <= std::min(seen, 6 * m); ++k) {
            const auto h = static_cast<std::size_t>(k * m);
            const double weight = c.mouth == Mouth::Lip ? (k == 1 ? 1.0 : 0.0) : c.mouth == Mouth::Reed ? gains[h] * std::pow(k, -reedPower) : c.mouth == Mouth::Flue ? gains[h] / (k * k) : gains[h] / std::sqrt(static_cast<double>(k));
            sum += weight * lags[h];
            weights += weight;
        }
        double pull = weights > 0.0 ? sum / weights : 0.0;
        const double needed = strongest / std::max(g, 1.0e-6);
        if (c.pressure > 0.0 && c.mouth == Mouth::Flue)
            pull += c.pressure * mouthLag(c.loopGain * 0.5, mouthPhase, needed) / m;
        else if (c.pressure > 0.0 && c.mouth == Mouth::Lip)
            pull += c.pressure * mouthLag(c.loopGain * 0.37, mouthPhase, needed * 1.1) / m;
        lag += vote * pull;
        votes += vote;
    }
    if (votes > 0.0) lag /= votes;
    if (c.harmonics > 0.001) {
        const double perStage = std::max(1.0, c.harmonics * c.harmonics * 0.25 * t.period / 4.0);
        t.stiffStages = 4;
        t.stiffness = (1.0 - perStage) / (1.0 + perStage);
        lag += 4.0 * allpassLag(t.stiffness, w);
    }

    // What is left of one cycle goes to the delay box.
    const double left = std::max(kTwoPi - lag, w * 5.0);
    const double angle = std::clamp(c.split, 0.0, 1.0) * 1.3;   // radians; short of 90 degrees, where the parts separate
    t.splitSin = std::sin(angle);
    t.splitCos = std::cos(angle);
    const double p = std::clamp(c.splitPoint, 0.05, 0.95);
    double x = left;
    if (angle > 1.0e-4) {
        // Newton held inside a shrinking bracket. The lag rises steadily with x, but beyond half a turn the nested all-pass
        // gives lag back, so the answer can lie well above `left`.
        double lo = 0.0, hi = left / p;
        const double q = 1.0 - p, s = t.splitSin;
        for (int i = 0; i < 24; ++i) {
            const double error = p * x + splitLag(s, q * x) - left;
            if (std::fabs(error) < 1.0e-7) break;
            if (error > 0.0) hi = x; else lo = x;
            const double slope = p + q * (1.0 - s * s) / (1.0 + s * s - 2.0 * s * std::cos(q * x));
            x -= error / slope;
            if (x <= lo || x >= hi) x = 0.5 * (lo + hi);
        }
    }
    const double total = x / w;
    t.delayA = std::clamp(p * total, 2.0, 16000.0);
    t.delayB = std::clamp(total - t.delayA, 2.0, 16000.0);
    t.halfDelay = std::max(2.0, left / w - 0.5 * t.period);
    return t;
}

double loopCycles(const LoopTuning& t, const double hz, const double rate) noexcept
{
    const double w = kTwoPi * hz / rate;
    double lag = highpassLag(t.highpass, w) + lowpassLag(t.lowpass, w) + w * t.delayA + splitLag(t.splitSin, w * t.delayB);
    if (t.stiffStages > 0) lag += t.stiffStages * allpassLag(t.stiffness, w);
    return lag / kTwoPi;
}

// ── Lifecycle ──────────────────────────────────────────────────────────────────────────────────────────────

void Engine::prepare(const double sampleRate)
{
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    oversample_ = sampleRate_ < 88000.0 ? 2 : 1;
    loopRate_ = sampleRate_ * oversample_;
    for (Voice& v : voices_)
        for (Pipe& p : v.pipes) {
            for (Line* const l : {&p.lineA, &p.lineB, &p.history}) {
                l->data.assign(kBufferSize, 0.0f);
                l->valid = 0;
            }
        }
    // Kaiser-windowed half-band low-pass for coming back down from the loop rate.
    const auto bessel = [](const double x) {
        double sum = 1.0, term = 1.0;
        for (int k = 1; k < 24; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; }
        return sum;
    };
    double total = 0.0;
    for (int i = 0; i < kTaps; ++i) {
        const double n = i - (kTaps - 1) * 0.5;
        const double sinc = n == 0.0 ? 0.5 : std::sin(kPi * n * 0.5) / (kPi * n);
        const double r = 2.0 * n / (kTaps - 1);
        const double h = sinc * bessel(8.0 * std::sqrt(std::max(0.0, 1.0 - r * r))) / bessel(8.0);
        taps_[static_cast<std::size_t>(i)] = static_cast<float>(h);
        total += h;
    }
    for (float& t : taps_) t = static_cast<float>(t / total);
    reverb_.prepare(sampleRate_);
    reset();
}

void Engine::reset() noexcept
{
    for (Voice& v : voices_) {
        clearVoice(v);
        v.active = v.held = v.sustained = v.droned = false;
    }
    for (std::size_t i = 0; i < lfos_.size(); ++i) lfos_[i] = Lfo {};
    bend_.fill(0.0f);
    keyCount_ = 0;
    sustain_ = droneOn_ = false;
    expression_ = 1.0f;
    modWheel_ = pressure_ = gust_ = choke_ = 0.0f;
    follower_ = extLast_ = 0.0f;
    ext_.fill(0.0f);
    extEnv_.fill(0.0f);
    for (auto& d : decimator_) d.fill(0.0f);
    decimatorPos_ = 0;
    blockL_.fill(0.0f);
    blockR_.fill(0.0f);
    blockPos_ = 0;
    reverb_.reset();
    pipeMeter_.fill(0.0f);
    pipeCents_.fill(0.0f);
    meter_.fill(0.0f);
    primed_ = false;
    morphLeft_ = 0.0;
    setTargets(target_);
}

void Engine::setTargets(const Values& v, const float morphSeconds) noexcept
{
    target_ = v;
    for (int i = 0; i < kValueCount; ++i)
        goal_[static_cast<std::size_t>(i)] = toNormalized(valueSpec(i), v[static_cast<std::size_t>(i)]);
    if (!primed_) {
        live_ = goal_;
        for (int i = 0; i < kValueCount; ++i) effective_[static_cast<std::size_t>(i)] = clampValue(valueSpec(i), v[static_cast<std::size_t>(i)]);
        spaceSmooth_ = effective(globalIndex(kSpace));
        volumeSmooth_ = effective(globalIndex(kVolume));
        primed_ = true;
        return;
    }
    if (morphSeconds > 0.0f) morphLeft_ = morphTotal_ = morphSeconds;
}

float Engine::random() noexcept
{
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return static_cast<float>(static_cast<std::int32_t>(rng_)) * (1.0f / 2147483648.0f);
}

// ── Notes ──────────────────────────────────────────────────────────────────────────────────────────────────

void Engine::Line::ensure(const int write, const int reach) noexcept
{
    const int wanted = std::min(reach, kBufferSize);
    for (int k = valid + 1; k <= wanted; ++k) data[static_cast<std::size_t>((write - k) & kMask)] = 0.0f;
    valid = std::max(valid, wanted);
}

void Engine::clearVoice(Voice& v) noexcept
{
    v.gainL = v.gainR = -1.0f;
    for (Pipe& p : v.pipes) {
        p.lineA.valid = p.lineB.valid = p.history.valid = 0;
        p.stage = Stage::Idle;
        p.envelope = p.steam1 = p.steam2 = p.hp = p.lp = p.lip1 = p.lip2 = p.last = p.peak = p.shaped = p.step = 0.0f;
        p.mouthChanged = false;
        p.apX.fill(0.0f);
        p.apY.fill(0.0f);
        p.tuned = false;
        p.asleep = true;
        p.strikeLeft = 0;
        p.quietFrames = 0;
        p.fade = 0.0f;
    }
}

Engine::Voice& Engine::chooseVoice(const int note, const int channel) noexcept
{
    for (Voice& v : voices_)
        if (v.active && v.note == note && v.channel == channel) return v;
    for (Voice& v : voices_)
        if (!v.active) return v;
    Voice* best = &voices_[0];
    double bestScore = 1.0e30;
    for (Voice& v : voices_) {
        float peak = 0.0f;
        for (const Pipe& p : v.pipes) peak = std::max(peak, p.peak);
        const double score = (gate(v) ? 1.0e6 + static_cast<double>(v.age) : static_cast<double>(peak));
        if (score < bestScore) { bestScore = score; best = &v; }
    }
    return *best;
}

void Engine::startVoice(Voice& v, const int note, const float velocity, const int channel, const bool retrigger) noexcept
{
    const bool wasActive = v.active;
    if (!wasActive) clearVoice(v);
    const double glide = global(kGlide);
    if (!wasActive || glide <= 0.0) {
        // A new voice glides from the last note played, when Glide is up.
        if (glide > 0.0 && lastNote_ >= 0) v.pitch = lastNote_; else v.pitch = note;
    }
    v.active = true;
    v.held = true;
    v.sustained = false;
    v.note = note;
    v.channel = channel;
    v.age = ++counter_;
    if (retrigger || !wasActive) {
        v.velocity = velocity;
        v.seconds = 0.0;
        for (Pipe& p : v.pipes) {
            p.stage = Stage::Attack;
            p.asleep = false;
            if (!wasActive) p.drift = random();
        }
    }
}

void Engine::noteOn(const int note, const int velocity, const int channel) noexcept
{
    if (velocity <= 0) { noteOff(note, channel); return; }
    const float amount = global(kVelocity);
    const float level = 1.0f - amount + amount * static_cast<float>(velocity) / 127.0f;
    bool anyHeld = false;
    for (const Voice& v : voices_) anyHeld |= v.active && v.held;
    for (int i = 0; i < kLfos; ++i) {
        Lfo& l = lfos_[static_cast<std::size_t>(i)];
        const bool retrig = effective(lfoIndex(i, kLfoRetrig)) >= 0.5f;
        if (retrig) l.phase = 0.0;
        if (retrig || !anyHeld) l.fadeSeconds = 0.0;
    }
    const int mode = static_cast<int>(global(kVoiceMode));
    if (mode == 0) {
        Voice& v = chooseVoice(note, channel);
        v.unison = 0.0f;
        v.level = 1.0f;
        v.droned = false;
        startVoice(v, note, level, channel, true);
    } else {
        const bool legato = global(kLegato) >= 0.5f && keyCount_ > 0;
        for (int i = 0; i < keyCount_; ++i)
            if (keyStack_[static_cast<std::size_t>(i)] == note) {
                for (int j = i; j + 1 < keyCount_; ++j) keyStack_[static_cast<std::size_t>(j)] = keyStack_[static_cast<std::size_t>(j + 1)];
                --keyCount_;
                break;
            }
        if (keyCount_ == static_cast<int>(keyStack_.size())) {
            for (int j = 0; j + 1 < keyCount_; ++j) keyStack_[static_cast<std::size_t>(j)] = keyStack_[static_cast<std::size_t>(j + 1)];
            --keyCount_;
        }
        keyStack_[static_cast<std::size_t>(keyCount_++)] = note;
        const int count = mode == 1 ? 1 : kVoices;
        for (int i = 0; i < kVoices; ++i) {
            Voice& v = voices_[static_cast<std::size_t>(i)];
            if (i >= count) { v.held = v.sustained = v.droned = false; continue; }
            v.unison = count == 1 ? 0.0f : static_cast<float>(2 * i - (kVoices - 1)) / static_cast<float>(kVoices - 1);
            v.level = count == 1 ? 1.0f : 0.42f;
            startVoice(v, note, level, channel, !legato);
        }
    }
    lastNote_ = note;
}

void Engine::noteOff(const int note, const int channel) noexcept
{
    const int mode = static_cast<int>(global(kVoiceMode));
    if (mode != 0) {
        for (int i = 0; i < keyCount_; ++i)
            if (keyStack_[static_cast<std::size_t>(i)] == note) {
                for (int j = i; j + 1 < keyCount_; ++j) keyStack_[static_cast<std::size_t>(j)] = keyStack_[static_cast<std::size_t>(j + 1)];
                --keyCount_;
                break;
            }
        if (keyCount_ > 0) {   // back to the key still down
            const int back = keyStack_[static_cast<std::size_t>(keyCount_ - 1)];
            for (Voice& v : voices_)
                if (v.active && v.held && v.note == note) {
                    if (global(kGlide) <= 0.0f) v.pitch = back;
                    v.note = back;
                    lastNote_ = back;
                }
            return;
        }
    }
    for (Voice& v : voices_)
        if (v.active && v.held && v.note == note && (mode != 0 || v.channel == channel)) {
            v.held = false;
            if (sustain_) v.sustained = true;
            if (droneOn_) v.droned = true;
        }
}

void Engine::pitchBend(const int channel, const float semitones) noexcept
{
    bend_[static_cast<std::size_t>(channel & 15)] = semitones;
}

void Engine::sustain(const bool down) noexcept
{
    sustain_ = down;
    if (!down)
        for (Voice& v : voices_) v.sustained = false;
}

// Hits every sounding pipe, or plays the last note as a struck one when nothing sounds.
void Engine::strike() noexcept
{
    bool any = false;
    for (const Voice& v : voices_) any |= v.active;
    if (!any) {
        Voice& v = voices_[0];
        v.unison = 0.0f;
        v.level = 1.0f;
        v.droned = false;
        startVoice(v, lastNote_, 1.0f, 0, true);
        for (Pipe& p : v.pipes) p.stage = Stage::Idle;   // no steam: only the blow
        v.held = false;
    }
    const float hard = global(kStrikeHardness);
    for (Voice& v : voices_) {
        if (!v.active) continue;
        for (Pipe& p : v.pipes) {
            p.strikeLength = std::max(8, static_cast<int>(loopRate_ * 0.001 * (5.0 - 4.2 * hard)));
            p.strikeLeft = p.strikeLength;
            p.asleep = false;
        }
        v.seconds = std::min(v.seconds, 0.05);
    }
}

void Engine::allNotesOff() noexcept
{
    keyCount_ = 0;
    for (Voice& v : voices_) v.held = v.sustained = v.droned = false;
}

void Engine::allSoundOff() noexcept
{
    allNotesOff();
    sustain_ = false;
    for (Voice& v : voices_) {
        clearVoice(v);
        v.active = false;
    }
    for (auto& d : decimator_) d.fill(0.0f);   // or its last samples would start the reverb again
    blockL_.fill(0.0f);
    blockR_.fill(0.0f);
    reverb_.reset();
}

int Engine::activeVoices() const noexcept
{
    int n = 0;
    for (const Voice& v : voices_) n += v.active ? 1 : 0;
    return n;
}

// ── Control rate ───────────────────────────────────────────────────────────────────────────────────────────

void Engine::updateLfos(const double seconds) noexcept
{
    for (int i = 0; i < kLfos; ++i) {
        Lfo& l = lfos_[static_cast<std::size_t>(i)];
        const float rate = live_[static_cast<std::size_t>(lfoIndex(i, kLfoRate))];
        const double before = l.phase;
        if (target_[static_cast<std::size_t>(lfoIndex(i, kLfoSync))] >= 0.5f) {
            const double length = kSyncQuarters[static_cast<std::size_t>(std::lround(rate * static_cast<float>(kSyncQuarters.size() - 1)))];
            if (transport_.playing) {
                const double cycles = transport_.quarters / length;
                l.phase = cycles - std::floor(cycles);
            } else {
                l.phase += seconds * std::max(transport_.bpm, 1.0) / 60.0 / length;
            }
        } else {
            l.phase += seconds * fromNormalized(kLfoSpecs[kLfoRate], rate);
        }
        l.phase -= std::floor(l.phase);
        if (l.phase < before) l.random = random();
        const float fade = effective(lfoIndex(i, kLfoFade));
        l.fadeSeconds += seconds;
        const float ramp = fade > 0.0f ? std::min(1.0f, static_cast<float>(l.fadeSeconds) / fade) : 1.0f;
        l.value = ramp * lfoWave(live_[static_cast<std::size_t>(lfoIndex(i, kLfoShape))], static_cast<float>(l.phase), l.random)
                  * live_[static_cast<std::size_t>(lfoIndex(i, kLfoDepth))];
    }
    if (transport_.playing) transport_.quarters += seconds * transport_.bpm / 60.0;
}

void Engine::controlTick(const int frames) noexcept
{
    const double seconds = frames / sampleRate_;
    // Every control glides in its normalised range, so a morph moves a frequency evenly by ear.
    if (morphLeft_ > 0.0) {
        const float step = static_cast<float>(std::min(1.0, seconds / morphLeft_));
        for (std::size_t i = 0; i < live_.size(); ++i) live_[i] += step * (goal_[i] - live_[i]);
        morphLeft_ = std::max(0.0, morphLeft_ - seconds);
        if (morphLeft_ < 1.0e-6) morphLeft_ = 0.0;
    } else {
        const float step = static_cast<float>(1.0 - std::exp(-seconds / 0.010));
        for (std::size_t i = 0; i < live_.size(); ++i) live_[i] += step * (goal_[i] - live_[i]);
    }
    updateLfos(seconds);

    std::array<float, kValueCount> moved = live_;
    for (int i = 0; i < kLfos; ++i) {
        const float amount = 0.5f * lfos_[static_cast<std::size_t>(i)].value;
        const int dest = static_cast<int>(target_[static_cast<std::size_t>(lfoIndex(i, kLfoDest))]);
        const int pipe = static_cast<int>(target_[static_cast<std::size_t>(lfoIndex(i, kLfoTarget))]);
        if (dest <= 0 || amount == 0.0f) continue;
        if (dest <= kDestLevel) {
            const int param = dest == kDestLevel ? static_cast<int>(kPipeLevel) : dest - 1;
            for (int p = 0; p < kPipes; ++p)
                if (pipe == 0 || pipe == p + 1) moved[static_cast<std::size_t>(pipeIndex(p, param))] += amount;
        } else {
            moved[static_cast<std::size_t>(globalIndex(kBreath + dest - kDestBreath))] += amount;
        }
    }
    const bool halfway = morphLeft_ <= 0.5 * morphTotal_;
    for (int i = 0; i < kValueCount; ++i) {
        const auto s = static_cast<std::size_t>(i);
        const ControlSpec& spec = valueSpec(i);
        if (spec.curve != Curve::Integer)
            effective_[s] = fromNormalized(spec, moved[s]);
        else if (i < kLfoStart && i % kPipeParamCount == kTune)   // slides between semitones
            effective_[s] = spec.minimum + std::clamp(moved[s], 0.0f, 1.0f) * (spec.maximum - spec.minimum);
        else if (halfway)
            effective_[s] = clampValue(spec, target_[s]);
    }

    const auto approach = [&](float& v, const float goal, const double time) {
        v += static_cast<float>(1.0 - std::exp(-seconds / time)) * (goal - v);
    };
    approach(gust_, target_[static_cast<std::size_t>(globalIndex(kGust))], 0.05);
    approach(choke_, target_[static_cast<std::size_t>(globalIndex(kChoke))], 0.01);
    breath_ = global(kBreath) / kDefaultBreath * expression_ * (1.0f + 0.5f * pressure_) * (1.0f + 0.7f * gust_) * (1.0f - choke_);
    overblow_ = std::clamp(global(kOverblow) + modWheel_ + 0.35f * gust_, 0.0f, 1.0f);
    coupleGain_ = 0.6f * global(kCouple) * global(kCouple);

    const bool drone = target_[static_cast<std::size_t>(globalIndex(kDrone))] >= 0.5f;
    if (drone && !droneOn_) {
        bool any = false;
        for (Voice& v : voices_)
            if (v.active && gate(v)) v.droned = any = true;
        droneOn_ = true;
        if (!any) {
            noteOn(lastNote_, 100, 0);
            noteOff(lastNote_, 0);
        }
    } else if (!drone && droneOn_) {
        droneOn_ = false;
        for (Voice& v : voices_) v.droned = false;
    }

    bool solo = false;
    for (int p = 0; p < kPipes; ++p) solo |= global(kSolo1 + p) >= 0.5f;
    for (int p = 0; p < kPipes; ++p) {
        PipeSettings& s = settings_[static_cast<std::size_t>(p)];
        const auto at = [&](const int param) { return effective(pipeIndex(p, param)); };
        s.on = at(kPipeOn) >= 0.5f;
        s.mouth = static_cast<Mouth>(static_cast<int>(at(kMouth)));
        s.airNoise = at(kAirNoise);
        s.cutoff = at(kCutoff);
        s.resonance = at(kResonance);
        s.attack = at(kAttack);
        s.decay = at(kDecay);
        s.sustain = at(kSustain);
        s.release = at(kRelease);
        s.envAmount = at(kEnvAmount);
        s.keytrack = at(kKeytrack);
        s.gain = at(kGain);
        s.push = at(kPush);
        s.embouchure = at(kEmbouchure);
        s.cents = 100.0f * at(kTune) + at(kFine) + global(kDetune) * (static_cast<float>(p) - 1.5f) / 1.5f;
        s.harmonics = at(kHarmonics);
        s.splitPoint = at(kSplitPoint);
        s.split = at(kSplit);
        s.bore = at(kBore);
        s.softHard = at(kSoftHard);
        s.symmetry = at(kSymmetry);
        s.loopDecay = at(kLoopDecay) * std::pow(0.02f, choke_);
        s.loopRelease = at(kLoopRelease) * std::pow(0.02f, choke_);
        s.highpass = at(kHighpass) + 3.5f * overblow_;
        s.lowpass = at(kLowpass);
        s.level = at(kPipeLevel) * at(kPipeLevel) * 2.0f * (solo && global(kSolo1 + p) < 0.5f ? 0.0f : 1.0f);
        // Symmetry: right bends the curve about an offset (even harmonics), left lets the wave modulate its own delay.
        s.bias = 0.9f * std::max(0.0f, s.symmetry);
        s.biasOut = saturate(s.bias, s.softHard);
        const float slope = (saturate(s.bias + 0.01f, s.softHard) - saturate(s.bias - 0.01f, s.softHard)) / 0.02f;
        s.biasScale = 1.0f / std::max(slope, 0.2f);
        s.phaseMod = 0.05f * std::max(0.0f, -s.symmetry);
        const float pan = 0.7f * global(kPipeSpread) * (static_cast<float>(p) - 1.5f) / 1.5f * ((p & 1) != 0 ? -1.0f : 1.0f);
        s.panL = std::sqrt(0.5f * (1.0f - pan));
        s.panR = std::sqrt(0.5f * (1.0f + pan));
    }

    // coupling_[to][from]. Each row's absolute sum is at most 1.
    for (auto& row : coupling_) row.fill(0.0f);
    const auto on = [&](const int p) { return settings_[static_cast<std::size_t>(p)].on; };
    const auto link = [&](const int to, const int from, const float g) {
        if (on(to) && on(from)) coupling_[static_cast<std::size_t>(to)][static_cast<std::size_t>(from)] = g;
    };
    std::array<int, kPipes> live {};
    int count = 0;
    for (int p = 0; p < kPipes; ++p)
        if (on(p)) live[static_cast<std::size_t>(count++)] = p;
    const auto pipeAt = [&](const int i) { return live[static_cast<std::size_t>((i + count) % std::max(count, 1))]; };
    if (count > 1) {
        switch (static_cast<int>(global(kTopology))) {
        case 0:   // Pairs: 1-2 and 3-4 of the pipes that are on
            for (int i = 0; i + 1 < count; i += 2) { link(pipeAt(i), pipeAt(i + 1), 1.0f); link(pipeAt(i + 1), pipeAt(i), 1.0f); }
            break;
        case 1:   // Ring: each hears both neighbours
            for (int i = 0; i < count; ++i) {
                link(pipeAt(i), pipeAt(i - 1), count == 2 ? 1.0f : 0.5f);
                link(pipeAt(i), pipeAt(i + 1), count == 2 ? 1.0f : 0.5f);
            }
            break;
        case 2:   // Chain: each drives the next, one way
            for (int i = 1; i < count; ++i) link(pipeAt(i), pipeAt(i - 1), 1.0f);
            break;
        default:  // Star: the first pipe and all the others
            for (int i = 1; i < count; ++i) {
                link(pipeAt(0), pipeAt(i), 1.0f / static_cast<float>(count - 1));
                link(pipeAt(i), pipeAt(0), 1.0f);
            }
            break;
        }
    }

    ReverbSettings r;
    r.sizeMetres = global(kReverbSize);
    r.decaySeconds = global(kReverbDecay);
    r.preDelayMs = global(kPreDelay);
    r.bass = global(kReverbBass);
    r.treble = global(kReverbTreble);
    r.spin = global(kSpin);
    r.spread = global(kReverbSpread);
    r.freeze = global(kFreeze) >= 0.5f;
    reverb_.configure(r);
}

void Engine::tuneVoice(Voice& v, const double seconds) noexcept
{
    const double glide = global(kGlide);
    if (glide > 0.0) v.pitch += (v.note - v.pitch) * (1.0 - std::exp(-seconds * 4.0 / glide));
    else v.pitch = v.note;
    v.seconds += seconds;
    const bool open = gate(v);
    const double base = v.pitch + bend_[static_cast<std::size_t>(v.channel & 15)];
    for (int i = 0; i < kPipes; ++i) {
        const PipeSettings& s = settings_[static_cast<std::size_t>(i)];
        Pipe& p = v.pipes[static_cast<std::size_t>(i)];
        if (!s.on && p.fade <= 0.0f) continue;
        // A slow random walk that wanders over a few seconds.
        if (random() > 0.995f) p.driftTarget = random();
        p.drift += static_cast<float>(1.0 - std::exp(-seconds / 0.6)) * (p.driftTarget - p.drift);
        const double cents = s.cents + global(kDrift) * p.drift + (v.unison != 0.0f ? v.unison * (6.0 + global(kDetune)) : 0.0);
        const double hz = 440.0 * std::exp2((base - 69.0 + cents * 0.01) / 12.0);
        LoopControls c;
        c.mouth = s.mouth;
        c.harmonics = s.harmonics;
        c.splitPoint = s.splitPoint;
        c.split = s.split;
        c.bore = s.bore;
        c.highpassOct = s.highpass;
        c.lowpassOct = s.lowpass;
        c.hpComp = global(kHpComp);
        c.lpComp = global(kLpComp);
        c.embouchure = s.embouchure;
        c.overblow = overblow_;
        c.loopGain = std::pow(10.0, -3.0 / (std::max(static_cast<double>(open || p.stage == Stage::Idle ? s.loopDecay : s.loopRelease), 0.001) * std::max(hz, kMinLoopHz)));
        c.pressure = std::clamp(static_cast<double>(p.envelope * s.gain * breath_) * 3.0, 0.0, 1.0);
        p.previous = p.tuning;
        p.tuning = tuneLoop(hz, c, loopRate_);
        // The all-pass stages start from the wave as it stands, not from whatever they last held.
        if (p.tuned && p.previous.stiffStages == 0 && p.tuning.stiffStages > 0) { p.apX.fill(p.shaped); p.apY.fill(p.shaped); }
        if (p.mouth != s.mouth) { p.mouth = s.mouth; p.lip1 = p.lip2 = 0.0f; p.mouthChanged = p.tuned; }
        if (!p.tuned) { p.previous = p.tuning; p.tuned = true; }

        const bool split = p.tuning.splitSin > 1.0e-4;
        if (split && !p.splitOn) {
            // The second delay takes over what the first already holds, so switching Split in is seamless.
            const int from = static_cast<int>(p.previous.delayA);
            const int length = std::min(static_cast<int>(2.0 * std::max(p.previous.delayB, p.tuning.delayB)) + 64, kBufferSize - from - 1);
            p.lineA.ensure(p.write, from + length);
            for (int k = 1; k <= length; ++k)
                p.lineB.data[static_cast<std::size_t>((p.write - k) & kMask)] = p.lineA.data[static_cast<std::size_t>((p.write - k - from) & kMask)];
            p.lineB.valid = length;
        }
        p.splitOn = split;
    }
}

void Engine::renderVoice(Voice& v, const int loopFrames) noexcept
{
    const bool open = gate(v);
    const float step = 1.0f / static_cast<float>(loopFrames);
    const float invRate = static_cast<float>(1.0 / loopRate_);
    const float keyScale = std::pow(2.0f, -global(kEnvKeytrack) * static_cast<float>(v.note - 60) / 12.0f);
    const float extMix = global(kExtMix);
    const float chop = global(kChop);
    // Chop lets only the first part of the input through after each note: 1 s down to 5 ms.
    const float window = chop > 0.001f ? 1.0f * std::pow(0.005f, chop) : 1.0e9f;
    const float extGate = std::clamp((window - static_cast<float>(v.seconds)) * 1000.0f, 0.0f, 1.0f);
    const float voicePan = v.unison != 0.0f ? v.unison : static_cast<float>(((v.note * 5) % 12) - 5.5f) / 5.5f;
    const float spread = 0.8f * global(kVoiceSpread) * voicePan;
    const float voiceL = std::sqrt(std::max(0.0f, 1.0f - spread)) * v.level;
    const float voiceR = std::sqrt(std::max(0.0f, 1.0f + spread)) * v.level;
    // A voice that takes a new note moves across the stereo field instead of jumping.
    if (v.gainL < 0.0f) { v.gainL = voiceL; v.gainR = voiceR; }
    const float glideGain = static_cast<float>(1.0 - std::exp(-loopFrames / (0.004 * loopRate_)));
    const float gainStepL = glideGain * (voiceL - v.gainL) * step, gainStepR = glideGain * (voiceR - v.gainR) * step;
    const float stepDecay = static_cast<float>(std::exp(-1.0 / (0.001 * loopRate_)));
    // A pipe switched during a note fades over 5 ms; a new note keeps its full bite.
    const float fadeMost = v.seconds < 0.005 ? 1.0f : 1.0f / static_cast<float>(0.005 * loopRate_);
    const double air = global(kDistance) / 343.0 * loopRate_;
    const float phaseShift = global(kPhase) / 360.0f;

    struct Run {
        Pipe* p; const PipeSettings* s; int index;
        double a, aStep, b, bStep, h, hStep, jet, jetStep;
        std::array<double, kPipes> couple;
        std::array<float, kPipes> coupleGain;
        float svfG, svfK, svfA1, svfA2, svfA3; bool onePole;
        float attackStep, decayCoef, releaseCoef;
        float ring, normalise, hp, lp, jetG, lipG, lipD, pm;
        float fadeStep;
    };
    std::array<Run, kPipes> runs;
    int count = 0;
    for (int i = 0; i < kPipes; ++i) {
        Pipe& p = v.pipes[static_cast<std::size_t>(i)];
        const PipeSettings& s = settings_[static_cast<std::size_t>(i)];
        if (!s.on && p.fade <= 0.0f) {
            if (!p.asleep) {
                // Switched on again, it speaks from the start.
                p.lineA.valid = p.lineB.valid = p.history.valid = 0;
                p.envelope = p.steam1 = p.steam2 = p.hp = p.lp = p.lip1 = p.lip2 = p.last = p.shaped = p.step = p.peak = 0.0f;
                p.apX.fill(0.0f);
                p.apY.fill(0.0f);
                p.stage = open ? Stage::Attack : Stage::Idle;
                p.asleep = true;
                p.tuned = false;
                p.mouthChanged = false;
            }
            continue;
        }
        if (s.on && open && p.asleep) p.asleep = false;
        if (p.asleep) continue;
        if (!open && p.stage != Stage::Idle) p.stage = Stage::Release;
        else if (open && (p.stage == Stage::Release)) p.stage = Stage::Decay;
        Run& r = runs[static_cast<std::size_t>(count++)];
        r.p = &p;
        r.s = &s;
        r.index = i;
        const LoopTuning& t = p.tuning;
        const LoopTuning& u = p.previous;
        const double inverse = 1.0 / loopFrames;
        const bool split = p.splitOn;
        r.a = split ? u.delayA : u.delayA + u.delayB;
        r.aStep = ((split ? t.delayA : t.delayA + t.delayB) - r.a) * inverse;
        r.b = u.delayB;
        r.bStep = (t.delayB - u.delayB) * inverse;
        r.h = u.halfDelay;
        r.hStep = (t.halfDelay - u.halfDelay) * inverse;
        r.jet = u.jetDelay;
        r.jetStep = (t.jetDelay - u.jetDelay) * inverse;
        for (int j = 0; j < kPipes; ++j) {
            const float g = coupleGain_ * coupling_[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)];
            r.coupleGain[static_cast<std::size_t>(j)] = g;
            r.couple[static_cast<std::size_t>(j)] = std::clamp(air + phaseShift * t.period, 2.0, static_cast<double>(kBufferSize - 8));
        }
        const float octaves = s.keytrack * static_cast<float>(v.note - 60) / 12.0f + 5.0f * s.envAmount * p.envelope;
        const float fc = std::clamp(s.cutoff * std::exp2(octaves), 20.0f, static_cast<float>(loopRate_ * 0.42));
        r.svfG = std::tan(static_cast<float>(kPi) * fc * invRate);
        r.onePole = s.resonance < 0.002f;
        r.svfK = 1.0f / (0.6f * std::pow(30.0f, s.resonance));
        r.svfA1 = 1.0f / (1.0f + r.svfG * (r.svfG + r.svfK));
        r.svfA2 = r.svfG * r.svfA1;
        r.svfA3 = r.svfG * r.svfA2;
        const auto perSample = [&](const float ms) { return invRate / std::max(ms * 0.001f * keyScale, 0.0002f); };
        r.attackStep = perSample(s.attack);
        r.decayCoef = 1.0f - std::exp(-4.0f * perSample(s.decay));
        r.releaseCoef = 1.0f - std::exp(-4.0f * perSample(s.release));
        const float t60 = std::max(open || p.stage == Stage::Idle ? s.loopDecay : s.loopRelease, 0.001f);
        r.ring = static_cast<float>(std::pow(10.0, -3.0 * t.period / (static_cast<double>(t60) * loopRate_)));
        r.normalise = static_cast<float>(t.normalise);
        r.hp = static_cast<float>(t.highpass / (1.0 + t.highpass));
        r.lp = static_cast<float>(t.lowpass / (1.0 + t.lowpass));
        r.jetG = static_cast<float>(t.jetG / (1.0 + t.jetG));
        r.lipG = static_cast<float>(t.lipG);
        r.lipD = 1.0f / (1.0f + r.lipG * (r.lipG + static_cast<float>(kLipDamping)));
        r.pm = s.phaseMod * static_cast<float>(t.period);
        r.fadeStep = std::clamp(((s.on ? 1.0f : 0.0f) - p.fade) * step, -fadeMost, fadeMost);

        // How far back this block can read. Self phase modulation swings the delay with the wave, which the saturator holds near +-1.
        const double swing = r.pm > 0.0f ? r.pm * (4.0 + 4.0 * r.normalise) : 0.0;
        const double pipeReach = std::max({u.delayA + (split ? 0.0 : u.delayB), t.delayA + (split ? 0.0 : t.delayB), u.halfDelay, t.halfDelay}) + swing;
        const auto margin = [](const double delay) { return static_cast<int>(std::min(delay, static_cast<double>(kBufferSize))) + 4; };
        p.lineA.ensure(p.write, margin(pipeReach));
        if (split) p.lineB.ensure(p.write, margin(std::max(u.delayB, t.delayB)));
        p.history.ensure(p.write, margin(std::max(u.jetDelay, t.jetDelay)));
    }
    if (count == 0) {
        if (!open) v.active = false;
        return;
    }

    for (int k = 0; k < count; ++k) {
        const Run& r = runs[static_cast<std::size_t>(k)];
        for (int j = 0; j < kPipes; ++j)
            if (r.coupleGain[static_cast<std::size_t>(j)] != 0.0f) {
                Pipe& other = v.pipes[static_cast<std::size_t>(j)];
                other.history.ensure(other.write, static_cast<int>(r.couple[static_cast<std::size_t>(j)]) + 4);
            }
    }

    std::array<float, kPipes> peaks {};
    for (int n = 0; n < loopFrames; ++n) {
        const float ext = ext_[static_cast<std::size_t>(n)] * extGate;
        const float extEnv = extEnv_[static_cast<std::size_t>(n)] * extGate;
        for (int k = 0; k < count; ++k) {
            Run& r = runs[static_cast<std::size_t>(k)];
            Pipe& p = *r.p;
            const PipeSettings& s = *r.s;

            // Envelope
            switch (p.stage) {
            case Stage::Attack:
                p.envelope += r.attackStep;
                if (p.envelope >= 1.0f) { p.envelope = 1.0f; p.stage = Stage::Decay; }
                break;
            case Stage::Decay: p.envelope += r.decayCoef * (s.sustain - p.envelope); break;
            case Stage::Release: p.envelope -= r.releaseCoef * p.envelope; break;
            case Stage::Idle: p.envelope -= r.releaseCoef * p.envelope; break;
            }

            // Steam: air pressure and noise, or the external input's envelope and signal, through the low-pass.
            const float white = random();
            const float dc = 1.0f + extMix * (extEnv - 1.0f);
            const float grit = white + extMix * (2.0f * ext - white);
            const float level = p.envelope * v.velocity * breath_ * s.gain;
            const float source = level * (dc * (1.0f - s.airNoise) + 1.4f * grit * s.airNoise);
            float steam;
            if (r.onePole) {
                const float d = (source - p.steam1) * (r.svfG / (1.0f + r.svfG));
                steam = d + p.steam1;
                p.steam1 = flush(steam + d);
                p.steam2 = steam;
            } else {
                const float v3 = source - p.steam2;
                const float v1 = r.svfA1 * p.steam1 + r.svfA2 * v3;
                const float v2 = p.steam2 + r.svfA2 * p.steam1 + r.svfA3 * v3;
                p.steam1 = flush(2.0f * v1 - p.steam1);
                p.steam2 = flush(2.0f * v2 - p.steam2);
                steam = v2;
            }

            // Delay box
            const double wobble = r.pm * p.last;
            float back = readCubic(p.lineA.data, kMask, p.write, std::max(r.a + wobble, 2.0));
            if (p.splitOn) {
                const float b = readCubic(p.lineB.data, kMask, p.write, r.b);
                const float sn = static_cast<float>(p.tuning.splitSin), cs = static_cast<float>(p.tuning.splitCos);
                p.lineB.data[static_cast<std::size_t>(p.write)] = flush(cs * back + sn * b * 0.9998f);
                back = cs * b - sn * back;
                r.b += r.bStep;
            }
            if (s.bore > 0.0f)
                back = (1.0f - s.bore) * back - s.bore * readCubic(p.lineA.data, kMask, p.write, std::max(r.h + wobble, 2.0));
            r.a += r.aStep;
            r.h += r.hStep;

            // Saturator, stiffness, filters
            float x = (saturate(back + s.bias, s.softHard) - s.biasOut) * s.biasScale;
            p.shaped = x;
            for (int a = 0; a < p.tuning.stiffStages; ++a) {
                const auto i = static_cast<std::size_t>(a);
                const float c = static_cast<float>(p.tuning.stiffness);
                const float y = c * x + p.apX[i] - c * p.apY[i];
                p.apX[i] = x;
                p.apY[i] = flush(y);
                x = y;
            }
            {
                const float d = (x - p.hp) * r.hp;
                const float low = d + p.hp;
                p.hp = flush(low + d);
                x -= low;
            }
            {
                const float d = (x - p.lp) * r.lp;
                const float low = d + p.lp;
                p.lp = flush(low + d);
                x = low;
            }
            const float ring = x * r.normalise;
            p.last = ring;
            p.history.data[static_cast<std::size_t>(p.write)] = ring;

            // Mouth: how the steam feeds the pipe, and how the pipe pushes back
            float in = 0.0f;
            switch (p.mouth) {
            case Mouth::Steam:
            default:
            {
                // Embouchure mixes in the wave of half a period ago: towards the octave above centre, towards odd harmonics below.
                const float lean = 1.2f * (s.embouchure - 0.5f);
                float pushed = ring;
                const float blow = 0.5f + (1.0f - s.push) * (1.0f - s.push);   // what does not push the wave strikes it
                if (lean != 0.0f) pushed = (ring + lean * readNearest(p.history.data, kMask, p.write, r.jet)) / (1.0f + std::fabs(lean));
                in = blow * steam + ring * r.ring + s.push * steam * pushed;
                r.jet += r.jetStep;
                break;
            }
            case Mouth::Flue: {
                // The jet swings against the pipe's own wave, one jet travel time late.
                const float late = readNearest(p.history.data, kMask, p.write, r.jet);
                const float d = (late - p.lip1) * r.jetG;
                const float seen = d + p.lip1;
                p.lip1 = flush(seen + d);
                const float pressure = std::clamp(steam, 0.0f, 3.0f);
                const float blown = std::min(1.0f, 3.0f * pressure);
                in = ring * r.ring * (1.0f - 0.3f * blown) + pressure * (0.35f + 0.9f * s.push) * jetCurve(0.3f - 1.1f * seen + 0.25f * (steam - level))
                     + 0.12f * (steam - level);
                r.jet += r.jetStep;
                break;
            }
            case Mouth::Reed: {
                // The reed closes as the pressure across it grows; shut, it reflects everything and the pipe falls silent. The breath is
                // scaled to the closing pressure, so the whole of Gain plays and only the very top chokes the reed.
                const float blow = std::clamp(steam, 0.0f, 4.0f);
                const float rest = 0.85f - 0.5f * s.embouchure;
                const float pressure = (1.0f - rest) * (1.0f - std::exp(-1.7f * blow));
                const float scale = (0.5f + 0.8f * s.push) / (1.0f - rest);
                const float across = ring / scale - pressure;
                const float reflect = std::clamp(rest - across, -1.0f, 1.0f);
                const float blown = std::min(1.0f, 6.0f * blow);
                in = ring * r.ring + blown * (scale * (pressure + across * reflect) - ring * r.ring) + 0.15f * (steam - level);
                break;
            }
            case Mouth::Lip: {
                // Lips driven by the pressure across them, opening with the square of their swing.
                const float raw = std::clamp(steam, -0.5f, 4.0f);
                const float pressure = 1.3f * raw / (1.0f + 0.3f * std::fabs(raw));
                const float blown = std::clamp(5.0f * pressure, 0.0f, 1.0f);
                const float force = 0.55f * pressure - (0.35f + 0.9f * s.push) * ring;
                const float v3 = force - p.lip2;
                const float g = r.lipG;
                const float v1 = r.lipD * (p.lip1 + g * v3);
                const float v2 = p.lip2 + g * v1;
                p.lip1 = flush(2.0f * v1 - p.lip1);
                p.lip2 = flush(2.0f * v2 - p.lip2);
                const float opening = std::clamp(v2, 0.0f, 1.3f);
                const float flow = opening * opening;
                in = ring * r.ring * (1.0f - 0.4f * blown) + 1.5f * flow * pressure * blown - 0.4f * flow * ring * blown;
                break;
            }
            }

            if (p.mouthChanged) {
                p.mouthChanged = false;
                p.step = std::clamp(p.lineA.data[static_cast<std::size_t>((p.write - 1) & kMask)] - in, -2.0f, 2.0f);
            }
            if (p.step != 0.0f) {
                in += p.step;
                p.step = std::fabs(p.step) > 1.0e-6f ? p.step * stepDecay : 0.0f;
            }
            if (p.strikeLeft > 0) {
                const float phase = 1.0f - static_cast<float>(p.strikeLeft) / static_cast<float>(p.strikeLength);
                const float shape = 4.0f * phase * (1.0f - phase);
                const float soft = 1.0f - s.airNoise * 0.7f;
                in += 1.6f * shape * (soft + (1.0f - soft) * white);
                --p.strikeLeft;
            }
            for (int j = 0; j < kPipes; ++j) {
                const float g = r.coupleGain[static_cast<std::size_t>(j)];
                if (g != 0.0f) {
                    const Pipe& other = v.pipes[static_cast<std::size_t>(j)];
                    if (!other.asleep) in += g * readNearest(other.history.data, kMask, other.write, r.couple[static_cast<std::size_t>(j)]);
                }
            }
            p.lineA.data[static_cast<std::size_t>(p.write)] = flush(std::clamp(in, -4.0f, 4.0f));

            p.fade += r.fadeStep;
            const float heard = ring * p.fade * s.level;
            peaks[static_cast<std::size_t>(r.index)] = std::max(peaks[static_cast<std::size_t>(r.index)], std::fabs(ring));
            busL_[static_cast<std::size_t>(n)] += heard * s.panL * v.gainL;
            busR_[static_cast<std::size_t>(n)] += heard * s.panR * v.gainR;
        }
        v.gainL += gainStepL;
        v.gainR += gainStepR;
        for (int k = 0; k < count; ++k) runs[static_cast<std::size_t>(k)].p->write = (runs[static_cast<std::size_t>(k)].p->write + 1) & kMask;
    }

    bool sounding = false;
    for (int k = 0; k < count; ++k) {
        Run& r = runs[static_cast<std::size_t>(k)];
        Pipe& p = *r.p;
        p.lineA.advance(loopFrames);
        if (p.splitOn) p.lineB.advance(loopFrames);
        p.history.advance(loopFrames);
        if (p.stage != Stage::Attack && std::fabs(p.envelope) < 1.0e-9f) p.envelope = 0.0f;   // an exponential never gets there
        if (std::fabs(p.fade - (r.s->on ? 1.0f : 0.0f)) < 1.0e-3f) p.fade = r.s->on ? 1.0f : 0.0f;
        p.peak = std::max(peaks[static_cast<std::size_t>(r.index)], p.peak * 0.9f);
        pipeMeter_[static_cast<std::size_t>(r.index)] = std::max(pipeMeter_[static_cast<std::size_t>(r.index)], p.peak * r.s->level * v.level);
        // A blow is only heard once it has been round the pipe, so silence has to last longer than that.
        p.quietFrames = p.peak < kSilence && p.strikeLeft == 0 ? p.quietFrames + loopFrames : 0;
        const bool quiet = p.quietFrames > static_cast<int>(p.tuning.delayA + p.tuning.delayB) + 64 && (p.stage == Stage::Idle || (p.stage == Stage::Release && p.envelope < 1.0e-4f));
        if (!open && quiet) {
            p.asleep = true;
            p.peak = kSilence;   // remembered as dirty, so the next note clears it
        }
        sounding |= !p.asleep;
    }
    if (!open && !sounding) {
        clearVoice(v);
        v.active = false;
    }
}

// Measured, not predicted: overblowing and coupling move a pipe away from the note, and the panel should say so.
// Correlates one pipe of the newest voice with itself a period earlier; one pipe per call.
void Engine::measurePitch() noexcept
{
    const int index = measurePipe_;
    measurePipe_ = (measurePipe_ + 1) % kPipes;
    Voice* newest = nullptr;
    for (Voice& v : voices_)
        if (v.active && (newest == nullptr || v.age > newest->age)) newest = &v;
    float& cents = pipeCents_[static_cast<std::size_t>(index)];
    if (newest == nullptr) { cents = 0.0f; return; }
    Pipe& p = newest->pipes[static_cast<std::size_t>(index)];
    if (p.asleep || !settings_[static_cast<std::size_t>(index)].on || p.peak < 0.01f || p.tuning.period > 4000.0) { cents = 0.0f; return; }
    const double period = p.tuning.period;
    const int low = std::max(2, static_cast<int>(period * 0.94)), high = static_cast<int>(period * 1.06) + 2;
    const int length = std::min(static_cast<int>(period * 3.0), 3000);
    const int stride = std::max(1, length / 300);
    p.history.ensure(p.write, length + high + 2);
    const auto score = [&](const int lag) {
        double cross = 0.0, a = 1.0e-12, b = 1.0e-12;
        for (int i = 1; i < length; i += stride) {
            const double x = p.history.data[static_cast<std::size_t>((p.write - i) & kMask)], y = p.history.data[static_cast<std::size_t>((p.write - i - lag) & kMask)];
            cross += x * y; a += x * x; b += y * y;
        }
        return cross / std::sqrt(a * b);
    };
    const int hop = std::max(1, (high - low) / 40);
    int best = low;
    double top = -2.0;
    for (int lag = low; lag <= high; lag += hop) { const double s = score(lag); if (s > top) { top = s; best = lag; } }
    for (int lag = std::max(low, best - hop); lag <= std::min(high, best + hop); ++lag) { const double s = score(lag); if (s > top) { top = s; best = lag; } }
    if (top < 0.6) { cents = 0.0f; return; }
    const double l = score(best - 1), r = score(best + 1), d = l - 2.0 * top + r;
    const double lag = best + (d < -1.0e-12 ? std::clamp(0.5 * (l - r) / d, -1.0, 1.0) : 0.0);
    cents += 0.4f * (static_cast<float>(1200.0 * std::log2(period / lag)) - cents);
}

void Engine::render(const float* inL, const float* inR, float* outL, float* outR, const std::uint32_t frames) noexcept
{
    const NoDenormals guard;
    for (std::uint32_t f = 0; f < frames; ++f) {
        if (blockPos_ == 0) {
            controlTick(kControlFrames);
            const auto follow = [&](const float ms) { return 1.0f - std::exp(-1.0f / (ms * 0.001f * static_cast<float>(sampleRate_))); };
            followerFast_ = follow(2.0f);
            followerSlow_ = follow(effective(globalIndex(kFollower)));
            const double seconds = kControlFrames / sampleRate_;
            const int loopFrames = kControlFrames * oversample_;
            busL_.fill(0.0f);
            busR_.fill(0.0f);
            for (float& m : pipeMeter_) m *= 0.97f;
            for (Voice& v : voices_) {
                if (!v.active) continue;
                tuneVoice(v, seconds);
                renderVoice(v, loopFrames);
            }
            if (--measureCountdown_ <= 0) {
                measureCountdown_ = std::max(1, static_cast<int>(0.02 / seconds));
                measurePitch();
            }
            for (int i = 0; i < kControlFrames; ++i) {
                float l = busL_[static_cast<std::size_t>(i)], r = busR_[static_cast<std::size_t>(i)];
                if (oversample_ == 2) {
                    float sumL = 0.0f, sumR = 0.0f;
                    for (int o = 0; o < 2; ++o) {
                        const auto at = static_cast<std::size_t>(decimatorPos_);
                        const auto n = static_cast<std::size_t>(2 * i + o);
                        decimator_[0][at] = decimator_[0][at + kTaps] = busL_[n];
                        decimator_[1][at] = decimator_[1][at + kTaps] = busR_[n];
                        if (++decimatorPos_ >= kTaps) decimatorPos_ = 0;
                    }
                    for (std::size_t t = 0; t < static_cast<std::size_t>(kTaps); ++t) {
                        sumL += taps_[t] * decimator_[0][static_cast<std::size_t>(decimatorPos_) + t];
                        sumR += taps_[t] * decimator_[1][static_cast<std::size_t>(decimatorPos_) + t];
                    }
                    l = sumL;
                    r = sumR;
                }
                float wetL = 0.0f, wetR = 0.0f;
                reverb_.process(l, r, wetL, wetR);
                spaceSmooth_ += 0.002f * (global(kSpace) - spaceSmooth_);
                volumeSmooth_ += 0.002f * (global(kVolume) - volumeSmooth_);
                if (spaceSmooth_ != wetFor_) {
                    wetFor_ = spaceSmooth_;
                    wet_ = std::sin(spaceSmooth_ * static_cast<float>(kPi) * 0.5f);
                    dry_ = std::cos(spaceSmooth_ * static_cast<float>(kPi) * 0.5f);
                }
                const float gain = volumeSmooth_ * volumeSmooth_ * 0.42f;
                std::array<float, 2> y {(dry_ * l + 1.6f * wet_ * wetL) * gain, (dry_ * r + 1.6f * wet_ * wetR) * gain};
                for (std::size_t c = 0; c < 2; ++c) {
                    const float a = std::fabs(y[c]);
                    // Clean below 0.7, then rounded off towards 1.
                    if (a > 0.7f) y[c] = std::copysign(0.7f + 0.3f * softClip((a - 0.7f) / 0.3f), y[c]);
                    meter_[c] = std::max(std::fabs(y[c]), meter_[c] * 0.9997f);
                }
                blockL_[static_cast<std::size_t>(i)] = y[0];
                blockR_[static_cast<std::size_t>(i)] = y[1];
            }
        }
        // The external input is one control block late, so the result does not depend on the host's block size.
        {
            const float x = 0.5f * ((inL != nullptr ? inL[f] : 0.0f) + (inR != nullptr ? inR[f] : inL != nullptr ? inL[f] : 0.0f));
            const float a = std::fabs(x);
            follower_ = flush(follower_ + (a > follower_ ? followerFast_ : followerSlow_) * (a - follower_));
            const float env = std::min(2.0f * follower_, 1.5f);
            const auto n = static_cast<std::size_t>(blockPos_ * oversample_);
            // ext_ is read by the next block, after this one's audio has been taken.
            if (oversample_ == 2) {
                ext_[n] = 0.5f * (extLast_ + x);
                ext_[n + 1] = x;
                extEnv_[n] = extEnv_[n + 1] = env;
            } else {
                ext_[n] = x;
                extEnv_[n] = env;
            }
            extLast_ = x;
        }
        outL[f] = blockL_[static_cast<std::size_t>(blockPos_)];
        outR[f] = blockR_[static_cast<std::size_t>(blockPos_)];
        if (++blockPos_ >= kControlFrames) blockPos_ = 0;
    }
}

}  // namespace downspout::gaspipe
