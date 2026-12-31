#pragma once

// One table of every Nodal control, used by the engine, the host wrapper, the panel and the documents.
//
// Nine pieces: five skins (drums) and four metals (cymbals and gongs). Each has 14 controls and 8 node levels at the
// same offsets, so piece p's control c is always parameter p * kPieceParams + c.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>

namespace downspout::nodal {

inline constexpr int kSkins = 5;
inline constexpr int kMetals = 4;
inline constexpr int kPieces = kSkins + kMetals;
inline constexpr int kControls = 14;
inline constexpr int kNodes = 8;
inline constexpr int kPieceParams = kControls + kNodes;

enum Piece { kKick, kSnare, kTom1, kTom2, kFloor, kHat, kCrash, kRide, kSpare };

// Shared by skins and metals at the same offset.
enum Shared { kSize = 0, kBeater = 5, kSpot = 6, kDamping = 7, kRing = 8, kLevel = 11, kPan = 12, kNote = 13, kNode1 = 14 };
enum SkinControl { kDepth = 1, kTension = 2, kLowerHead = 3, kShell = 4, kDrop = 9, kWires = 10 };
enum MetalControl { kThickness = 1, kBell = 2, kHammer = 3, kOpen = 4, kBloom = 9, kRivets = 10 };

enum class Shell { TwoHeads, Kettle, Open };
inline constexpr std::array<const char*, 3> kShellNames {{"Two Heads", "Kettle", "Open"}};
inline constexpr std::array<const char*, 2> kNoteMapNames {{"General MIDI", "Own Notes"}};

enum class Curve : std::uint8_t { Linear, Log, Integer };

struct ControlSpec {
    const char* label;
    const char* symbol;
    const char* unit;
    float minimum;
    float maximum;
    float defaultValue;
    Curve curve;
};

inline constexpr std::array<ControlSpec, kControls> kSkinSpecs {{
    {"Size", "size", "cm", 15.0f, 100.0f, 35.0f, Curve::Log},
    {"Depth", "depth", "cm", 4.0f, 100.0f, 20.0f, Curve::Log},
    {"Tension", "tension", "N/m", 200.0f, 8000.0f, 1500.0f, Curve::Log},
    {"Lower Head", "lower_head", "x", 0.25f, 4.0f, 1.0f, Curve::Log},
    {"Shell", "shell", "", 0.0f, 2.0f, 0.0f, Curve::Integer},
    {"Beater", "beater", "", 0.0f, 1.0f, 0.6f, Curve::Linear},
    {"Spot", "spot", "", 0.0f, 1.0f, 0.3f, Curve::Linear},
    {"Damping", "damping", "", 0.0f, 1.0f, 0.1f, Curve::Linear},
    {"Ring", "ring", "x", 0.25f, 4.0f, 1.0f, Curve::Log},
    {"Drop", "drop", "", 0.0f, 1.0f, 0.3f, Curve::Linear},
    {"Wires", "wires", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Level", "level", "dB", -40.0f, 12.0f, 0.0f, Curve::Linear},
    {"Pan", "pan", "", -1.0f, 1.0f, 0.0f, Curve::Linear},
    {"Note", "note", "", 0.0f, 127.0f, 36.0f, Curve::Integer},
}};

inline constexpr std::array<ControlSpec, kControls> kMetalSpecs {{
    {"Size", "size", "cm", 15.0f, 130.0f, 45.0f, Curve::Log},
    {"Thickness", "thickness", "mm", 0.4f, 6.0f, 1.0f, Curve::Log},
    {"Bell", "bell", "", 0.0f, 1.0f, 0.4f, Curve::Linear},
    {"Hammer", "hammer", "", 0.0f, 1.0f, 0.4f, Curve::Linear},
    {"Open", "open", "", 0.0f, 1.0f, 1.0f, Curve::Linear},
    {"Beater", "beater", "", 0.0f, 1.0f, 0.7f, Curve::Linear},
    {"Spot", "spot", "", 0.0f, 1.0f, 0.8f, Curve::Linear},
    {"Damping", "damping", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Ring", "ring", "x", 0.25f, 4.0f, 1.0f, Curve::Log},
    {"Bloom", "bloom", "", 0.0f, 1.0f, 0.4f, Curve::Linear},
    {"Rivets", "rivets", "", 0.0f, 1.0f, 0.0f, Curve::Linear},
    {"Level", "level", "dB", -40.0f, 12.0f, 0.0f, Curve::Linear},
    {"Pan", "pan", "", -1.0f, 1.0f, 0.0f, Curve::Linear},
    {"Note", "note", "", 0.0f, 127.0f, 49.0f, Curve::Integer},
}};

// A skin's levels are for single patterns of nodal lines, named (lines across, rings); the last one is all the rest.
// A metal has far too many patterns for that, so its levels are for bands of them, low to high.
inline constexpr std::array<const char*, kNodes> kSkinNodeNames {{"0,1", "1,1", "2,1", "0,2", "3,1", "1,2", "4,1", "rest"}};
inline constexpr std::array<const char*, kNodes> kMetalNodeNames {{"<250", "250", "500", "1k", "2k", "4k", "8k", "12k"}};
inline constexpr std::array<std::array<int, 2>, kNodes - 1> kSkinNodes {{{0, 1}, {1, 1}, {2, 1}, {0, 2}, {3, 1}, {1, 2}, {4, 1}}};
inline constexpr std::array<float, kNodes - 1> kMetalNodeEdges {{250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 12000.0f}};
inline constexpr ControlSpec kNodeSpec {"Node", "node", "x", 0.0f, 2.0f, 1.0f, Curve::Linear};

inline constexpr std::array<const char*, kPieces> kPieceNames {{"Kick", "Snare", "Tom 1", "Tom 2", "Floor", "Hat", "Crash", "Ride", "Spare"}};
inline constexpr std::array<const char*, kPieces> kPieceSymbols {{"kick", "snare", "tom1", "tom2", "floor", "hat", "crash", "ride", "spare"}};

enum Global {
    kVolume, kRingTogether, kWander, kDynamics, kRoomMix, kRoomSize, kWalls, kMics, kWidth, kNoteMap, kGlobalCount
};
inline constexpr std::array<ControlSpec, kGlobalCount> kGlobalSpecs {{
    {"Volume", "volume", "dB", -40.0f, 12.0f, 0.0f, Curve::Linear},
    {"Sympathy", "sympathy", "", 0.0f, 1.0f, 0.3f, Curve::Linear},
    {"Wander", "wander", "", 0.0f, 1.0f, 0.15f, Curve::Linear},
    {"Dynamics", "dynamics", "", 0.0f, 1.0f, 0.75f, Curve::Linear},
    {"Room", "room", "", 0.0f, 1.0f, 0.25f, Curve::Linear},
    {"Room Size", "room_size", "m", 2.0f, 40.0f, 7.0f, Curve::Log},
    {"Walls", "walls", "", 0.0f, 1.0f, 0.4f, Curve::Linear},
    {"Mics", "mics", "", 0.0f, 1.0f, 0.35f, Curve::Linear},
    {"Width", "width", "", 0.0f, 1.0f, 0.8f, Curve::Linear},
    {"Note Map", "note_map", "", 0.0f, 1.0f, 0.0f, Curve::Integer},
}};

inline constexpr int kGlobalStart = kPieces * kPieceParams;
inline constexpr int kValueCount = kGlobalStart + kGlobalCount;   // everything that makes the sound

// How a click on the panel is described to the engine: where and how hard, then a count for the piece that was hit.
enum Panel { kPanelSpot, kPanelAngle, kPanelForce, kPanelKit, kPanelCount };
inline constexpr int kPanelStart = kValueCount;
inline constexpr int kStrikeStart = kPanelStart + kPanelCount;    // one request count for each piece
inline constexpr int kDampAll = kStrikeStart + kPieces;
inline constexpr int kInputCount = kDampAll + 1;

inline constexpr int kStatusStart = kInputCount;
enum Status {
    kStatusActivity = 0,
    kStatusSpot = kStatusActivity + kPieces,
    kStatusAngle = kStatusSpot + kPieces,
    kStatusMeterL = kStatusAngle + kPieces,
    kStatusMeterR,
    kStatusOpen,
    kStatusCount
};
inline constexpr int kParameterCount = kStatusStart + kStatusCount;

[[nodiscard]] constexpr int pieceIndex(const int piece, const int control) { return piece * kPieceParams + control; }
[[nodiscard]] constexpr int globalIndex(const int g) { return kGlobalStart + g; }
[[nodiscard]] constexpr bool isSkin(const int piece) { return piece < kSkins; }

using Values = std::array<float, kValueCount>;

[[nodiscard]] constexpr const ControlSpec& valueSpec(const int index)
{
    if (index >= kGlobalStart) return kGlobalSpecs[static_cast<std::size_t>(index - kGlobalStart)];
    const int control = index % kPieceParams;
    if (control >= kNode1) return kNodeSpec;
    return (isSkin(index / kPieceParams) ? kSkinSpecs : kMetalSpecs)[static_cast<std::size_t>(control)];
}

[[nodiscard]] inline float clampValue(const ControlSpec& s, const float v)
{
    if (!std::isfinite(v)) return s.defaultValue;
    const float c = std::clamp(v, s.minimum, s.maximum);
    return s.curve == Curve::Integer ? std::round(c) : c;
}

[[nodiscard]] inline float toNormalized(const ControlSpec& s, const float v)
{
    const float n = s.curve == Curve::Log ? std::log(std::max(v, s.minimum) / s.minimum) / std::log(s.maximum / s.minimum)
                                          : (v - s.minimum) / (s.maximum - s.minimum);
    return std::clamp(n, 0.0f, 1.0f);
}

[[nodiscard]] inline float fromNormalized(const ControlSpec& s, const float n)
{
    const float c = std::clamp(n, 0.0f, 1.0f);
    return clampValue(s, s.curve == Curve::Log ? s.minimum * std::pow(s.maximum / s.minimum, c) : s.minimum + c * (s.maximum - s.minimum));
}

// nodal_kits.cpp: the default kit is the first one.
[[nodiscard]] const Values& defaultValues();
[[nodiscard]] inline float defaultValue(const int index) { return defaultValues()[static_cast<std::size_t>(index)]; }

// nodal_text.cpp
[[nodiscard]] std::string valueName(int index);
[[nodiscard]] std::string valueSymbol(int index);
[[nodiscard]] std::string valueText(int index, float value);
[[nodiscard]] std::string noteName(int note);
[[nodiscard]] std::string pitchText(double hz);

}  // namespace downspout::nodal
