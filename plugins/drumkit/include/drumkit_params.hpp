#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>

namespace downspout::drumkit {

struct ParameterSpec {
    const char* name;
    const char* symbol;
    float minimum;
    float maximum;
    float defaultValue;
    bool boolean;
    bool output = false;
};

enum ParameterId : std::uint32_t {
    kParamKickPitch = 0,
    kParamKickDecay,
    kParamKickDrive,
    kParamKickPunch,
    kParamKickLevel,
    kParamSnareTone,
    kParamSnareSnap,
    kParamSnareLevel,
    kParamClapDensity,
    kParamClapTone,
    kParamClapLevel,
    kParamTom1Pitch,
    kParamTom1Decay,
    kParamTom1Level,
    kParamTom2Pitch,
    kParamTom2Decay,
    kParamTom2Level,
    kParamClosedHHBrightness,
    kParamClosedHHDecay,
    kParamClosedHHLevel,
    kParamOpenHHBrightness,
    kParamOpenHHDecay,
    kParamOpenHHLevel,
    kParamCrashBrightness,
    kParamCrashDecay,
    kParamCrashLevel,
    kParamCowbellTone,
    kParamCowbellDecay,
    kParamCowbellLevel,
    kParamClaveTone,
    kParamClaveDecay,
    kParamClaveLevel,
    kParamBashSize,
    kParamBashSpread,
    kParamBashDecay,
    kParamBashDrive,
    kParamBashNoise,
    kParamBashEdge,
    kParamBashLevel,
    kParamBitCrush,
    kParamMasterDrive,
    kParamMasterReverb,
    kParamMasterGain,
    kParamKickMute,
    kParamClapMute,
    kParamSnareMute,
    kParamCrashMute,
    kParamClosedHHMute,
    kParamTom1Mute,
    kParamOpenHHMute,
    kParamTom2Mute,
    kParamBashMute,
    kParamCowbellMute,
    kParamClaveMute,
    kParamKickTransient,
    kParamClapMetal,
    kParamSnareMetal,
    kParamCrashMetal,
    kParamClosedHHMetal,
    kParamTom1Metal,
    kParamOpenHHMetal,
    kParamTom2Metal,
    kParamCowbellMetal,
    kParamClaveMetal,
    kParamKickPan,
    kParamClapPan,
    kParamSnarePan,
    kParamCrashPan,
    kParamClosedHHPan,
    kParamTom1Pan,
    kParamOpenHHPan,
    kParamTom2Pan,
    kParamBashPan,
    kParamCowbellPan,
    kParamClavePan,
    kParamKickTrig,
    kParamClapTrig,
    kParamSnareTrig,
    kParamCrashTrig,
    kParamClosedHHTrig,
    kParamTom1Trig,
    kParamOpenHHTrig,
    kParamTom2Trig,
    kParamBashTrig,
    kParamCowbellTrig,
    kParamClaveTrig,
    // v0.2: eight controls per instrument (appended after the read-only Trig outputs; every default leaves the
    // original voice unchanged).
    kParamKickFold,
    kParamKickShell,
    kParamKickTunnel,
    kParamClapDecay,
    kParamClapScatter,
    kParamClapRoom,
    kParamClapRing,
    kParamClapFold,
    kParamSnareDecay,
    kParamSnareRattle,
    kParamSnareRing,
    kParamSnareTube,
    kParamSnareFold,
    kParamCrashSwell,
    kParamCrashBell,
    kParamCrashWobble,
    kParamCrashSizzle,
    kParamCrashFold,
    kParamClosedHHPitch,
    kParamClosedHHSpread,
    kParamClosedHHBell,
    kParamClosedHHFold,
    kParamClosedHHGrit,
    kParamTom1Sweep,
    kParamTom1Head,
    kParamTom1Tube,
    kParamTom1Buzz,
    kParamTom1Fold,
    kParamOpenHHPitch,
    kParamOpenHHSpread,
    kParamOpenHHBell,
    kParamOpenHHFold,
    kParamOpenHHGrit,
    kParamTom2Sweep,
    kParamTom2Head,
    kParamTom2Tube,
    kParamTom2Buzz,
    kParamTom2Fold,
    kParamBashGong,
    kParamBashScream,
    kParamCowbellDetune,
    kParamCowbellBell,
    kParamCowbellRing,
    kParamCowbellBend,
    kParamCowbellFold,
    kParamClaveWood,
    kParamClaveRatchet,
    kParamClaveBend,
    kParamClaveTube,
    kParamClaveGrit,
    // v0.3: per-instrument solo (appended).
    kParamKickSolo,
    kParamClapSolo,
    kParamSnareSolo,
    kParamCrashSolo,
    kParamClosedHHSolo,
    kParamTom1Solo,
    kParamOpenHHSolo,
    kParamTom2Solo,
    kParamBashSolo,
    kParamCowbellSolo,
    kParamClaveSolo,
    kParameterCount
};

enum class InstrumentId : std::uint8_t {
    Kick = 0,
    Clap,
    Snare,
    Crash,
    ClosedHH,
    Tom1,
    OpenHH,
    Tom2,
    Bash,
    Cowbell,
    Clave,
    Count
};

inline constexpr std::uint32_t kInstrumentCount = static_cast<std::uint32_t>(InstrumentId::Count);

struct InstrumentSpec {
    InstrumentId id;
    const char* name;
    const char* shortName;
    std::uint8_t midiNote;
    std::uint32_t levelParam;
    std::uint32_t muteParam;
    std::uint32_t panParam;
    std::uint32_t trigParam;
    std::uint32_t soloParam;
};

inline constexpr std::array<ParameterSpec, kParameterCount> kParameterSpecs = {{
    {"Kick Pitch", "kick_pitch", 0.0f, 1.0f, 0.35f, false},
    {"Kick Decay", "kick_decay", 0.0f, 1.0f, 0.4f, false},
    {"Kick Drive", "kick_drive", 0.0f, 1.0f, 0.3f, false},
    {"Kick Punch", "kick_punch", 0.0f, 1.0f, 0.15f, false},
    {"Kick Level", "kick_level", 0.0f, 1.5f, 1.0f, false},
    {"Snare Tone", "snare_tone", 0.0f, 1.0f, 0.5f, false},
    {"Snare Snap", "snare_snap", 0.0f, 1.0f, 0.6f, false},
    {"Snare Level", "snare_level", 0.0f, 1.5f, 1.05f, false},
    {"Clap Density", "clap_density", 0.0f, 1.0f, 0.55f, false},
    {"Clap Tone", "clap_tone", 0.0f, 1.0f, 0.45f, false},
    {"Clap Level", "clap_level", 0.0f, 1.5f, 1.0f, false},
    {"Tom 1 Pitch", "tom1_pitch", 0.0f, 1.0f, 0.4f, false},
    {"Tom 1 Decay", "tom1_decay", 0.0f, 1.0f, 0.45f, false},
    {"Tom 1 Level", "tom1_level", 0.0f, 1.5f, 0.74f, false},
    {"Tom 2 Pitch", "tom2_pitch", 0.0f, 1.0f, 0.55f, false},
    {"Tom 2 Decay", "tom2_decay", 0.0f, 1.0f, 0.45f, false},
    {"Tom 2 Level", "tom2_level", 0.0f, 1.5f, 0.72f, false},
    {"Closed HH Brightness", "hh_closed_brightness", 0.0f, 1.0f, 0.6f, false},
    {"Closed HH Decay", "hh_closed_decay", 0.0f, 1.0f, 0.3f, false},
    {"Closed HH Level", "hh_closed_level", 0.0f, 1.5f, 1.05f, false},
    {"Open HH Brightness", "hh_open_brightness", 0.0f, 1.0f, 0.7f, false},
    {"Open HH Decay", "hh_open_decay", 0.0f, 1.0f, 0.55f, false},
    {"Open HH Level", "hh_open_level", 0.0f, 1.5f, 1.02f, false},
    {"Crash Brightness", "crash_brightness", 0.0f, 1.0f, 0.65f, false},
    {"Crash Decay", "crash_decay", 0.0f, 1.0f, 0.5f, false},
    {"Crash Level", "crash_level", 0.0f, 1.5f, 1.0f, false},
    {"Cowbell Tone", "cowbell_tone", 0.0f, 1.0f, 0.45f, false},
    {"Cowbell Decay", "cowbell_decay", 0.0f, 1.0f, 0.35f, false},
    {"Cowbell Level", "cowbell_level", 0.0f, 1.5f, 1.0f, false},
    {"Clave Tone", "clave_tone", 0.0f, 1.0f, 0.5f, false},
    {"Clave Decay", "clave_decay", 0.0f, 1.0f, 0.25f, false},
    {"Clave Level", "clave_level", 0.0f, 1.5f, 1.0f, false},
    {"Bash Size", "bash_size", 0.0f, 1.0f, 0.45f, false},
    {"Bash Spread", "bash_spread", 0.0f, 1.0f, 0.55f, false},
    {"Bash Decay", "bash_decay", 0.0f, 1.0f, 0.7f, false},
    {"Bash Drive", "bash_drive", 0.0f, 1.0f, 0.65f, false},
    {"Bash Noise", "bash_noise", 0.0f, 1.0f, 0.6f, false},
    {"Bash Edge", "bash_edge", 0.0f, 1.0f, 0.7f, false},
    {"Bash Level", "bash_level", 0.0f, 1.5f, 1.0f, false},
    {"Bit Crush", "bit_crush", 0.0f, 1.0f, 0.0f, false},
    {"Master Drive", "master_drive", 0.0f, 1.0f, 0.25f, false},
    {"Master Reverb", "master_reverb", 0.0f, 1.0f, 0.2f, false},
    {"Master Gain", "master_gain", 0.0f, 1.0f, 0.7f, false},
    {"Kick Mute", "kick_mute", 0.0f, 1.0f, 0.0f, true},
    {"Clap Mute", "clap_mute", 0.0f, 1.0f, 0.0f, true},
    {"Snare Mute", "snare_mute", 0.0f, 1.0f, 0.0f, true},
    {"Crash Mute", "crash_mute", 0.0f, 1.0f, 0.0f, true},
    {"Closed HH Mute", "hh_closed_mute", 0.0f, 1.0f, 0.0f, true},
    {"Tom 1 Mute", "tom1_mute", 0.0f, 1.0f, 0.0f, true},
    {"Open HH Mute", "hh_open_mute", 0.0f, 1.0f, 0.0f, true},
    {"Tom 2 Mute", "tom2_mute", 0.0f, 1.0f, 0.0f, true},
    {"Bash Mute", "bash_mute", 0.0f, 1.0f, 0.0f, true},
    {"Cowbell Mute", "cowbell_mute", 0.0f, 1.0f, 0.0f, true},
    {"Clave Mute", "clave_mute", 0.0f, 1.0f, 0.0f, true},
    {"Kick Transient", "kick_transient", 0.0f, 1.0f, 0.0f, false},
    {"Clap Metal", "clap_metal", 0.0f, 1.0f, 0.0f, false},
    {"Snare Metal", "snare_metal", 0.0f, 1.0f, 0.0f, false},
    {"Crash Metal", "crash_metal", 0.0f, 1.0f, 0.0f, false},
    {"Closed HH Metal", "hh_closed_metal", 0.0f, 1.0f, 0.0f, false},
    {"Tom 1 Metal", "tom1_metal", 0.0f, 1.0f, 0.0f, false},
    {"Open HH Metal", "hh_open_metal", 0.0f, 1.0f, 0.0f, false},
    {"Tom 2 Metal", "tom2_metal", 0.0f, 1.0f, 0.0f, false},
    {"Cowbell Metal", "cowbell_metal", 0.0f, 1.0f, 0.0f, false},
    {"Clave Metal", "clave_metal", 0.0f, 1.0f, 0.0f, false},
    {"Kick Pan", "kick_pan", -1.0f, 1.0f, 0.00f, false},
    {"Clap Pan", "clap_pan", -1.0f, 1.0f, 0.16f, false},
    {"Snare Pan", "snare_pan", -1.0f, 1.0f, -0.08f, false},
    {"Crash Pan", "crash_pan", -1.0f, 1.0f, -0.44f, false},
    {"Closed HH Pan", "hh_closed_pan", -1.0f, 1.0f, -0.52f, false},
    {"Tom 1 Pan", "tom1_pan", -1.0f, 1.0f, 0.22f, false},
    {"Open HH Pan", "hh_open_pan", -1.0f, 1.0f, 0.32f, false},
    {"Tom 2 Pan", "tom2_pan", -1.0f, 1.0f, -0.16f, false},
    {"Bash Pan", "bash_pan", -1.0f, 1.0f, 0.42f, false},
    {"Cowbell Pan", "cowbell_pan", -1.0f, 1.0f, 0.14f, false},
    {"Clave Pan", "clave_pan", -1.0f, 1.0f, -0.24f, false},
    {"Kick Trig",      "kick_trig",      0.0f, 1.0f, 0.0f, false, true},
    {"Clap Trig",      "clap_trig",      0.0f, 1.0f, 0.0f, false, true},
    {"Snare Trig",     "snare_trig",     0.0f, 1.0f, 0.0f, false, true},
    {"Crash Trig",     "crash_trig",     0.0f, 1.0f, 0.0f, false, true},
    {"Closed HH Trig", "hh_closed_trig", 0.0f, 1.0f, 0.0f, false, true},
    {"Tom 1 Trig",     "tom1_trig",      0.0f, 1.0f, 0.0f, false, true},
    {"Open HH Trig",   "hh_open_trig",   0.0f, 1.0f, 0.0f, false, true},
    {"Tom 2 Trig",     "tom2_trig",      0.0f, 1.0f, 0.0f, false, true},
    {"Bash Trig",      "bash_trig",      0.0f, 1.0f, 0.0f, false, true},
    {"Cowbell Trig",   "cowbell_trig",   0.0f, 1.0f, 0.0f, false, true},
    {"Clave Trig",     "clave_trig",     0.0f, 1.0f, 0.0f, false, true},
    {"Kick Fold", "kick_fold", 0.0f, 1.0f, 0.0f, false},
    {"Kick Shell", "kick_shell", 0.0f, 1.0f, 0.0f, false},
    {"Kick Tunnel", "kick_tunnel", 0.0f, 1.0f, 0.0f, false},
    {"Clap Decay", "clap_decay", 0.0f, 1.0f, 0.4f, false},
    {"Clap Scatter", "clap_scatter", 0.0f, 1.0f, 0.0f, false},
    {"Clap Room", "clap_room", 0.0f, 1.0f, 0.0f, false},
    {"Clap Ring", "clap_ring", 0.0f, 1.0f, 0.0f, false},
    {"Clap Fold", "clap_fold", 0.0f, 1.0f, 0.0f, false},
    {"Snare Decay", "snare_decay", 0.0f, 1.0f, 0.4f, false},
    {"Snare Rattle", "snare_rattle", 0.0f, 1.0f, 0.0f, false},
    {"Snare Ring", "snare_ring", 0.0f, 1.0f, 0.0f, false},
    {"Snare Tube", "snare_tube", 0.0f, 1.0f, 0.0f, false},
    {"Snare Fold", "snare_fold", 0.0f, 1.0f, 0.0f, false},
    {"Crash Swell", "crash_swell", 0.0f, 1.0f, 0.0f, false},
    {"Crash Bell", "crash_bell", 0.0f, 1.0f, 0.0f, false},
    {"Crash Wobble", "crash_wobble", 0.0f, 1.0f, 0.0f, false},
    {"Crash Sizzle", "crash_sizzle", 0.0f, 1.0f, 0.0f, false},
    {"Crash Fold", "crash_fold", 0.0f, 1.0f, 0.0f, false},
    {"Closed HH Pitch", "hh_closed_pitch", 0.0f, 1.0f, 0.5f, false},
    {"Closed HH Spread", "hh_closed_spread", 0.0f, 1.0f, 0.0f, false},
    {"Closed HH Bell", "hh_closed_bell", 0.0f, 1.0f, 0.0f, false},
    {"Closed HH Fold", "hh_closed_fold", 0.0f, 1.0f, 0.0f, false},
    {"Closed HH Grit", "hh_closed_grit", 0.0f, 1.0f, 0.0f, false},
    {"Tom 1 Sweep", "tom1_sweep", 0.0f, 1.0f, 0.25f, false},
    {"Tom 1 Head", "tom1_head", 0.0f, 1.0f, 0.0f, false},
    {"Tom 1 Tube", "tom1_tube", 0.0f, 1.0f, 0.0f, false},
    {"Tom 1 Buzz", "tom1_buzz", 0.0f, 1.0f, 0.0f, false},
    {"Tom 1 Fold", "tom1_fold", 0.0f, 1.0f, 0.0f, false},
    {"Open HH Pitch", "hh_open_pitch", 0.0f, 1.0f, 0.5f, false},
    {"Open HH Spread", "hh_open_spread", 0.0f, 1.0f, 0.0f, false},
    {"Open HH Bell", "hh_open_bell", 0.0f, 1.0f, 0.0f, false},
    {"Open HH Fold", "hh_open_fold", 0.0f, 1.0f, 0.0f, false},
    {"Open HH Grit", "hh_open_grit", 0.0f, 1.0f, 0.0f, false},
    {"Tom 2 Sweep", "tom2_sweep", 0.0f, 1.0f, 0.25f, false},
    {"Tom 2 Head", "tom2_head", 0.0f, 1.0f, 0.0f, false},
    {"Tom 2 Tube", "tom2_tube", 0.0f, 1.0f, 0.0f, false},
    {"Tom 2 Buzz", "tom2_buzz", 0.0f, 1.0f, 0.0f, false},
    {"Tom 2 Fold", "tom2_fold", 0.0f, 1.0f, 0.0f, false},
    {"Bash Gong", "bash_gong", 0.0f, 1.0f, 0.0f, false},
    {"Bash Scream", "bash_scream", 0.0f, 1.0f, 0.0f, false},
    {"Cowbell Detune", "cowbell_detune", 0.0f, 1.0f, 0.3f, false},
    {"Cowbell Bell", "cowbell_bell", 0.0f, 1.0f, 0.0f, false},
    {"Cowbell Ring", "cowbell_ring", 0.0f, 1.0f, 0.0f, false},
    {"Cowbell Bend", "cowbell_bend", 0.0f, 1.0f, 0.0f, false},
    {"Cowbell Fold", "cowbell_fold", 0.0f, 1.0f, 0.0f, false},
    {"Clave Wood", "clave_wood", 0.0f, 1.0f, 0.0f, false},
    {"Clave Ratchet", "clave_ratchet", 0.0f, 1.0f, 0.0f, false},
    {"Clave Bend", "clave_bend", 0.0f, 1.0f, 0.0f, false},
    {"Clave Tube", "clave_tube", 0.0f, 1.0f, 0.0f, false},
    {"Clave Grit", "clave_grit", 0.0f, 1.0f, 0.0f, false},
    {"Kick Solo", "kick_solo", 0.0f, 1.0f, 0.0f, true},
    {"Clap Solo", "clap_solo", 0.0f, 1.0f, 0.0f, true},
    {"Snare Solo", "snare_solo", 0.0f, 1.0f, 0.0f, true},
    {"Crash Solo", "crash_solo", 0.0f, 1.0f, 0.0f, true},
    {"Closed HH Solo", "hh_closed_solo", 0.0f, 1.0f, 0.0f, true},
    {"Tom 1 Solo", "tom1_solo", 0.0f, 1.0f, 0.0f, true},
    {"Open HH Solo", "hh_open_solo", 0.0f, 1.0f, 0.0f, true},
    {"Tom 2 Solo", "tom2_solo", 0.0f, 1.0f, 0.0f, true},
    {"Bash Solo", "bash_solo", 0.0f, 1.0f, 0.0f, true},
    {"Cowbell Solo", "cowbell_solo", 0.0f, 1.0f, 0.0f, true},
    {"Clave Solo", "clave_solo", 0.0f, 1.0f, 0.0f, true},
}};

[[nodiscard]] inline float normalizedKickPitchToHz(const float value)
{
    const float clamped = std::clamp(value, 0.0f, 1.0f);
    constexpr float oldMinimumHz = 60.0f;
    constexpr float minimumHz = 30.0f;
    constexpr float maximumHz = 250.0f;
    constexpr float defaultNormalized = 0.35f;
    // std::pow is not constexpr on the libc++ shipped with the macOS runner.
    // This value is constant for the algorithm, but it need not be a
    // translation-time constant.
    const float defaultHz = oldMinimumHz * std::pow(maximumHz / oldMinimumHz, defaultNormalized);
    if (clamped <= defaultNormalized) {
        return minimumHz * std::pow(defaultHz / minimumHz, clamped / defaultNormalized);
    }
    return defaultHz * std::pow(maximumHz / defaultHz, (clamped - defaultNormalized) / (1.0f - defaultNormalized));
}

// Maps 0-1 exponentially through `mid` at `def`: `lo` at 0, `hi` at 1, exactly `mid` at the default (pow(x, 0) is 1),
// so a control whose default reproduces a fixed constant of the original voice changes nothing until moved.
[[nodiscard]] inline float anchoredExpo(const float value, const float def, const float lo, const float mid, const float hi)
{
    const float v = std::clamp(value, 0.0f, 1.0f);
    if (v >= def)
        return mid * std::pow(hi / mid, def >= 1.0f ? 0.0f : (v - def) / (1.0f - def));
    return mid * std::pow(lo / mid, (def - v) / def);
}

// The v0.2 controls whose defaults stand for a fixed constant of the original voice.
[[nodiscard]] inline float snareDecaySeconds(const float v) { return anchoredExpo(v, 0.4f, 0.05f, 0.17f, 1.4f); }
[[nodiscard]] inline float clapDecaySeconds(const float v) { return anchoredExpo(v, 0.4f, 0.06f, 0.3f, 2.2f); }
[[nodiscard]] inline float crashSwellSeconds(const float v) { return anchoredExpo(v, 0.0f, 0.005f, 0.005f, 1.6f); }
[[nodiscard]] inline float hatPitchRatio(const float v) { return anchoredExpo(v, 0.5f, 0.25f, 1.0f, 4.0f); }
// Tom pitch-sweep depth, as a multiple of the original sweep: 0 none, 1 at the default, 8 at the top.
[[nodiscard]] inline float tomSweepScale(const float v)
{
    const float c = std::clamp(v, 0.0f, 1.0f);
    return c <= 0.25f ? c / 0.25f : 1.0f + (c - 0.25f) / 0.75f * 7.0f;
}
// Cowbell partial ratio: 1.45 at the default (the original), unison at 0, 2.6 at the top.
[[nodiscard]] inline float cowbellRatio(const float v)
{
    const float c = std::clamp(v, 0.0f, 1.0f);
    return c >= 0.3f ? 1.45f + (c - 0.3f) / 0.7f * 1.15f : 1.45f - (0.3f - c) / 0.3f * 0.45f;
}

inline constexpr std::array<InstrumentSpec, kInstrumentCount> kInstrumentSpecs = {{
    {InstrumentId::Kick,     "Kick",       "KICK",  36, kParamKickLevel,     kParamKickMute,     kParamKickPan,     kParamKickTrig, kParamKickSolo},
    {InstrumentId::Clap,     "Clap",       "CLAP",  39, kParamClapLevel,     kParamClapMute,     kParamClapPan,     kParamClapTrig, kParamClapSolo},
    {InstrumentId::Snare,    "Snare",      "SNARE", 40, kParamSnareLevel,    kParamSnareMute,    kParamSnarePan,    kParamSnareTrig, kParamSnareSolo},
    {InstrumentId::Crash,    "Crash",      "CRASH", 41, kParamCrashLevel,    kParamCrashMute,    kParamCrashPan,    kParamCrashTrig, kParamCrashSolo},
    {InstrumentId::ClosedHH, "Closed Hat", "CHH",   42, kParamClosedHHLevel, kParamClosedHHMute, kParamClosedHHPan, kParamClosedHHTrig, kParamClosedHHSolo},
    {InstrumentId::Tom1,     "Low Tom",    "LTOM",  45, kParamTom1Level,     kParamTom1Mute,     kParamTom1Pan,     kParamTom1Trig, kParamTom1Solo},
    {InstrumentId::OpenHH,   "Open Hat",   "OHH",   46, kParamOpenHHLevel,   kParamOpenHHMute,   kParamOpenHHPan,   kParamOpenHHTrig, kParamOpenHHSolo},
    {InstrumentId::Tom2,     "High Tom",   "HTOM",  50, kParamTom2Level,     kParamTom2Mute,     kParamTom2Pan,     kParamTom2Trig, kParamTom2Solo},
    {InstrumentId::Bash,     "Bash",       "BASH",  51, kParamBashLevel,     kParamBashMute,     kParamBashPan,     kParamBashTrig, kParamBashSolo},
    {InstrumentId::Cowbell,  "Cowbell",    "COW",   52, kParamCowbellLevel,  kParamCowbellMute,  kParamCowbellPan,  kParamCowbellTrig, kParamCowbellSolo},
    {InstrumentId::Clave,    "Clave",      "CLAVE", 53, kParamClaveLevel,    kParamClaveMute,    kParamClavePan,    kParamClaveTrig, kParamClaveSolo},
}};

} // namespace downspout::drumkit
