#include "dapple_engine.hpp"

#include "dapple_fft.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::dapple {

namespace {

constexpr double kVoiceGain = 0.45;
constexpr double kSilence = 1e-4;   // an envelope below this in release is over

const RealFft<kTable>& tableFft()
{
    static const RealFft<kTable> instance;
    return instance;
}

// Louder settings are turned down so that Drive and Asymmetry change the sound more than the volume.
double evenOut(const Controls& c) noexcept
{
    const double drive = std::max(0.0, static_cast<double>(c[kDrive]));
    const double asymmetry = c[kAsymmetry];
    return 1.0 / std::sqrt(1.0 + drive + 0.25 * asymmetry * asymmetry);
}

double cubic(const float* t, const double x) noexcept   // t[-1..2] around 0..1, Catmull-Rom
{
    const double a = t[-1], b = t[0], c = t[1], d = t[2];
    return b + 0.5 * x * (c - a + x * (2.0 * a - 5.0 * b + 4.0 * c - d + x * (3.0 * (b - c) + d - a)));
}

}  // namespace

double Envelope::next(const Rates& r) noexcept
{
    switch (stage_) {
    case Stage::Off:
        return 0.0;
    case Stage::Attack:
        value_ += r.attack;
        if (value_ >= 1.0) {
            value_ = 1.0;
            stage_ = Stage::Decay;
        }
        break;
    case Stage::Decay:
        value_ = r.sustain + (value_ - r.sustain) * r.decay;
        break;
    case Stage::Release:
        value_ *= r.release;
        if (value_ < kSilence) stop();
        break;
    }
    return value_;
}

Engine::Engine()
{
    // Build the shared tables here rather than on the audio thread.
    (void) tableFft();
    Pattern warm;
    warm.start(1, 0.1);
    warm.advance({}, 0.001, 1);
    setSampleRate(48000.0);
}

void Engine::setSampleRate(const double sampleRate) noexcept
{
    sampleRate_ = std::isfinite(sampleRate) && sampleRate >= 8000.0 ? sampleRate : 48000.0;
    frameLength_ = static_cast<std::uint32_t>(std::lround(sampleRate_ / kFramesPerSecond));
    tailDecay_ = std::exp(-1.0 / (0.002 * sampleRate_));
    levelGlide_ = 1.0 - std::exp(-1.0 / (0.01 * sampleRate_));
    updateRates();
    reset();
}

void Engine::setControl(const std::uint32_t index, const float value) noexcept
{
    if (index >= kControlCount) return;
    controls_[index] = clampControl(index, value);
    updateRates();
}

void Engine::updateRates() noexcept
{
    const auto fall = [this](const double ms) { return std::pow(10.0, -3.0 / (ms * 0.001 * sampleRate_)); };
    rates_.attack = 1.0 / (controls_[kAttack] * 0.001 * sampleRate_);
    rates_.decay = fall(controls_[kDecay]);
    rates_.sustain = controls_[kSustain];
    rates_.release = fall(controls_[kRelease]);
}

void Engine::reset() noexcept
{
    for (auto& v : voices_) {
        v.envelope.stop();
        v.pattern.clear();
        v.last = v.tail = 0.0;
        v.note = -1;
        v.held = v.pedalled = false;
    }
    bend_.fill(0.0);
    pedal_.fill(false);
    level_ = controls_[kLevel] * evenOut(controls_);
    counter_ = noteCount_ = 0;
    newest_ = 0;
}

int Engine::activeVoices() const noexcept
{
    int n = 0;
    for (const auto& v : voices_) n += v.envelope.stage() != Envelope::Stage::Off;
    return n;
}

const Spectrum& Engine::shownSpectrum() const noexcept
{
    int best = newest_;
    std::uint64_t age = 0;
    for (int i = 0; i < kVoices; ++i) {
        const auto& v = voices_[static_cast<std::size_t>(i)];
        if (v.envelope.stage() != Envelope::Stage::Off && v.age >= age) {
            age = v.age;
            best = i;
        }
    }
    return voices_[static_cast<std::size_t>(best)].pattern.spectrum();
}

double Engine::frequency(const Voice& v) const noexcept
{
    const double semitones = v.note - 69 + bend_[static_cast<std::size_t>(v.channel)] * controls_[kBendRange];
    return std::min(440.0 * std::exp2(semitones / 12.0), 0.45 * sampleRate_);
}

void Engine::draw(const Voice& v, std::array<float, kTable + 3>& table) const noexcept
{
    // Harmonics above the limit are left out; the last one fades, so a bend cannot switch one on suddenly.
    const double limit = 0.47 * sampleRate_ / frequency(v);
    Spectrum shown = v.pattern.spectrum();
    for (std::size_t h = 1; h <= kHarmonics; ++h) shown[h] *= std::clamp(limit - static_cast<double>(h), 0.0, 1.0);
    std::array<double, kTable> cycle;
    tableFft().inverse(shown.data(), shown.size(), cycle.data());
    for (std::size_t i = 0; i < kTable; ++i) table[i + 1] = static_cast<float>(cycle[i]);
    table[0] = table[kTable];
    table[kTable + 1] = table[1];
    table[kTable + 2] = table[2];
}

void Engine::noteOn(const int channel, const int note, const int velocity) noexcept
{
    // The same key again reuses its voice; otherwise a free voice, then the oldest released one, then the oldest.
    Voice* chosen = nullptr;
    for (auto& v : voices_)
        if (v.envelope.stage() != Envelope::Stage::Off && v.note == note && v.channel == channel) chosen = &v;
    const auto oldest = [&](const auto& accept) {
        for (auto& v : voices_)
            if (accept(v) && (chosen == nullptr || v.age < chosen->age)) chosen = &v;
    };
    if (chosen == nullptr) oldest([](const Voice& v) { return v.envelope.stage() == Envelope::Stage::Off; });
    if (chosen == nullptr) oldest([](const Voice& v) { return v.envelope.stage() == Envelope::Stage::Release; });
    if (chosen == nullptr) oldest([](const Voice&) { return true; });

    Voice& v = *chosen;
    v.tail += v.last;   // whatever was sounding fades over a few milliseconds
    v.last = 0.0;
    v.note = note;
    v.channel = channel;
    v.held = true;
    v.pedalled = false;
    v.age = ++counter_;
    v.phase = 0.0;
    newest_ = static_cast<int>(&v - voices_.data());

    // Softer notes are quieter and start from a smaller pattern, so they bloom more slowly.
    const double softness = controls_[kVelocity] * (1.0 - velocity / 127.0);
    v.gain = (1.0 - softness) * (1.0 - softness);
    ++noteCount_;
    const auto seed = static_cast<std::uint64_t>(controls_[kSeed]);
    v.pattern.start(seed != 0 ? seed : 1000 + noteCount_, startLevel(controls_[kBloom] + 0.4 * softness));
    v.envelope.start();
    v.current = 0;
    draw(v, v.tables[1]);   // becomes the table being left at the first pattern step
    v.untilFrame = 0;
}

void Engine::noteOff(const int channel, const int note) noexcept
{
    for (auto& v : voices_) {
        if (!v.held || v.note != note || v.channel != channel) continue;
        v.held = false;
        if (pedal_[static_cast<std::size_t>(channel)])
            v.pedalled = true;
        else
            v.envelope.release();
    }
}

void Engine::handle(const MidiEvent& e) noexcept
{
    const int channel = e.channel & 15;
    const auto c = static_cast<std::size_t>(channel);
    switch (e.type) {
    case MidiEvent::Type::NoteOn:
        if (e.data2 > 0) noteOn(channel, e.data1 & 127, e.data2 & 127);
        else noteOff(channel, e.data1 & 127);
        break;
    case MidiEvent::Type::NoteOff:
        noteOff(channel, e.data1 & 127);
        break;
    case MidiEvent::Type::PitchBend:
        bend_[c] = std::clamp(e.bend / 8192.0, -1.0, 1.0);
        break;
    case MidiEvent::Type::Controller:
        if (e.data1 == 64) {
            pedal_[c] = e.data2 >= 64;
        } else if (e.data1 == 121) {
            pedal_[c] = false;
            bend_[c] = 0.0;
        } else if (e.data1 == 123 || e.data1 == 120) {
            pedal_[c] = false;
            for (auto& v : voices_) {
                if (v.channel != channel || v.envelope.stage() == Envelope::Stage::Off) continue;
                v.held = v.pedalled = false;
                if (e.data1 == 123) {
                    v.envelope.release();
                } else {
                    v.envelope.stop();
                    v.tail += v.last;
                    v.last = 0.0;
                }
            }
        }
        if (!pedal_[c])
            for (auto& v : voices_)
                if (v.pedalled && v.channel == channel) {
                    v.pedalled = false;
                    v.envelope.release();
                }
        break;
    }
}

void Engine::renderVoice(Voice& v, float* out, const std::uint32_t frames) noexcept
{
    const bool sounding = v.envelope.stage() != Envelope::Stage::Off;
    if (!sounding && v.tail == 0.0) return;
    const double step = sounding ? frequency(v) / sampleRate_ : 0.0;
    const double gain = kVoiceGain * v.gain;
    for (std::uint32_t i = 0; i < frames; ++i) {
        double sample = 0.0;
        if (v.envelope.stage() != Envelope::Stage::Off) {
            if (v.untilFrame == 0) {
                const Settings s = settingsFor(controls_, v.envelope.value());
                const double seconds = frameLength_ / sampleRate_;
                v.pattern.advance(s, seconds, substepsFor(s, seconds));
                v.current ^= 1;
                draw(v, v.tables[static_cast<std::size_t>(v.current ^ 1)]);
                v.untilFrame = frameLength_;
            }
            const double mix = 1.0 - static_cast<double>(v.untilFrame) / frameLength_;
            --v.untilFrame;
            const double at = v.phase * static_cast<double>(kTable);
            const auto index = std::min(static_cast<std::size_t>(at), kTable - 1);
            const double part = at - static_cast<double>(index);
            const auto& from = v.tables[static_cast<std::size_t>(v.current)];
            const auto& to = v.tables[static_cast<std::size_t>(v.current ^ 1)];
            const double a = cubic(&from[index + 1], part), b = cubic(&to[index + 1], part);
            sample = (a + (b - a) * mix) * v.envelope.next(rates_) * gain;
            v.phase += step;
            if (v.phase >= 1.0) v.phase -= 1.0;
        }
        v.last = sample;
        out[i] += static_cast<float>(sample + v.tail);
        v.tail *= tailDecay_;
        if (std::fabs(v.tail) < 1e-7) v.tail = 0.0;
    }
    if (v.envelope.stage() == Envelope::Stage::Off) {
        v.held = v.pedalled = false;
        v.last = 0.0;
    }
}

void Engine::process(float* left, float* right, const std::uint32_t frames, const MidiEvent* events, const std::uint32_t eventCount) noexcept
{
    std::fill(left, left + frames, 0.0f);
    std::uint32_t done = 0, next = 0;
    while (done < frames || next < eventCount) {
        while (next < eventCount && (events[next].frame <= done || done >= frames)) handle(events[next++]);
        if (done >= frames) break;
        const std::uint32_t until = next < eventCount ? std::min(events[next].frame, frames) : frames;
        for (auto& v : voices_) renderVoice(v, left + done, until - done);
        done = until;
    }
    const double target = controls_[kLevel] * evenOut(controls_);
    for (std::uint32_t i = 0; i < frames; ++i) {
        level_ += (target - level_) * levelGlide_;
        left[i] = right[i] = static_cast<float>(left[i] * level_);
    }
}

}  // namespace downspout::dapple
