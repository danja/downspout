#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// The talking stage: turns the scream filter's output into a growl. See docs/growl.md.
//
//   sub split -> level-independent pulse drive (after FM by the note's own fundamental) -> moving vowel
//   formants -> second drive -> two-band up/down compression -> + clean sub
namespace downspout::skream {

inline constexpr int kGrowlRateCount = 10;
inline constexpr int kGrowlShapeCount = 6;
// Period of one mouth movement in quarter notes.
inline constexpr std::array<double, kGrowlRateCount> kGrowlRateQuarters {
    4.0, 2.0, 1.5, 1.0, 0.75, 2.0 / 3.0, 0.5, 1.0 / 3.0, 0.25, 0.125};
inline constexpr std::array<const char*, kGrowlRateCount> kGrowlRateNames {
    "1 bar", "1/2", "1/4 dot", "1/4", "1/8 dot", "1/4 trip", "1/8", "1/8 trip", "1/16", "1/32"};
inline constexpr std::array<const char*, kGrowlShapeCount> kGrowlShapeNames {
    "Sine", "Open", "Close", "Snap", "Gate", "Random"};

struct GrowlParameters {
    float from    = 0.0f;    // 0-100: mouth position at the start of a movement (OO OH AH EH EE)
    float to      = 100.0f;  // 0-100: mouth position at the far end
    int   rate    = 6;       // index into kGrowlRateQuarters
    int   shape   = 0;       // Sine, Open (ramp up), Close (ramp down), Snap (fast open, slow close), Gate, Random
    bool  perNote = true;    // movement restarts on each note; false: locked to the song position
    float throat  = 45.0f;   // 0-100: FM by the fundamental; above 50 adds a sub-octave rattle
    float smash   = 70.0f;   // 0-100: two-band upward and downward compression
    float size    = 0.0f;    // -12..+12 semitones: formant shift (- monster, + small)
    float sub     = 80.0f;   // 0-100: clean low end under the growl
};

// Where the music is; only used for the movement's speed and phase.
struct GrowlClock {
    bool   playing  = false;
    double quarters = 0.0;   // song position at the start of the block
    double bpm      = 120.0;
};

inline constexpr int kFormantCount = 5;
inline constexpr int kGrowlChunk = 16;   // frames between formant updates
inline constexpr std::size_t kGrowlDelay = 1024;

struct SoftClipState { double x1 = 0.0, f1 = 0.0; };

struct GrowlChannel {
    std::array<std::array<float, 2>, 4> split {};       // LR4 crossover: two low-pass, two high-pass sections
    std::array<std::array<float, 2>, 2> subFilter {};
    std::array<std::array<float, 2>, 2> modFilter {};
    std::array<std::array<float, 2>, kFormantCount> formants {};
    std::array<float, 2> tiltLow {}, tiltHigh {};
    std::array<float, kGrowlDelay> delay {};
    std::uint32_t write = 0;
    float env = 0.0f, modEnv = 0.0f, bankEnv = 0.0f, lowEnv = 0.0f, highEnv = 0.0f;
    float rattle = 0.0f, lastPulse = 0.0f;
    bool modHigh = false, flip = false;
    SoftClipState drive1 {}, drive2 {};
};

struct GrowlState {
    std::array<GrowlChannel, 2> channels {};
    double phase = 0.0;          // 0-1 within the movement
    std::int64_t cycle = 0;
    float position = 0.0f;       // smoothed mouth position, 0-1
    bool  started = false;
    float fast = 0.0f, slow = 0.0f;  // onset detector
    int   sinceOnset = 1 << 20;
    bool  noteOn = false;        // set by the wrapper on a MIDI note: restarts a per-note movement
};

[[nodiscard]] GrowlParameters clampGrowl(const GrowlParameters& p) noexcept;

// The movement's value, 0 (From) to 1 (To), for a phase in 0-1.
[[nodiscard]] float growlShape(int shape, double phase, std::int64_t cycle) noexcept;

// Formant centre frequencies in Hz for a mouth position 0-1 and a shift in semitones.
[[nodiscard]] std::array<float, kFormantCount> growlFormants(float position, float size) noexcept;

// Processes up to kGrowlChunk frames in place. `amount` is 0-1; callers skip the stage at 0. `dry` holds the
// unprocessed input (for the sub). `quarters` is the song position at the start of the chunk.
void processGrowl(GrowlState& state, const GrowlParameters& params, float amount, const GrowlClock& clock, double quarters,
                  const std::array<const float*, 2>& dry, const std::array<float*, 2>& wet, std::uint32_t frames,
                  double sampleRate) noexcept;

}  // namespace downspout::skream
