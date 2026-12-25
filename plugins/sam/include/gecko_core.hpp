#pragma once

// Part of the C++ port of Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace downspout::sam::gecko {

// ── The sound: a port of geckospeach-core.js ───────────────────────────────
//
//   vocal folds --> [ throat ....... tongue ....... lips ] --> sound
//                              \--> [ nose ............. ] --> sound
//
// The mouth is a tube of 48 slices (at 48 kHz), each 3.6 mm long, with two travelling waves in it; a second tube is the
// nose. The Score says how the mouth moves (a value of each track every 10 ms) and when the vocal folds close. Read
// Synth::nextSample() first, then tubeStep() in gecko_core.cpp. Names and comments follow the original.

inline constexpr int kBlock = 32;         // samples between two shapes of the mouth
inline constexpr double kStep = 0.01;     // s between two values of a track
inline constexpr std::size_t kPulseShapePoints = 257;

// The 27 tracks, in the order of geckospeach.js Tracks.names.
enum Track : int {
    tQ0, tQ1, tQ2, tQ3, tLipAp, tLipLen, tTipPlace, tTipDeg, tBodyPlace, tBodyDeg, tVelum, tLat,
    tAsp, tHf, tFr, tFout, tPlace, tFc, tPk, tDb, tN0, tN1, tN2, tN3, tN4, tQ4, tQ5,
    kTrackCount
};

struct Filters {
    std::vector<double> microphone;  // 512 taps
    std::vector<double> breath;      // 256
    std::vector<double> hiss;        // 128
    std::vector<double> room;        // 512
    std::array<std::vector<double>, 5> bands;  // 256 each
};

// P, T, K, B, D, G, CH, JH: shut from `from`, open at `open` (s).
struct Stop {
    double from = 0.0;
    double open = 0.0;
    int voiced = 0;
    double depth = 0.0;  // dB
};

// The closings of the vocal folds and, for each, its slackness, its level (ln) and the weights of the five stored
// pulse curves. The owner may append while a synth reads it, as long as count only grows.
struct PulseView {
    const double* times = nullptr;
    const float* slack = nullptr;
    const float* level = nullptr;
    const float* weights = nullptr;  // 5 for each pulse
    std::size_t count = 0;
};

// Whose head it is. Not in Geckospeach, which models one man: this is Sam's addition, and the default leaves his voice
// exactly as it was.
struct Head {
    double length = 1.0;  // of the throat, mouth and nose; shorter is a smaller person: every resonance goes up
    double open = 0.0;    // > 0: a wider mouth and a narrower throat (the first resonance goes up); < 0: the reverse
    bool operator==(const Head&) const = default;
};

// What geckospeach.js Tracks.empty() gives, with the tracks filled in.
struct Score {
    double fs = 48000.0;
    int slices = 48;
    double returnPhase = 0.0;
    double humLevel = 0.0;   // ln
    double roomLevel = 0.0;  // ln
    double burst[2] {};      // ln: [without voice, with voice]
    Filters filters;
    std::array<std::array<double, kPulseShapePoints>, 5> pulseShapes {};
    int steps = 0;
    std::array<std::vector<float>, kTrackCount> tracks;  // `steps` values each
    std::vector<double> times;
    std::vector<float> slack, level, weights;
    std::vector<Stop> stops;

    [[nodiscard]] PulseView pulses() const noexcept
    {
        return {times.data(), slack.data(), level.data(), weights.data(), times.size()};
    }
    [[nodiscard]] double end() const noexcept { return static_cast<double>(steps - 1) * kStep; }  // s
};

// Two samples of memory: a low, high, band or peak filter.
struct Biquad {
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    void set(const std::array<double, 5>& c) noexcept
    {
        b0 = c[0]; b1 = c[1]; b2 = c[2]; a1 = c[3]; a2 = c[4];
    }
    void clear() noexcept { x1 = x2 = y1 = y2 = 0.0; }
    double run(double x) noexcept
    {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }
};

// A filter by a list of numbers (its answer to one click). The memory is written twice, so the sum runs over one
// piece.
struct LongFilter {
    std::vector<double> taps;
    std::vector<double> memory;
    std::size_t i = 0;
    void prepare(std::size_t length) { taps.assign(length, 0.0); memory.assign(2 * length, 0.0); i = 0; }
    void load(const std::vector<double>& h) noexcept;  // same length as prepared
    void clear() noexcept;
    double run(double x) noexcept;
};

std::array<double, 5> passFilter(bool high, double hz, double fs) noexcept;
std::array<double, 5> bandFilter(double hz, double width, double fs) noexcept;
std::array<double, 5> peakFilter(double hz, double dB, double fs) noexcept;

// One voice of the tube. prepare() allocates; start() and nextSample() do not.
class Synth {
public:
    // maxSlices: the longest tube this voice will play, in slices (Score::slices times the longest Head::length).
    void prepare(double fs, int maxSlices);
    // Plays `score` from `startSample` (rounded down to a block of 32): the tube and all filters start empty, as in a
    // new geckospeach-core.js Voice. `pulses` may be the score's own or the caller's (sung) pulses.
    void start(const Score& score, const PulseView& pulses, std::int64_t startSample, const Head& head = {}) noexcept;
    void setPulses(const PulseView& pulses) noexcept { pulses_ = pulses; }
    [[nodiscard]] double nextSample() noexcept;

    [[nodiscard]] std::int64_t sample() const noexcept { return sample_; }
    [[nodiscard]] double time() const noexcept { return static_cast<double>(sample_) / fs_; }
    [[nodiscard]] bool prepared() const noexcept { return maxSlices_ > 0; }
    [[nodiscard]] std::size_t period() const noexcept { return folds_.period; }
    [[nodiscard]] int slices() const noexcept { return n_; }

private:
    struct Pocket {
        int at = 0;
        std::vector<double> waves;
        std::size_t i = 0;
        double loss = 1.0;
        double a = 0.0, b = 0.0, c = 0.0, share = 0.0;
        double back() const noexcept { return waves[i]; }
        void turn(double wave) noexcept
        {
            waves[i] = wave * loss;
            if (++i == waves.size())
                i = 0;
        }
    };
    struct Joint {
        int at = 0;
        double a = 0.0, b = 0.0, c = 0.0, share = 0.0;
    };
    struct PulseShape {
        double opens = 0.0, closes = 0.0, fall = 0.0, shift = 0.0, growth = 0.0, turn = 0.0, size = 0.0;
    };
    struct Folds {
        std::size_t period = 0;
        std::int64_t shapeOf = -1;
        PulseShape shape;
        double size = 0.0;
        double flow = 0.0;
        double voiced = 0.0;
    };

    // tube
    void buildTube(int n);  // allocates only when n is larger than any before
    void resetTube() noexcept;
    void glide(double f) noexcept;
    void setShape(const double* areas, double noseArea, double tongueArea) noexcept;
    [[nodiscard]] double lossOf(double area) const noexcept;
    void noseBorder(int i) noexcept;
    [[nodiscard]] double tubeStep(double throat, double hiss, double place) noexcept;
    [[nodiscard]] double noseStep(double first) noexcept;
    double branch(int i, double a, double b, double c, double share, double back) noexcept;
    template <class J>
    double joint(J& j, double back) noexcept { return branch(j.at, j.a, j.b, j.c, j.share, back); }

    // voice
    void nextShape() noexcept;
    [[nodiscard]] double valve() noexcept;
    [[nodiscard]] double foldPulse(double t) noexcept;
    [[nodiscard]] double ownPulse(std::size_t k, double part) const noexcept;
    [[nodiscard]] double valueAt(Track track, double t) const noexcept;
    void areasAt(double t) noexcept;
    [[nodiscard]] double random() noexcept;

    double fs_ = 48000.0;
    int maxSlices_ = 0;
    const Score* score_ = nullptr;
    PulseView pulses_;
    std::int64_t sample_ = 0;
    std::uint32_t seed_ = 7;
    std::size_t stop_ = 0;

    // Tube
    int n_ = 0;
    double slice_ = 0.0;
    int half_ = 0;
    double lipEcho_ = 0.0;
    std::vector<double> right_, left_, toRight_, toLeft_, root_;
    std::vector<double> turned_, passed_, loss_, turnedFrom_, passedFrom_, lossFrom_, turnedBy_, passedBy_, lossBy_;
    double lipIn_[2] {}, lipOut_[2] {};
    double lip0_ = 0.0, lip1_ = 0.0, lip2_ = 0.0;
    Joint nose_;
    Pocket larynxPocket_, tonguePocket_;
    std::vector<int> walls_;
    std::vector<double> wallArea_, wallRoot_, wallLeft_, wallRight_, wallShare_, wallFrom_, wallBy_, wallIn_, wallOut_;
    double wall0_ = 0.0, wall1_ = 0.0, wall2_ = 0.0;
    std::vector<double> noseAreas_, noseRight_, noseLeft_, noseTurned_, nosePassed_, noseLoss_;
    std::vector<double> noseAreasAtRest_;
    double nostril_ = 0.0;
    double noseArea_ = 0.0;

    // Mouth
    struct Wave {
        double taper = 0.0;
        double w[6] {};
    };
    std::vector<Wave> waves_;
    std::vector<double> widths_, areas_;
    double open_ = 0.0;
    std::vector<double> openness_;  // Head::open at each slice: the width is multiplied by it

    // Voice
    Folds folds_;
    struct Gain {
        double breathLow = 0.0, breathHigh = 0.0, hissInside = 0.0, hissOutside = 0.0, hissPlace = 1.0;
        double hissCorner = 0.0, hissLevel = 0.0;
    } gain_;
    Biquad breathLow_, breathHigh_, peak_, top1_, top2_;
    LongFilter breathColour_, breathBands_, hissColour_, microphone_, roomColour_;
    double speed500Hz_ = 0.0;
    double belowTop_ = 0.0, below500Hz_ = 0.0, lastRush_ = 0.0, room_ = 0.0;
    double skin_[6] {};
    double skinSpeed_ = 0.0;
    double humLevel_ = 0.0;
    double roomLevel_ = 0.0;
};

}  // namespace downspout::sam::gecko
