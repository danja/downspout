#include "gaspipe_processor.hpp"

#include "gaspipe_patches.hpp"

#include <algorithm>
#include <cmath>
#include <locale>
#include <sstream>

namespace downspout::gaspipe {

Processor::Processor()
{
    for (int s = 0; s < kScenes; ++s) {
        Values v = defaultValues();
        applyPatch(kStartScenes[static_cast<std::size_t>(s)], v);
        std::copy_n(v.begin(), kSoundCount, scenes_[static_cast<std::size_t>(s)].begin());
    }
}

void Processor::prepare(const double sampleRate)
{
    sampleRate_ = sampleRate > 1000.0 ? sampleRate : 48000.0;
    engine_.setTargets(values_);
    engine_.prepare(sampleRate_);
    midimix_.reset();
    dirty_ = true;
}

void Processor::reset() noexcept
{
    engine_.reset();
    midimix_.reset();
    dirty_ = true;
}

void Processor::setParameter(const int index, const float value) noexcept
{
    if (index < 0 || index >= kInputCount) return;
    if (index < kValueCount) {
        float& v = values_[static_cast<std::size_t>(index)];
        const float next = clampValue(valueSpec(index), value);
        if (v != next) { v = next; dirty_ = true; }
    } else if (index < kPatchIndex) {
        requests_[static_cast<std::size_t>(index - kRequestStart)].set(value);
    } else {
        // The panel sends the patch number, then the patch's values. What was there before goes on the undo stack.
        const float next = std::clamp(std::isfinite(value) ? std::round(value) : 0.0f, 0.0f, static_cast<float>(kPatchCount));
        if (next != patch_ && started_ && !settling()) pushUndo(lastBlock_);
        patch_ = next;
    }
}

float Processor::parameter(const int index) const noexcept
{
    if (index < 0 || index >= kParameterCount) return 0.0f;
    if (index < kValueCount) return values_[static_cast<std::size_t>(index)];
    if (index < kPatchIndex) return requests_[static_cast<std::size_t>(index - kRequestStart)].value();
    if (index == kPatchIndex) return patch_;
    const int s = index - kStatusStart;
    if (s < kStatusCents1) return std::min(engine_.pipeLevel(s - kStatusLevel1), 2.0f);
    if (s < kStatusMeterL) return engine_.pipeCents(s - kStatusCents1);
    switch (s) {
    case kStatusMeterL: return engine_.meter(0);
    case kStatusMeterR: return engine_.meter(1);
    case kStatusVoices: return static_cast<float>(engine_.activeVoices());
    case kStatusLeds: return static_cast<float>(leds_);
    case kStatusScenes: return static_cast<float>(storedScenes_);
    case kStatusScene: return static_cast<float>(scene_);
    case kStatusPickup: return static_cast<float>(midimix_.guide() + 1);
    default: return static_cast<float>(engine_.lastNote());
    }
}

void Processor::pushUndo(const Values& v) noexcept
{
    std::copy_n(v.begin(), kSoundCount, undo_[static_cast<std::size_t>(undoTop_)].begin());
    undoTop_ = (undoTop_ + 1) % kUndoDepth;
    undoCount_ = std::min(undoCount_ + 1, kUndoDepth);
}

void Processor::adopt(const float* const sound, const float morphSeconds) noexcept
{
    for (int i = 0; i < kSoundCount; ++i) {
        const auto s = static_cast<std::size_t>(i);
        if (values_[s] == sound[i]) continue;
        values_[s] = sound[i];
        changed_.set(s);
    }
    morph_ = morphSeconds;
    dirty_ = true;
}

// Shakes what the knobs are showing: the edited pipes, the LFOs, or the space. Pitch and routing stay put.
void Processor::vary() noexcept
{
    const auto random = [&] {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return static_cast<float>(static_cast<std::int32_t>(rng_)) / 2147483648.0f;
    };
    const float amount = 0.6f * values_[static_cast<std::size_t>(globalIndex(kVaryAmount))];
    const auto shake = [&](const int index) {
        const ControlSpec& spec = valueSpec(index);
        if (spec.curve == Curve::Integer) return;
        float& v = values_[static_cast<std::size_t>(index)];
        const float next = fromNormalized(spec, toNormalized(spec, v) + amount * random());
        if (next != v) { v = next; changed_.set(static_cast<std::size_t>(index)); }
    };
    const int page = static_cast<int>(values_[static_cast<std::size_t>(globalIndex(kPage))]);
    if (page == static_cast<int>(Page::Pipe)) {
        const int mask = static_cast<int>(values_[static_cast<std::size_t>(globalIndex(kEditMask))]);
        for (int p = 0; p < kPipes; ++p)
            if ((mask >> p) & 1)
                for (int k = 0; k < kKnobs; ++k)
                    if (k != kFine) shake(pipeIndex(p, k));
    } else if (page == static_cast<int>(Page::Motion)) {
        for (int l = 0; l < kLfos; ++l)
            for (int k = kLfoRate; k <= kLfoFade; ++k) shake(lfoIndex(l, k));
    } else {
        for (int k = 0; k < kHpComp; ++k)
            if (k != kExtMix) shake(globalIndex(k));   // Ext Mix would silence a pipe that has no input
    }
    morph_ = std::max(morph_, 0.05f);
    dirty_ = true;
}

void Processor::fire(const int request) noexcept
{
    const float morph = values_[static_cast<std::size_t>(globalIndex(kMorphTime))];
    if (request == kStrike) {
        if (dirty_) { engine_.setTargets(values_, morph_); morph_ = 0.0f; dirty_ = false; }
        engine_.strike();
    } else if (request == kVary) {
        pushUndo(values_);
        vary();
    } else if (request == kUndo) {
        if (undoCount_ == 0) return;
        undoTop_ = (undoTop_ + kUndoDepth - 1) % kUndoDepth;
        --undoCount_;
        adopt(undo_[static_cast<std::size_t>(undoTop_)].data(), 0.05f);
    } else if (request == kPanic) {
        for (const int p : {kDrone, kGust, kChoke, kFreeze}) {
            float& v = values_[static_cast<std::size_t>(globalIndex(p))];
            if (v != 0.0f) { v = 0.0f; changed_.set(static_cast<std::size_t>(globalIndex(p))); }
        }
        engine_.setTargets(values_);
        engine_.allSoundOff();
    } else if (request < kStore1) {
        const int s = request - kRecall1;
        pushUndo(values_);
        {
            const SceneLock lock(sceneFlag_);
            adopt(scenes_[static_cast<std::size_t>(s)].data(), morph);
        }
        scene_ = s + 1;
    } else {
        const int s = request - kStore1;
        const SceneLock lock(sceneFlag_);
        std::copy_n(values_.begin(), kSoundCount, scenes_[static_cast<std::size_t>(s)].begin());
        storedScenes_ |= 1u << s;
        scene_ = s + 1;
    }
}

void Processor::midi(const ShortMessage& m) noexcept
{
    unsigned requests = 0;
    const std::size_t before = changed_.count();
    const Values previous = values_;
    if (midimix_.handle(m, values_, changed_, requests)) {
        if (changed_.count() != before || previous != values_) dirty_ = true;
        for (int r = 0; r < kRequestCount; ++r)
            if ((requests >> r) & 1u) fire(r);
        return;
    }
    const int kind = m.status & 0xf0, channel = m.status & 0x0f;
    switch (kind) {
    case 0x90: engine_.noteOn(m.data1, m.data2, channel); break;
    case 0x80: engine_.noteOff(m.data1, channel); break;
    case 0xe0:
        engine_.pitchBend(channel, static_cast<float>((m.data2 << 7 | m.data1) - 8192) / 8192.0f * values_[static_cast<std::size_t>(globalIndex(kBendRange))]);
        break;
    case 0xd0: engine_.pressure(static_cast<float>(m.data1) / 127.0f); break;
    case 0xb0:
        switch (m.data1) {
        case 1: engine_.modulation(static_cast<float>(m.data2) / 127.0f); break;
        case 2: case 11: engine_.expression(static_cast<float>(m.data2) / 127.0f); break;
        case 64: engine_.sustain(m.data2 >= 64); break;
        case 120: engine_.allSoundOff(); break;
        case 121:
            engine_.modulation(0.0f); engine_.expression(1.0f); engine_.pressure(0.0f); engine_.sustain(false); engine_.pitchBend(channel, 0.0f);
            break;
        case 123: engine_.allNotesOff(); break;
        default: break;
        }
        break;
    default: break;
    }
}

int Processor::process(const float* const inL, const float* const inR, float* const outL, float* const outR, const std::uint32_t frames,
                       const Transport& transport, const TimedMessage* const input, const int inputCount,
                       std::array<TimedMessage, kMaxOutput>& output) noexcept
{
    started_ = true;
    const bool restoring = settling();   // still taking in a restored project
    if (restoring) settling_.fetch_sub(static_cast<int>(std::min<std::uint32_t>(frames, 1u << 20)), std::memory_order_relaxed);
    for (int r = 0; r < kRequestCount; ++r)
        if (requests_[static_cast<std::size_t>(r)].take() && !restoring) fire(r);
    engine_.setTransport(transport);

    int sent = 0, next = 0;
    std::uint32_t at = 0;
    while (at < frames || next < inputCount) {
        while (next < inputCount && (input[next].frame <= at || at >= frames)) midi(input[next++].message);
        if (at >= frames) continue;
        if (dirty_) {
            engine_.setTargets(values_, morph_);
            morph_ = 0.0f;
            dirty_ = false;
        }
        // Short steps, so lights and buttons keep their timing inside long blocks.
        std::uint32_t until = std::min(frames, at + 128u);
        if (next < inputCount) until = std::min(until, std::max(at + 1u, input[next].frame));
        const std::uint32_t n = until - at;
        engine_.render(inL != nullptr ? inL + at : nullptr, inR != nullptr ? inR + at : nullptr, outL + at, outR + at, n);
        midimix_.advance(n / sampleRate_);
        LedInputs in;
        for (int l = 0; l < kLfos; ++l) in.lfoPhase[static_cast<std::size_t>(l)] = engine_.lfoPhase(l);
        in.scene = scene_;
        in.storedScenes = storedScenes_;
        leds_ = midimix_.leds(values_, in);
        ShortMessage led;
        while (sent < kMaxOutput
               && midimix_.nextLed(leds_, values_[static_cast<std::size_t>(globalIndex(kLeds))] >= 0.5f,
                                   static_cast<int>(values_[static_cast<std::size_t>(globalIndex(kControllerCh))]), led))
            output[static_cast<std::size_t>(sent++)] = {until - 1u, led};
        at = until;
    }
    lastBlock_ = values_;
    return sent;
}

// ── State ──────────────────────────────────────────────────────────────────────────────────────────────────

std::string Processor::serializeScenes() const
{
    std::array<Sound, kScenes> scenes;
    unsigned stored = 0;
    {
        const SceneLock lock(sceneFlag_);
        scenes = scenes_;
        stored = storedScenes_;
    }
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(9);
    out << "gaspipe 1\n";
    for (int s = 0; s < kScenes; ++s) {
        out << "scene " << s + 1 << ' ' << ((stored >> s) & 1u) << '\n';
        for (int i = 0; i < kSoundCount; ++i) out << valueSymbol(i) << ' ' << scenes[static_cast<std::size_t>(s)][static_cast<std::size_t>(i)] << '\n';
    }
    out << "end\n";
    return out.str();
}

bool Processor::deserializeScenes(const std::string_view text)
{
    std::istringstream in {std::string(text)};
    in.imbue(std::locale::classic());
    std::string word;
    int version = 0;
    if (!(in >> word >> version) || word != "gaspipe" || version != 1) return false;

    std::array<Sound, kScenes> scenes;
    {
        const SceneLock lock(sceneFlag_);
        scenes = scenes_;
    }
    unsigned stored = 0;
    int scene = -1;
    bool ended = false;
    std::array<std::string, static_cast<std::size_t>(kSoundCount)> symbols;
    for (int i = 0; i < kSoundCount; ++i) symbols[static_cast<std::size_t>(i)] = valueSymbol(i);
    std::size_t guess = 0;
    while (in >> word) {
        if (word == "end") { ended = true; break; }
        if (word == "scene") {
            int number = 0, flag = 0;
            if (!(in >> number >> flag) || number < 1 || number > kScenes) return false;
            scene = number - 1;
            if (flag != 0) stored |= 1u << scene;
            for (int i = 0; i < kSoundCount; ++i) scenes[static_cast<std::size_t>(scene)][static_cast<std::size_t>(i)] = defaultValue(i);
            guess = 0;
            continue;
        }
        float value = 0.0f;
        if (scene < 0 || !(in >> value)) return false;
        // Saved in order, so the next one is nearly always right. A name from a newer version is skipped.
        if (guess >= symbols.size() || symbols[guess] != word)
            guess = static_cast<std::size_t>(std::find(symbols.begin(), symbols.end(), word) - symbols.begin());
        if (guess < symbols.size()) {
            scenes[static_cast<std::size_t>(scene)][guess] = clampValue(valueSpec(static_cast<int>(guess)), value);
            ++guess;
        }
    }
    if (!ended) return false;
    settling_.store(static_cast<int>(0.4 * sampleRate_), std::memory_order_relaxed);
    const SceneLock lock(sceneFlag_);
    scenes_ = scenes;
    storedScenes_ = stored;
    return true;
}

}  // namespace downspout::gaspipe
