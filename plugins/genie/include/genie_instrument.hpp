#pragma once

// Genie instrument engine: MIDI -> per-voice (f0, power) -> DDSP decoder ->
// harmonic bank + filtered noise. Portable, no DPF.
//
// Timing
//  * Each voice runs its own decoder frame clock (model frame rate, 50 Hz),
//    started at its note-on sample, so onsets are sample-accurate. Frame i of a
//    voice lasts floor((i+1)*sr/rate) - floor(i*sr/rate) samples (exact on
//    average at any sample rate).
//  * At each frame boundary the voice computes the envelope and pitch for the
//    END of the frame, runs one decoder step, pushes the noise frame (audible
//    after NoiseFilter::latency() samples) and schedules the matching harmonic
//    target to start that same number of samples later. Harmonics and noise
//    stay aligned with no audio delay line. latencySamples() is the noise FIR's
//    group delay (its centre tap). The windowed linear-phase FIR pre-rings
//    quietly from the note-on sample itself (measured -33 dB against the next
//    frame); the harmonics start at the group delay. Both ramp over one frame
//    to their first target.
//
// Dynamics: a linear-amplitude ADSR scaled by velocity, converted to power dB
// (floor -80 dB) as the network's loudness input. The network shapes the
// timbre from that. After the release ends, the voice spends two frames ramping
// to exact zero and frees itself.
//
// Threading: setModel() and prepare() allocate and must not overlap process().
// The DPF wrapper (phase 5) hands models over without blocking the audio thread.

#include "genie_adapter.hpp"
#include "genie_harmonic_bank.hpp"
#include "genie_model.hpp"
#include "genie_noise_filter.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace genie {

struct InstrumentParams {
    int voices = 6;               // 1..8; 1 = mono legato
    float attackMs = 40.0f;       // 0..2000
    float decayMs = 200.0f;       // 0..4000
    float sustain = 0.8f;         // 0..1, linear envelope level
    float releaseMs = 250.0f;     // 5..5000
    float loudnessDb = -10.0f;    // network power at full velocity and envelope, -40..0
    float velocitySens = 0.6f;    // 0..1: velocity 0 is this x 30 dB quieter than 127
    float tuneCents = 0.0f;       // -100..100
    float bendRange = 2.0f;       // semitones, 0..24
    float glideMs = 0.0f;         // 0..2000, from the previous note's pitch
    float outputDb = -6.0f;       // -60..12
    bool operator==(const InstrumentParams&) const = default;
};

// What the network hears, as opposed to what is played (genome L2; identity by default).
struct Conditioning {
    float f0ShiftSemitones = 0.0f;
    float vibratoDepthSt = 0.0f;   // network-only vibrato, restarted at each note-on
    float vibratoRateHz = 5.0f;
    float powerOffsetDb = 0.0f;
    float powerGamma = 1.0f;       // network power input (DDSP-scaled, 0..1) -> pw^gamma
};

struct MidiEvent {
    std::uint32_t offset = 0;     // sample within the block
    std::uint8_t data[3] = {0, 0, 0};
};

inline constexpr int kMaxVoices = 8;

class Instrument {
public:
    Instrument();
    ~Instrument();
    Instrument(Instrument&&) noexcept;
    Instrument& operator=(Instrument&&) noexcept;

    void prepare(double sampleRate);
    void setModel(std::shared_ptr<const Model> model);
    void setParams(const InstrumentParams& p);
    void setConditioning(const Conditioning& c);
    void setAdapter(const Adapter& a);
    // Genome L3: blend a second model's outputs (amount 0..1). Allocates and resets the voices;
    // returns false (and changes nothing) if the models' output shapes or rates differ.
    // nullptr removes the blend. Kept across setModel().
    bool setBlend(std::shared_ptr<const Model> other, float amount);   // genome L1; computes partial ratios (no allocation)
    const InstrumentParams& params() const { return params_; }

    // Silence everything and clear voice/decoder state; keeps model and params (host activate()).
    void reset();

    // Mono output, replaced (not added). events must be sorted by offset; offsets >= n are ignored.
    void process(float* out, std::size_t n, const MidiEvent* events, std::size_t eventCount);

    int activeVoices() const;
    std::size_t latencySamples() const;

private:
    class Voice;
    void handle(const MidiEvent& e);
    void noteOn(int note, int velocity);
    void noteOff(int note);
    Voice* allocate();
    void releaseAll(bool hard);
    void applyRatios();

    double sampleRate_ = 48000.0;
    std::shared_ptr<const Model> model_;
    std::shared_ptr<const Model> blendModel_;
    float blendAmount_ = 0.0f;
    InstrumentParams params_;
    Conditioning conditioning_;
    Adapter adapter_;
    std::vector<std::unique_ptr<Voice>> voices_;
    std::uint64_t noteCounter_ = 0;
    float bendSemis_ = 0.0f;
    bool sustainPedal_ = false;
    float lastPitch_ = -1.0f;            // MIDI pitch of the most recent note (glide source)
    std::array<std::uint8_t, 128> held_{};   // keys physically down
    std::vector<int> monoStack_;         // mono mode: held notes in order (capacity 128, never grows)
};

} // namespace genie
