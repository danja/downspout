#pragma once

#include "gaspipe_engine.hpp"
#include "gaspipe_midimix.hpp"

#include "downspout/request_counter.hpp"

#include <array>
#include <atomic>
#include <bitset>
#include <string>
#include <string_view>

namespace downspout::gaspipe {

struct TimedMessage {
    std::uint32_t frame = 0;
    ShortMessage message {};
};

// The part of the plugin with no host in it: owns the control values, scenes and undo, and joins the MIDImix to the engine.
class Processor {
public:
    using Changed = MidiMix::Changed;
    static constexpr int kMaxOutput = 32;
    static constexpr int kUndoDepth = 16;

    Processor();
    void prepare(double sampleRate);   // clears the sound, keeps the patch
    void reset() noexcept;

    // Host parameters by index: values, requests, patch, then read-only status.
    void setParameter(int index, float value) noexcept;
    [[nodiscard]] float parameter(int index) const noexcept;

    // `input` must be in frame order. LED messages are written to `output`; returns how many.
    int process(const float* inL, const float* inR, float* outL, float* outR, std::uint32_t frames, const Transport& transport,
                const TimedMessage* input, int inputCount, std::array<TimedMessage, kMaxOutput>& output) noexcept;

    // Values changed from inside (MIDImix, scenes, Vary, Undo) since the last call: the host has to be told.
    [[nodiscard]] Changed takeChanged() noexcept { const Changed c = changed_; changed_.reset(); return c; }

    // Scenes as text. Everything else is an ordinary parameter, which the host saves itself.
    [[nodiscard]] std::string serializeScenes() const;
    bool deserializeScenes(std::string_view text);   // all or nothing

    [[nodiscard]] const Values& values() const noexcept { return values_; }
    [[nodiscard]] const Engine& engine() const noexcept { return engine_; }

private:
    void midi(const ShortMessage& m) noexcept;
    void fire(int request) noexcept;
    void pushUndo(const Values& v) noexcept;
    void adopt(const float* sound, float morphSeconds) noexcept;
    void vary() noexcept;

    using Sound = std::array<float, kSoundCount>;
    Values values_ = defaultValues();
    Values lastBlock_ = defaultValues();   // as they were before this block's parameter changes
    // The host saves from its own thread. Held only while scenes are copied (microseconds), never while text is built.
    class SceneLock {
    public:
        explicit SceneLock(std::atomic_flag& f) noexcept : flag_(f) { while (flag_.test_and_set(std::memory_order_acquire)) {} }
        ~SceneLock() { flag_.clear(std::memory_order_release); }
        SceneLock(const SceneLock&) = delete;
        SceneLock& operator=(const SceneLock&) = delete;
    private:
        std::atomic_flag& flag_;
    };
    mutable std::atomic_flag sceneFlag_ = ATOMIC_FLAG_INIT;
    std::array<Sound, kScenes> scenes_ {};
    unsigned storedScenes_ = 0;
    int scene_ = 0;
    std::array<Sound, kUndoDepth> undo_ {};
    int undoTop_ = 0, undoCount_ = 0;
    std::array<RequestCounter, kRequestCount> requests_ {};
    float patch_ = 0.0f;
    bool started_ = false;
    // Hosts restore state into a running plugin (REAPER's own undo does): scenes first, then every parameter, request counts
    // included. For this many frames after scenes arrive, a changed count is a restored one and not a press.
    std::atomic<int> settling_ {0};
    [[nodiscard]] bool settling() const noexcept { return settling_.load(std::memory_order_relaxed) > 0; }
    bool dirty_ = true;
    float morph_ = 0.0f;
    Changed changed_ {};
    Engine engine_ {};
    MidiMix midimix_ {};
    double sampleRate_ = 48000.0;
    std::uint32_t leds_ = 0;
    std::uint32_t rng_ = 0x2545f491u;
};

}  // namespace downspout::gaspipe
