#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace paddy {
enum Param {
    Rise,
    Ring,
    Focus,
    Strike,
    Hardness,
    Colour,
    Beating,
    Width,
    Space,
    RoomDecay,
    Damping,
    Release,
    Output,
    Transpose,
    Velocity,
    Gate,
    HumLevel,
    HumTune,
    HumDecay,
    PrimeLevel,
    PrimeTune,
    PrimeDecay,
    TierceLevel,
    TierceTune,
    TierceDecay,
    QuintLevel,
    QuintTune,
    QuintDecay,
    NominalLevel,
    NominalTune,
    NominalDecay,
    Audition,
    Voices,
    Peak,
    Position,
    Count
};

struct Spec {
    const char* name;
    const char* symbol;
    const char* unit;
    float minimum, maximum, initial;
    bool integer = false;
    bool logarithmic = false;
};
inline constexpr std::array<Spec, Count> specs {{
    {"Rise", "rise", "s", 0, 32, 3},
    {"Ring", "ring", "s", 0.05, 90, 9, false, true},
    {"Focus", "focus", "%", 0, 100, 65},
    {"Strike", "strike", "%", 0, 300, 25},
    {"Hardness", "hardness", "%", 0, 100, 60},
    {"Colour", "colour", "dB/oct", -36, 24, -3},
    {"Beating", "beating", "%", 0, 1200, 100},
    {"Width", "width", "%", 0, 100, 65},
    {"Space", "space", "%", 0, 100, 18},
    {"Room decay", "room_decay", "s", 0.1, 60, 4, false, true},
    {"Damping", "damping", "Hz", 200, 18000, 4000, false, true},
    {"Release", "release", "s", 0.01, 30, 1.5, false, true},
    {"Output", "output", "dB", -60, 12, -12},
    {"Transpose", "transpose", "st", -48, 48, 0, true},
    {"Velocity", "velocity", "%", 0, 100, 100},
    {"Gate", "gate", "", 0, 1, 0, true},
    {"Hum level", "hum_level", "%", 0, 400, 60},
    {"Hum tune", "hum_tune", "ct", -2400, 2400, 0},
    {"Hum decay", "hum_decay", "%", 1, 800, 100, false, true},
    {"Prime level", "prime_level", "%", 0, 400, 100},
    {"Prime tune", "prime_tune", "ct", -2400, 2400, 0},
    {"Prime decay", "prime_decay", "%", 1, 800, 100, false, true},
    {"Tierce level", "tierce_level", "%", 0, 400, 38},
    {"Tierce tune", "tierce_tune", "ct", -2400, 2400, 0},
    {"Tierce decay", "tierce_decay", "%", 1, 800, 100, false, true},
    {"Quint level", "quint_level", "%", 0, 400, 23},
    {"Quint tune", "quint_tune", "ct", -2400, 2400, 0},
    {"Quint decay", "quint_decay", "%", 1, 800, 100, false, true},
    {"Nominal level", "nominal_level", "%", 0, 400, 32},
    {"Nominal tune", "nominal_tune", "ct", -2400, 2400, 0},
    {"Nominal decay", "nominal_decay", "%", 1, 800, 100, false, true},
    {"Audition", "audition", "", 0, 65535, 0, true},
    {"Voices", "voices", "", 0, 16, 0, true},
    {"Peak", "peak", "dB", -90, 0, -90},
    {"Position", "position", "%", 0, 100, 0},
}};

using Patch = std::array<float, Count>;
inline Patch defaults()
{
    Patch values{};
    for (unsigned i = 0; i < Count; ++i)
        values[i] = specs[i].initial;
    return values;
}

inline float sanitize(unsigned i, float v)
{
    const auto& s = specs[i];
    if (!std::isfinite(v))
        return s.initial;
    v = std::clamp(v, s.minimum, s.maximum);
    return s.integer ? std::round(v) : v;
}
} // namespace paddy
