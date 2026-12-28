#include "gaspipe_text.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace downspout::gaspipe {

std::string valueText(const int index, const Values& values)
{
    const float v = values[static_cast<std::size_t>(index)];
    const ControlSpec& s = valueSpec(index);
    const int whole = static_cast<int>(std::lround(v));
    char text[32];
    const auto format = [&](const char* f, const double x) {
        std::snprintf(text, sizeof text, f, x);
        return std::string(text[0] == '+' && std::strncmp(text, "+0", 2) == 0 && (text[2] == ' ' || text[2] == '%') ? text + 1 : text);   // "0 st", not "+0 st"
    };

    if (index < kLfoStart) {
        switch (index % kPipeParamCount) {
        case kMouth: return kMouthNames[static_cast<std::size_t>(whole)];
        case kTune: return format("%+.0f st", v);
        case kFine: return format("%+.0f ct", v);
        case kHighpass: case kLowpass: return format("%+.1f oct", v);
        default: break;
        }
    } else if (index < kGlobalStart) {
        const int lfo = (index - kLfoStart) / kLfoParamCount;
        switch ((index - kLfoStart) % kLfoParamCount) {
        case kLfoRate:
            if (values[static_cast<std::size_t>(lfoIndex(lfo, kLfoSync))] >= 0.5f)
                return kSyncNames[static_cast<std::size_t>(std::lround(toNormalized(s, v) * static_cast<float>(kSyncNames.size() - 1)))];
            break;
        case kLfoShape: {
            constexpr std::array<const char*, 5> names {{"sine", "tri", "square", "ramp", "random"}};
            const int nearest = static_cast<int>(std::lround(v * 4.0f));
            return std::fabs(v * 4.0f - static_cast<float>(nearest)) < 0.1f ? names[static_cast<std::size_t>(nearest)]
                                                                            : std::string(names[static_cast<std::size_t>(v * 4.0f)]) + " >";
        }
        case kLfoDest: return destinationName(whole);
        case kLfoTarget: return whole == 0 ? "All" : "Pipe " + std::to_string(whole);
        default: break;
        }
    } else {
        switch (index - kGlobalStart) {
        case kTopology: return kTopologyNames[static_cast<std::size_t>(whole)];
        case kVoiceMode: return kVoiceModeNames[static_cast<std::size_t>(whole)];
        case kPage: return kPageNames[static_cast<std::size_t>(whole)];
        case kControllerCh: return whole == 0 ? "Off" : std::to_string(whole);
        case kDistance: return format("%.2f m", v);
        default: break;
        }
    }
    if (s.curve == Curve::Integer) return s.maximum == 1.0f ? (whole != 0 ? "On" : "Off") : format(s.unit[0] != '\0' ? "%.0f st" : "%.0f", v);
    if (std::strcmp(s.unit, "Hz") == 0) return v >= 1000.0f ? format("%.1f kHz", v / 1000.0) : format(v >= 100.0f ? "%.0f Hz" : v >= 10.0f ? "%.1f Hz" : "%.2f Hz", v);
    if (std::strcmp(s.unit, "ms") == 0) return v >= 1000.0f ? format("%.2f s", v / 1000.0) : format(v >= 10.0f ? "%.0f ms" : "%.1f ms", v);
    if (std::strcmp(s.unit, "s") == 0) return format(v >= 10.0f ? "%.0f s" : v >= 1.0f ? "%.1f s" : "%.2f s", v);
    if (std::strcmp(s.unit, "m") == 0) return format(v >= 10.0f ? "%.0f m" : "%.1f m", v);
    if (std::strcmp(s.unit, "deg") == 0) return format("%.0f deg", v);
    if (std::strcmp(s.unit, "ct") == 0) return format("%.0f ct", v);
    if (s.minimum < 0.0f) return format("%+.0f%%", 100.0 * v);
    return format("%.0f%%", 100.0 * v);
}

std::string columnName(const Page page, const int column)
{
    if (page == Page::Pipe) return kPipeColumnNames[static_cast<std::size_t>(column)];
    if (page == Page::Space) return kSpaceColumnNames[static_cast<std::size_t>(column)];
    return "LFO " + std::to_string(column % kLfos + 1) + (column < kLfos ? "" : " TO");
}

const char* muteName(const int column, const bool solo) noexcept
{
    constexpr std::array<const char*, 8> plain {{"Pipe 1", "Pipe 2", "Pipe 3", "Pipe 4", "Drone", "Gust", "Choke", "Freeze"}};
    constexpr std::array<const char*, 8> held {{"Solo 1", "Solo 2", "Solo 3", "Solo 4", "Strike", "Vary", "Undo", "Panic"}};
    return (solo ? held : plain)[static_cast<std::size_t>(column)];
}

std::string recName(const Page page, const int column, const bool solo)
{
    const std::string n = std::to_string(column % 4 + 1);
    if (solo) return (column < 4 ? "Scene " : "Store ") + n;
    if (page == Page::Pipe) return column < 4 ? "Edit " + n : std::string(kMouthNames[static_cast<std::size_t>(column - 4)]);
    if (page == Page::Motion) return (column < 4 ? "Sync " : "Retrig ") + n;
    if (column < 4) return kTopologyNames[static_cast<std::size_t>(column)];
    return column < 7 ? kVoiceModeNames[static_cast<std::size_t>(column - 4)] : "Legato";
}

const char* faderName(const int fader) noexcept
{
    constexpr std::array<const char*, 9> names {{"Pipe 1", "Pipe 2", "Pipe 3", "Pipe 4", "Breath", "Overblow", "Couple", "Space", "Volume"}};
    return names[static_cast<std::size_t>(fader)];
}

}  // namespace downspout::gaspipe
