#pragma once

// Genie host parameters (portable: shared by the DPF wrapper, the UI and the tests).
//
// Performance controls are ordinary automatable parameters and are the truth for live
// playing; a .genie preset carries them in its "performance" block, which the UI writes
// from these values on Save and commits back into them on Load. Distance and Target are
// panel settings stored as parameters so the host saves them. The rest are read-only
// outputs, the only reliable DSP -> UI channel through DPF's VST3 bridge.
//
// Breeding needs no request counters: the UI owns it and sends the chosen sound and each
// preview to the DSP as state (keys below).

#include "genie_instrument.hpp"

#include <cstdint>

namespace genie {

enum ParamId : std::uint32_t {
    kParamOutput = 0,
    kParamAttack,
    kParamDecay,
    kParamSustain,
    kParamRelease,
    kParamLoudness,
    kParamVelocity,
    kParamTune,
    kParamBendRange,
    kParamGlide,
    kParamVoices,
    kParamDistance,
    kParamTarget,
    kParamDryWet,          // 0 = dry (pass-through), 1 = fully wet; effect mode only
    // outputs
    kParamSoundStatus,     // SoundStatus
    kParamPreviewPlaying,  // 0/1
    kParamActiveVoices,
    kParamOutputPeakDb,
    kParamCount
};

enum SoundStatus { kSoundDefault = 0, kSoundLoaded = 1, kSoundError = 2 };

struct ParamSpec {
    const char* name;
    const char* symbol;
    const char* unit;
    float minimum, maximum, defaultValue;
    bool integer, logarithmic, output;
};

inline constexpr ParamSpec kParamSpecs[kParamCount] = {
    {"Output", "output", "dB", -60.0f, 12.0f, -6.0f, false, false, false},
    {"Attack", "attack", "ms", 1.0f, 2000.0f, 40.0f, false, true, false},
    {"Decay", "decay", "ms", 1.0f, 4000.0f, 200.0f, false, true, false},
    {"Sustain", "sustain", "", 0.0f, 1.0f, 0.8f, false, false, false},
    {"Release", "release", "ms", 5.0f, 5000.0f, 250.0f, false, true, false},
    {"Loudness", "loudness", "dB", -40.0f, 0.0f, -10.0f, false, false, false},
    {"Velocity", "velocity", "", 0.0f, 1.0f, 0.6f, false, false, false},
    {"Tune", "tune", "ct", -100.0f, 100.0f, 0.0f, false, false, false},
    {"Bend range", "bend_range", "st", 0.0f, 24.0f, 2.0f, true, false, false},
    {"Glide", "glide", "ms", 0.0f, 2000.0f, 0.0f, false, false, false},
    {"Voices", "voices", "", 1.0f, 8.0f, 6.0f, true, false, false},
    {"Distance", "distance", "", 0.0f, 1.0f, 0.5f, false, false, false},
    {"Target", "target", "", 0.0f, 1.0f, 0.0f, true, false, false},
    {"Dry/Wet", "dry_wet", "", 0.0f, 1.0f, 0.5f, false, false, false},
    {"Sound status", "sound_status", "", 0.0f, 2.0f, 0.0f, true, false, true},
    {"Preview playing", "preview_playing", "", 0.0f, 1.0f, 0.0f, true, false, true},
    {"Active voices", "active_voices", "", 0.0f, 8.0f, 0.0f, true, false, true},
    {"Output peak", "output_peak", "dB", -90.0f, 6.0f, -90.0f, false, false, true},
};

// State keys. "sound": the live genome's .genie JSON (empty: the default starter).
// "session": the UI's breeding session (opaque to the DSP). "preview": transient; a
// "<nonce>\n<genome JSON>" request to play the probe phrase once (never saved).
inline constexpr const char* kStateSound = "sound";
inline constexpr const char* kStateSession = "session";
inline constexpr const char* kStatePreview = "preview";

// Performance parameters <-> InstrumentParams (values in parameter order kParamOutput..kParamVoices).
inline InstrumentParams performanceFromParams(const float* v)
{
    InstrumentParams p;
    p.outputDb = v[kParamOutput];
    p.attackMs = v[kParamAttack];
    p.decayMs = v[kParamDecay];
    p.sustain = v[kParamSustain];
    p.releaseMs = v[kParamRelease];
    p.loudnessDb = v[kParamLoudness];
    p.velocitySens = v[kParamVelocity];
    p.tuneCents = v[kParamTune];
    p.bendRange = v[kParamBendRange];
    p.glideMs = v[kParamGlide];
    p.voices = static_cast<int>(v[kParamVoices] + 0.5f);
    return p;
}

inline void paramsFromPerformance(const InstrumentParams& p, float* v)
{
    v[kParamOutput] = p.outputDb;
    v[kParamAttack] = p.attackMs;
    v[kParamDecay] = p.decayMs;
    v[kParamSustain] = p.sustain;
    v[kParamRelease] = p.releaseMs;
    v[kParamLoudness] = p.loudnessDb;
    v[kParamVelocity] = p.velocitySens;
    v[kParamTune] = p.tuneCents;
    v[kParamBendRange] = p.bendRange;
    v[kParamGlide] = p.glideMs;
    v[kParamVoices] = static_cast<float>(p.voices);
}

} // namespace genie
