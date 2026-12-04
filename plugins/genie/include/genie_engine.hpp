#pragma once

// Genie's audio-thread engine (portable; the DPF wrapper is a thin shell around it).
//
// A Rig is one playable sound: an Instrument and EffectStage prepared at the host rate
// and configured from a resolved genome. Rigs and preview clips are built on the main
// thread (buildRig, buildPreview: they allocate and load) and handed to the audio
// thread, which only swaps pointers:
//   - setRig: the new rig takes over at once; the old one keeps playing and fades out
//     over kCrossfadeMs, so held notes end smoothly instead of clicking;
//   - setPreview: the probe phrase, pre-rendered, plays once on top of the live voices
//     (a preview never touches them).
// The caller keeps every rig and clip it handed over alive until the engine has let go
// of it (see released()); the engine never frees anything on the audio thread.
//
// EffectEngine: pitch-tracks a mono audio input (Decimator + YIN) and drives the DDSP
// decoder as a monophonic pitch-follower. The dry signal is delayed by latencySamples()
// so it time-aligns with the wet output for the dry/wet mix.

#include "genie_effects.hpp"
#include "genie_instrument.hpp"
#include "genie_library.hpp"
#include "genie_pitch.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace genie {

struct Rig {
    Genome genome;
    Instrument instrument;
    EffectStage effects;
};

struct PreviewClip {
    std::vector<float> left, right;
};

// Main thread. sampleRate is the host rate.
std::shared_ptr<Rig> buildRig(const Genome& g, ModelLibrary& library, double sampleRate, std::string* error);
std::shared_ptr<PreviewClip> buildPreview(const Genome& g, ModelLibrary& library, double sampleRate, std::string* error);

class Engine {
public:
    static constexpr double kCrossfadeMs = 15.0;

    // Allocates scratch for blocks up to maxBlock (longer blocks are split).
    void prepare(double sampleRate, std::size_t maxBlock);
    void reset();   // silence: voices, effect tails, preview (keeps the rig)

    // Audio thread from here on.
    void setRig(const std::shared_ptr<Rig>& rig);
    void setPreview(const std::shared_ptr<PreviewClip>& clip);
    void setPerformance(const InstrumentParams& p);

    // Stereo out, replaced. events sorted by offset (as Instrument::process).
    void process(float* left, float* right, std::size_t n, const MidiEvent* events, std::size_t eventCount);

    bool previewPlaying() const { return preview_ && previewPos_ < preview_->left.size(); }
    int activeVoices() const;
    float peakDb() const { return peakDb_; }
    // The pointers the engine still holds; anything else handed over may be freed.
    const Rig* currentRig() const { return rig_.get(); }
    const Rig* fadingRig() const { return fading_.get(); }
    const PreviewClip* currentPreview() const { return preview_.get(); }

private:
    void renderRig(Rig& rig, float* l, float* r, std::size_t n, const MidiEvent* events, std::size_t count);

    double sampleRate_ = 48000.0;
    std::size_t maxBlock_ = 0;
    std::shared_ptr<Rig> rig_, fading_;
    std::shared_ptr<PreviewClip> preview_;
    std::size_t previewPos_ = 0;
    std::size_t fadeLeft_ = 0, fadeLength_ = 1;
    InstrumentParams performance_;
    std::vector<float> mono_, fadeL_, fadeR_;
    float peakDb_ = -90.0f;
};

// ---- Effect-mode engine -------------------------------------------------------
//
// Pitch-tracks mono audio input and drives the DDSP instrument decoder from the
// detected f0/power. MIDI note events (note-on/off) are synthesised at block
// granularity whenever the detected pitch changes by more than a semitone or the
// voiced/unvoiced state changes.
//
// Latency: one YIN window (1024 / 16000 s = 64 ms). The dry input is delayed by
// that amount so that it lines up with the processed wet output at any dry/wet mix.
// Previews are not supported in effect mode (the breed panel still runs the instrument
// engine for previews).
class EffectEngine {
public:
    void prepare(double sampleRate, std::size_t maxBlock);
    void reset();

    void setRig(const std::shared_ptr<Rig>& rig);
    void setPerformance(const InstrumentParams& p);

    std::size_t latencySamples() const { return latency_; }

    // Stereo out, replaced. audioIn: mono at sampleRate, n frames.
    // dryWet: 0 = dry input pass-through (delayed), 1 = fully wet (re-synthesised).
    void process(float* left, float* right, std::size_t n,
                 const float* audioIn, float dryWet);

    int   activeVoices() const { return noteOn_ ? 1 : 0; }
    float peakDb()       const { return peakDb_; }
    const Rig* currentRig() const { return rig_.get(); }

private:
    void updateNote(float f0Hz, float powerDb);

    double      sampleRate_ = 48000.0;
    std::size_t maxBlock_   = 0;
    std::size_t latency_    = 0;

    std::shared_ptr<Rig> rig_;
    InstrumentParams     performance_;

    Decimator  dec_;
    YinDetector yin_;

    std::vector<float>      dec16_;
    std::vector<PitchFrame> pitchFrames_;

    std::vector<float> dryDelay_;   // circular delay line for the dry signal
    std::size_t        dryWrite_ = 0;

    std::vector<float> mono_, effectL_, effectR_;

    int  lastNote_ = -1;
    bool noteOn_   = false;

    float peakDb_ = -90.0f;
};

} // namespace genie
