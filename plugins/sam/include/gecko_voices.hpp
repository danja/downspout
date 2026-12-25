#pragma once

// Part of the C++ port of Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.

#include "gecko_speaker.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace downspout::sam {

// ── The Gecko voice: Geckospeach (by Dan Brickley, danbri.org) as Sam's second voice ─
//
// Geckospeach plans a whole sentence before it can say any of it: how long each sound is, the melody, how the mouth
// moves. So the text is turned into one score on a worker thread whenever the text, Speed, Pitch, Phonetic or the
// sample rate change, and the audio thread plays one token's part of that score when Sam would speak that token. The
// tube itself (gecko::Synth) runs live, so a key can sing a word at its own pitch. See docs/gecko.md.

// What a score is built from.
struct GeckoRequest {
    std::string text;
    bool phonetic = false;
    int speed = 72;
    int pitch = 64;
    double fs = 0.0;
    bool operator==(const GeckoRequest&) const = default;
};

struct GeckoScore {
    GeckoRequest request;
    gecko::Spoken spoken;
};

// Sam's Speed (lower is faster, 72 normal) and Pitch (lower is higher, 64 normal) as Geckospeach's rate and pitch.
// The geckospeach page speaks at rate 1.3, pitch 0.8; Sam's defaults give exactly that.
[[nodiscard]] double geckoRate(int speed) noexcept;
[[nodiscard]] double geckoPitch(int pitch) noexcept;

// Sam's Mouth and Throat (0-255, 128 = Geckospeach's own voice) as the shape of the head. As with SAM, a higher Throat
// is a smaller voice and a higher Mouth raises the first resonance. They are not part of the score, so a change is
// heard from the next word.
[[nodiscard]] gecko::Head geckoHead(int mouth, int throat) noexcept;

// Builds a score for one request (what the worker runs; also for tests).
[[nodiscard]] std::unique_ptr<GeckoScore> buildGeckoScore(const GeckoRequest& request);

class GeckoBank {
public:
    static constexpr std::size_t kVoices = 4;
    static constexpr std::size_t kMaxPulses = 16384;  // a live voice's closings: 16 s at 1 kHz

    // The worker calls `source` every few ms; it fills the request and returns true when a score is wanted.
    using Source = std::function<bool(GeckoRequest&)>;
    explicit GeckoBank(Source source);
    ~GeckoBank();
    GeckoBank(const GeckoBank&) = delete;
    GeckoBank& operator=(const GeckoBank&) = delete;

    // Allocates the voices for this rate. Not on the audio thread.
    void prepare(double fs);
    // Blocks until the worker has built (or tried) a score for what `source` now gives. For tests and offline use.
    void waitUntilBuilt();

    // ── Audio thread: no allocation, no waiting ────────────────────────────
    void poll();  // takes a new score in, hands back old ones
    // The score for this text, or null while it is being made.
    [[nodiscard]] const GeckoScore* scoreFor(const std::string& text) const noexcept;
    // Speaks token `slot` of `score`, from `seek` s into it. hz > 0: sung at that pitch (live pulses); otherwise with
    // the melody of the score. Returns false when the token says nothing.
    bool start(const GeckoScore& score, std::size_t slot, double hz, float gain, int note, int channel, double seek,
               const gecko::Head& head = {});
    void release(float samples, int note, int channel, bool matchNote) noexcept;
    void setBend(double ratio) noexcept { bend_ = ratio; }
    void clear() noexcept;
    [[nodiscard]] float tick() noexcept;
    [[nodiscard]] std::size_t activeVoices() const noexcept;

private:
    struct Voice {
        gecko::Synth synth;
        const GeckoScore* score = nullptr;
        std::vector<double> times;
        std::vector<float> slack, level, weights;
        std::size_t pulses = 0;
        double hz = 0.0;  // > 0: live pulses
        std::int64_t sample = 0, fadeIn = 0, fadeOutFrom = 0, end = 0;
        float gain = 1.0f;
        float releaseGain = 1.0f, releaseStep = 0.0f;
        float lastOut = 0.0f;
        std::uint64_t age = 0;
        int note = -1, channel = 0;
        bool active = false, releasing = false;
    };
    void run();
    void pulsesUntil(Voice& voice, double t) noexcept;
    [[nodiscard]] bool inUse(const GeckoScore* score) const noexcept;

    Source source_;
    std::atomic<bool> quit_ {false};
    std::atomic<std::uint64_t> builds_ {0};  // requests the worker has finished
    std::thread worker_;

    std::mutex mutex_;  // pending_ and retired_; the audio thread only try_locks it
    std::unique_ptr<GeckoScore> pending_;
    std::array<std::unique_ptr<GeckoScore>, kVoices + 2> retired_;

    // audio thread
    std::array<std::unique_ptr<GeckoScore>, kVoices + 2> held_;
    const GeckoScore* current_ = nullptr;
    std::array<Voice, kVoices> voices_;
    double fs_ = 0.0;
    double bend_ = 1.0;
    float stealTail_ = 0.0f;
    std::uint64_t clock_ = 0;
};

}  // namespace downspout::sam
