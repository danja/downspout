#pragma once

// The kit: nine pieces, each a bank of ringing modes that stays in place between hits. A hit is a push on the bank, so
// rolls build up, a control moves what is already ringing, and one piece can set another going.

#include "nodal_model.hpp"
#include "nodal_room.hpp"

#include "downspout/request_counter.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace downspout::nodal {

struct MidiMessage {
    std::uint32_t frame = 0;
    std::uint8_t status = 0, data1 = 0, data2 = 0;
};

// Which part of which piece a note plays.
enum class Touch : std::uint8_t { Spot, Rim, SideStick, Bell, Edge, Closed, ClosedEdge, Foot, OpenHat, OpenEdge };
struct NoteTarget { int piece = -1; Touch touch = Touch::Spot; };

class Engine {
public:
    static constexpr int kBlock = 32;

    Engine();
    void prepare(double sampleRate);           // allocates; keeps every setting
    void reset();                              // silence; keeps every setting

    void setParameter(int index, float value);
    [[nodiscard]] float parameter(int index) const;

    void process(float* left, float* right, std::uint32_t frames, const MidiMessage* midi, int midiCount);

    // For tests and tools.
    void strike(int piece, double spot, double angle, double force);
    [[nodiscard]] NoteTarget targetOf(int note) const;
    [[nodiscard]] const Model& model(const int piece) const { return banks_[static_cast<std::size_t>(piece)].model; }
    [[nodiscard]] int awakeModes() const;

private:
    struct Push { int left = 0, length = 0, touch = 0; float height = 0.0f, touchHeight = 0.0f; };
    struct Bank {
        Model model;
        alignas(32) Model::Row re {}, im {}, cosine {}, sine {}, omega {};
        alignas(32) std::array<Model::Row, 2> gains {};
        std::array<Push, 2> push {};
        std::array<bool, kMaxModes / kLanes> awake {}, hasAir {};
        std::array<float, kTiers> hold {{1.0f, 1.0f, 1.0f}};      // extra loss per sample for each tier
        double stretch = 0.0;                  // how much tighter the skin is pulled just now
        double open = 1.0, openTarget = 1.0;
        float activity = 0.0f, lastSpot = 0.0f, lastAngle = 0.0f;
        float buzz = 0.0f;
        std::array<std::array<float, 3>, 2> wire {};        // filters for the rattle, one set for each side
        float gainL = 0.0f, gainR = 0.0f;
        int nextPush = 0;
        bool dirty = true, asleep = true, held = false, damped = false, hears = false;
        std::uint32_t noise = 1, noiseAbove = 2;
    };
    struct Feed { const float* gain; const float* signal; };

    void rebuild(int piece);
    void tick();
    [[nodiscard]] float heard(int piece, int at) const;
    void handle(const MidiMessage& m);
    void playNote(int note, float velocity);
    void renderPiece(int piece, int phase, int frames, float* left, float* right);
    template <int Feeds>
    static void ringChunk(Bank& b, int first, int frames, const Feed* feeds, float stretch, float hold, float* left, float* right, float* motion);
    void ringRange(Bank& b, int first, int last, int frames, const Feed* feeds, int feedCount, int airFeed, float stretch, float hold, float* left, float* right, float* motion);
    [[nodiscard]] float value(const int index) const { return values_[static_cast<std::size_t>(index)]; }
    [[nodiscard]] float control(const int piece, const int c) const { return value(pieceIndex(piece, c)); }
    [[nodiscard]] float global(const int g) const { return value(globalIndex(g)); }
    [[nodiscard]] double chance();

    double rate_ = 48000.0;
    Values values_ {};
    std::array<float, kPanelCount> panel_ {{0.35f, 0.6f, 0.7f, 1.0f}};
    std::array<RequestCounter, kPieces + 1> requests_ {};
    std::array<float, 2> meter_ {};
    std::atomic<int> writes_ {0};              // settings that arrived since the last block
    double restoring_ = 0.0;                   // seconds during which counts are taken as restored, not pressed
    std::array<Bank, kPieces> banks_ {};
    Room room_;
    alignas(32) std::array<std::array<float, kBlock>, kPieces> airNow_ {}, airBefore_ {};
    std::array<float, 3> placeCc_ {{-1.0f, -1.0f, -1.0f}};      // snare, ride, toms
    float volume_ = 1.0f, pedal_ = -1.0f;
    std::uint32_t random_ = 0x1234567u;
    int phase_ = 0, buildWait_ = 0, nextBuild_ = 0;
    bool prepared_ = false;
};

}  // namespace downspout::nodal
