// The Gecko voice of Sam: Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.

#include "gecko_voices.hpp"

#include "sam_speech.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace downspout::sam {
namespace {

constexpr double kLead = 0.010;       // s of the score before a token: the mouth is already moving
constexpr double kTail = 0.030;       // s after its last sound: the tube rings, and the microphone filter is 5 ms late
constexpr double kFadeIn = 0.008;     // s
constexpr double kFadeOut = 0.020;    // s, the end of the tail
constexpr float kGain = 4.5f;         // peaks near the SAM voice's (see testGeckoLoudnessIsNearSam)
constexpr double kLowestHz = 40.0;
constexpr double kHighestHz = 1000.0;
constexpr double kThroatOctave = 256.0;  // steps of Throat for half the length: 0-255 is 1.41 to 0.71 times
constexpr double kMouthRange = 0.35;     // ln of the width at the lips, at the ends of Mouth
// A narrower throat takes more pressure from the folds: Head::open changes the level by about -16.3 dB for 1 (measured
// over a sentence, both ways), which this takes out again, in ln.
constexpr double kOpenLevel = 16.3 / 8.686;
// More pulses in a second are louder, by about 6 dB an octave (measured from C2 to C6), so a high voice is turned down
// from here up. Geckospeach's own speech, near 88 Hz at Sam's default Pitch, is below it and stays as it was.
constexpr double kLevelHz = 100.0;
constexpr double kSpeechHz = 110.0;  // the middle of the spoken melody at geckoPitch() = 1

}  // namespace

double geckoRate(const int speed) noexcept
{
    return std::clamp(1.3 * 72.0 / std::max(1, speed), 0.45, 3.0);
}

double geckoPitch(const int pitch) noexcept
{
    return std::clamp(0.8 * 64.0 / std::max(1, pitch), 0.35, 2.2);
}

gecko::Head geckoHead(const int mouth, const int throat) noexcept
{
    gecko::Head head;
    head.length = std::exp2((128.0 - std::clamp(throat, 0, 255)) / kThroatOctave);
    head.open = kMouthRange * (std::clamp(mouth, 0, 255) - 128.0) / 128.0;
    return head;
}

std::unique_ptr<GeckoScore> buildGeckoScore(const GeckoRequest& request)
{
    auto out = std::make_unique<GeckoScore>();
    out->request = request;
    // The same tokens as the SAM voice, so a slot is the same word in both. A rest is a short pause.
    const Script script = parseScript(request.text);
    std::vector<std::string> tokens;
    tokens.reserve(script.size());
    for (const Token& token : script.tokens)
        tokens.push_back(token.rest ? std::string(",") : token.word);
    try {
        out->spoken = gecko::speak(tokens, request.phonetic, geckoRate(request.speed), geckoPitch(request.pitch),
                                   request.fs);
    } catch (...) {
        out->spoken = gecko::Spoken {};  // says nothing rather than taking the host down
    }
    out->spoken.tokens.resize(tokens.size());
    return out;
}

GeckoBank::GeckoBank(Source source) : source_(std::move(source))
{
    worker_ = std::thread([this] { run(); });
}

GeckoBank::~GeckoBank()
{
    quit_.store(true);
    if (worker_.joinable())
        worker_.join();
}

void GeckoBank::run()
{
    GeckoRequest built;
    bool any = false;
    while (!quit_.load()) {
        GeckoRequest wanted;
        std::unique_ptr<GeckoScore> fresh;
        bool made = false;
        if (source_ && source_(wanted) && wanted.fs > 0.0 && (!any || !(wanted == built))) {
            fresh = buildGeckoScore(wanted);
            built = wanted;
            any = true;
            made = true;
        }
        std::array<std::unique_ptr<GeckoScore>, kVoices + 3> toFree;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (std::size_t i = 0; i < retired_.size(); ++i)
                toFree[i] = std::move(retired_[i]);
            if (made) {
                toFree.back() = std::move(pending_);
                pending_ = std::move(fresh);
            }
        }
        // toFree goes here, off the audio thread and outside the lock.
        builds_.fetch_add(1);
        if (!made)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void GeckoBank::waitUntilBuilt()
{
    // Two whole passes: the first may have started before the caller's change.
    const std::uint64_t from = builds_.load();
    while (builds_.load() < from + 2 && worker_.joinable())
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
}

void GeckoBank::prepare(const double fs)
{
    if (fs == fs_)
        return;
    fs_ = fs;
    const int slices = static_cast<int>(std::floor(48.0 * fs / 48000.0 + 0.5));
    const int longest = static_cast<int>(std::ceil(slices * geckoHead(128, 0).length));
    for (Voice& voice : voices_) {
        voice.synth.prepare(fs, longest);
        voice.times.assign(kMaxPulses, 0.0);
        voice.slack.assign(kMaxPulses, 0.0f);
        voice.level.assign(kMaxPulses, 0.0f);
        voice.weights.assign(5 * kMaxPulses, 0.0f);
    }
    clear();
}

void GeckoBank::clear() noexcept
{
    for (Voice& voice : voices_) {
        voice.active = false;
        voice.releasing = false;
        voice.lastOut = 0.0f;
    }
    stealTail_ = 0.0f;
    bend_ = 1.0;
}

bool GeckoBank::inUse(const GeckoScore* score) const noexcept
{
    for (const Voice& voice : voices_)
        if (voice.active && voice.score == score)
            return true;
    return false;
}

void GeckoBank::poll()
{
    std::unique_lock<std::mutex> lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock())
        return;
    // Scores no voice plays any more go back to the worker to be freed.
    for (auto& held : held_) {
        if (!held || held.get() == current_ || inUse(held.get()))
            continue;
        for (auto& retired : retired_)
            if (!retired) {
                retired = std::move(held);
                break;
            }
    }
    if (!pending_)
        return;
    for (auto& held : held_)
        if (!held) {
            held = std::move(pending_);
            current_ = held.get();
            return;
        }
}

const GeckoScore* GeckoBank::scoreFor(const std::string& text) const noexcept
{
    return current_ != nullptr && current_->request.text == text ? current_ : nullptr;
}

bool GeckoBank::start(const GeckoScore& score, const std::size_t slot, const double hz, const float gain,
                      const int note, const int channel, const double seek, const gecko::Head& head)
{
    const gecko::Spoken& spoken = score.spoken;
    if (fs_ <= 0.0 || score.request.fs != fs_ || slot >= spoken.tokens.size())
        return false;
    const gecko::TokenSpan& span = spoken.tokens[slot];
    if (!span.spoken)
        return false;
    const double from = std::max(0.0, seek > 0.0 ? span.t0 + seek : span.t0 - kLead);
    const double to = span.t1 + kTail;
    if (from >= to - kFadeOut)
        return false;

    Voice* chosen = nullptr;
    for (Voice& voice : voices_) {
        if (!voice.active) {
            chosen = &voice;
            break;
        }
        if (chosen == nullptr || voice.age < chosen->age)
            chosen = &voice;
    }
    if (chosen->active)
        stealTail_ += chosen->lastOut;  // stolen mid-word: its last value decays instead of stopping dead
    Voice& v = *chosen;
    v.score = &score;
    v.hz = hz > 0.0 ? std::clamp(hz, kLowestHz, kHighestHz) : 0.0;
    v.pulses = 0;
    v.synth.start(spoken.score, v.hz > 0.0 ? gecko::PulseView {} : spoken.score.pulses(),
                  static_cast<std::int64_t>(std::floor(from * fs_)), head);
    v.sample = 0;
    v.fadeIn = std::max<std::int64_t>(1, static_cast<std::int64_t>(kFadeIn * fs_));
    v.end = static_cast<std::int64_t>((to - v.synth.time()) * fs_);
    v.fadeOutFrom = v.end - static_cast<std::int64_t>(kFadeOut * fs_);
    const double pitchHz = v.hz > 0.0 ? v.hz : kSpeechHz * geckoPitch(score.request.pitch);
    v.gain = gain * kGain * static_cast<float>(std::exp(kOpenLevel * head.open) * std::min(1.0, kLevelHz / pitchHz));
    v.releaseGain = 1.0f;
    v.releaseStep = 0.0f;
    v.lastOut = 0.0f;
    v.age = ++clock_;
    v.note = note;
    v.channel = channel;
    v.releasing = false;
    v.active = true;
    if (v.hz > 0.0)
        pulsesUntil(v, v.synth.time());
    return true;
}

// Sung: the closings of the folds at the key's pitch, made just ahead of the tube. The other values of each pulse
// (slackness, level, the mix of curves) are those the score gives at its time, so the word keeps its voicing.
void GeckoBank::pulsesUntil(Voice& v, const double t) noexcept
{
    const std::size_t before = v.pulses;
    const double period = 1.0 / std::clamp(v.hz * bend_, kLowestHz, kHighestHz);
    while (v.pulses < kMaxPulses && (v.pulses < 3 || v.times[v.pulses - 2] <= t)) {
        const std::size_t k = v.pulses;
        const double at = k == 0 ? t : v.times[k - 1] + period;
        const gecko::PulseValues values = gecko::pulseAt(v.score->spoken, at, period);
        v.times[k] = at;
        v.slack[k] = values.slack;
        v.level[k] = values.level;
        std::copy(values.weights, values.weights + 5, v.weights.begin() + static_cast<std::ptrdiff_t>(5 * k));
        ++v.pulses;
    }
    if (v.pulses != before)
        v.synth.setPulses({v.times.data(), v.slack.data(), v.level.data(), v.weights.data(), v.pulses});
}

void GeckoBank::release(const float samples, const int note, const int channel, const bool matchNote) noexcept
{
    for (Voice& voice : voices_) {
        if (!voice.active || voice.releasing)
            continue;
        if (matchNote && (voice.note != note || voice.channel != channel))
            continue;
        voice.releasing = true;
        voice.releaseStep = voice.releaseGain / std::max(1.0f, samples);
    }
}

float GeckoBank::tick() noexcept
{
    float sum = stealTail_;
    stealTail_ = std::fabs(stealTail_) < 1.0e-9f ? 0.0f : stealTail_ * 0.99f;
    for (Voice& v : voices_) {
        if (!v.active)
            continue;
        if (v.hz > 0.0) {
            pulsesUntil(v, v.synth.time());
            if (v.pulses >= kMaxPulses) {
                v.active = false;
                continue;
            }
        }
        float env = v.gain;
        if (v.sample < v.fadeIn)
            env *= static_cast<float>(v.sample) / static_cast<float>(v.fadeIn);
        if (v.sample >= v.fadeOutFrom)
            env *= static_cast<float>(v.end - v.sample) / static_cast<float>(std::max<std::int64_t>(1, v.end - v.fadeOutFrom));
        if (v.releasing) {
            v.releaseGain -= v.releaseStep;
            env *= std::max(0.0f, v.releaseGain);
        }
        const float y = static_cast<float>(v.synth.nextSample()) * env;
        ++v.sample;
        if (v.sample >= v.end || (v.releasing && v.releaseGain <= 0.0f)) {
            v.active = false;
            v.lastOut = 0.0f;
            continue;
        }
        v.lastOut = y;
        sum += y;
    }
    return sum;
}

std::size_t GeckoBank::activeVoices() const noexcept
{
    std::size_t count = 0;
    for (const Voice& voice : voices_)
        count += voice.active ? 1 : 0;
    return count;
}

}  // namespace downspout::sam
