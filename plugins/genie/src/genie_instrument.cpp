#include "genie_instrument.hpp"

#include "genie_adapter.hpp"
#include "genie_dsp.hpp"

#include <algorithm>
#include <cmath>

namespace genie {

static_assert(kMaxPartials == HarmonicBank::kMaxPartials, "adapter and bank partial counts differ");

namespace {

constexpr float kFloorDb = -80.0f;
constexpr double kReleaseFloor = 1e-4;   // -80 dB: the release ends here
constexpr int kFinishingFrames = 2;      // zero frames that drain the ramp and noise tail

double msToSamples(float ms, double sr) { return std::max(0.0, static_cast<double>(ms)) * 0.001 * sr; }

} // namespace

// ---------------------------------------------------------------------------------------
class Instrument::Voice {
public:
    enum class Stage { Idle, Attack, Decay, Sustain, Release, Finishing };

    void prepare(double sampleRate, const Model& model)
    {
        sampleRate_ = sampleRate;
        model_ = &model;
        frameRate_ = model.info().frameRate;
        const auto maxHop = static_cast<std::size_t>(std::ceil(sampleRate / frameRate_)) + 1;
        state_ = std::make_unique<DecoderState>(model);
        bank_.prepare(sampleRate);
        noise_.prepare(sampleRate, model.info().sampleRate, model.info().noiseBands, maxHop);
        latency_ = noise_.latency();
        clear();
    }

    void clear()
    {
        stage_ = Stage::Idle;
        if (state_)
            state_->reset();
        if (blendState_)
            blendState_->reset();
        bank_.reset();
        noise_.reset();
        pending_ = false;
        pendingDelay_ = 0;
        frameIndex_ = 0;
        samplesToFrame_ = 0;
        vibPhase_ = 0.0;
        env_ = 0.0;
        released_ = false;
        sustained_ = false;
        note = -1;
    }

    // fromPitch < 0: no glide.
    void start(int midiNote, float velAttenDb, float fromPitch, std::uint64_t ord, std::uint64_t seed,
               const InstrumentParams& p)
    {
        clear();
        noise_.seed(seed);
        note = midiNote;
        order = ord;
        velAttenDb_ = velAttenDb;
        stage_ = Stage::Attack;
        targetPitch_ = static_cast<float>(midiNote);
        pitch_ = fromPitch >= 0.0f && p.glideMs > 0.0f ? fromPitch : targetPitch_;
        setGlide(p);
    }

    // Mono legato: move to a new note without retriggering the envelope.
    void retarget(int midiNote, const InstrumentParams& p)
    {
        note = midiNote;
        targetPitch_ = static_cast<float>(midiNote);
        released_ = false;
        sustained_ = false;
        if (stage_ == Stage::Release || stage_ == Stage::Finishing)
            stage_ = Stage::Attack;
        setGlide(p);
    }

    void release()
    {
        released_ = true;
        sustained_ = false;
        if (stage_ == Stage::Attack || stage_ == Stage::Decay || stage_ == Stage::Sustain)
            stage_ = Stage::Release;
    }

    bool idle() const { return stage_ == Stage::Idle; }

    // nullptr removes the blend. Allocates; not on the audio thread.
    void setBlendModel(const Model* m)
    {
        blendModel_ = m;
        blendState_ = m ? std::make_unique<DecoderState>(*m) : nullptr;
    }
    void setRatios(const float* ratios) { bank_.setPartialRatios(ratios, kMaxPartials); }
    std::size_t latency() const { return latency_; }
    bool released() const { return released_; }
    double envelope() const { return env_; }

    void render(float* out, std::size_t n, const Instrument& owner)
    {
        while (n > 0 && stage_ != Stage::Idle) {
            if (samplesToFrame_ == 0) {
                beginFrame(owner);
                if (stage_ == Stage::Idle)
                    return;
            }
            if (pending_ && pendingDelay_ == 0) {
                bank_.setTarget(pendingF0_, pendingAmps_.data(), pendingCount_, pendingRamp_);
                pending_ = false;
            }
            std::size_t chunk = std::min(n, samplesToFrame_);
            if (pending_)
                chunk = std::min(chunk, pendingDelay_);
            bank_.render(out, chunk);
            noise_.render(out, chunk);
            out += chunk;
            n -= chunk;
            samplesToFrame_ -= chunk;
            if (pending_)
                pendingDelay_ -= chunk;
        }
    }

    int note = -1;
    std::uint64_t order = 0;
    bool sustained_ = false;   // released by the key but held by the pedal

private:
    void setGlide(const InstrumentParams& p)
    {
        const double glide = msToSamples(p.glideMs, sampleRate_);
        glidePerSample_ = glide > 0.0 ? std::fabs(targetPitch_ - pitch_) / glide : 1e9;
    }

    std::size_t frameLength(std::uint64_t i) const
    {
        const double spf = sampleRate_ / frameRate_;
        return static_cast<std::size_t>(std::floor(static_cast<double>(i + 1) * spf))
             - static_cast<std::size_t>(std::floor(static_cast<double>(i) * spf));
    }

    void advanceEnvelope(double hop, const InstrumentParams& p)
    {
        switch (stage_) {
        case Stage::Attack: {
            const double a = msToSamples(p.attackMs, sampleRate_);
            env_ = a > 0.0 ? env_ + hop / a : 1.0;
            if (env_ >= 1.0) {
                env_ = 1.0;
                stage_ = released_ ? Stage::Release : Stage::Decay;
            }
            break;
        }
        case Stage::Decay: {
            const double s = std::clamp(static_cast<double>(p.sustain), 0.0, 1.0);
            const double d = msToSamples(p.decayMs, sampleRate_);
            env_ = d > 0.0 ? env_ - hop * (1.0 - s) / d : s;
            if (env_ <= s) {
                env_ = s;
                stage_ = Stage::Sustain;
            }
            break;
        }
        case Stage::Sustain:
            env_ = std::clamp(static_cast<double>(p.sustain), 0.0, 1.0);
            break;
        case Stage::Release: {
            // Exponential: -80 dB over the release time.
            const double r = std::max(msToSamples(p.releaseMs, sampleRate_), 1.0);
            env_ *= std::exp(std::log(kReleaseFloor) * hop / r);
            if (env_ <= kReleaseFloor) {
                env_ = 0.0;
                stage_ = Stage::Finishing;
                finishing_ = kFinishingFrames;
            }
            break;
        }
        case Stage::Finishing:
        case Stage::Idle:
            break;
        }
        if (stage_ == Stage::Sustain && env_ <= 0.0 && !released_)
            env_ = 0.0;   // sustain 0: silent but held, like any ADSR
    }

    void beginFrame(const Instrument& owner)
    {
        if (stage_ == Stage::Finishing && finishing_ == 0) {
            clear();
            return;
        }
        const InstrumentParams& p = owner.params_;
        const std::size_t hop = frameLength(frameIndex_++);
        samplesToFrame_ = hop;
        const auto& info = model_->info();

        // Pitch at the end of this frame.
        const double step = glidePerSample_ * static_cast<double>(hop);
        if (pitch_ < targetPitch_)
            pitch_ = static_cast<float>(std::min<double>(targetPitch_, pitch_ + step));
        else if (pitch_ > targetPitch_)
            pitch_ = static_cast<float>(std::max<double>(targetPitch_, pitch_ - step));
        const float played = pitch_ + owner.bendSemis_ * p.bendRange + p.tuneCents * 0.01f;
        const float f0 = midiToHz(played);

        pendingF0_ = f0;
        pendingCount_ = kMaxPartials;
        pendingRamp_ = static_cast<int>(hop);
        if (stage_ == Stage::Finishing) {
            --finishing_;
            std::fill(pendingAmps_.begin(), pendingAmps_.end(), 0.0f);
            std::fill(zeroNoise_.begin(), zeroNoise_.end(), 0.0f);
            noise_.pushFrame(zeroNoise_.data(), hop);
        } else {
            advanceEnvelope(static_cast<double>(hop), p);
            float db = kFloorDb;
            if (env_ > 0.0)
                db = p.loudnessDb - velAttenDb_ + 20.0f * static_cast<float>(std::log10(env_));
            const Conditioning& c = owner.conditioning_;
            db = std::clamp(db + c.powerOffsetDb, kFloorDb, 0.0f);
            float pw = scaleDb(db);
            if (c.powerGamma != 1.0f)
                pw = std::pow(pw, c.powerGamma);
            // Vibrato the network hears (not the played pitch), at the frame's end.
            vibPhase_ += static_cast<double>(hop) / sampleRate_ * c.vibratoRateHz;
            vibPhase_ -= std::floor(vibPhase_);
            const float vib = c.vibratoDepthSt != 0.0f ? c.vibratoDepthSt * sinCycles(vibPhase_) : 0.0f;
            const float netF0 = midiToHz(played + c.f0ShiftSemitones + vib);
            model_->step(*state_, scaleF0Hz(netF0), pw, frame_);
            if (blendModel_ && owner.blendAmount_ > 0.0f) {
                blendModel_->step(*blendState_, scaleF0Hz(netF0), pw, blendFrame_);
                blendFrames(frame_, blendFrame_, owner.blendAmount_, info.harmonics, info.noiseBands, frame_);
            }
            adaptFrame(owner.adapter_, info, frame_, f0, pendingAmps_.data(), noiseMags_.data());
            noise_.pushFrame(noiseMags_.data(), hop);
        }
        pending_ = true;
        pendingDelay_ = latency_;   // < hop by construction (see NoiseFilter sizing)
    }

    double sampleRate_ = 48000.0;
    double frameRate_ = 50.0;
    const Model* model_ = nullptr;
    std::unique_ptr<DecoderState> state_;
    DecoderFrame frame_;
    const Model* blendModel_ = nullptr;
    std::unique_ptr<DecoderState> blendState_;
    DecoderFrame blendFrame_;
    HarmonicBank bank_;
    NoiseFilter noise_;
    std::size_t latency_ = 0;

    Stage stage_ = Stage::Idle;
    double env_ = 0.0;
    float velAttenDb_ = 0.0f;
    bool released_ = false;
    int finishing_ = 0;
    float pitch_ = 60.0f;
    float targetPitch_ = 60.0f;
    double glidePerSample_ = 1e9;

    std::uint64_t frameIndex_ = 0;
    std::size_t samplesToFrame_ = 0;
    bool pending_ = false;
    std::size_t pendingDelay_ = 0;
    float pendingF0_ = 0.0f;
    std::size_t pendingCount_ = 0;
    int pendingRamp_ = 0;
    std::array<float, HarmonicBank::kMaxPartials> pendingAmps_{};
    std::array<float, kMaxNoiseBands> zeroNoise_{};
    std::array<float, kMaxNoiseBands> noiseMags_{};
    double vibPhase_ = 0.0;
};

// ---------------------------------------------------------------------------------------
Instrument::Instrument()
{
    monoStack_.reserve(128);
}

Instrument::~Instrument() = default;
Instrument::Instrument(Instrument&&) noexcept = default;
Instrument& Instrument::operator=(Instrument&&) noexcept = default;

void Instrument::prepare(double sampleRate)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    if (model_)
        setModel(model_);
}

void Instrument::setModel(std::shared_ptr<const Model> model)
{
    model_ = std::move(model);
    voices_.clear();
    if (!model_)
        return;
    for (int i = 0; i < kMaxVoices; ++i) {
        voices_.push_back(std::make_unique<Voice>());
        voices_.back()->prepare(sampleRate_, *model_);
        voices_.back()->setBlendModel(blendModel_.get());
    }
    applyRatios();
    reset();
}

bool Instrument::setBlend(std::shared_ptr<const Model> other, float amount)
{
    if (other && model_) {
        const ModelInfo& a = model_->info();
        const ModelInfo& b = other->info();
        if (a.harmonics != b.harmonics || a.noiseBands != b.noiseBands || a.sampleRate != b.sampleRate
            || a.frameRate != b.frameRate)
            return false;
    }
    blendModel_ = std::move(other);
    blendAmount_ = blendModel_ ? std::clamp(amount, 0.0f, 1.0f) : 0.0f;
    for (auto& v : voices_) {
        v->setBlendModel(blendModel_.get());
    }
    reset();
    return true;
}

void Instrument::setParams(const InstrumentParams& p)
{
    const int before = params_.voices;
    params_ = p;
    params_.voices = std::clamp(p.voices, 1, kMaxVoices);
    // Voices beyond a reduced count fade out normally rather than cutting.
    for (int i = params_.voices; i < static_cast<int>(voices_.size()); ++i)
        if (!voices_[static_cast<std::size_t>(i)]->idle())
            voices_[static_cast<std::size_t>(i)]->release();
    if ((before == 1) != (params_.voices == 1))
        monoStack_.clear();
}

void Instrument::setConditioning(const Conditioning& c) { conditioning_ = c; }

void Instrument::setAdapter(const Adapter& a)
{
    adapter_ = a;
    applyRatios();
}

void Instrument::applyRatios()
{
    std::array<float, kMaxPartials> ratios{};
    partialRatios(adapter_, ratios.data(), ratios.size());
    for (auto& v : voices_)
        v->setRatios(ratios.data());
}

void Instrument::reset()
{
    for (auto& v : voices_)
        v->clear();
    bendSemis_ = 0.0f;
    sustainPedal_ = false;
    noteCounter_ = 0;   // noise seeds restart too: the same input after reset() renders identically
    lastPitch_ = -1.0f;
    held_.fill(0);
    monoStack_.clear();
}

int Instrument::activeVoices() const
{
    int n = 0;
    for (const auto& v : voices_)
        n += v->idle() ? 0 : 1;
    return n;
}

std::size_t Instrument::latencySamples() const
{
    return voices_.empty() ? 0 : voices_.front()->latency();
}

Instrument::Voice* Instrument::allocate()
{
    const auto count = static_cast<std::size_t>(params_.voices);
    for (std::size_t i = 0; i < count && i < voices_.size(); ++i)
        if (voices_[i]->idle())
            return voices_[i].get();
    // Steal: the quietest released voice, else the oldest.
    Voice* best = nullptr;
    for (std::size_t i = 0; i < count && i < voices_.size(); ++i) {
        Voice* v = voices_[i].get();
        if (v->released() && (!best || v->envelope() < best->envelope()))
            best = v;
    }
    if (best)
        return best;
    for (std::size_t i = 0; i < count && i < voices_.size(); ++i)
        if (!best || voices_[i]->order < best->order)
            best = voices_[i].get();
    return best;
}

void Instrument::noteOn(int note, int velocity)
{
    if (voices_.empty())
        return;
    held_[static_cast<std::size_t>(note)] = 1;
    const float velAtten = std::clamp(params_.velocitySens, 0.0f, 1.0f) * 30.0f
                         * (1.0f - static_cast<float>(velocity) / 127.0f);
    const float from = lastPitch_;
    lastPitch_ = static_cast<float>(note);
    ++noteCounter_;

    if (params_.voices == 1) {
        monoStack_.erase(std::remove(monoStack_.begin(), monoStack_.end(), note), monoStack_.end());
        monoStack_.push_back(note);
        Voice& v = *voices_[0];
        if (!v.idle() && !v.released()) {
            v.retarget(note, params_);
            return;
        }
        v.start(note, velAtten, from, noteCounter_, noteCounter_ * 0x9E3779B97F4A7C15ull, params_);
        return;
    }
    // Poly: a repeated key releases its previous voice first.
    for (auto& v : voices_)
        if (!v->idle() && !v->released() && v->note == note)
            v->release();
    Voice* v = allocate();
    if (v)
        v->start(note, velAtten, from, noteCounter_, noteCounter_ * 0x9E3779B97F4A7C15ull, params_);
}

void Instrument::noteOff(int note)
{
    held_[static_cast<std::size_t>(note)] = 0;
    if (params_.voices == 1 && !voices_.empty()) {
        monoStack_.erase(std::remove(monoStack_.begin(), monoStack_.end(), note), monoStack_.end());
        Voice& v = *voices_[0];
        if (v.idle() || v.released() || v.note != note)
            return;
        if (!monoStack_.empty()) {
            v.retarget(monoStack_.back(), params_);
            lastPitch_ = static_cast<float>(monoStack_.back());
        } else if (sustainPedal_) {
            v.sustained_ = true;
        } else {
            v.release();
        }
        return;
    }
    for (auto& v : voices_) {
        if (v->idle() || v->released() || v->note != note)
            continue;
        if (sustainPedal_)
            v->sustained_ = true;
        else
            v->release();
    }
}

void Instrument::releaseAll(bool hard)
{
    for (auto& v : voices_) {
        if (hard)
            v->clear();
        else if (!v->idle())
            v->release();
    }
    monoStack_.clear();
    held_.fill(0);
}

void Instrument::handle(const MidiEvent& e)
{
    const int type = e.data[0] & 0xF0;
    const int d1 = e.data[1] & 0x7F;
    const int d2 = e.data[2] & 0x7F;
    switch (type) {
    case 0x90:
        if (d2 > 0) {
            noteOn(d1, d2);
            break;
        }
        [[fallthrough]];
    case 0x80:
        noteOff(d1);
        break;
    case 0xE0:
        bendSemis_ = static_cast<float>((d2 << 7 | d1) - 8192) / 8192.0f;
        break;
    case 0xB0:
        if (d1 == 64) {
            const bool down = d2 >= 64;
            if (sustainPedal_ && !down)
                for (auto& v : voices_)
                    if (v->sustained_ && !held_[static_cast<std::size_t>(std::max(v->note, 0))])
                        v->release();
            sustainPedal_ = down;
        } else if (d1 == 120) {
            releaseAll(true);    // all sound off
        } else if (d1 == 123) {
            releaseAll(false);   // all notes off
        }
        break;
    default:
        break;
    }
}

void Instrument::process(float* out, std::size_t n, const MidiEvent* events, std::size_t eventCount)
{
    std::fill(out, out + n, 0.0f);
    std::size_t pos = 0;
    auto renderTo = [&](std::size_t end) {
        if (end <= pos)
            return;
        for (auto& v : voices_)
            v->render(out + pos, end - pos, *this);
        pos = end;
    };
    for (std::size_t i = 0; i < eventCount; ++i) {
        if (events[i].offset >= n)
            break;
        renderTo(events[i].offset);
        handle(events[i]);
    }
    renderTo(n);

    const float gain = std::pow(10.0f, std::clamp(params_.outputDb, -60.0f, 12.0f) / 20.0f);
    for (std::size_t i = 0; i < n; ++i) {
        const float v = out[i] * gain;
        out[i] = std::isfinite(v) ? std::clamp(v, -4.0f, 4.0f) : 0.0f;
    }
}

} // namespace genie
