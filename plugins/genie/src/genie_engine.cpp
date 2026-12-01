#include "genie_engine.hpp"

#include "genie_breeder.hpp"

#include <algorithm>
#include <cmath>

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

} // namespace genie
