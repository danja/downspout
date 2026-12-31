#include "qune_harmony.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::qune {

namespace {

constexpr double kTwoPi = 6.28318530717958647692;
constexpr float kMaxShift = 24.0f;          // what the shifters can do
constexpr float kOctaveHysteresis = 8.0f;   // semitones from the voice before Near voice moves
constexpr float kJump = 2.5f;               // matches the tracker's "believe it twice" threshold
constexpr double kMaxHumaniseDelay = 0.025; // seconds
constexpr float kStealSeconds = 0.005f;
// How far the pitch is read ahead of the audio being emitted (in periods), and
// how far behind the input (as a part of the frame). Chosen by measuring how
// long a harmony strays when the singer changes note: 3 ms and 6 ms.
constexpr double kGrainLook = 1.5;
constexpr double kSpectralLook = 0.35;

// Where each voice sits. Neighbouring slots go to opposite sides, so any number
// of keys is roughly balanced; the first two stay fairly central.
constexpr std::array<float, kHarmonyVoices> kPan = {{-0.4f, 0.4f, -0.9f, 0.9f, 0.15f, -0.65f, 0.65f, -0.15f}};
// Humanise: how late and how far off each singer is, and how fast they wander.
constexpr std::array<float, kHarmonyVoices> kLate = {{0.35f, 0.75f, 0.55f, 1.0f, 0.2f, 0.9f, 0.45f, 0.65f}};
constexpr std::array<float, kHarmonyVoices> kOffset = {{5.0f, -6.0f, -3.0f, 4.0f, 7.0f, -7.0f, 3.0f, -4.0f}};
constexpr std::array<double, kHarmonyVoices> kWander = {{0.23, 0.31, 0.17, 0.27, 0.37, 0.21, 0.34, 0.19}};
constexpr float kWanderCents = 10.0f;

// Small movements around the sung note pass; the leap between two notes does
// not, or every harmony would lurch when the singer changes note.
[[nodiscard]] float expressionOf(const float deviation) noexcept
{
    const float x = deviation / 0.9f;
    return deviation * std::exp(-x * x * x * x);
}

[[nodiscard]] float smoothStep(const float x) noexcept
{
    return x * x * (3.0f - 2.0f * x);
}

[[nodiscard]] int octaveFor(const int note, const float sung, const int current, const Register reg) noexcept
{
    const auto distance = [&](const int octave) { return static_cast<float>(note + 12 * octave) - sung; };
    if (reg == Register::nearVoice)
    {
        if (std::fabs(distance(current)) <= kOctaveHysteresis)
            return current;
        return -static_cast<int>(std::lround(distance(0) / 12.0f));
    }

    // As played, unless the key is out of the shifter's reach: then the nearest
    // octave that is within it. One semitone of slack stops it flapping.
    const float limit = kMaxShift - (current != 0 ? 1.0f : 0.0f);
    int octave = 0;
    while (distance(octave) > limit)
        --octave;
    while (distance(octave) < -limit)
        ++octave;
    return octave;
}

}  // namespace

void Harmony::prepare(const double sampleRate)
{
    sampleRate_ = sampleRate;
    for (Voice& v : voices_)
    {
        v.fast.prepare(sampleRate);
        v.psola.prepare(sampleRate);
        v.spectral.prepare(sampleRate);
        v.fast.setHarmonyVoice(true);
        v.psola.setHarmonyVoice(true);
        v.spectral.setHarmonyVoice(true);
        v.delay.assign(static_cast<std::size_t>(kMaxHumaniseDelay * sampleRate) + kSubBlock + 2u, 0.0f);
    }
    const double longest = std::max(2.4 * sampleRate / static_cast<double>(kAbsoluteMinHz),
                                    static_cast<double>(voices_[0].spectral.latencySamples()));
    history_.prepare(static_cast<std::uint32_t>(2.0 * longest) + 8192u);
    reset();
}

void Harmony::reset()
{
    history_.clear();
    eventHead_ = eventCount_ = 0;
    pitch_.fill({});
    pitchHead_ = 0;
    centre_ = 0.0f;
    sounding_ = 0.0f;
    age_ = 0;
    for (std::size_t i = 0; i < voices_.size(); ++i)
    {
        Voice& v = voices_[i];
        v.note = v.nextNote = -1;
        v.armed = v.held = v.stolen = false;
        v.envelope = v.gainLeft = v.gainRight = 0.0f;
        v.drift = static_cast<double>(i) / static_cast<double>(voices_.size());
        v.octave = 0;
    }
}

void Harmony::restartShifters(const int quality)
{
    quality_ = quality;
    for (std::size_t i = 0; i < voices_.size(); ++i)
    {
        Voice& v = voices_[i];
        if (v.note < 0)
            continue;
        v.fast.reset();
        v.psola.reset();
        v.spectral.prime(history_, static_cast<float>(i) / static_cast<float>(voices_.size()));
    }
}

void Harmony::setLowestPitch(const float minHz)
{
    for (Voice& v : voices_)
        v.psola.setLowestPitch(minHz);
}

void Harmony::pushAudio(const float* mono, const int frames)
{
    history_.push(mono, mono, frames);
}

void Harmony::pushPitch(const bool voiced, const float detected, const float period)
{
    PitchPoint point;
    // The tracker's final estimate compares the last 2.5 periods, so it speaks
    // for the middle of them.
    point.time = history_.count() - static_cast<std::int64_t>(voiced ? 1.25f * period : 0.0f);
    point.voiced = voiced;
    point.note = detected;
    point.period = period;

    PitchPoint& last = pitch_[(pitchHead_ + pitch_.size() - 1) % pitch_.size()];
    if (voiced)
    {
        const bool leap = !last.voiced || std::fabs(detected - last.note) > kJump;
        if (leap)
            centre_ = detected;
        else
            centre_ += 0.02f * (detected - centre_);  // 4 ms hops: about 0.2 s
        const float deviation = detected - centre_;
        if (std::fabs(deviation) > 1.2f)
            centre_ = detected;  // a new note, reached by a slide
        point.expression = expressionOf(deviation);

        // The tracker waits for a leap to repeat before reporting it, so the
        // hop before this one was already the new note.
        if (last.voiced && leap)
        {
            last.note = detected;
            last.period = period;
            last.expression = 0.0f;
        }
    }
    pitch_[pitchHead_] = point;
    pitchHead_ = (pitchHead_ + 1) % pitch_.size();
}

Harmony::PitchPoint Harmony::pitchAt(const double time) const noexcept
{
    // Newest first; stop at the first point at or before `time`.
    const std::size_t size = pitch_.size();
    PitchPoint after = pitch_[(pitchHead_ + size - 1) % size];
    for (std::size_t back = 1; back <= size; ++back)
    {
        const PitchPoint& point = pitch_[(pitchHead_ + size - back) % size];
        if (static_cast<double>(point.time) <= time)
        {
            if (back == 1 || after.time <= point.time)
                return point;
            const auto t = static_cast<float>((time - static_cast<double>(point.time))
                                              / static_cast<double>(after.time - point.time));
            if (!point.voiced || !after.voiced || std::fabs(after.note - point.note) > 1.0f)
                return t < 0.5f ? point : after;
            PitchPoint between = point;
            between.note += t * (after.note - point.note);
            between.expression += t * (after.expression - point.expression);
            between.period += t * (after.period - point.period);
            return between;
        }
        after = point;
    }
    return after;
}

Harmony::Voice* Harmony::find(const int note) noexcept
{
    for (Voice& v : voices_)
        if (v.note == note)
            return &v;
    return nullptr;
}

Harmony::Voice* Harmony::findFree() noexcept
{
    for (Voice& v : voices_)
        if (v.note < 0)
            return &v;
    return nullptr;
}

void Harmony::start(Voice& v, const int note, const int velocity, const int quality)
{
    const auto index = static_cast<std::size_t>(&v - voices_.data());
    v.note = note;
    v.nextNote = -1;
    v.armed = v.held = v.stolen = false;
    v.velocity = static_cast<float>(velocity) / 127.0f;
    v.envelope = v.gainLeft = v.gainRight = 0.0f;
    v.octave = 0;
    v.age = ++age_;
    std::fill(v.delay.begin(), v.delay.end(), 0.0f);
    v.delayWrite = 0;
    v.delaySamples = -1;
    switch (quality)
    {
    case 0: v.fast.reset(); break;
    case 1: v.psola.reset(); break;
    default: v.spectral.prime(history_, static_cast<float>(index) / static_cast<float>(voices_.size())); break;
    }
}

void Harmony::pushEvent(const Event& event)
{
    if (eventCount_ == events_.size())
    {
        // Never lose a note-off: act on the oldest early instead.
        const Event oldest = events_[eventHead_];
        eventHead_ = (eventHead_ + 1) % events_.size();
        --eventCount_;
        apply(oldest);
    }
    events_[(eventHead_ + eventCount_++) % events_.size()] = event;
}

void Harmony::noteOn(const int note, const int velocity, const int delay, const int quality)
{
    quality_ = quality;
    // Start the shifter now, silently, so it is already running when the key is
    // due. If every voice is busy, open() steals one at that point instead.
    if (find(note) == nullptr)
    {
        if (Voice* v = findFree())
        {
            start(*v, note, velocity, quality);
            v->armed = true;
        }
    }
    pushEvent({history_.count() + delay, note, std::clamp(velocity, 1, 127)});
}

void Harmony::noteOff(const int note, const int delay)
{
    pushEvent({history_.count() + delay, note, 0});
}

void Harmony::allNotesOff(const int delay)
{
    pushEvent({history_.count() + delay, -1, 0});
}

void Harmony::release()
{
    eventCount_ = 0;
    for (Voice& v : voices_)
    {
        v.armed = v.held = false;
        v.nextNote = -1;
    }
}

void Harmony::open(const int note, const int velocity)
{
    Voice* v = find(note);
    if (v == nullptr)
    {
        v = findFree();
        if (v != nullptr)
            start(*v, note, velocity, quality_);
    }
    if (v != nullptr)
    {
        v->armed = false;
        v->held = true;
        v->stolen = false;
        v->nextNote = -1;
        v->velocity = static_cast<float>(velocity) / 127.0f;
        v->age = ++age_;
        return;
    }

    // Every voice is busy: take the quietest one on its way out, or the oldest.
    Voice* victim = nullptr;
    for (Voice& candidate : voices_)
    {
        if (victim == nullptr)
        {
            victim = &candidate;
            continue;
        }
        const auto rank = [](const Voice& x) { return x.nextNote >= 0 ? 2 : (x.held || x.armed ? 1 : 0); };
        const int a = rank(candidate);
        const int b = rank(*victim);
        if (a < b || (a == b && (a == 0 ? candidate.envelope < victim->envelope : candidate.age < victim->age)))
            victim = &candidate;
    }
    victim->armed = victim->held = false;
    victim->stolen = true;
    victim->nextNote = note;
    victim->nextVelocity = velocity;
    victim->age = ++age_;
}

void Harmony::apply(const Event& event)
{
    if (event.velocity > 0)
    {
        open(event.note, event.velocity);
        return;
    }
    for (Voice& v : voices_)
    {
        if (event.note < 0 || v.nextNote == event.note)
            v.nextNote = -1;
        if (event.note < 0 || v.note == event.note)
            v.held = false;
    }
}

void Harmony::process(const Parameters& p, const float bendSemitones, const int quality, const int latency,
                      float* left, float* right, const int frames)
{
    quality_ = quality;
    const std::int64_t now = history_.count();
    while (eventCount_ > 0 && events_[eventHead_].due <= now - frames)
    {
        const Event event = events_[eventHead_];
        eventHead_ = (eventHead_ + 1) % events_.size();
        --eventCount_;
        apply(event);
    }

    // The pitch of the audio each tier is working on right now. A PSOLA grain is
    // laid down about a period before it is heard; a spectral frame is centred
    // half its length back, and one that straddles a leap suits the newer note; Fast reads what has only just arrived.
    const PitchPoint emitted = pitchAt(static_cast<double>(now - latency));
    PitchPoint point = emitted;
    if (quality == 0)
        point = pitchAt(static_cast<double>(now));
    else if (quality == 1)
        point = pitchAt(static_cast<double>(now - latency) + kGrainLook * static_cast<double>(emitted.period));
    else
        point = pitchAt(static_cast<double>(now) - kSpectralLook * latency);

    // One gate for all: consonants and breath stay with the lead, which is what
    // a section does, and what keeps eight copies of an "s" from piling up.
    const float seconds = static_cast<float>(frames / sampleRate_);
    const bool voicedNow = quality == 0 ? point.voiced : emitted.voiced;
    const float soundingStart = sounding_;
    sounding_ += ((voicedNow ? 1.0f : 0.0f) - sounding_) * (1.0f - std::exp(-seconds / 0.004f));
    if (sounding_ < 1.0e-4f)
        sounding_ = 0.0f;

    const auto reg = static_cast<Register>(clampInt(p.harmonyRegister, 0, 1));
    const float master = std::pow(10.0f, p.harmonyLevel / 20.0f);
    const float fadeStep = seconds / std::max(0.001f, p.harmonyFade * 0.001f);
    const float approach = 1.0f - std::exp(-seconds / 0.008f);
    const float inverseFrames = 1.0f / static_cast<float>(frames);

    for (std::size_t index = 0; index < voices_.size(); ++index)
    {
        Voice& v = voices_[index];
        if (v.note < 0)
            continue;

        if (v.held)
            v.envelope = std::min(1.0f, v.envelope + fadeStep);
        else if (!v.armed)
            v.envelope = std::max(0.0f, v.envelope - (v.stolen ? std::max(fadeStep, seconds / kStealSeconds) : fadeStep));

        if (point.voiced)
            v.octave = octaveFor(v.note, point.note, v.octave, reg);

        v.drift += kWander[index] * static_cast<double>(seconds);
        v.drift -= std::floor(v.drift);
        const float cents = p.harmonyHumanise
                            * (kOffset[index] + kWanderCents * static_cast<float>(std::sin(kTwoPi * v.drift)));

        const float wanted = static_cast<float>(v.note + 12 * v.octave) + bendSemitones + 0.01f * cents
                             + p.harmonyVibrato * point.expression;
        ShiftControl control;
        control.ratio = std::clamp(std::exp2((wanted - point.note) / 12.0f), 0.25f, 4.0f);
        // 0 keeps the singer's own formants, 1 lets them follow the pitch.
        control.formantRatio = std::pow(control.ratio, p.harmonyFormant);
        control.period = point.voiced ? point.period : 0.0f;
        control.voiced = point.voiced;
        if (!point.voiced)
            control.ratio = control.formantRatio = 1.0f;

        switch (quality)
        {
        case 0: v.fast.process(history_, control, scratch_.data(), unused_.data(), frames); break;
        case 1: v.psola.process(history_, control, scratch_.data(), unused_.data(), frames); break;
        default: v.spectral.process(history_, control, scratch_.data(), unused_.data(), frames); break;
        }

        if (v.delaySamples < 0)
            v.delaySamples = static_cast<int>(p.harmonyHumanise * kLate[index] * kMaxHumaniseDelay * sampleRate_);

        const float touch = 1.0f - p.harmonyVelocity * (1.0f - v.velocity);
        const float angle = static_cast<float>(0.125 * kTwoPi) * (1.0f + p.harmonySpread * kPan[index]);
        const float level = master * touch * smoothStep(v.envelope) * std::sqrt(2.0f);
        // Fades set their own pace; anything else that moves is smoothed here.
        const float follow = (v.held && v.envelope >= 1.0f) ? approach : 1.0f;
        const float startLeft = v.gainLeft;
        const float startRight = v.gainRight;
        v.gainLeft += (level * std::cos(angle) - v.gainLeft) * follow;
        v.gainRight += (level * std::sin(angle) - v.gainRight) * follow;

        const int size = static_cast<int>(v.delay.size());
        for (int i = 0; i < frames; ++i)
        {
            const float t = static_cast<float>(i + 1) * inverseFrames;
            v.delay[static_cast<std::size_t>(v.delayWrite)] =
                scratch_[static_cast<std::size_t>(i)] * (soundingStart + (sounding_ - soundingStart) * t);
            int read = v.delayWrite - v.delaySamples;
            if (read < 0)
                read += size;
            if (++v.delayWrite == size)
                v.delayWrite = 0;
            const float x = v.delay[static_cast<std::size_t>(read)];
            left[i] += x * (startLeft + (v.gainLeft - startLeft) * t);
            right[i] += x * (startRight + (v.gainRight - startRight) * t);
        }

        if (!v.held && !v.armed && v.envelope <= 0.0f)
        {
            if (v.nextNote >= 0)
            {
                const int note = v.nextNote;
                const int velocity = v.nextVelocity;
                start(v, note, velocity, quality);
                v.held = true;
            }
            else
                v.note = -1;
        }
    }
}

float Harmony::voiceNote(const std::size_t index) const noexcept
{
    const Voice& v = voices_[index];
    return (v.note >= 0 && (v.held || v.armed)) ? static_cast<float>(v.note + 12 * v.octave) : 0.0f;
}

}  // namespace downspout::qune
