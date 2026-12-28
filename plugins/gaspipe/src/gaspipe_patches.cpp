#include "gaspipe_patches.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::gaspipe {
namespace {

struct Info { const char* name; const char* hint; };
constexpr std::array<Info, kPatchCount> kInfo {{
    {"First Breath", "Steam and an octave flue. Push Overblow slowly: the pipe jumps to its octave."},
    {"Harbour Flute", "One airy flue. Embouchure bends it; Gust leans into the note."},
    {"Kettle Pan", "A stopped pipe with a chiff. Short notes, then Space."},
    {"Night Clarinet", "Mono reed with glide. Overlap notes for legato; Breath is the bow arm."},
    {"Steel Oboe", "Open reed, hard saturation. Turn Symmetry both ways."},
    {"Brass Boiler", "Three lip pipes. Overblow climbs the partials like a trombone."},
    {"Steam Bells", "Fully split pipes, struck. Split Point retunes the partials."},
    {"Glass Block", "Stiff and split, very short. Raise Loop Release for bowls."},
    {"Iron String", "A pluck of steam into a stiff loop. Try Strike with Hardness up."},
    {"Drone Cathedral", "Press Drone. Four pipes in a ring: move Couple and Distance slowly."},
    {"Beating Pair", "Two pairs a few cents apart. Couple pulls them into one note, Phase pushes them off it."},
    {"Leap Engine", "A synced LFO throws the flue between partials. Start the transport."},
    {"Chain Reaction", "Steam drives flue drives reed drives lip. Couple is the throttle."},
    {"Whistle Kettle", "Boiling over: resonant steam and a high flue. Hold Gust."},
    {"Ghost Train", "Reed and flue chugging in time. Choke stops it dead."},
    {"Talking Pipes", "Needs a sound on the input: it blows the pipes in place of steam."},
}};

class Editor {
public:
    explicit Editor(Values& v) noexcept : v_(v) {}
    void pipe(const int p, const int param, const float value) noexcept { put(pipeIndex(p, param), value); }
    void all(const int param, const float value) noexcept { for (int p = 0; p < kPipes; ++p) pipe(p, param, value); }
    void global(const int param, const float value) noexcept { put(globalIndex(param), value); }
    void envelope(const int p, const float a, const float d, const float s, const float r) noexcept
    {
        pipe(p, kAttack, a); pipe(p, kDecay, d); pipe(p, kSustain, s); pipe(p, kRelease, r);
    }
    // Pipe on, with its mouth, tuning and level.
    void voice(const int p, const Mouth m, const float tune, const float fine, const float level) noexcept
    {
        pipe(p, kPipeOn, 1.0f); pipe(p, kMouth, static_cast<float>(m)); pipe(p, kTune, tune); pipe(p, kFine, fine); pipe(p, kPipeLevel, level);
        pipe(p, kBore, m == Mouth::Reed ? 1.0f : 0.0f);
        pipe(p, kHighpass, m == Mouth::Reed ? -4.0f : -3.5f);
        pipe(p, kLowpass, m == Mouth::Reed ? 2.5f : 3.0f);
    }
    void lfo(const int l, const float rate, const float shape, const float depth, const int dest, const int target, const float fade = 0.0f) noexcept
    {
        put(lfoIndex(l, kLfoRate), rate); put(lfoIndex(l, kLfoShape), shape); put(lfoIndex(l, kLfoDepth), depth);
        put(lfoIndex(l, kLfoDest), static_cast<float>(dest)); put(lfoIndex(l, kLfoTarget), static_cast<float>(target)); put(lfoIndex(l, kLfoFade), fade);
    }
    // A synced LFO: `step` indexes kSyncQuarters.
    void synced(const int l, const int step, const float shape, const float depth, const int dest, const int target) noexcept
    {
        lfo(l, fromNormalized(kLfoSpecs[kLfoRate], static_cast<float>(step) / static_cast<float>(kSyncQuarters.size() - 1)), shape, depth, dest, target);
        put(lfoIndex(l, kLfoSync), 1.0f);
    }
    void clear() noexcept
    {
        all(kPipeOn, 0.0f);
        for (int l = 0; l < kLfos; ++l) lfo(l, 1.0f, 0.0f, 0.0f, 0, 0);
    }

private:
    void put(const int index, const float value) noexcept { v_[static_cast<std::size_t>(index)] = clampValue(valueSpec(index), value); }
    Values& v_;
};

// Brings each patch to the loudness of First Breath on the same chord, in dB. The struck patches are matched by
// peak instead. Checked by testPatchesAreLevelMatched.
constexpr std::array<float, kPatchCount> kTrimDb {{0.0f, 1.4f, 2.9f, 5.7f, 2.8f, 1.8f, 4.0f, 3.8f, 2.5f, -0.9f, -2.2f, -2.4f, -1.7f, 2.6f, 3.8f, -2.4f}};

constexpr int dest(const int pipeParam) noexcept { return pipeParam + 1; }

}  // namespace

const char* patchName(const int patch) noexcept { return kInfo[static_cast<std::size_t>(std::clamp(patch, 0, kPatchCount - 1))].name; }
const char* patchHint(const int patch) noexcept { return kInfo[static_cast<std::size_t>(std::clamp(patch, 0, kPatchCount - 1))].hint; }

void applyPatch(const int patch, Values& v) noexcept
{
    for (int i = 0; i < kSoundCount; ++i) v[static_cast<std::size_t>(i)] = defaultValue(i);
    Editor e(v);
    if (patch != 0) e.clear();
    switch (patch) {
    default: break;   // First Breath is the default sound
    case 1:   // Harbour Flute
        e.voice(0, Mouth::Flue, 0, 0, 0.7f);
        e.envelope(0, 70, 500, 0.8f, 180);
        e.pipe(0, kAirNoise, 0.3f); e.pipe(0, kCutoff, 4200); e.pipe(0, kLowpass, 2.4f); e.pipe(0, kLoopRelease, 0.35f);
        e.lfo(0, 4.6f, 0.0f, 0.07f, dest(kFine), 0, 1.4f);
        e.lfo(1, 4.6f, 0.0f, 0.12f, dest(kGain), 0, 1.4f);
        e.global(kSpace, 0.35f); e.global(kReverbSize, 40); e.global(kReverbDecay, 3.5f);
        break;
    case 2:   // Kettle Pan
        e.voice(0, Mouth::Flue, 0, 0, 0.7f);
        e.voice(1, Mouth::Steam, 12, 0, 0.3f);
        e.pipe(0, kBore, 1.0f); e.pipe(0, kAirNoise, 0.45f); e.pipe(0, kLoopDecay, 0.5f); e.pipe(0, kLoopRelease, 0.12f);
        e.pipe(0, kGain, 1.5f); e.envelope(0, 4, 260, 0.6f, 90);
        e.pipe(1, kAirNoise, 0.95f); e.pipe(1, kBore, 1.0f); e.pipe(1, kGain, 1.6f); e.envelope(1, 1, 70, 0.0f, 40);
        e.global(kSpace, 0.28f); e.global(kVelocity, 0.8f);
        break;
    case 3:   // Night Clarinet
        e.voice(0, Mouth::Reed, 0, 0, 0.72f);
        e.envelope(0, 45, 600, 0.75f, 90);
        e.pipe(0, kAirNoise, 0.05f); e.pipe(0, kLowpass, 2.2f);
        e.lfo(0, 5.2f, 0.0f, 0.05f, dest(kFine), 0, 1.8f);
        e.global(kVoiceMode, 1); e.global(kLegato, 1); e.global(kGlide, 0.09f); e.global(kSpace, 0.3f);
        break;
    case 4:   // Steel Oboe
        e.voice(0, Mouth::Reed, 0, 0, 0.6f);
        e.voice(1, Mouth::Reed, 12, 4, 0.35f);
        for (const int p : {0, 1}) {
            e.pipe(p, kBore, 0.12f); e.pipe(p, kSoftHard, 0.7f); e.pipe(p, kSymmetry, 0.45f); e.pipe(p, kLowpass, 4.0f); e.pipe(p, kEmbouchure, 0.7f);
            e.envelope(p, 25, 300, 0.85f, 70);
        }
        e.lfo(0, 5.6f, 0.0f, 0.06f, dest(kFine), 0, 0.8f);
        break;
    case 5:   // Brass Boiler
        e.voice(0, Mouth::Lip, 0, -4, 0.62f); e.voice(1, Mouth::Lip, 0, 5, 0.55f); e.voice(3, Mouth::Lip, -12, 0, 0.6f);
        e.all(kLowpass, 3.6f); e.all(kSymmetry, 0.35f); e.all(kAirNoise, 0.05f);
        for (const int p : {0, 1, 3}) e.envelope(p, 60.0f + 15.0f * static_cast<float>(p), 500, 0.8f, 110);
        e.global(kCouple, 0.15f); e.global(kSpace, 0.3f); e.global(kReverbSize, 60);
        break;
    case 6:   // Steam Bells
        e.voice(0, Mouth::Steam, 0, 0, 0.75f); e.voice(1, Mouth::Steam, 12, 3, 0.5f);
        e.all(kSplit, 1.0f); e.all(kHighpass, -4.0f); e.all(kLowpass, 6.5f); e.all(kLoopDecay, 5.0f); e.all(kLoopRelease, 3.5f); e.all(kPush, 0.0f);
        e.all(kAirNoise, 0.8f); e.all(kGain, 2.0f); e.all(kCutoff, 7000);
        e.pipe(0, kSplitPoint, 0.31f); e.pipe(1, kSplitPoint, 0.44f);
        for (const int p : {0, 1}) e.envelope(p, 1, 45, 0.0f, 20);
        e.global(kSpace, 0.35f); e.global(kReverbDecay, 5); e.global(kVelocity, 0.9f);
        break;
    case 7:   // Glass Block
        e.voice(0, Mouth::Steam, 12, 0, 0.8f);
        e.pipe(0, kSplit, 0.6f); e.pipe(0, kSplitPoint, 0.27f); e.pipe(0, kHarmonics, 0.55f); e.pipe(0, kHighpass, -4.0f); e.pipe(0, kLowpass, 5.0f);
        e.pipe(0, kLoopDecay, 0.45f); e.pipe(0, kLoopRelease, 0.4f); e.pipe(0, kPush, 0.0f); e.pipe(0, kGain, 2.0f); e.pipe(0, kAirNoise, 0.5f);
        e.pipe(0, kCutoff, 9000);
        e.envelope(0, 1, 18, 0.0f, 10);
        e.global(kSpace, 0.25f); e.global(kVelocity, 1.0f);
        break;
    case 8:   // Iron String
        e.voice(0, Mouth::Steam, 0, 0, 0.8f); e.voice(1, Mouth::Steam, 0, 6, 0.6f);
        e.all(kHarmonics, 0.22f); e.all(kHighpass, -4.0f); e.all(kLowpass, 5.5f); e.all(kLoopDecay, 4.0f); e.all(kLoopRelease, 0.3f); e.all(kPush, 0.0f);
        e.all(kGain, 2.0f); e.all(kAirNoise, 0.7f); e.all(kCutoff, 5000); e.all(kSoftHard, 0.5f);
        for (const int p : {0, 1}) e.envelope(p, 1, 25, 0.0f, 10);
        e.global(kVelocity, 0.9f); e.global(kCouple, 0.12f);
        break;
    case 9:   // Drone Cathedral
        e.voice(0, Mouth::Flue, 0, 0, 0.55f); e.voice(1, Mouth::Steam, -12, 4, 0.55f); e.voice(2, Mouth::Reed, 7, -2, 0.4f); e.voice(3, Mouth::Lip, -24, 0, 0.6f);
        e.envelope(0, 1800, 2000, 0.9f, 1500); e.envelope(1, 900, 2000, 0.9f, 2200); e.envelope(2, 3000, 2000, 0.8f, 1500); e.envelope(3, 600, 2000, 0.9f, 2500);
        e.lfo(0, 0.07f, 0.0f, 0.35f, dest(kPush), 1); e.lfo(1, 0.05f, 0.25f, 0.4f, dest(kEmbouchure), 0); e.lfo(2, 0.11f, 0.0f, 0.3f, kDestLevel, 3);
        e.global(kCouple, 0.3f); e.global(kDistance, 0.9f); e.global(kTopology, 1); e.global(kDrift, 5);
        e.global(kSpace, 0.5f); e.global(kReverbSize, 160); e.global(kReverbDecay, 11); e.global(kMorphTime, 6);
        break;
    case 10:  // Beating Pair
        e.voice(0, Mouth::Steam, 0, -9, 0.55f); e.voice(1, Mouth::Steam, 0, 9, 0.55f); e.voice(2, Mouth::Flue, 12, -6, 0.35f); e.voice(3, Mouth::Flue, 12, 6, 0.35f);
        for (int p = 0; p < kPipes; ++p) e.envelope(p, 120, 800, 0.85f, 250);
        e.global(kTopology, 0); e.global(kCouple, 0.1f); e.global(kPipeSpread, 0.9f); e.global(kDrift, 0);
        e.lfo(0, 0.09f, 0.25f, 0.5f, kDestCouple, 0);
        break;
    case 11:  // Leap Engine
        e.voice(0, Mouth::Flue, 0, 0, 0.7f); e.voice(3, Mouth::Lip, -12, 0, 0.5f);
        e.envelope(0, 10, 300, 0.9f, 100); e.envelope(3, 40, 300, 0.85f, 120);
        e.synced(0, 9, 1.0f, 1.0f, kDestOverblow, 0);
        e.synced(1, 10, 0.75f, 0.5f, dest(kCutoff), 1);
        e.global(kOverblow, 0.45f); e.global(kSpace, 0.25f);
        break;
    case 12:  // Chain Reaction
        e.voice(0, Mouth::Steam, 0, 0, 0.45f); e.voice(1, Mouth::Flue, 7, 0, 0.5f); e.voice(2, Mouth::Reed, 0, 5, 0.5f); e.voice(3, Mouth::Lip, -12, 0, 0.55f);
        for (int p = 0; p < kPipes; ++p) e.envelope(p, 20.0f + 120.0f * static_cast<float>(p), 700, 0.8f, 200);
        e.global(kTopology, 2); e.global(kCouple, 0.45f); e.global(kDistance, 0.4f); e.global(kPhase, 60);
        break;
    case 13:  // Whistle Kettle
        e.voice(0, Mouth::Flue, 24, 0, 0.5f); e.voice(1, Mouth::Steam, 12, 0, 0.5f);
        e.pipe(0, kAirNoise, 0.35f); e.pipe(0, kResonance, 0.35f); e.envelope(0, 1500, 1000, 1.0f, 600);
        e.pipe(1, kAirNoise, 1.0f); e.pipe(1, kResonance, 0.55f); e.pipe(1, kCutoff, 1200); e.pipe(1, kEnvAmount, 0.5f); e.pipe(1, kGain, 1.5f); e.envelope(1, 900, 1000, 0.9f, 900);
        e.lfo(0, 7.5f, 1.0f, 0.12f, dest(kFine), 1);
        e.lfo(1, 0.6f, 0.0f, 0.3f, dest(kCutoff), 2);
        break;
    case 14:  // Ghost Train
        e.voice(1, Mouth::Flue, 12, 0, 0.45f); e.voice(2, Mouth::Reed, 0, 0, 0.6f); e.voice(0, Mouth::Steam, -12, 0, 0.5f);
        e.pipe(0, kAirNoise, 0.9f); e.pipe(0, kGain, 1.4f); e.pipe(0, kLoopDecay, 0.2f);
        e.synced(0, 9, 0.75f, 0.9f, dest(kGain), 1); e.synced(1, 7, 0.75f, 0.8f, dest(kGain), 3); e.synced(2, 3, 0.25f, 0.3f, kDestSpace, 0);
        e.global(kSpace, 0.4f); e.global(kReverbSize, 220); e.global(kReverbDecay, 7); e.global(kReverbTreble, 0.3f);
        break;
    case 15:  // Talking Pipes
        e.voice(0, Mouth::Steam, 0, 0, 0.8f); e.voice(1, Mouth::Steam, 7, 0, 0.6f); e.voice(2, Mouth::Steam, 12, 0, 0.55f);
        e.all(kBore, 0.0f); e.all(kPush, 0.0f); e.all(kLoopDecay, 0.6f); e.all(kLowpass, 5.0f); e.all(kHighpass, -4.0f); e.all(kAirNoise, 1.0f); e.all(kCutoff, 9000);
        e.global(kExtMix, 1.0f); e.global(kFollower, 15);
        break;
    }
    // The faders are square-law, so half the dB on the fader.
    const float trim = std::pow(10.0f, kTrimDb[static_cast<std::size_t>(std::clamp(patch, 0, kPatchCount - 1))] / 40.0f);
    if (trim != 1.0f)
        for (int p = 0; p < kPipes; ++p) e.pipe(p, kPipeLevel, v[static_cast<std::size_t>(pipeIndex(p, kPipeLevel))] * trim);
}

}  // namespace downspout::gaspipe
