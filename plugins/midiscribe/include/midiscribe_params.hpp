#pragma once

#include <cstdint>

namespace downspout::midiscribe {

// Parameter IDs — keep in sync with MidiscribePlugin::initParameter
enum ParamId : uint32_t {
    kParamArmed        = 0,   // bool: 0=off, 1=on (input)
    kParamWrite        = 1,   // trigger: momentary float 0→1 (input)
    kParamCaptureBeats = 2,   // enum: 8, 16, 32, 64 (input)
    kParamBar          = 3,   // current bar number (output)
    kParamBeat         = 4,   // current beat within bar (output)
    kParamBpm          = 5,   // current BPM (output)
    kParamIsPlaying    = 6,   // transport playing bool (output)
    kParamCount
};

// State key for export path
constexpr const char* kStateKeyExportPath = "exportPath";
constexpr const char* kDefaultExportPath  = "/tmp/midiscribe.mid";

// Capture beat options
constexpr int kCaptureBeatValues[] = {8, 16, 32, 64};
constexpr int kCaptureBeatCount    = 4;
constexpr int kDefaultCaptureBeatIndex = 1;  // index into kCaptureBeatValues → 16

// Internal ring buffer capacity (events, not beats)
constexpr int kMaxCapturedEvents = 16384;

// The Write request counter wraps to 1 after this.
constexpr int kMaxWriteRequest = 1048576;

// SMF resolution
constexpr int kSmfPpq = 480;

// Default BPM if transport position is unavailable
constexpr double kDefaultBpm = 120.0;

}  // namespace downspout::midiscribe
