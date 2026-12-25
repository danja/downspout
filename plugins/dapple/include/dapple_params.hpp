#pragma once

#include "dapple_pattern.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace downspout::dapple {

inline constexpr std::uint32_t kShownHarmonics = 24;   // of the newest voice, reported to the panel

// Parameter indices are stable: never reorder, only append.
enum ParameterIndex : std::uint32_t {
    kHarmonic = 0, kDrive, kFocus, kEdge, kUnrest, kRate, kWidth, kAsymmetry, kDrift,
    kBloom, kSeed, kAttack, kDecay, kSustain, kRelease, kEnvDrive, kVelocity, kBendRange, kLevel,
    kControlCount,
    // Read-only outputs: how many voices sound, then the newest voice's harmonics as (re, im) pairs.
    kVoicesOut = kControlCount,
    kFirstHarmonicOut,
    kParameterCount = kFirstHarmonicOut + 2 * kShownHarmonics
};

struct ParameterSpec {
    const char* symbol;
    const char* name;
    const char* unit;
    float minimum, maximum, defaultValue;
    bool logarithmic;
    bool integer;
};

inline constexpr std::array<ParameterSpec, kControlCount> kParameterSpecs = {{
    {"harmonic",   "Harmonic",     "",   1.0f,   16.0f,   5.0f,   true,  false},
    {"drive",      "Drive",        "",  -1.0f,   3.0f,    0.5f,   false, false},
    {"focus",      "Focus",        "",   0.0f,   2.0f,    1.2f,   false, false},
    {"edge",       "Edge",         "",   0.0f,   6.0f,    1.5f,   false, false},
    {"unrest",     "Unrest",       "",   0.0f,   4.0f,    2.0f,   false, false},
    {"rate",       "Rate",         "/s", 0.5f,   200.0f,  12.0f,  true,  false},
    {"width",      "Width",        "",   0.3f,   8.0f,    2.5f,   true,  false},
    {"asymmetry",  "Asymmetry",    "",   0.0f,   3.0f,    0.4f,   false, false},
    {"drift",      "Drift",        "",   0.0f,   1.0f,    0.0f,   false, false},
    {"bloom",      "Bloom",        "",   0.0f,   1.0f,    0.3f,   false, false},
    {"seed",       "Seed",         "",   0.0f,   99.0f,   1.0f,   false, true },
    {"attack",     "Attack",       "ms", 1.0f,   5000.0f, 10.0f,  true,  false},
    {"decay",      "Decay",        "ms", 5.0f,   10000.0f,600.0f, true,  false},
    {"sustain",    "Sustain",      "",   0.0f,   1.0f,    0.8f,   false, false},
    {"release",    "Release",      "ms", 5.0f,   10000.0f,300.0f, true,  false},
    {"env_drive",  "Env to Drive", "",  -2.0f,   2.0f,    0.0f,   false, false},
    {"velocity",   "Velocity",     "",   0.0f,   1.0f,    0.6f,   false, false},
    {"bend_range", "Bend Range",   "st", 0.0f,   24.0f,   2.0f,   false, true },
    {"level",      "Level",        "",   0.0f,   1.0f,    0.7f,   false, false},
}};

using Controls = std::array<float, kControlCount>;

[[nodiscard]] constexpr Controls defaultControls() noexcept
{
    Controls c {};
    for (std::size_t i = 0; i < c.size(); ++i) c[i] = kParameterSpecs[i].defaultValue;
    return c;
}

[[nodiscard]] inline float clampControl(const std::uint32_t index, const float value) noexcept
{
    const auto& s = kParameterSpecs[index];
    if (!std::isfinite(value)) return s.defaultValue;
    const float v = std::clamp(value, s.minimum, s.maximum);
    return s.integer ? std::round(v) : v;
}

// The pattern settings for a set of controls. `envelope` (0-1) moves Drive by Env to Drive.
[[nodiscard]] inline Settings settingsFor(const Controls& c, const double envelope) noexcept
{
    Settings s;
    s.harmonic  = c[kHarmonic];
    s.drive     = std::clamp(static_cast<double>(c[kDrive]) + static_cast<double>(c[kEnvDrive]) * envelope, -3.0, 4.0);
    s.width     = c[kWidth];
    s.asymmetry = c[kAsymmetry];
    s.rate      = c[kRate];
    s.drift     = 0.03 * static_cast<double>(c[kDrift]) * static_cast<double>(c[kDrift]);
    s.focus     = c[kFocus];
    s.edge      = c[kEdge];
    s.unrest    = c[kUnrest];
    return s;
}

// The size of the starting pattern: 1 (as large as a grown one) at Bloom 0, a two-thousandth at Bloom 1.
[[nodiscard]] inline double startLevel(const double bloom) noexcept
{
    return std::pow(10.0, -3.3 * std::clamp(bloom, 0.0, 1.0));
}

struct Preset {
    const char* name;
    Controls values;
};

// The first is the defaults; the others are the prototype's presets with an envelope each. Order follows ParameterIndex.
inline constexpr std::array<Preset, 8> kPresets = {{
    {"Dapple",  defaultControls()},
    //            harm  drive   focus edge  unrest rate  width asym  drift  bloom seed  A      D        S     R        env   vel   bend level
    {"Bloom",   {6.0f,  0.4f,   0.8f, 1.0f, 0.0f, 8.0f,  2.0f, 0.5f, 0.0f,  0.7f, 6.0f, 5.0f,  1000.0f, 1.0f, 900.0f,  0.0f, 0.6f, 2.0f, 0.7f}},
    {"Talker",  {7.4f,  0.3f,   1.9f, 1.6f, 2.4f, 20.0f, 0.9f, 0.45f,0.0f,  0.4f, 6.0f,8.0f,  600.0f,  0.9f, 200.0f,  0.0f, 0.6f, 2.0f, 0.7f}},
    {"Wobble",  {1.9f,  1.0f,   1.9f, 2.2f, 2.9f, 20.0f, 5.6f, 0.14f,0.0f,  0.4f, 1.0f,5.0f,  600.0f,  0.9f, 200.0f,  0.0f, 0.6f, 2.0f, 0.7f}},
    {"Swarm",   {12.6f, 0.95f,  1.4f, 3.0f, 3.0f, 8.0f,  5.5f, 1.2f, 0.0f,  0.4f, 3.0f,60.0f, 1000.0f, 0.9f, 1200.0f, 0.0f, 0.6f, 2.0f, 0.7f}},
    {"Shimmer", {4.0f,  0.8f,   1.0f, 2.0f, 0.0f, 20.0f, 3.0f, 0.6f, 0.316f,0.4f, 2.0f, 200.0f,1000.0f, 0.9f, 2000.0f, 0.0f, 0.6f, 2.0f, 0.7f}},
    {"Merge",   {5.0f,  1.5f,   0.5f, 3.0f, 0.0f, 20.0f, 1.0f, 0.5f, 0.0f,  0.4f, 16.0f,10.0f, 1000.0f, 0.9f, 600.0f,  0.0f, 0.6f, 2.0f, 0.7f}},
    {"Pluck",   {5.0f, -0.15f,  0.1f, 3.0f, 0.0f, 15.0f, 6.0f, 0.3f, 0.0f,  0.0f, 1.0f, 1.0f,  1500.0f, 1.0f, 150.0f,  0.0f, 0.6f, 2.0f, 0.7f}},
}};

}  // namespace downspout::dapple
