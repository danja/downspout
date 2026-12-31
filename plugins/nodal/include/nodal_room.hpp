#pragma once

// Where the kit stands and what the room does with it: a pair of overhead microphones that hear every piece from its own
// place, with one bounce off each wall, and a reverberant tail from an eight-line feedback network.

#include "nodal_params.hpp"

#include <array>
#include <vector>

namespace downspout::nodal {

struct Place { double x, y, z; };                         // metres; x to the listener's right, y away from the drummer
inline constexpr std::array<Place, kPieces> kPlaces {{
    {0.0, 0.45, 0.30}, {-0.30, 0.0, 0.65}, {-0.18, 0.45, 0.80}, {0.25, 0.45, 0.78}, {0.60, 0.0, 0.60},
    {-0.70, 0.10, 0.90}, {-0.55, 0.65, 1.35}, {0.75, 0.55, 1.10}, {1.00, 0.10, 1.30},
}};

class Room {
public:
    void prepare(double sampleRate);                      // allocates
    void reset();
    void set(float size, float walls);                    // cheap when nothing changed

    // Mono sound of one piece over the overheads; call for every piece before finish().
    void add(int piece, const float* sound, int frames);
    // Adds overheads * overheadGain and tail * tailGain to the outputs and moves on.
    void finish(float* left, float* right, int frames, float overheadGain, float tailGain);

    [[nodiscard]] double tailSeconds() const { return seconds_; }

private:
    static constexpr int kPaths = 5;                      // straight, then left, right, front and back walls
    static constexpr int kLines = 8;
    struct Path { int delay[2]; float gain[2]; };

    double rate_ = 48000.0, seconds_ = 1.0;
    float size_ = -1.0f, walls_ = -1.0f;
    std::array<std::array<Path, kPaths>, kPieces> paths_ {};
    std::vector<float> scatterL_, scatterR_, send_;       // sums written ahead of time, read once
    std::vector<std::vector<float>> lines_;
    std::array<double, kLines> length_ {}, target_ {};
    std::array<float, kLines> back_ {}, dull_ {};
    std::array<std::size_t, kLines> write_ {};
    std::size_t at_ = 0, mask_ = 0, lineMask_ = 0;
    float dullness_ = 0.3f;
};

}  // namespace downspout::nodal
