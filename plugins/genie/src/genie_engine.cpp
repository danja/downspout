#include "genie_engine.hpp"

#include "genie_breeder.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace genie {

std::shared_ptr<Rig> buildRig(const Genome& g, ModelLibrary& library, double sampleRate, std::string* error)
{
    ResolvedSound sound;
    if (!resolve(g, library, sound, error))
        return nullptr;
    auto rig = std::make_shared<Rig>();
    rig->genome = g;
    rig->instrument.prepare(sampleRate);
    rig->effects.prepare(sampleRate);
    applySound(sound, rig->instrument, rig->effects);
    return rig;
}

std::shared_ptr<PreviewClip> buildPreview(const Genome& g, ModelLibrary& library, double sampleRate, std::string* error)
{
    ResolvedSound sound;
    if (!resolve(g, library, sound, error))
        return nullptr;
    ProbeAudio audio = renderProbe(sound, sampleRate);
    auto clip = std::make_shared<PreviewClip>();
    clip->left = std::move(audio.left);
    clip->right = std::move(audio.right);
    return clip;
}

void Engine::prepare(double sampleRate, std::size_t maxBlock)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxBlock_ = std::max<std::size_t>(maxBlock, 64);
    mono_.assign(maxBlock_, 0.0f);
    fadeL_.assign(maxBlock_, 0.0f);
    fadeR_.assign(maxBlock_, 0.0f);
    fadeLength_ = std::max<std::size_t>(1, static_cast<std::size_t>(kCrossfadeMs * 0.001 * sampleRate_));
    reset();
}

void Engine::reset()
{
    if (rig_) {
        rig_->instrument.reset();
        rig_->effects.reset();
    }
    fading_.reset();
    fadeLeft_ = 0;
    previewPos_ = preview_ ? preview_->left.size() : 0;
    peakDb_ = -90.0f;
}

void Engine::setRig(const std::shared_ptr<Rig>& rig)
{
    if (rig == rig_)
        return;
    if (rig_) {
        fading_ = rig_;
        fadeLeft_ = fadeLength_;
    }
    rig_ = rig;
    if (rig_)
        rig_->instrument.setParams(performance_);
}

void Engine::setPreview(const std::shared_ptr<PreviewClip>& clip)
{
    preview_ = clip;
    previewPos_ = 0;
}

void Engine::setPerformance(const InstrumentParams& p)
{
    performance_ = p;
    if (rig_)
        rig_->instrument.setParams(p);
}

int Engine::activeVoices() const { return rig_ ? rig_->instrument.activeVoices() : 0; }

void Engine::renderRig(Rig& rig, float* l, float* r, std::size_t n, const MidiEvent* events, std::size_t count)
{
    rig.instrument.process(mono_.data(), n, events, count);
    rig.effects.process(mono_.data(), l, r, n);
}

void Engine::process(float* left, float* right, std::size_t n, const MidiEvent* events, std::size_t eventCount)
{
    float peak = 0.0f;
    std::size_t done = 0, e = 0;
    while (done < n) {
        const std::size_t chunk = std::min(n - done, maxBlock_);
        // This chunk's events, rebased.
        std::size_t first = e;
        while (e < eventCount && events[e].offset < done + chunk)
            ++e;
        MidiEvent local[256];
        std::size_t localCount = 0;
        for (std::size_t i = first; i < e && localCount < 256; ++i) {
            local[localCount] = events[i];
            local[localCount].offset = static_cast<std::uint32_t>(events[i].offset >= done ? events[i].offset - done : 0);
            ++localCount;
        }

        float* l = left + done;
        float* r = right + done;
        if (rig_) {
            renderRig(*rig_, l, r, chunk, local, localCount);
        } else {
            std::fill(l, l + chunk, 0.0f);
            std::fill(r, r + chunk, 0.0f);
        }
        if (fading_ && fadeLeft_ > 0) {
            // The old rig hears no new events; it plays out its held notes under a linear fade.
            renderRig(*fading_, fadeL_.data(), fadeR_.data(), chunk, nullptr, 0);
            for (std::size_t i = 0; i < chunk; ++i) {
                const float g = fadeLeft_ > 0 ? static_cast<float>(fadeLeft_) / static_cast<float>(fadeLength_) : 0.0f;
                l[i] += g * fadeL_[i];
                r[i] += g * fadeR_[i];
                if (fadeLeft_ > 0)
                    --fadeLeft_;
            }
        }
        if (fading_ && fadeLeft_ == 0)
            fading_.reset();   // only drops a reference: the main thread still owns the rig
        if (preview_) {
            const std::size_t len = preview_->left.size();
            for (std::size_t i = 0; i < chunk && previewPos_ < len; ++i, ++previewPos_) {
                l[i] += preview_->left[previewPos_];
                r[i] += preview_->right[previewPos_];
            }
        }
        for (std::size_t i = 0; i < chunk; ++i) {
            l[i] = std::isfinite(l[i]) ? std::clamp(l[i], -4.0f, 4.0f) : 0.0f;
            r[i] = std::isfinite(r[i]) ? std::clamp(r[i], -4.0f, 4.0f) : 0.0f;
            peak = std::max({peak, std::fabs(l[i]), std::fabs(r[i])});
        }
        done += chunk;
    }
    peakDb_ = peak > 0.0f ? std::max(-90.0f, 20.0f * std::log10(peak)) : -90.0f;
}

// ---- EffectEngine ----------------------------------------------------------

void EffectEngine::prepare(double sampleRate, std::size_t maxBlock)
{
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxBlock_   = std::max<std::size_t>(maxBlock, 64);

    dec_.prepare(sampleRate_);
    yin_.reset();

    latency_ = YinDetector::windowSamples(sampleRate_);

    // Circular delay buffer: large enough to hold the latency plus one max block.
    dryDelay_.assign(latency_ + maxBlock_ + 1, 0.0f);
    dryWrite_ = 0;

    mono_.assign(maxBlock_, 0.0f);
    effectL_.assign(maxBlock_, 0.0f);
    effectR_.assign(maxBlock_, 0.0f);

    // Pre-reserve to avoid audio-thread allocations in process().
    // Worst case: maxBlock_ host samples at 48 kHz -> ~maxBlock_/3 decimated samples.
    // Pitch frames: maxBlock_/320*3 is a generous upper bound.
    dec16_.clear();
    dec16_.reserve(maxBlock_ + 64);
    pitchFrames_.clear();
    pitchFrames_.reserve(maxBlock_ / 32 + 4);

    if (rig_) {
        rig_->instrument.prepare(sampleRate_);
        rig_->effects.prepare(sampleRate_);
        rig_->instrument.setParams(performance_);
    }
    reset();
}

void EffectEngine::reset()
{
    dec_.reset();
    yin_.reset();
    noteOn_   = false;
    lastNote_ = -1;
    std::fill(dryDelay_.begin(), dryDelay_.end(), 0.0f);
    dryWrite_ = 0;
    if (rig_) {
        rig_->instrument.reset();
        rig_->effects.reset();
    }
    peakDb_ = -90.0f;
}

void EffectEngine::setRig(const std::shared_ptr<Rig>& rig)
{
    rig_ = rig;
    if (rig_) {
        rig_->instrument.prepare(sampleRate_);
        rig_->effects.prepare(sampleRate_);
        rig_->instrument.setParams(performance_);
    }
    noteOn_   = false;
    lastNote_ = -1;
}

void EffectEngine::setPerformance(const InstrumentParams& p)
{
    performance_ = p;
    if (rig_)
        rig_->instrument.setParams(p);
}

void EffectEngine::updateNote(float f0Hz, float powerDb)
{
    // Voicing gate: f0 in [30, 2000] Hz and power above -55 dBFS.
    const bool voiced = f0Hz > 30.0f && f0Hz < 2000.0f && powerDb > -55.0f;

    if (!voiced) {
        // State only; the note-off MIDI event is built in process() from prevOn/noteOn_.
        noteOn_   = false;
        lastNote_ = -1;
        return;
    }

    // Nearest MIDI semitone.
    const float midi = 69.0f + 12.0f * std::log2(f0Hz / 440.0f);
    const int   note = static_cast<int>(std::round(std::clamp(midi, 21.0f, 108.0f)));

    // Update target state; the MIDI event is built in process() from prevNote/lastNote_.
    noteOn_   = true;
    lastNote_ = note;
}

void EffectEngine::process(float* left, float* right, std::size_t n,
                           const float* audioIn, float dryWet)
{
    if (n == 0)
        return;

    float peak = 0.0f;
    const std::size_t delaySize = dryDelay_.size();
    const float wet = std::clamp(dryWet, 0.0f, 1.0f);
    const float dry = 1.0f - wet;

    // Analyze the whole input buffer for pitch: decimate + YIN.
    // We collect pitch frames and use the latest one for this block's note events.
    dec16_.clear();
    dec_.process(audioIn, n, dec16_);
    pitchFrames_.clear();
    yin_.process(dec16_.data(), dec16_.size(), pitchFrames_);

    // Track note state from the latest pitch frame.
    int   prevNote  = lastNote_;
    bool  prevOn    = noteOn_;
    if (!pitchFrames_.empty()) {
        for (const PitchFrame& f : pitchFrames_)
            updateNote(f.f0Hz, f.powerDb);
    }

    std::size_t done = 0;
    while (done < n) {
        const std::size_t chunk = std::min(n - done, maxBlock_);
        const float* in = audioIn + done;
        float*       l  = left    + done;
        float*       r  = right   + done;

        // Build MIDI events for the first chunk only (block-granularity).
        MidiEvent blockEvents[2];
        std::size_t evtCount = 0;
        if (done == 0 && rig_) {
            if (prevOn && (!noteOn_ || lastNote_ != prevNote)) {
                // Note-off for the previous note.
                blockEvents[evtCount].offset  = 0;
                blockEvents[evtCount].data[0] = 0x80;
                blockEvents[evtCount].data[1] = static_cast<std::uint8_t>(std::clamp(prevNote, 0, 127));
                blockEvents[evtCount].data[2] = 0;
                ++evtCount;
            }
            if (noteOn_ && lastNote_ != prevNote) {
                // Note-on for the new note.
                blockEvents[evtCount].offset  = 0;
                blockEvents[evtCount].data[0] = 0x90;
                blockEvents[evtCount].data[1] = static_cast<std::uint8_t>(lastNote_);
                // Fixed moderate velocity; the DDSP loudness knob controls level.
                blockEvents[evtCount].data[2] = 100;
                ++evtCount;
            } else if (noteOn_ && !prevOn) {
                // Initial note-on (was silent before).
                blockEvents[evtCount].offset  = 0;
                blockEvents[evtCount].data[0] = 0x90;
                blockEvents[evtCount].data[1] = static_cast<std::uint8_t>(lastNote_);
                blockEvents[evtCount].data[2] = 100;
                ++evtCount;
            }
        }

        // Render the instrument.
        std::fill(mono_.begin(), mono_.begin() + chunk, 0.0f);
        if (rig_) {
            rig_->instrument.process(mono_.data(), chunk,
                                     evtCount > 0 ? blockEvents : nullptr, evtCount);
            rig_->effects.process(mono_.data(), effectL_.data(), effectR_.data(), chunk);
        } else {
            std::fill(effectL_.begin(), effectL_.begin() + chunk, 0.0f);
            std::fill(effectR_.begin(), effectR_.begin() + chunk, 0.0f);
        }

        // Write dry signal into the delay buffer and read it back latency_ samples later.
        for (std::size_t i = 0; i < chunk; ++i) {
            dryDelay_[dryWrite_] = in[i];
            const std::size_t readIdx = (dryWrite_ + delaySize - latency_) % delaySize;
            const float delayedDry = dryDelay_[readIdx];
            dryWrite_ = (dryWrite_ + 1) % delaySize;

            l[i] = dry * delayedDry + wet * effectL_[i];
            r[i] = dry * delayedDry + wet * effectR_[i];
            l[i] = std::isfinite(l[i]) ? std::clamp(l[i], -4.0f, 4.0f) : 0.0f;
            r[i] = std::isfinite(r[i]) ? std::clamp(r[i], -4.0f, 4.0f) : 0.0f;
            peak = std::max({peak, std::fabs(l[i]), std::fabs(r[i])});
        }
        done += chunk;
    }
    peakDb_ = peak > 0.0f ? std::max(-90.0f, 20.0f * std::log10(peak)) : -90.0f;
}

} // namespace genie
