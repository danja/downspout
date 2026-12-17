#include "skream_growl.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::skream {
namespace {

constexpr float kPi = 3.14159265358979f;

struct Svf { float a1, a2, a3, k; };

Svf svf(const float hz, const float q, const float sampleRate) noexcept
{
    const float g = std::tan(kPi * std::clamp(hz, 10.0f, sampleRate * 0.45f) / sampleRate);
    const float k = 1.0f / q;
    const float a1 = 1.0f / (1.0f + g * (g + k));
    return {a1, g * a1, g * g * a1, k};
}

struct SvfOut { float low, band, high; };  // band is normalised to unity gain at the centre

SvfOut tick(const Svf& c, std::array<float, 2>& s, const float x) noexcept
{
    const float v3 = x - s[1];
    const float v1 = c.a1 * s[0] + c.a2 * v3;
    const float v2 = s[1] + c.a2 * s[0] + c.a3 * v3;
    s[0] = 2.0f * v1 - s[0];
    s[1] = 2.0f * v2 - s[1];
    return {v2, c.k * v1, x - c.k * v1 - v2};
}

double logCosh(const double x) noexcept
{
    const double a = std::fabs(x);
    return a + std::log1p(std::exp(-2.0 * a)) - 0.69314718055994531;
}

// tanh with first-order antiderivative anti-aliasing.
float softClip(SoftClipState& s, const double x) noexcept
{
    const double f = logCosh(x);
    const double dx = x - s.x1;
    const double y = std::fabs(dx) < 1.0e-5 ? std::tanh(0.5 * (x + s.x1)) : (f - s.f1) / dx;
    s.x1 = x;
    s.f1 = f;
    return static_cast<float>(y);
}

float coefficient(const float seconds, const float sampleRate) noexcept { return std::exp(-1.0f / (seconds * sampleRate)); }

void follow(float& env, const float x, const float attack, const float release) noexcept
{
    const float a = std::fabs(x);
    env = a + (a > env ? attack : release) * (env - a);
}

// Bass-voice formants after the table in the Csound manual, for OO OH AH EH EE. Its levels (up to -40 dB for the
// upper formants) are a singer's; a growl needs the mouth heard over a wall of harmonics, so kLevel is far flatter.
constexpr float kFrequency[5][kFormantCount] = {
    {350.0f, 600.0f, 2400.0f, 2675.0f, 2950.0f},
    {400.0f, 750.0f, 2400.0f, 2600.0f, 2900.0f},
    {600.0f, 1040.0f, 2250.0f, 2450.0f, 2750.0f},
    {400.0f, 1620.0f, 2400.0f, 2800.0f, 3100.0f},
    {250.0f, 1750.0f, 2600.0f, 3050.0f, 3340.0f},
};
constexpr float kLevel[5][kFormantCount] = {
    {1.0f, 0.75f, 0.06f, 0.05f, 0.04f},
    {1.0f, 0.95f, 0.14f, 0.12f, 0.08f},
    {1.0f, 1.25f, 0.65f, 0.55f, 0.35f},
    {0.8f, 1.55f, 1.25f, 0.9f, 0.6f},
    {0.5f, 1.7f, 1.7f, 1.4f, 1.0f},
};
constexpr float kQ[kFormantCount] = {5.0f, 8.0f, 10.0f, 11.0f, 11.0f};

struct Place { int vowel; float fraction; };

Place placeOf(const float position) noexcept
{
    const float p = std::clamp(position, 0.0f, 1.0f) * 4.0f;
    const int v = std::min(static_cast<int>(p), 3);
    return {v, p - static_cast<float>(v)};
}

float hash01(std::int64_t n) noexcept
{
    auto h = static_cast<std::uint32_t>(n) * 2654435761u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    return static_cast<float>(h & 0xffffu) / 65535.0f;
}

}  // namespace

GrowlParameters clampGrowl(const GrowlParameters& p) noexcept
{
    const GrowlParameters def;
    const auto safe = [](const float v, const float lo, const float hi, const float d) {
        return std::isfinite(v) ? std::clamp(v, lo, hi) : d;
    };
    GrowlParameters out = p;
    out.from = safe(p.from, 0.0f, 100.0f, def.from);
    out.to = safe(p.to, 0.0f, 100.0f, def.to);
    out.rate = std::clamp(p.rate, 0, kGrowlRateCount - 1);
    out.shape = std::clamp(p.shape, 0, kGrowlShapeCount - 1);
    out.throat = safe(p.throat, 0.0f, 100.0f, def.throat);
    out.smash = safe(p.smash, 0.0f, 100.0f, def.smash);
    out.size = safe(p.size, -12.0f, 12.0f, def.size);
    out.sub = safe(p.sub, 0.0f, 100.0f, def.sub);
    return out;
}

float growlShape(const int shape, const double phase, const std::int64_t cycle) noexcept
{
    const float p = static_cast<float>(phase - std::floor(phase));
    switch (shape) {
    case 0: return 0.5f - 0.5f * std::cos(2.0f * kPi * p);
    case 1: return p;
    case 2: return 1.0f - p;
    case 3: return p < 0.15f ? p / 0.15f : std::pow(1.0f - (p - 0.15f) / 0.85f, 2.0f);
    case 4: return p < 0.5f ? 1.0f : 0.0f;
    default: return hash01(cycle);
    }
}

std::array<float, kFormantCount> growlFormants(const float position, const float size) noexcept
{
    const Place place = placeOf(position);
    const float shift = std::pow(2.0f, size / 12.0f);
    std::array<float, kFormantCount> hz {};
    for (std::size_t i = 0; i < hz.size(); ++i) {
        const float a = kFrequency[place.vowel][i], b = kFrequency[place.vowel + 1][i];
        hz[i] = a * std::pow(b / a, place.fraction) * shift;
    }
    return hz;
}

void processGrowl(GrowlState& state, const GrowlParameters& params, const float amount, const GrowlClock& clock,
                  const double quarters, const std::array<const float*, 2>& dry, const std::array<float*, 2>& wet,
                  const std::uint32_t frames, const double sampleRate) noexcept
{
    const float sr = static_cast<float>(sampleRate);

    // ---- Movement: one mouth for both channels ----
    float level = 0.0f;
    for (std::uint32_t i = 0; i < frames; ++i)
        level = std::max({level, std::fabs(dry[0][i]), std::fabs(dry[1][i])});
    const float n = static_cast<float>(frames);
    state.fast = std::max(level, state.fast * std::exp(-n / (0.030f * sr)));
    state.sinceOnset = std::min(state.sinceOnset + static_cast<int>(frames), 1 << 20);
    const bool onset = state.fast > 0.003f && state.fast > 1.8f * state.slow && state.sinceOnset > static_cast<int>(0.08f * sr);
    state.slow += (state.fast - state.slow) * (1.0f - std::exp(-n / (0.040f * sr)));

    const double period = kGrowlRateQuarters[static_cast<std::size_t>(params.rate)];
    if (params.perNote || !clock.playing) {
        if (params.perNote && (onset || state.noteOn)) {
            state.phase = 0.0;
            ++state.cycle;
        } else {
            state.phase += static_cast<double>(frames) * clock.bpm / (60.0 * sampleRate * period);
            if (state.phase >= 1.0) {
                state.phase -= std::floor(state.phase);
                ++state.cycle;
            }
        }
    } else {
        const double at = quarters / period;
        state.cycle = static_cast<std::int64_t>(std::floor(at));
        state.phase = at - std::floor(at);
    }
    if (onset)
        state.sinceOnset = 0;
    state.noteOn = false;

    const float move = growlShape(params.shape, state.phase, state.cycle);
    const float target = 0.01f * (params.from + (params.to - params.from) * move);
    // 4 ms: jumps in the movement are fast consonants, not clicks.
    state.position = state.started ? target + (state.position - target) * std::exp(-n / (0.004f * sr)) : target;
    state.started = true;

    const Place place = placeOf(state.position);
    const auto hz = growlFormants(state.position, params.size);
    std::array<Svf, kFormantCount> formant {};
    std::array<float, kFormantCount> gain {};
    for (std::size_t f = 0; f < formant.size(); ++f) {
        formant[f] = svf(hz[f], kQ[f], sr);
        const float g = kLevel[place.vowel][f] + (kLevel[place.vowel + 1][f] - kLevel[place.vowel][f]) * place.fraction;
        gain[f] = f % 2 == 0 ? g : -g;   // alternating signs keep the dips between neighbours deep
    }

    // ---- Audio ----
    const Svf split = svf(110.0f, 0.70710678f, sr);
    const Svf modLow = svf(160.0f, 0.70710678f, sr);
    const Svf tilt = svf(1800.0f, 0.70710678f, sr);
    const float attack = coefficient(0.0015f, sr), release = coefficient(0.060f, sr);
    const float bandRelease = coefficient(0.035f, sr);
    const float rattleSmooth = coefficient(0.0012f, sr);

    const float throat = params.throat * 0.01f;
    const float smash = params.smash * 0.01f;
    const float fmDepth = throat * throat * 0.0011f * sr;
    const float centre = 0.0013f * sr;
    const float rattle = std::max(0.0f, throat - 0.5f) * 1.7f;
    const float drive = 6.0f + 16.0f * amount;
    const float emphasis = sr / (2.0f * kPi * 450.0f);  // +6 dB/octave above 450 Hz: evens out the pulse's own slope
    const float subGain = params.sub * 0.0125f;

    for (std::size_t ch = 0; ch < 2; ++ch) {
        GrowlChannel& c = state.channels[ch];
        for (std::uint32_t i = 0; i < frames; ++i) {
            const float x = wet[ch][i];
            const float low = tick(split, c.split[1], tick(split, c.split[0], x).low).low;
            const float high = tick(split, c.split[3], tick(split, c.split[2], x).high).high;
            const float sub = tick(split, c.subFilter[1], tick(split, c.subFilter[0], dry[ch][i]).low).low;

            // The note's own fundamental modulates the delay: FM whose sidebands stay in tune.
            const float mod = tick(modLow, c.modFilter[1], tick(modLow, c.modFilter[0], dry[ch][i]).low).low;
            follow(c.modEnv, mod, attack, release);
            const float m = std::clamp(mod / (c.modEnv + 1.0e-4f), -1.0f, 1.0f);
            if (!c.modHigh && m > 0.3f) {
                c.modHigh = true;
                c.flip = !c.flip;   // once per cycle, so the rattle is an octave down
            } else if (c.modHigh && m < -0.3f) {
                c.modHigh = false;
            }
            const float flipTo = c.flip ? 1.0f : 0.0f;
            c.rattle = flipTo + rattleSmooth * (c.rattle - flipTo);

            c.delay[c.write % kGrowlDelay] = x * 0.35f + high;   // some low keeps a pure sine growling
            const float at = std::clamp(centre + fmDepth * m, 1.0f, static_cast<float>(kGrowlDelay - 4));
            const auto whole = static_cast<std::uint32_t>(at);
            const float frac = at - static_cast<float>(whole);
            const float d0 = c.delay[(c.write - whole) % kGrowlDelay];
            const float d1 = c.delay[(c.write - whole - 1) % kGrowlDelay];
            ++c.write;
            const float voiced = d0 + (d1 - d0) * frac;

            // Level-independent drive into an uneven pulse: every harmonic present, whatever came in.
            follow(c.env, voiced, attack, release);
            const float norm = voiced / (c.env + 1.0e-3f);
            const float pulse = softClip(c.drive1, static_cast<double>(drive) * (norm - 0.3)) * (1.0f - rattle * c.rattle);

            const float bright = pulse + emphasis * (pulse - c.lastPulse);
            c.lastPulse = pulse;

            float bank = 0.0f;
            for (std::size_t f = 0; f < formant.size(); ++f)
                bank += gain[f] * tick(formant[f], c.formants[f], bright).band;
            bank += 0.035f * bright;   // breath between the formants

            // Second drive, again level-independent, so every vowel snarls equally.
            follow(c.bankEnv, bank, attack, release);
            const float snarl = softClip(c.drive2, (1.5 + 2.5 * amount) * bank / (c.bankEnv + 0.02f));

            // Two bands pulled towards one level from both sides.
            const float body = tick(tilt, c.tiltLow, snarl).low;
            const float edge = snarl - body;
            follow(c.lowEnv, body, attack, bandRelease);
            follow(c.highEnv, edge, attack, bandRelease);
            const float bodyGain = std::pow(0.55f / std::max(c.lowEnv, 0.03f), 0.75f * smash);
            const float edgeGain = std::pow(0.60f / std::max(c.highEnv, 0.03f), 0.75f * smash);
            const float mixed = body * bodyGain + edge * edgeGain;

            // The input's own level comes back, less of it the harder the smash; silence stays silent.
            const float in = std::min(c.env, 1.0f);
            const float gate = in / (in + 0.004f);
            const float out = 0.8f * std::tanh(mixed) * std::pow(in + 1.0e-6f, 0.8f * (1.0f - smash)) * gate * gate;

            wet[ch][i] = low + (sub * subGain - low) * amount + high + (out - high) * amount;
        }
        for (auto& s : c.split) for (float& v : s) if (std::fabs(v) < 1.0e-9f) v = 0.0f;
        for (auto& s : c.subFilter) for (float& v : s) if (std::fabs(v) < 1.0e-9f) v = 0.0f;
        for (auto& s : c.modFilter) for (float& v : s) if (std::fabs(v) < 1.0e-9f) v = 0.0f;
        for (auto& s : c.formants) for (float& v : s) if (std::fabs(v) < 1.0e-9f) v = 0.0f;
        for (float* v : {&c.env, &c.modEnv, &c.bankEnv, &c.lowEnv, &c.highEnv, &c.rattle}) if (*v < 1.0e-9f) *v = 0.0f;
    }
}

}  // namespace downspout::skream
