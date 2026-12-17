#pragma once

#include "skream_core.hpp"

namespace downspout::skream {

struct PresetDef {
    const char* name;
    Parameters  params;
};

namespace preset_detail {

// inputGain, cutoff, scream, resonance, mix, outputGain, track; CC routing is not part of a preset.
[[nodiscard]] inline Parameters filter(const float in, const float cutoff, const float scream, const float resonance,
                                       const float mix, const float out, const float track)
{
    Parameters p;
    p.inputGain = in;
    p.cutoff = cutoff;
    p.scream = scream;
    p.resonance = resonance;
    p.mix = mix;
    p.outputGain = out;
    p.track = track;
    p.growl = 0.0f;
    return p;
}

[[nodiscard]] inline Parameters growl(Parameters p, const float amount, const GrowlParameters& voice)
{
    p.growl = amount;
    p.voice = voice;
    return p;
}

}  // namespace preset_detail

// Growls first (the first is the default patch), then the plain scream filter, whose talking stage is off.
// Voice fields: from, to, rate, shape, perNote, throat, smash, size, sub.
inline const PresetDef kPresets[] = {
    { "Classic Growl",     Parameters {} },
    { "Yoi Yoi",           preset_detail::growl(preset_detail::filter( 0.0f, 85.0f, 46.5f, 100.0f, 100.0f, -6.0f, 0.0f), 100.0f, {25.0f, 100.0f, 7, 1, true, 30.0f, 80.0f, 0.0f, 80.0f}) },
    { "Talking Bass",      preset_detail::growl(preset_detail::filter( 0.0f, 80.0f, 40.0f,  80.0f, 100.0f, -6.0f, 0.0f), 100.0f, {8.0f, 72.0f, 3, 3, true, 25.0f, 60.0f, 0.0f, 85.0f}) },
    { "Monster Throat",    preset_detail::growl(preset_detail::filter( 3.0f, 80.0f, 46.5f, 100.0f, 100.0f, -6.0f, 0.0f), 100.0f, {70.0f, 10.0f, 3, 1, true, 95.0f, 80.0f, -6.0f, 80.0f}) },
    { "Robot Vowels",      preset_detail::growl(preset_detail::filter( 0.0f, 90.0f, 46.5f,  80.0f, 100.0f, -6.0f, 0.0f), 100.0f, {0.0f, 100.0f, 8, 5, false, 15.0f, 90.0f, 0.0f, 70.0f}) },
    { "Chainsaw",          preset_detail::growl(preset_detail::filter( 6.0f, 95.0f, 60.0f, 100.0f, 100.0f, -7.0f, 0.0f), 100.0f, {70.0f, 100.0f, 9, 4, false, 75.0f, 100.0f, 4.0f, 70.0f}) },
    { "Wobbly Bass",       preset_detail::growl(preset_detail::filter( 0.0f, 70.0f, 40.0f,  80.0f, 100.0f, -6.0f, 0.0f),  85.0f, {0.0f, 50.0f, 3, 0, false, 20.0f, 45.0f, -2.0f, 95.0f}) },
    { "Gremlin Scream",    preset_detail::growl(preset_detail::filter( 3.0f, 90.0f, 70.0f, 100.0f, 100.0f, -7.0f, 0.0f), 100.0f, {100.0f, 40.0f, 6, 3, true, 60.0f, 90.0f, 9.0f, 60.0f}) },
    { "Scream Filter",     preset_detail::filter( 0.0f, 85.0f, 46.5f, 100.0f, 100.0f,  -6.0f,  0.0f) },
    { "Scream Lead",       preset_detail::filter( 6.0f, 62.0f, 82.0f,  82.0f, 100.0f,  -9.0f,  0.0f) },
    { "Metallic Edge",     preset_detail::filter( 0.0f, 90.0f, 88.0f,  72.0f, 100.0f,  -7.0f,  0.0f) },
    { "Nasal Filter",      preset_detail::filter(-6.0f, 45.0f, 22.0f, 100.0f, 100.0f, -10.0f, 20.0f) },
    { "Tight Bite",        preset_detail::filter(10.0f, 76.0f, 50.0f,  42.0f, 100.0f, -12.0f,  0.0f) },
    { "Squelch",           preset_detail::filter( 0.0f, 94.0f, 86.0f,  65.0f, 100.0f,  -6.0f,  0.0f) },
    { "Subtle Saturation", preset_detail::filter(-8.0f, 78.0f,  5.0f,  32.0f,  72.0f,  -3.0f,  0.0f) },
    { "Feedback Drone",    preset_detail::filter(-3.0f, 48.0f, 44.0f, 100.0f, 100.0f, -14.0f, 35.0f) },
};

inline constexpr int kPresetCount = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));

}  // namespace downspout::skream
