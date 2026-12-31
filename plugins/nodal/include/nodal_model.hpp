#pragma once

// The physics: which patterns a skin or a metal plate can vibrate in, how fast each one goes, how long it lasts, how
// strongly it is heard, and how much of it a hit in a given place sets off. No audio is made here.

#include "nodal_params.hpp"

#include <array>
#include <cstdint>

namespace downspout::nodal {

inline constexpr int kLanes = 8;            // modes are worked on eight at a time
inline constexpr int kMaxModes = 1024;
inline constexpr int kMaxSkinModes = 384;
inline constexpr int kTiers = 3;            // a metal's low, middle and high modes; energy climbs from one to the next

struct Model {
    using Row = std::array<float, kMaxModes>;

    int count = 0;                          // always a multiple of kLanes; unused ones are silent
    int listed = 0;                         // of a skin's modes, how many are real patterns; the rest are stick and shell
    std::array<int, kTiers + 1> tier {};    // first mode of each tier
    double pitch = 0.0;                     // Hz of the pattern the ear takes as the note

    alignas(32) Row hz {};
    alignas(32) Row fade {};                // 1/s, amplitude
    alignas(32) Row left {}, right {};      // how loud a unit of motion is at each microphone
    alignas(32) Row motion {};              // how much it stretches or moves the piece as a whole
    alignas(32) Row air {};                 // how much a sound from another piece moves it
    alignas(32) Row drive {};               // metals: how much energy from the tier below reaches it
    alignas(32) Row unit {};                // strength of a unit hit before place and stick are counted
    std::array<std::int16_t, kMaxModes> across {}, rings {};
    std::array<std::uint8_t, kMaxModes> twin {}, node {}, stick {};
    alignas(32) Row order {};               // zero of the Bessel function, or wave number times radius
    std::array<float, kMaxModes> axis {};   // direction of a line across the piece, radians
};

// Rebuilds a model from one piece's kPieceParams values. Keeps each mode in its slot, so a piece can ring on while a
// control moves. Allocates nothing.
void buildModel(int piece, const float* values, double sampleRate, Model& model);

// How strongly each mode is moved by a hit `spot` of the way from the middle to the edge.
void strikeAt(int piece, const Model& model, double spot, double angle, double patch, float* gains);

// Shape of one pattern along the radius, 0 to 1, for drawing and tests.
[[nodiscard]] double skinShape(int across, int rings, double r);

// Building blocks, open to the tests.
[[nodiscard]] double besselJ(int order, double x);
[[nodiscard]] double skinZero(int across, int rings);          // j_mn
[[nodiscard]] double plateNumber(int across, int rings);       // free round plate: wave number times radius
void prepareTables();                                           // slow the first time; call before audio starts

// A hit is a rounded push, and this much of it comes in a sharper touch at the start, this much shorter.
inline constexpr double kFirstTouch = 0.16, kTouchLength = 0.14;
struct Contact { double seconds; double patch; };              // how long a beater touches, and how wide it is (m)
[[nodiscard]] Contact contactOf(int piece, float beater, double force);

}  // namespace downspout::nodal
