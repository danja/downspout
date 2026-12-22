#include "paddy.hpp"
#include <numbers>

namespace paddy {
namespace {
constexpr double pi = std::numbers::pi;
double amplitude(double db) { return std::pow(10., db / 20); }
double clean(double x) { return std::abs(x) < 1e-18 ? 0 : x; }
}

void Engine::prepare(double sampleRate)
{
    sr = sampleRate;
    smoothing = -std::expm1(-1 / (.02 * sr));
    constexpr int lengths[] = {1493, 1747, 2017, 2381, 2683, 3001, 3319, 3767};
    for (unsigned i = 0; i < lines.size(); ++i)
        lines[i].data.resize(std::max(1L, std::lround(lengths[i] * sr / 48000)));
    updateRoom();
    reset();
}

void Engine::reset()
{
    voices = {};
    tails = {};
    pedal = {};
    for (auto& line : lines) {
        std::fill(line.data.begin(), line.data.end(), 0);
        line.low = 0;
        line.index = 0;
    }
    width = patch[Width] * .01;
    mix = patch[Space] * .01;
    gain = targetGain = amplitude(patch[Output]);
    peak = 0;
    patch[Peak] = -90;
    patch[Position] = patch[Voices] = 0;
}

void Engine::set(unsigned i, float v)
{
    if (i >= Voices)
        return;
    patch[i] = sanitize(i, v);
    if (i == Output)
        targetGain = amplitude(patch[i]);
    if (i == RoomDecay || i == Damping)
        updateRoom();
}

void Engine::updateRoom()
{
    damping = -std::expm1(-2 * pi * patch[Damping] / sr);
    for (auto& line : lines)
        line.feedback = envelope(line.data.size() / (sr * patch[RoomDecay]), 1);
}

Stereo Engine::room(Stereo dry)
{
    // Householder reflection: the feedback matrix preserves energy before losses.
    double sum = 0;
    for (auto& line : lines) {
        line.low = clean(line.low + damping * (line.data[line.index] - line.low));
        sum += line.low;
    }
    for (unsigned i = 0; i < lines.size(); ++i) {
        auto& line = lines[i];
        line.data[line.index] = .25 * (i % 2 ? dry.l : dry.r)
                              + line.feedback * (line.low - .25 * sum);
        if (++line.index == line.data.size())
            line.index = 0;
    }
    return {lines[0].low + lines[1].low - lines[2].low - lines[3].low,
            lines[4].low - lines[5].low + lines[6].low - lines[7].low};
}

void Engine::Voice::damp(double seconds, double sr)
{
    down = false;
    fading = true;
    fadeFactor = envelope(1 / (seconds * sr), 1);
    if (time < 0)
        accent = 0;
}

void Engine::start(int channel, int key, int velocity, bool held)
{
    auto slot = std::find_if(voices.begin(), voices.end(), [](const Voice& v) { return !v.serial; });
    if (slot == voices.end()) {
        slot = std::min_element(voices.begin(), voices.end(), [](const Voice& a, const Voice& b) {
            if (a.fading != b.fading)
                return a.fading;
            if (a.magnitude != b.magnitude)
                return a.magnitude < b.magnitude;
            return a.serial < b.serial;
        });
        auto& tail = tails[slot - voices.begin()];
        tail = *slot;
        tail.damp(.005, sr);
    }
    Voice& v = *slot;
    v = {};
    v.serial = ++sequence;
    v.channel = channel;
    v.key = key;
    v.down = v.held = held;
    v.rise = std::llround(sr * patch[Rise]);
    v.ring = std::llround(sr * patch[Ring]);
    v.time = -v.rise;
    const double strength = 1 - patch[Velocity] * .01 * (1 - velocity / 127.);
    v.accent = patch[Strike] * .01 * strength;
    const double brightness = 200 + patch[Hardness] * 160 * strength;
    v.cutoff = -std::expm1(-2 * pi * brightness / (4 * sr));
    const double fundamental = 440 * std::exp2((key + patch[Transpose] - 69.) / 12.);
    for (unsigned i = 0; i < bell.size(); ++i) {
        Mode& mode = v.modes[i];
        const unsigned level = HumLevel + 3 * (i / 2);
        const double centre = (bell[i].hz + bell[i ^ 1].hz) * .5;
        const double ratio = (centre + patch[Beating] * .01 * (bell[i].hz - centre))
                           / 2894.95 * std::exp2(patch[level + 1] / 1200.);
        const double freq = fundamental * ratio;
        const double rolloff = std::clamp((.48 - freq / sr) / .06, 0., 1.);
        if (rolloff == 0 || !patch[level])
            continue;
        const double tilt = (patch[Colour] + 6 * (strength - 1)) * std::max(0., std::log2(ratio));
        const double volume = patch[level] * .005 * std::pow(strength, 1.4)
                            * amplitude(std::min(24., tilt)) * rolloff;
        mode.gain = {volume, i % 2 ? volume : -volume};
        const double angle = 2 * pi * freq / sr;
        const double phase = .5 * pi * (1 - patch[Focus] * .01) * std::sin(13.78 * i);
        mode.crest = std::polar(1., phase);
        mode.wave = std::polar(1., phase + v.rise * angle);
        mode.step = std::polar(1., -angle);
        mode.rate = weight(i, patch[level + 2]);
        mode.decayFactor = envelope(1. / v.ring, mode.rate);
        // Re-anchor the reverse envelope every 64 samples to avoid underflow
        // over long rises. Very fast attacks use direct evaluation instead.
        if (v.rise && mode.rate / v.rise < .1)
            mode.attackFactor = envelope(-1. / v.rise, mode.rate);
    }
}

Stereo Engine::Voice::tick(double sr, double width)
{
    const bool rising = time < 0;
    const double onset = rising ? std::min(1., (time + rise) / std::min(.005 * sr, rise * .5)) : 1.;
    double mid = 0, side = 0;
    magnitude = 0;
    for (auto& m : modes) {
        if (!m.gain.l)
            continue;
        if (time == 0) {
            m.wave = m.crest;
            m.step = std::conj(m.step);
            m.level = 1;
        } else if (rising) {
            if (!fading) {
                if (time == -rise || time % 64 == 0 || m.attackFactor == 1) {
                    const double distance = -double(time) / rise * m.rate;
                    m.level = distance > 8 ? 0 : envelope(distance, 1);
                } else {
                    m.level *= m.attackFactor;
                }
            }
        } else {
            m.level = clean(m.level * m.decayFactor);
        }
        const double x = m.wave.real() * m.level;
        m.wave *= m.step;
        mid += x * m.gain.l;
        side += x * m.gain.r;
        magnitude += m.level * m.gain.l;
    }
    const double angle = width * pi / 4;
    mid *= std::cos(angle) * onset / std::numbers::sqrt2;
    side *= std::sin(angle) * onset / std::numbers::sqrt2;
    if (!rising && time < .015 * sr && accent > 0) {
        double pulse = 0;
        for (int j = 0; j < 4; ++j) {
            const double t = (time + .25 * j) / (.0003 * sr);
            const double contact = t < 1 ? std::pow(std::sin(pi * t), 1.5) : 0;
            filter += cutoff * (contact - filter);
            dc += (550 / sr) * (filter - dc);
            pulse += filter - dc;
        }
        mid += accent * .25 * pulse;
    }
    if (!rising || !fading)
        ++time;
    fade *= fadeFactor;
    magnitude *= fade;
    if (fade < .00001 || (time > .015 * sr && magnitude < .00001))
        serial = 0;
    return {(mid - side) * fade, (mid + side) * fade};
}

void Engine::audition() { start(0, 60, 100, false); }

void Engine::midi(int status, int key, int velocity)
{
    const int channel = status & 15;
    const int command = status & 240;
    if (command == 144 && velocity > 0) {
        start(channel, key, velocity, patch[Gate] > 0);
    } else if (command == 128 || command == 144) {
        Voice* first = nullptr;
        for (auto& v : voices)
            if (v.serial && v.down && v.key == key && v.channel == channel
                && (!first || v.serial < first->serial))
                first = &v;
        if (first) {
            first->down = false;
            if (!pedal[channel])
                first->damp(patch[Release], sr);
        }
    } else if (command == 176) {
        if (key == 120) {
            reset();
            return;
        }
        if (key == 64)
            pedal[channel] = velocity >= 64;
        for (auto& v : voices) {
            if (!v.serial || v.channel != channel || v.fading)
                continue;
            if (key == 123 || (key == 64 && !pedal[channel] && v.held && !v.down))
                v.damp(patch[Release], sr);
        }
    }
}

void Engine::render(float* left, float* right, unsigned frames)
{
    const double fall = std::exp(-1 / (.25 * sr));
    for (unsigned j = 0; j < frames; ++j) {
        width += smoothing * (patch[Width] * .01 - width);
        mix += smoothing * (patch[Space] * .01 - mix);
        gain += smoothing * (targetGain - gain);
        Stereo dry;
        for (auto& v : voices)
            if (v.serial)
                dry.add(v.tick(sr, width));
        for (auto& v : tails)
            if (v.serial)
                dry.add(v.tick(sr, width));
        Stereo wet = room(dry);
        left[j] = std::tanh(gain * ((1 - mix) * dry.l + mix * wet.l));
        right[j] = std::tanh(gain * ((1 - mix) * dry.r + mix * wet.r));
        peak = std::max({.00003, peak * fall, std::abs(double(left[j])), std::abs(double(right[j]))});
    }
    patch[Peak] = 20 * std::log10(std::max(.000031623, peak));
    patch[Voices] = patch[Position] = 0;
    std::uint64_t newest = 0;
    for (const auto& v : voices) {
        if (!v.serial)
            continue;
        ++patch[Voices];
        if (v.serial > newest) {
            newest = v.serial;
            patch[Position] = std::min(100., 100. * (v.rise + v.time) / (v.rise + v.ring));
        }
    }
}
} // namespace paddy
