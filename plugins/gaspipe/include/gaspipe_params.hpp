#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

// The one table of GasPipe's controls. The engine, the MIDImix mapping, the DPF wrapper, the panel and
// scripts/generate-gaspipe-manual.py all read it, so a label or range is only ever written here.
//
// Parameter order is append-only: hosts and saved projects refer to the index.

namespace downspout::gaspipe {

inline constexpr int kPipes = 4;
inline constexpr int kVoices = 8;
inline constexpr int kLfos = 4;
inline constexpr int kScenes = 4;
inline constexpr int kColumns = 8;
inline constexpr int kRows = 3;
inline constexpr int kKnobs = kColumns * kRows;

enum class Curve : std::uint8_t { Linear, Log, Integer };

struct ControlSpec {
    const char* label;    // short, for the panel and the overlay
    const char* name;     // full, for the host
    const char* symbol;
    const char* unit;
    float minimum;
    float maximum;
    float defaultValue;
    Curve curve;
};

[[nodiscard]] inline float toNormalized(const ControlSpec& s, const float v) noexcept
{
    if (!std::isfinite(v))
        return toNormalized(s, s.minimum);
    const float n = s.curve == Curve::Log ? std::log(std::max(v, s.minimum) / s.minimum) / std::log(s.maximum / s.minimum)
                                          : (v - s.minimum) / (s.maximum - s.minimum);
    return std::clamp(n, 0.0f, 1.0f);
}

[[nodiscard]] inline float fromNormalized(const ControlSpec& s, const float normalized) noexcept
{
    const float n = std::clamp(normalized, 0.0f, 1.0f);
    if (s.curve == Curve::Log)
        return s.minimum * std::pow(s.maximum / s.minimum, n);
    const float v = s.minimum + n * (s.maximum - s.minimum);
    return s.curve == Curve::Integer ? std::round(v) : v;
}

[[nodiscard]] inline float clampValue(const ControlSpec& s, const float v) noexcept
{
    if (!std::isfinite(v))
        return s.defaultValue;
    const float c = std::clamp(v, s.minimum, s.maximum);
    return s.curve == Curve::Integer ? std::round(c) : c;
}

// ── Per-pipe controls. The first 24 are the PIPE page's knobs: column x 3 + row. ───────────────────────────
enum PipeParam : int {
    kAirNoise = 0, kCutoff, kResonance,
    kAttack, kDecay, kSustain,
    kRelease, kEnvAmount, kKeytrack,
    kGain, kPush, kEmbouchure,
    kTune, kFine, kHarmonics,
    kSplitPoint, kSplit, kBore,
    kSoftHard, kSymmetry, kLoopDecay,
    kHighpass, kLowpass, kLoopRelease,
    kMouth, kPipeOn, kPipeLevel,
    kPipeParamCount
};

inline constexpr std::array<ControlSpec, kPipeParamCount> kPipeSpecs {{
    {"Air/Noise", "Air/Noise", "air_noise", "", 0.0f, 1.0f, 0.12f, Curve::Linear},
    {"Cutoff", "Steam Cutoff", "cutoff", "Hz", 40.0f, 18000.0f, 2500.0f, Curve::Log},
    {"Resonance", "Steam Resonance", "resonance", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Attack", "Attack", "attack", "ms", 1.0f, 4000.0f, 30.0f, Curve::Log},
    {"Decay", "Decay", "decay", "ms", 5.0f, 8000.0f, 400.0f, Curve::Log},
    {"Sustain", "Sustain", "sustain", "", 0.0f, 1.0f, 0.85f, Curve::Linear},
    {"Release", "Release", "release", "ms", 5.0f, 8000.0f, 120.0f, Curve::Log},
    {"Env Amount", "Envelope to Cutoff", "env_amount", "", -1.0f, 1.0f, 0.2f, Curve::Linear},
    {"Keytrack", "Cutoff Keytrack", "keytrack", "", 0.0f, 1.0f, 0.5f, Curve::Linear},
    {"Gain", "Steam Gain", "gain", "", 0.0f, 2.0f, 1.0f, Curve::Linear},
    {"Push", "Push", "push", "", 0.0f, 1.0f, 0.5f, Curve::Linear},
    {"Embouchure", "Embouchure", "embouchure", "", 0.0f, 1.0f, 0.5f, Curve::Linear},
    {"Tune", "Tune", "tune", "st", -36.0f, 24.0f, 0.0f, Curve::Integer},
    {"Fine", "Fine", "fine", "ct", -100.0f, 100.0f, 0.0f, Curve::Linear},
    {"Harmonics", "Harmonics", "harmonics", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Split Point", "Split Point", "split_point", "", 0.05f, 0.95f, 0.38f, Curve::Linear},
    {"Split", "Split", "split", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Bore", "Bore", "bore", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Soft/Hard", "Saturation Soft/Hard", "soft_hard", "", 0.0f, 1.0f, 0.15f, Curve::Linear},
    {"Symmetry", "Saturation Symmetry", "symmetry", "", -1.0f, 1.0f, 0.0f, Curve::Linear},
    {"Loop Decay", "Loop Decay", "loop_decay", "s", 0.02f, 30.0f, 1.2f, Curve::Log},
    {"Highpass", "Loop Highpass", "highpass", "oct", -4.0f, 3.0f, -3.5f, Curve::Linear},
    {"Lowpass", "Loop Lowpass", "lowpass", "oct", 0.0f, 8.0f, 3.0f, Curve::Linear},
    {"Loop Release", "Loop Release", "loop_release", "s", 0.02f, 30.0f, 0.25f, Curve::Log},
    {"Mouth", "Mouth", "mouth", "", 0.0f, 3.0f, 0.0f, Curve::Integer},
    {"On", "On", "on", "", 0.0f, 1.0f, 1.0f, Curve::Integer},
    {"Level", "Level", "level", "", 0.0f, 1.0f, 0.62f, Curve::Linear},
}};

enum class Mouth : int { Steam = 0, Flue, Reed, Lip, count };
inline constexpr std::array<const char*, 4> kMouthNames {{"Steam", "Flue", "Reed", "Lip"}};

// ── Motion: eight controls per LFO ─────────────────────────────────────────────────────────────────────────
enum LfoParam : int { kLfoRate = 0, kLfoShape, kLfoDepth, kLfoDest, kLfoTarget, kLfoFade, kLfoSync, kLfoRetrig, kLfoParamCount };

// Destinations: 0 is off, 1-24 the PIPE page's knobs, then these.
inline constexpr int kDestLevel = 25, kDestBreath = 26, kDestOverblow = 27, kDestCouple = 28, kDestSpace = 29;
inline constexpr int kDestCount = 30;
// Synced LFO lengths in quarter notes, slow to fast.
inline constexpr std::array<double, 12> kSyncQuarters {{32.0, 16.0, 8.0, 4.0, 3.0, 2.0, 1.5, 1.0, 0.75, 0.5, 0.25, 0.125}};
inline constexpr std::array<const char*, 12> kSyncNames {{"8 bar", "4 bar", "2 bar", "1 bar", "1/2.", "1/2", "1/4.", "1/4", "1/8.", "1/8", "1/16", "1/32"}};

inline constexpr std::array<ControlSpec, kLfoParamCount> kLfoSpecs {{
    {"Rate", "Rate", "rate", "Hz", 0.02f, 30.0f, 1.0f, Curve::Log},
    {"Shape", "Shape", "shape", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Depth", "Depth", "depth", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Dest", "Destination", "dest", "", 0.0f, static_cast<float>(kDestCount - 1), 0.0f, Curve::Integer},
    {"Target", "Target Pipe", "target", "", 0.0f, 4.0f, 0.0f, Curve::Integer},
    {"Fade-in", "Fade-in", "fade", "s", 0.0f, 10.0f, 0.0f, Curve::Linear},
    {"Sync", "Sync", "sync", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
    {"Retrigger", "Retrigger", "retrig", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
}};

// ── Space: the SPACE page's 24 knobs, column x 3 + row, then the globals ───────────────────────────────────
enum GlobalParam : int {
    kDistance = 0, kPhase, kDetune,
    kGlide, kDrift, kVelocity,
    kVoiceSpread, kPipeSpread, kReverbSpread,
    kExtMix, kFollower, kChop,
    kReverbSize, kReverbDecay, kPreDelay,
    kReverbBass, kReverbTreble, kSpin,
    kHpComp, kLpComp, kEnvKeytrack,
    kMorphTime, kVaryAmount, kStrikeHardness,
    kTopology, kVoiceMode, kLegato,
    kBreath, kOverblow, kCouple, kSpace, kVolume,
    kDrone, kGust, kChoke, kFreeze,
    kSolo1, kSolo2, kSolo3, kSolo4,
    kPage, kEditMask, kControllerCh, kPickup, kLeds, kBendRange,
    kGlobalParamCount
};

inline constexpr std::array<ControlSpec, kGlobalParamCount> kGlobalSpecs {{
    {"Distance", "Coupling Distance", "couple_distance", "m", 0.0f, 3.0f, 0.15f, Curve::Linear},
    {"Phase", "Coupling Phase", "couple_phase", "deg", 0.0f, 180.0f, 0.0f, Curve::Linear},
    {"Detune", "Pipe Detune", "detune", "ct", 0.0f, 50.0f, 0.0f, Curve::Linear},
    {"Glide", "Glide", "glide", "s", 0.0f, 3.0f, 0.0f, Curve::Linear},
    {"Drift", "Drift", "drift", "ct", 0.0f, 50.0f, 2.0f, Curve::Linear},
    {"Velocity", "Velocity", "velocity", "", 0.0f, 1.0f, 0.5f, Curve::Linear},
    {"Voice Spread", "Voice Spread", "voice_spread", "", 0.0f, 1.0f, 0.25f, Curve::Linear},
    {"Pipe Spread", "Pipe Spread", "pipe_spread", "", 0.0f, 1.0f, 0.5f, Curve::Linear},
    {"Rev Spread", "Reverb Spread", "reverb_spread", "", 0.0f, 1.0f, 1.0f, Curve::Linear},
    {"Ext Mix", "External Mix", "ext_mix", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Follower", "External Follower", "ext_follower", "ms", 1.0f, 500.0f, 20.0f, Curve::Log},
    {"Chop", "External Chop", "ext_chop", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Size", "Reverb Size", "reverb_size", "m", 2.6f, 666.0f, 24.0f, Curve::Log},
    {"Rev Decay", "Reverb Decay", "reverb_decay", "s", 0.1f, 60.0f, 2.5f, Curve::Log},
    {"Pre-delay", "Reverb Pre-delay", "reverb_predelay", "ms", 0.0f, 250.0f, 10.0f, Curve::Linear},
    {"Bass", "Reverb Bass", "reverb_bass", "", 0.0f, 1.0f, 0.6f, Curve::Linear},
    {"Treble", "Reverb Treble", "reverb_treble", "", 0.0f, 1.0f, 0.5f, Curve::Linear},
    {"Spin", "Reverb Spin", "reverb_spin", "", 0.0f, 1.0f, 0.25f, Curve::Linear},
    {"HP Comp", "Highpass Tuning Compensation", "hp_comp", "", 0.0f, 1.0f, 1.0f, Curve::Linear},
    {"LP Comp", "Lowpass Tuning Compensation", "lp_comp", "", 0.0f, 1.0f, 1.0f, Curve::Linear},
    {"Env Keytrack", "Envelope Keytrack", "env_keytrack", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Morph Time", "Scene Morph Time", "morph_time", "s", 0.0f, 20.0f, 0.5f, Curve::Linear},
    {"Vary Amount", "Vary Amount", "vary_amount", "", 0.0f, 1.0f, 0.2f, Curve::Linear},
    {"Strike", "Strike Hardness", "strike_hardness", "", 0.0f, 1.0f, 0.5f, Curve::Linear},
    {"Coupling", "Coupling Shape", "topology", "", 0.0f, 3.0f, 1.0f, Curve::Integer},
    {"Voices", "Voice Mode", "voice_mode", "", 0.0f, 2.0f, 0.0f, Curve::Integer},
    {"Legato", "Legato", "legato", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
    {"Breath", "Breath", "breath", "", 0.0f, 1.0f, 0.7f, Curve::Linear},
    {"Overblow", "Overblow", "overblow", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Couple", "Couple", "couple", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Space", "Reverb Mix", "space", "", 0.0f, 1.0f, 0.22f, Curve::Linear},
    {"Volume", "Volume", "volume", "", 0.0f, 1.0f, 0.7f, Curve::Linear},
    {"Drone", "Drone", "drone", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
    {"Gust", "Gust", "gust", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
    {"Choke", "Choke", "choke", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
    {"Freeze", "Freeze", "freeze", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
    {"Solo 1", "Solo Pipe 1", "solo_1", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
    {"Solo 2", "Solo Pipe 2", "solo_2", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
    {"Solo 3", "Solo Pipe 3", "solo_3", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
    {"Solo 4", "Solo Pipe 4", "solo_4", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
    {"Page", "Knob Page", "page", "", 0.0f, 2.0f, 0.0f, Curve::Integer},
    {"Edit", "Edited Pipes", "edit_mask", "", 1.0f, 15.0f, 1.0f, Curve::Integer},
    {"Control Ch", "Controller Channel", "controller_ch", "", 0.0f, 16.0f, 1.0f, Curve::Integer},
    {"Pickup", "Knob Pickup", "pickup", "", 0.0f, 1.0f, 1.0f, Curve::Integer},
    {"LEDs", "LED Feedback", "leds", "", 0.0f, 1.0f, 1.0f, Curve::Integer},
    {"Bend", "Bend Range", "bend_range", "st", 0.0f, 24.0f, 2.0f, Curve::Integer},
}};

enum class Page : int { Pipe = 0, Motion, Space };
inline constexpr std::array<const char*, 3> kPageNames {{"PIPE", "MOTION", "SPACE"}};
inline constexpr std::array<const char*, 4> kTopologyNames {{"Pairs", "Ring", "Chain", "Star"}};
inline constexpr std::array<const char*, 3> kVoiceModeNames {{"Poly", "Mono", "Unison"}};
inline constexpr std::array<const char*, 8> kPipeColumnNames {{"STEAM", "ENVELOPE", "ENVELOPE", "MOUTH", "TUNE", "BORE", "SHAPE", "FILTER"}};
inline constexpr std::array<const char*, 8> kSpaceColumnNames {{"COUPLING", "VOICE", "STEREO", "EXT IN", "REVERB", "REV TONE", "TRACKING", "PERFORM"}};

// ── Requests (see downspout/request_counter.hpp) ───────────────────────────────────────────────────────────
enum Request : int { kStrike = 0, kVary, kUndo, kPanic, kRecall1, kStore1 = kRecall1 + kScenes, kRequestCount = kStore1 + kScenes };
inline constexpr std::array<const char*, kRequestCount> kRequestNames {{
    "Strike", "Vary", "Undo", "Panic", "Recall Scene 1", "Recall Scene 2", "Recall Scene 3", "Recall Scene 4",
    "Store Scene 1", "Store Scene 2", "Store Scene 3", "Store Scene 4"}};
inline constexpr std::array<const char*, kRequestCount> kRequestSymbols {{
    "strike", "vary", "undo", "panic", "recall_1", "recall_2", "recall_3", "recall_4", "store_1", "store_2", "store_3", "store_4"}};

// ── Status outputs ─────────────────────────────────────────────────────────────────────────────────────────
enum Status : int {
    kStatusLevel1 = 0, kStatusCents1 = kStatusLevel1 + kPipes, kStatusMeterL = kStatusCents1 + kPipes, kStatusMeterR,
    kStatusVoices, kStatusLeds, kStatusScenes, kStatusScene, kStatusPickup, kStatusNote, kStatusCount
};

// ── Host parameter indices ─────────────────────────────────────────────────────────────────────────────────
inline constexpr int kLfoStart = kPipes * kPipeParamCount;
inline constexpr int kGlobalStart = kLfoStart + kLfos * kLfoParamCount;
inline constexpr int kValueCount = kGlobalStart + kGlobalParamCount;   // everything the engine and controller read
inline constexpr int kRequestStart = kValueCount;
inline constexpr int kPatchIndex = kRequestStart + kRequestCount;      // applied by the panel, ignored by the engine
inline constexpr int kInputCount = kPatchIndex + 1;
inline constexpr int kStatusStart = kInputCount;
inline constexpr int kParameterCount = kStatusStart + kStatusCount;
// What a scene, Vary and Undo hold: every pipe, LFO and Space control and the faders, but not Volume, holds or setup.
inline constexpr int kSoundCount = kGlobalStart + kVolume;

[[nodiscard]] constexpr int pipeIndex(const int pipe, const int param) noexcept { return pipe * kPipeParamCount + param; }
[[nodiscard]] constexpr int lfoIndex(const int lfo, const int param) noexcept { return kLfoStart + lfo * kLfoParamCount + param; }
[[nodiscard]] constexpr int globalIndex(const int param) noexcept { return kGlobalStart + param; }

[[nodiscard]] constexpr const ControlSpec& valueSpec(const int index) noexcept
{
    if (index < kLfoStart) return kPipeSpecs[static_cast<std::size_t>(index % kPipeParamCount)];
    if (index < kGlobalStart) return kLfoSpecs[static_cast<std::size_t>((index - kLfoStart) % kLfoParamCount)];
    return kGlobalSpecs[static_cast<std::size_t>(index - kGlobalStart)];
}

using Values = std::array<float, kValueCount>;

// A fresh instance: a breathy flute with an octave flue ready to join, a reed and a lip pipe switched off.
[[nodiscard]] inline float defaultValue(const int index) noexcept
{
    if (index < kLfoStart) {
        const int pipe = index / kPipeParamCount, param = index % kPipeParamCount;
        if (param == kMouth) return static_cast<float>(pipe);
        if (param == kPipeOn) return pipe < 2 ? 1.0f : 0.0f;
        if (param == kPipeLevel && pipe == 1) return 0.31f;
        if (param == kTune && pipe == 1) return 12.0f;
        if (param == kBore && pipe == 2) return 1.0f;
        if (param == kHighpass && pipe == 2) return -4.0f;   // a brighter reed jumps to its twelfth
        if (param == kLowpass && pipe == 2) return 2.5f;
        if (param == kTune && pipe == 3) return -12.0f;
    }
    if (index == lfoIndex(0, kLfoRate)) return 5.0f;
    if (index == lfoIndex(0, kLfoDepth)) return 0.06f;
    if (index == lfoIndex(0, kLfoDest)) return static_cast<float>(kFine + 1);
    if (index == lfoIndex(0, kLfoFade)) return 1.0f;
    return valueSpec(index).defaultValue;
}

[[nodiscard]] inline Values defaultValues() noexcept
{
    Values v {};
    for (int i = 0; i < kValueCount; ++i) v[static_cast<std::size_t>(i)] = defaultValue(i);
    return v;
}

[[nodiscard]] inline std::string valueName(const int index)
{
    const ControlSpec& s = valueSpec(index);
    if (index < kLfoStart) return "P" + std::to_string(index / kPipeParamCount + 1) + " " + s.name;
    if (index < kGlobalStart) return "LFO" + std::to_string((index - kLfoStart) / kLfoParamCount + 1) + " " + s.name;
    return s.name;
}

[[nodiscard]] inline std::string valueSymbol(const int index)
{
    const ControlSpec& s = valueSpec(index);
    if (index < kLfoStart) return "p" + std::to_string(index / kPipeParamCount + 1) + "_" + s.symbol;
    if (index < kGlobalStart) return "lfo" + std::to_string((index - kLfoStart) / kLfoParamCount + 1) + "_" + s.symbol;
    return s.symbol;
}

[[nodiscard]] inline const char* destinationName(const int dest) noexcept
{
    switch (dest) {
    case 0: return "Off";
    case kDestLevel: return "Level";
    case kDestBreath: return "Breath";
    case kDestOverblow: return "Overblow";
    case kDestCouple: return "Couple";
    case kDestSpace: return "Space";
    default: return dest > 0 && dest <= kKnobs ? kPipeSpecs[static_cast<std::size_t>(dest - 1)].label : "Off";
    }
}

// The parameter behind a knob on a page. On the PIPE page `pipe` is the pipe being edited.
[[nodiscard]] constexpr int knobParameter(const Page page, const int column, const int row, const int pipe) noexcept
{
    if (page == Page::Pipe) return pipeIndex(pipe, column * kRows + row);
    if (page == Page::Space) return globalIndex(column * kRows + row);
    return lfoIndex(column % kLfos, (column < kLfos ? kLfoRate : kLfoDest) + row);
}

// The parameter behind channel fader 0-7; 8 is the master fader.
[[nodiscard]] constexpr int faderParameter(const int fader) noexcept
{
    return fader < kPipes ? pipeIndex(fader, kPipeLevel) : globalIndex(kBreath + fader - kPipes);
}

}  // namespace downspout::gaspipe
