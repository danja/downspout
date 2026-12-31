#include "nodal_params.hpp"

#include <cstdio>

namespace downspout::nodal {
namespace {
std::string print(const char* format, const double v)
{
    char text[48];
    std::snprintf(text, sizeof text, format, v);
    return text;
}
}  // namespace

std::string valueName(const int index)
{
    if (index >= kGlobalStart) return valueSpec(index).label;
    const auto p = static_cast<std::size_t>(index / kPieceParams);
    const int c = index % kPieceParams;
    const std::string piece = kPieceNames[p];
    if (c < kNode1) return piece + " " + valueSpec(index).label;
    const auto n = static_cast<std::size_t>(c - kNode1);
    if (isSkin(static_cast<int>(p))) return piece + " Node " + kSkinNodeNames[n];
    return piece + " Band " + kMetalNodeNames[n];
}

std::string valueSymbol(const int index)
{
    if (index >= kGlobalStart) return valueSpec(index).symbol;
    const std::string piece = kPieceSymbols[static_cast<std::size_t>(index / kPieceParams)];
    const int c = index % kPieceParams;
    if (c < kNode1) return piece + "_" + valueSpec(index).symbol;
    return piece + "_node" + std::to_string(c - kNode1 + 1);
}

std::string noteName(const int note)
{
    static constexpr std::array<const char*, 12> names {{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}};
    return std::string(names[static_cast<std::size_t>(note % 12)]) + std::to_string(note / 12 - 1);
}

std::string pitchText(const double hz)
{
    if (hz < 8.0) return "";
    const double note = 69.0 + 12.0 * std::log2(hz / 440.0);
    const int nearest = static_cast<int>(std::lround(note));
    char text[48];
    std::snprintf(text, sizeof text, "%.0f Hz  %s %+.0f", hz, noteName(std::clamp(nearest, 0, 127)).c_str(), std::round(100.0 * (note - nearest)) + 0.0);
    return text;
}

std::string valueText(const int index, const float value)
{
    const ControlSpec& s = valueSpec(index);
    const double v = clampValue(s, value);
    if (index >= kGlobalStart) {
        switch (index - kGlobalStart) {
        case kVolume: return v <= -39.99 ? "off" : print("%+.1f dB", v + 0.0);
        case kRoomSize: return print("%.1f m", v);
        case kNoteMap: return kNoteMapNames[static_cast<std::size_t>(v)];
        default: return print("%.0f %%", 100.0 * v);
        }
    }
    const int c = index % kPieceParams, p = index / kPieceParams;
    if (c >= kNode1) return v <= 0.001 ? "off" : print("%+.1f dB", 20.0 * std::log10(v) + 0.0);
    switch (c) {
    case kSize: return print("%.1f cm", v);
    case kLevel: return v <= -39.99 ? "off" : print("%+.1f dB", v + 0.0);
    case kRing: return print("%.2f x", v);
    case kNote: return noteName(static_cast<int>(v)) + print(" (%.0f)", v);
    case kPan: return std::fabs(v) < 0.005 ? "centre" : print(v < 0.0 ? "%.0f L" : "%.0f R", 100.0 * std::fabs(v));
    case kSpot: return v < 0.03 ? "middle" : v > 0.97 ? (isSkin(p) ? "rim" : "edge") : print("%.0f %% out", 100.0 * v);
    default: break;
    }
    if (isSkin(p)) {
        if (c == kDepth) return print("%.1f cm", v);
        if (c == kTension) return print("%.0f N/m", v);
        if (c == kLowerHead) return print("%.2f x", v);
        if (c == kShell) return kShellNames[static_cast<std::size_t>(v)];
    } else if (c == kThickness) {
        return print("%.2f mm", v);
    }
    return print("%.0f %%", 100.0 * v);
}

}  // namespace downspout::nodal
