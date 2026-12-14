#include "counterpointer_engine.hpp"

#include "counterpointer_transport.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace downspout::counterpointer {
namespace {

struct Rng {
    std::uint32_t state = 0x12345678u;

    void seed(const std::uint32_t value)
    {
        state = value == 0 ? 0x12345678u : value;
    }

    std::uint32_t next()
    {
        std::uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }

    float nextFloat()
    {
        return static_cast<float>(next() & 0x00ffffffu) / static_cast<float>(0x01000000u);
    }
};

struct ScaleDef {
    const int* intervals = nullptr;
    int count = 0;
};

static const int kScaleChromatic[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
static const int kScaleMajor[] = {0, 2, 4, 5, 7, 9, 11};
static const int kScaleNatMinor[] = {0, 2, 3, 5, 7, 8, 10};
static const int kScaleHarmMinor[] = {0, 2, 3, 5, 7, 8, 11};
static const int kScalePentMajor[] = {0, 2, 4, 7, 9};
static const int kScalePentMinor[] = {0, 3, 5, 7, 10};
static const int kScaleBlues[] = {0, 3, 5, 6, 7, 10};
static const int kScaleDorian[] = {0, 2, 3, 5, 7, 9, 10};
static const int kScaleMixolydian[] = {0, 2, 4, 5, 7, 9, 10};
static const int kScaleLydian[] = {0, 2, 4, 6, 7, 9, 11};
static const int kScaleMelodicMinor[] = {0, 2, 3, 5, 7, 9, 11};
static const int kScaleWholeTone[] = {0, 2, 4, 6, 8, 10};
static const int kScaleAltered[] = {0, 1, 3, 4, 6, 8, 10};
static const int kScaleHalfWholeDiminished[] = {0, 1, 3, 4, 6, 7, 9, 10};
static const int kScaleWholeHalfDiminished[] = {0, 2, 3, 5, 6, 8, 9, 11};
static const int kScaleBebopDominant[] = {0, 2, 4, 5, 7, 9, 10, 11};
static const int kScaleBebopMajor[] = {0, 2, 4, 5, 7, 8, 9, 11};
static const int kScaleBebopMinor[] = {0, 2, 3, 4, 5, 7, 9, 10};
static const int kScalePhrygian[] = {0, 1, 3, 5, 7, 8, 10};
static const int kScaleLocrian[] = {0, 1, 3, 5, 6, 8, 10};
static const int kScalePhrygianDominant[] = {0, 1, 4, 5, 7, 8, 10};
static const int kScaleIonian[] = {0, 2, 4, 5, 8, 9, 11};
static const int kScaleNeapolitanMajor[] = {0, 1, 3, 5, 7, 9, 11};
static const int kScaleNeapolitanMinor[] = {0, 1, 3, 5, 7, 8, 11};

static const ScaleDef kScales[SCALE_COUNT] = {
    {kScaleChromatic, 12},
    {kScaleMajor, 7},
    {kScaleIonian, 7},
    {kScaleNatMinor, 7},
    {kScaleHarmMinor, 7},
    {kScaleMelodicMinor, 7},
    {kScaleDorian, 7},
    {kScalePhrygian, 7},
    {kScaleLydian, 7},
    {kScaleMixolydian, 7},
    {kScaleLocrian, 7},
    {kScalePhrygianDominant, 7},
    {kScaleNeapolitanMajor, 7},
    {kScaleNeapolitanMinor, 7},
    {kScalePentMajor, 5},
    {kScalePentMinor, 5},
    {kScaleBlues, 6},
    {kScaleWholeTone, 6},
    {kScaleAltered, 7},
    {kScaleHalfWholeDiminished, 8},
    {kScaleWholeHalfDiminished, 8},
    {kScaleBebopDominant, 8},
    {kScaleBebopMajor, 8},
    {kScaleBebopMinor, 8}
};

// What the input is playing at a point: the notes that started in the latest bin at or before it, or the notes
// carried over from earlier segments. `low` is the lowest of them, -1 when nothing has sounded.
struct Sounding {
    int low = -1;
    std::uint16_t pcs = 0;
};

int wrap12(const int value)
{
    int out = value % 12;
    if (out < 0)
        out += 12;
    return out;
}

std::uint32_t mix_u32(std::uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    return value;
}

std::uint32_t controls_seed(const Controls& controls)
{
    std::uint32_t seed = 0xC0217A3Du;
    seed ^= static_cast<std::uint32_t>(controls.key & 0xff);
    seed ^= static_cast<std::uint32_t>(controls.scale & 0xff) << 8;
    seed ^= static_cast<std::uint32_t>(controls.cycle_bars & 0xff) << 16;
    seed ^= static_cast<std::uint32_t>(controls.granularity & 0xff) << 24;
    seed ^= mix_u32(static_cast<std::uint32_t>(std::lround(controls.follow * 1000.0f)));
    seed ^= mix_u32(static_cast<std::uint32_t>(std::lround(controls.counter * 1000.0f)) << 1);
    seed ^= mix_u32(static_cast<std::uint32_t>(std::lround(controls.short_random * 1000.0f)) << 2);
    seed ^= mix_u32(static_cast<std::uint32_t>(std::lround(controls.long_random * 1000.0f)) << 3);
    seed ^= mix_u32(static_cast<std::uint32_t>(std::lround(controls.density * 1000.0f)) << 4);
    seed ^= mix_u32(static_cast<std::uint32_t>(std::lround(controls.embellish * 1000.0f)) << 5);
    seed ^= mix_u32(static_cast<std::uint32_t>(std::lround(controls.regularity * 1000.0f)) << 6);
    seed ^= mix_u32(static_cast<std::uint32_t>(std::lround(controls.color * 1000.0f)) << 7);
    return seed;
}

bool is_jazz_scale(const int scale)
{
    switch (scale)
    {
    case SCALE_DORIAN:
    case SCALE_MIXOLYDIAN:
    case SCALE_LYDIAN:
    case SCALE_MELODIC_MINOR:
    case SCALE_PHRYGIAN:
    case SCALE_LOCRIAN:
    case SCALE_PHRYGIAN_DOMINANT:
    case SCALE_WHOLE_TONE:
    case SCALE_ALTERED:
    case SCALE_HALF_WHOLE_DIMINISHED:
    case SCALE_WHOLE_HALF_DIMINISHED:
    case SCALE_BEBOP_DOMINANT:
    case SCALE_BEBOP_MAJOR:
    case SCALE_BEBOP_MINOR:
        return true;
    default:
        return false;
    }
}

float color_amount(const Controls& controls)
{
    const float color = clampf(controls.color, 0.0f, 1.0f);
    return is_jazz_scale(controls.scale) ? color : color * 0.45f;
}

Controls effective_controls_for_generation(const Controls& controls)
{
    Controls out = controls;
    const float irregularity = 1.0f - clampf(controls.regularity, 0.0f, 1.0f);
    const float color = color_amount(controls);

    out.short_random = clampf(controls.short_random * (0.18f + irregularity * 1.25f) + irregularity * 0.28f + color * 0.18f, 0.0f, 1.0f);
    out.long_random = clampf(controls.long_random * (0.10f + irregularity * 1.15f) + color * 0.08f, 0.0f, 1.0f);
    out.syncopation = clampf(controls.syncopation * (0.35f + irregularity * 0.95f) + irregularity * 0.18f + color * 0.12f, 0.0f, 1.0f);
    out.rhythm_follow = clampf(controls.rhythm_follow * (0.55f + controls.regularity * 0.45f), 0.0f, 1.0f);
    out.consonance = clampf(controls.consonance * (0.65f + controls.regularity * 0.35f) * (1.0f - color * 0.32f), 0.0f, 1.0f);
    out.embellish = clampf(controls.embellish + color * 0.24f, 0.0f, 1.0f);
    out.span = clampf(controls.span + color * 0.18f, 0.0f, 1.0f);
    out.regularity = clampf(controls.regularity - color * 0.14f, 0.0f, 1.0f);
    return out;
}

bool scale_contains_pc(const int scaleIndex, const int key, const int notePc)
{
    const ScaleDef& scale = kScales[clampi(scaleIndex, 0, SCALE_COUNT - 1)];
    const int rel = wrap12(notePc - key);
    for (int i = 0; i < scale.count; ++i)
    {
        if (scale.intervals[i] == rel)
            return true;
    }
    return false;
}

int nearest_scale_note(const Controls& controls, const int target, const int minNote, const int maxNote)
{
    int best = clampi(target, minNote, maxNote);
    int bestDistance = 1024;
    for (int note = minNote; note <= maxNote; ++note)
    {
        if (!scale_contains_pc(controls.scale, controls.key, note))
            continue;
        const int distance = std::abs(note - target);
        if (distance < bestDistance)
        {
            best = note;
            bestDistance = distance;
        }
    }
    return best;
}

bool chromatic_approach_allowed(const Controls& controls, const int note, const int source)
{
    const float color = color_amount(controls);
    if (color <= 0.0001f) {
        return false;
    }
    if (scale_contains_pc(controls.scale, controls.key, note - 1) ||
        scale_contains_pc(controls.scale, controls.key, note + 1)) {
        int distance = std::abs(wrap12(note - source));
        if (distance > 6) {
            distance = 12 - distance;
        }
        return distance <= 2 || distance == 5 || distance == 6;
    }
    return false;
}

int register_center(const int reg)
{
    switch (reg)
    {
    case REGISTER_LOW:
        return 52;
    case REGISTER_HIGH:
        return 76;
    case REGISTER_MID:
    default:
        return 64;
    }
}

int bass_register_center(const Controls& controls)
{
    return clampi(register_center(controls.reg) - 12, 36, 64);
}

double timing_center(const SegmentCapture& capture)
{
    double best = -1.0;
    int bestIndex = 0;
    for (int i = 0; i < kTimingBins; ++i)
    {
        if (capture.timing_bins[static_cast<std::size_t>(i)] > best)
        {
            best = capture.timing_bins[static_cast<std::size_t>(i)];
            bestIndex = i;
        }
    }

    if (best <= 0.0001)
        return 0.0;
    return (static_cast<double>(bestIndex) + 0.5) / static_cast<double>(kTimingBins);
}

int interval_class(const int a, const int b)
{
    int distance = std::abs(wrap12(a - b));
    if (distance > 6)
        distance = 12 - distance;
    return distance;
}

double consonance_score(const int candidate, const int source, const float consonance)
{
    const int interval = interval_class(candidate, source);
    double score = 0.0;
    if (interval == 0)
        score = -0.4;
    else if (interval == 3 || interval == 4 || interval == 5 || interval == 7 || interval == 8 || interval == 9)
        score = 1.0;
    else if (interval == 2)
        score = 0.15;
    else
        score = -0.65;
    return score * static_cast<double>(consonance);
}

// The worst consonance of a candidate against every input pitch class sounding: a counter note has to agree with
// all of them, not with their average (the average of C and G is an E nobody played).
double consonance_against(const int candidate, const Sounding& ref, const float consonance)
{
    if (ref.pcs == 0)
        return ref.low >= 0 ? consonance_score(candidate, ref.low, consonance) : 0.0;
    double worst = std::numeric_limits<double>::infinity();
    for (int pc = 0; pc < 12; ++pc) {
        if ((ref.pcs & (1u << pc)) != 0)
            worst = std::min(worst, consonance_score(candidate, pc, consonance));
    }
    return worst;
}

// The line so far, for voice leading: the previous counter note, its interval from the one before, the input note
// under it and the perfect interval it made with that note (0 unison/octave, 7 fifth, -1 neither).
struct VoiceContext {
    int previousOutput = 60;
    int previousInterval = 0;
    int previousRef = -1;
    int previousPerfect = -1;
};

int perfect_interval(const int note, const int ref)
{
    if (ref < 0)
        return -1;
    const int interval = wrap12(note - ref);
    return interval == 0 || interval == 7 ? interval : -1;
}

// Parallel fifths and octaves: the same perfect interval twice running, both voices moving the same way.
bool parallel_perfect(const VoiceContext& voice, const int note, const int ref)
{
    if (voice.previousPerfect < 0 || ref < 0 || voice.previousRef < 0)
        return false;
    const int outputDelta = note - voice.previousOutput;
    const int refDelta = ref - voice.previousRef;
    return outputDelta != 0 && refDelta != 0 && (outputDelta > 0) == (refDelta > 0) &&
           perfect_interval(note, ref) == voice.previousPerfect;
}

bool strict_fugue_mode(const Controls& controls)
{
    return controls.regularity >= 0.88f &&
           controls.counter >= 0.72f &&
           controls.short_random <= 0.18f &&
           controls.long_random <= 0.12f;
}

void appendMidi(BlockResult& result,
                const std::uint32_t frame,
                const std::uint8_t size,
                const std::uint8_t b0,
                const std::uint8_t b1 = 0,
                const std::uint8_t b2 = 0,
                const std::uint8_t b3 = 0)
{
    if (result.eventCount >= kMaxScheduledMidiEvents)
        return;

    ScheduledMidiEvent& event = result.events[static_cast<std::size_t>(result.eventCount++)];
    event.frame = frame;
    event.size = size;
    event.data[0] = b0;
    event.data[1] = b1;
    event.data[2] = b2;
    event.data[3] = b3;
}

void appendMidi(BlockResult& result, const InputMidiEvent& event)
{
    if (result.eventCount >= kMaxScheduledMidiEvents)
        return;
    result.events[static_cast<std::size_t>(result.eventCount++)] = event;
}

int resolve_output_channel(const EngineState& state, const int configuredChannel)
{
    if (configuredChannel == 0)
        return clampi(state.lastInputChannel, 1, 16);
    return clampi(configuredChannel, 1, 16);
}

void emit_note_on(BlockResult& result, const std::uint32_t frame, const int note, const int velocity, const int outputChannel)
{
    const std::uint8_t channel = static_cast<std::uint8_t>(clampi(outputChannel, 1, 16) - 1);
    appendMidi(result,
               frame,
               3,
               static_cast<std::uint8_t>(0x90 | channel),
               static_cast<std::uint8_t>(clampi(note, 0, 127)),
               static_cast<std::uint8_t>(clampi(velocity, 1, 127)));
}

void emit_note_off(BlockResult& result, const std::uint32_t frame, const int note, const int outputChannel)
{
    const std::uint8_t channel = static_cast<std::uint8_t>(clampi(outputChannel, 1, 16) - 1);
    appendMidi(result,
               frame,
               3,
               static_cast<std::uint8_t>(0x80 | channel),
               static_cast<std::uint8_t>(clampi(note, 0, 127)),
               0);
}

void silence_output(EngineState& state, BlockResult& result, const std::uint32_t frame)
{
    if (state.activeOutput)
        emit_note_off(result, frame, state.activeOutputNote, state.activeOutputChannel);
    state.activeOutput = false;
    state.noteOffPending = false;
    state.noteOnPending = false;
    state.pendingHitActive.fill(false);
}

void clear_capture(std::array<SegmentCapture, kMaxSegments>& capture)
{
    for (SegmentCapture& segment : capture)
        segment = SegmentCapture {};
}

void clear_phrase(PhraseState& phrase)
{
    phrase = PhraseState {};
}

void clear_held_notes(EngineState& state)
{
    state.heldNotes.fill(false);
    state.heldVelocity.fill(0);
}

bool capture_has_material(const std::array<SegmentCapture, kMaxSegments>& capture, const int segmentCount)
{
    for (int i = 0; i < segmentCount; ++i)
    {
        const SegmentCapture& segment = capture[static_cast<std::size_t>(i)];
        if (segment.onset_weight > 0.0001)
            return true;
        for (double value : segment.duration)
        {
            if (value > 0.0001)
                return true;
        }
    }
    return false;
}

void capture_interval(EngineState& state,
                      const double beatsPerBar,
                      const int segmentCount,
                      const double absStart,
                      const double absEnd)
{
    if (absEnd <= absStart + 1e-12 || segmentCount <= 0)
        return;

    const int segment = counterpointer_segment_index_for_time(state.controls,
                                                              beatsPerBar,
                                                              segmentCount,
                                                              absStart + kBeatEpsilon);
    for (int note = 0; note < 128; ++note)
    {
        if (!state.heldNotes[static_cast<std::size_t>(note)])
            continue;
        state.capture[static_cast<std::size_t>(segment)].duration[static_cast<std::size_t>(note % 12)] += absEnd - absStart;
    }
}

void capture_onset(EngineState& state,
                   const double beatsPerBar,
                   const int segmentCount,
                   const double absBeats,
                   const std::uint8_t note,
                   const std::uint8_t velocity)
{
    if (segmentCount <= 0)
        return;

    const int segment = counterpointer_segment_index_for_time(state.controls,
                                                              beatsPerBar,
                                                              segmentCount,
                                                              absBeats + kBeatEpsilon);
    const double segmentBeats = counterpointer_segment_beats_for_controls(state.controls, beatsPerBar);
    const double cyclePos = counterpointer_wrapped_cycle_position(absBeats, state.controls, beatsPerBar);
    const double segmentPos = std::fmod(cyclePos, segmentBeats);
    const double rel = clampd(segmentPos / segmentBeats, 0.0, 0.999999);
    int bin = static_cast<int>(std::floor(rel * static_cast<double>(kTimingBins)));
    bin = clampi(bin, 0, kTimingBins - 1);

    const double weight = 0.35 + (static_cast<double>(velocity) / 127.0) * 0.65;
    SegmentCapture& capture = state.capture[static_cast<std::size_t>(segment)];
    capture.onset_weight += weight;
    capture.note_sum += static_cast<double>(note) * weight;
    capture.velocity_sum += static_cast<double>(velocity) * weight;
    capture.timing_bins[static_cast<std::size_t>(bin)] += weight;
    capture.bin_pcs[static_cast<std::size_t>(bin)] |= static_cast<std::uint16_t>(1u << (note % 12));
    int& low = capture.bin_low[static_cast<std::size_t>(bin)];
    low = low < 0 ? static_cast<int>(note) : std::min(low, static_cast<int>(note));
}

Sounding sounding_at(const SegmentCapture& segment, const int bin, const Sounding& carry)
{
    for (int b = clampi(bin, 0, kTimingBins - 1); b >= 0; --b) {
        if (segment.bin_pcs[static_cast<std::size_t>(b)] != 0)
            return {segment.bin_low[static_cast<std::size_t>(b)], segment.bin_pcs[static_cast<std::size_t>(b)]};
    }
    return carry;
}

// The bin with the most onset weight, -1 when the segment has no onsets.
int strongest_bin(const SegmentCapture& capture)
{
    double best = 0.0001;
    int bestIndex = -1;
    for (int i = 0; i < kTimingBins; ++i) {
        if (capture.timing_bins[static_cast<std::size_t>(i)] > best) {
            best = capture.timing_bins[static_cast<std::size_t>(i)];
            bestIndex = i;
        }
    }
    return bestIndex;
}

int source_note_for_segment(const std::array<SegmentCapture, kMaxSegments>& capture,
                            const int segment,
                            const int fallback)
{
    const SegmentCapture& direct = capture[static_cast<std::size_t>(segment)];
    if (direct.onset_weight > 0.0001)
        return clampi(static_cast<int>(std::lround(direct.note_sum / direct.onset_weight)), 0, 127);

    double best = 0.0;
    int bestPc = -1;
    for (int pc = 0; pc < 12; ++pc)
    {
        if (direct.duration[static_cast<std::size_t>(pc)] > best)
        {
            best = direct.duration[static_cast<std::size_t>(pc)];
            bestPc = pc;
        }
    }
    if (bestPc >= 0)
        return fallback + wrap12(bestPc - fallback);

    return fallback;
}

int source_velocity_for_segment(const SegmentCapture& capture)
{
    if (capture.onset_weight > 0.0001)
        return clampi(static_cast<int>(std::lround(capture.velocity_sum / capture.onset_weight)), 1, 127);
    return 92;
}

// Narmour-style melodic inertia: after a leap the line tends to turn back (and
// not overshoot), after a step it tends to keep going. Zero when inertia is off.
double inertia_score(const float inertia, const int previousInterval, const int outputDelta)
{
    if (inertia <= 0.0f || previousInterval == 0 || outputDelta == 0)
        return 0.0;
    const bool sameDirection = (previousInterval > 0) == (outputDelta > 0);
    const int previousSize = std::abs(previousInterval);
    const int size = std::abs(outputDelta);
    if (previousSize >= 5) {
        if (!sameDirection && size <= previousSize)
            return static_cast<double>(inertia) * 1.1;
        return sameDirection ? -static_cast<double>(inertia) * 0.6 : 0.0;
    }
    if (previousSize <= 2 && sameDirection && size <= 2)
        return static_cast<double>(inertia) * 0.5;
    return 0.0;
}

// Hits on a segment's first bin are strong; embellishments are weak and may pass by step.
enum class HitRole { strong, main, embellish };

double role_consonance_weight(const HitRole role)
{
    return role == HitRole::strong ? 1.2 : (role == HitRole::embellish ? 0.6 : 1.0);
}

int choose_output_note(const Controls& controls, const Sounding& ref, const VoiceContext& voice, const HitRole role, Rng& rng)
{
    const int center = register_center(controls.reg);
    const int minNote = clampi(center - 18, 0, 127);
    const int maxNote = clampi(center + 18, 0, 127);
    const int refNote = ref.low >= 0 ? ref.low : center;
    const int sourceDelta = voice.previousRef >= 0 ? clampi(refNote - voice.previousRef, -12, 12) : 0;
    const int maxLeap = 2 + static_cast<int>(std::lround(10.0f * controls.span));
    double bestScore = -std::numeric_limits<double>::infinity();
    int bestNote = nearest_scale_note(controls, center, minNote, maxNote);

    for (int note = minNote; note <= maxNote; ++note)
    {
        const bool inScale = scale_contains_pc(controls.scale, controls.key, note);
        const bool chromaticApproach = !inScale && chromatic_approach_allowed(controls, note, refNote);
        if (!inScale && !chromaticApproach)
            continue;

        const int outputDelta = clampi(note - voice.previousOutput, -12, 12);
        double score = 0.0;
        score -= std::abs(note - center) * 0.035;
        score -= std::max(0, std::abs(note - voice.previousOutput) - maxLeap) * 0.35;
        score += consonance_against(note, ref, controls.consonance) * role_consonance_weight(role);
        score += inertia_score(controls.inertia, voice.previousInterval, outputDelta);
        if (parallel_perfect(voice, note, refNote))
            score -= 1.4 * static_cast<double>(controls.consonance);
        if (role == HitRole::embellish)
            score += outputDelta == 0 ? -0.4 : (std::abs(outputDelta) <= 2 ? 0.3 : 0.0);
        if (chromaticApproach) {
            score += static_cast<double>(color_amount(controls)) * 0.32;
            score -= 0.26;
        }

        if (sourceDelta != 0)
        {
            if ((outputDelta > 0 && sourceDelta > 0) || (outputDelta < 0 && sourceDelta < 0))
                score += static_cast<double>(controls.follow) * 0.9;
            if ((outputDelta > 0 && sourceDelta < 0) || (outputDelta < 0 && sourceDelta > 0))
                score += static_cast<double>(controls.counter) * 1.25;
            score -= std::abs(std::abs(outputDelta) - std::abs(sourceDelta)) * static_cast<double>(controls.follow) * 0.08;
        }
        else
        {
            score += (outputDelta == 0 ? 0.25 : 0.0) * static_cast<double>(controls.follow);
            score += (std::abs(outputDelta) <= 2 ? 0.15 : 0.0) * static_cast<double>(controls.counter);
        }

        const double randomJitter = (static_cast<double>(rng.nextFloat()) - 0.5) *
                                    static_cast<double>(controls.short_random) * 1.8;
        score += randomJitter;
        score += static_cast<double>(color_amount(controls)) * static_cast<double>(std::abs(outputDelta) > 2 ? 0.10 : -0.02);

        if (score > bestScore)
        {
            bestScore = score;
            bestNote = note;
        }
    }

    return bestNote;
}

int choose_bass_descend_note(const Controls& controls,
                             const Sounding& ref,
                             const VoiceContext& voice,
                             const HitRole role,
                             const int segmentIndex,
                             const int segmentCount,
                             Rng& rng)
{
    const int center = bass_register_center(controls);
    const int minNote = clampi(center - 16, 24, 127);
    const int maxNote = clampi(center + 14, 0, 127);
    const float progress = segmentCount > 1
        ? static_cast<float>(segmentIndex) / static_cast<float>(segmentCount - 1)
        : 0.0f;
    const int descent = static_cast<int>(std::lround(progress * (7.0f + controls.span * 8.0f)));
    const int target = nearest_scale_note(controls, center + 7 - descent, minNote, maxNote);
    const int refNote = ref.low >= 0 ? ref.low : center + 12;
    const int sourceDelta = voice.previousRef >= 0 ? clampi(refNote - voice.previousRef, -12, 12) : 0;
    const int maxLeap = 3 + static_cast<int>(std::lround(7.0f * controls.span));

    double bestScore = -std::numeric_limits<double>::infinity();
    int bestNote = target;
    for (int note = minNote; note <= maxNote; ++note)
    {
        const bool inScale = scale_contains_pc(controls.scale, controls.key, note);
        const bool chromaticApproach = !inScale && chromatic_approach_allowed(controls, note, refNote);
        if (!inScale && !chromaticApproach)
            continue;

        const int outputDelta = clampi(note - voice.previousOutput, -12, 12);
        double score = 0.0;
        score -= std::abs(note - target) * 0.18;
        score -= std::abs(note - center) * 0.018;
        score -= std::max(0, std::abs(note - voice.previousOutput) - maxLeap) * 0.42;
        score += consonance_against(note, ref, controls.consonance) * 1.10 * role_consonance_weight(role);
        if (parallel_perfect(voice, note, refNote))
            score -= 1.4 * static_cast<double>(controls.consonance);

        if (sourceDelta > 0) {
            score += outputDelta < 0 ? 1.10 + static_cast<double>(controls.counter) * 1.20 : -0.55;
        } else if (sourceDelta < 0) {
            score += outputDelta <= 0 ? 0.42 : -0.16;
        } else {
            score += outputDelta <= 0 ? 0.32 : -0.20;
        }

        if (outputDelta == 0 && (segmentIndex > 0 || role == HitRole::embellish))
            score -= role == HitRole::embellish ? 0.4 : 0.12;
        if (chromaticApproach)
            score += static_cast<double>(color_amount(controls)) * 0.24 - 0.22;

        score += (static_cast<double>(rng.nextFloat()) - 0.5) * static_cast<double>(controls.short_random) * 0.45;

        if (score > bestScore)
        {
            bestScore = score;
            bestNote = note;
        }
    }

    return bestNote;
}

void sync_primary_from_hits(PhraseStep& step)
{
    step.active = false;
    step.hitCount = clampi(step.hitCount, 0, kMaxHitsPerSegment);

    for (int i = 0; i < step.hitCount; ++i)
    {
        const PhraseHit& hit = step.hits[static_cast<std::size_t>(i)];
        if (!hit.active)
            continue;

        step.active = true;
        step.note = hit.note;
        step.velocity = hit.velocity;
        step.onset = hit.onset;
        step.gate = hit.gate;
        return;
    }
}

// `rank` 0 is the segment's main hit, 1 and 2 its embellishments: softer and shorter.
PhraseHit make_hit(const Controls& controls, const int note, const int rank, const int velocity, const double onset)
{
    PhraseHit hit {};
    hit.active = true;
    hit.note = static_cast<std::uint8_t>(clampi(note, 0, 127));
    hit.velocity = static_cast<std::uint8_t>(clampi(static_cast<int>(std::lround(84.0 +
                                                                                  static_cast<double>(velocity - 84) *
                                                                                      static_cast<double>(controls.velocity_follow))) -
                                                        rank * 8,
                                                    1,
                                                    127));
    hit.onset = onset;
    hit.gate = clampd(static_cast<double>(controls.gate) *
                          (rank == 0 ? 1.0 : 0.58) *
                          (0.92 - static_cast<double>(controls.syncopation) * 0.20),
                      0.08,
                      1.0);
    return hit;
}

PhraseHit make_fugue_hit(const Controls& controls,
                         const int source,
                         const int subjectRoot,
                         const int segmentIndex,
                         const int hitIndex,
                         const int velocity,
                         const double inputOnset)
{
    PhraseHit hit {};
    hit.active = true;

    const int dominantRoot = subjectRoot + 7;
    const int subjectInterval = source - subjectRoot;
    const bool invert = color_amount(controls) >= 0.55f;
    const int target = dominantRoot + (invert ? -subjectInterval : subjectInterval);
    const int center = register_center(controls.reg);
    const int minNote = clampi(center - 20, 0, 127);
    const int maxNote = clampi(center + 20, 0, 127);
    const int ornament = hitIndex == 0 ? 0 : (hitIndex == 1 ? -1 : 1);

    hit.note = static_cast<std::uint8_t>(nearest_scale_note(controls, target + ornament, minNote, maxNote));
    hit.velocity = static_cast<std::uint8_t>(clampi(static_cast<int>(std::lround(78.0 +
                                                                                  static_cast<double>(velocity - 78) *
                                                                                      static_cast<double>(controls.velocity_follow))) -
                                                        hitIndex * 9,
                                                    1,
                                                    127));
    hit.onset = hitIndex == 0
        ? clampd(inputOnset * 0.72 + 0.08, 0.0, 0.62)
        : clampd((hitIndex == 1 ? 0.48 : 0.74) + static_cast<double>(segmentIndex % 2) * 0.04, 0.04, 0.92);
    hit.gate = clampd(static_cast<double>(controls.gate) * (hitIndex == 0 ? 0.82 : 0.42), 0.10, 0.92);
    return hit;
}

bool build_phrase_from_capture(const std::array<SegmentCapture, kMaxSegments>& capture,
                               const int segmentCount,
                               const Controls& rawControls,
                               VariationState& variation,
                               PhraseState& out)
{
    if (segmentCount <= 0 || !capture_has_material(capture, segmentCount))
        return false;

    const Controls controls = effective_controls_for_generation(rawControls);
    const bool fugueMode = rawControls.response_mode == RESPONSE_COUNTERPOINT && strict_fugue_mode(rawControls);
    clear_phrase(out);
    out.version = kPhraseStateVersion;
    out.segmentCount = segmentCount;
    out.ready = true;

    Rng rng;
    rng.seed(controls_seed(controls) ^
             mix_u32(static_cast<std::uint32_t>(variation.completed_cycles)) ^
             mix_u32(static_cast<std::uint32_t>(variation.mutation_serial) * 2246822519u));

    int previousSource = 60 + controls.key;
    const int subjectRoot = source_note_for_segment(capture, 0, previousSource);
    if (fugueMode)
    {
        for (int i = 0; i < segmentCount; ++i)
        {
            const SegmentCapture& segment = capture[static_cast<std::size_t>(i)];
            const int source = source_note_for_segment(capture, i, previousSource);
            const int velocity = source_velocity_for_segment(segment);
            const double inputOnset = timing_center(segment);
            PhraseStep step {};
            step.hits[static_cast<std::size_t>(step.hitCount++)] = make_fugue_hit(controls, source, subjectRoot, i, 0, velocity, inputOnset);
            if (rng.nextFloat() <= clampd(static_cast<double>(controls.embellish) * 0.38, 0.0, 0.44))
                step.hits[static_cast<std::size_t>(step.hitCount++)] = make_fugue_hit(controls, source, subjectRoot, i, 1, velocity, inputOnset);
            if (step.hitCount < kMaxHitsPerSegment)
                (void)rng.nextFloat();  // the second embellishment's draw (its chance is 0 here): keeps the stream as it was
            if (controls.long_random > 0.0001f && rng.nextFloat() < controls.long_random * 0.18f)
                step.hits[0].active = !step.hits[0].active;
            std::sort(step.hits.begin(), step.hits.begin() + step.hitCount, [](const PhraseHit& a, const PhraseHit& b) {
                return a.onset < b.onset;
            });
            sync_primary_from_hits(step);
            out.steps[static_cast<std::size_t>(i)] = step;
            previousSource = source;
        }
        return true;
    }

    // What sounds at the cycle's start is whatever the cycle ended on (it loops); failing that, the first segment's
    // held notes.
    Sounding carry {};
    for (int i = segmentCount - 1; i >= 0 && carry.low < 0; --i)
        carry = sounding_at(capture[static_cast<std::size_t>(i)], kTimingBins - 1, Sounding {});
    if (carry.low < 0) {
        carry.low = source_note_for_segment(capture, 0, previousSource);
        carry.pcs = static_cast<std::uint16_t>(1u << (carry.low % 12));
    }

    // The line's draws also follow the input's notes and rhythm (only the grid bins and pitches, so a loop replayed
    // with small timing or velocity differences keeps its counter-line). They used to depend on the controls alone:
    // every input melody rested in the same segments.
    std::uint32_t inputHash = 0x9E3779B9u;
    for (int i = 0; i < segmentCount; ++i) {
        const SegmentCapture& segment = capture[static_cast<std::size_t>(i)];
        for (int b = 0; b < kTimingBins; ++b) {
            inputHash = mix_u32(inputHash ^ (static_cast<std::uint32_t>(segment.bin_pcs[static_cast<std::size_t>(b)]) |
                                             static_cast<std::uint32_t>(segment.bin_low[static_cast<std::size_t>(b)] + 1) << 16));
        }
    }
    rng.seed(rng.state ^ inputHash);

    VoiceContext voice {};
    voice.previousOutput = nearest_scale_note(controls, register_center(controls.reg), 0, 127);
    if (controls.response_mode == RESPONSE_BASS_DESCEND)
        voice.previousOutput = nearest_scale_note(controls, bass_register_center(controls) + 7, 0, 127);

    // Onsets sit on the capture grid (eighths of a segment). The main hit plays with the input's strongest onset, or
    // answers half a segment after it (Syncopation can push the answer two bins later); Rhythm Follow is the chance
    // of playing with it, and Syncopation lowers that chance. Embellishments take free even bins at least two bins from any other hit. Rhythm
    // used to average the two positions, so every hit landed between grid lines (0.23-0.35 of a beat at defaults).
    constexpr int kEvenBins[] = {0, 2, 4, 6};
    for (int i = 0; i < segmentCount; ++i)
    {
        const SegmentCapture& segment = capture[static_cast<std::size_t>(i)];
        const int velocity = source_velocity_for_segment(segment);
        const int inputBin = std::max(0, strongest_bin(segment));

        const float noteRoll = rng.nextFloat();
        const float followRoll = rng.nextFloat();
        const float syncRoll = rng.nextFloat();
        const float extraRoll1 = rng.nextFloat();
        const float extraRoll2 = rng.nextFloat();
        const float placeRoll1 = rng.nextFloat();
        const float placeRoll2 = rng.nextFloat();
        const float longRoll = rng.nextFloat();

        const double activity = segment.onset_weight > 0.0001 ? 0.18 : 0.0;
        const double noteChance = clampd(static_cast<double>(controls.density) + activity -
                                             static_cast<double>(controls.counter) * 0.08,
                                         0.0,
                                         1.0);
        bool mainHit = noteRoll <= noteChance;
        if (controls.long_random > 0.0001f && longRoll < controls.long_random * 0.18f)
            mainHit = !mainHit;

        std::array<int, kMaxHitsPerSegment> bins {};
        std::array<int, kMaxHitsPerSegment> ranks {};
        int count = 0;
        if (mainHit) {
            int bin = inputBin;
            if (followRoll >= controls.rhythm_follow * (1.0f - 0.6f * controls.syncopation)) {
                bin = (inputBin + kTimingBins / 2) % kTimingBins;
                if (syncRoll < controls.syncopation * 0.8f)
                    bin = (bin + 2) % kTimingBins;
            }
            bins[0] = bin;
            ranks[0] = 0;
            count = 1;
        }

        const auto placeExtra = [&](const float roll, const int rank) {
            std::array<int, 4> free {};
            int freeCount = 0;
            for (const int candidate : kEvenBins) {
                bool clear = true;
                for (int h = 0; h < count; ++h)
                    clear = clear && std::abs(bins[static_cast<std::size_t>(h)] - candidate) >= 2;
                if (clear)
                    free[static_cast<std::size_t>(freeCount++)] = candidate;
            }
            if (freeCount == 0 || count >= kMaxHitsPerSegment)
                return;
            bins[static_cast<std::size_t>(count)] = free[static_cast<std::size_t>(clampi(static_cast<int>(roll * static_cast<float>(freeCount)), 0, freeCount - 1))];
            ranks[static_cast<std::size_t>(count)] = rank;
            ++count;
        };
        const double firstExtraChance = controls.embellish >= 0.999f
            ? 1.0
            : clampd(static_cast<double>(controls.embellish) * (0.45 + static_cast<double>(controls.density) * 0.50), 0.0, 1.0);
        const double secondExtraChance = clampd(static_cast<double>(controls.embellish) * static_cast<double>(controls.embellish) *
                                                    (0.18 + (1.0 - static_cast<double>(controls.regularity)) * 0.24),
                                                0.0,
                                                1.0);
        if (extraRoll1 <= firstExtraChance)
            placeExtra(placeRoll1, 1);
        if (extraRoll2 <= secondExtraChance)
            placeExtra(placeRoll2, 2);

        // Pitches in time order, each led from the hit before it.
        std::array<int, kMaxHitsPerSegment> order {0, 1, 2};
        std::sort(order.begin(), order.begin() + count, [&](const int a, const int b) {
            return bins[static_cast<std::size_t>(a)] < bins[static_cast<std::size_t>(b)];
        });
        PhraseStep step {};
        for (int k = 0; k < count; ++k)
        {
            const int h = order[static_cast<std::size_t>(k)];
            const int bin = bins[static_cast<std::size_t>(h)];
            const int rank = ranks[static_cast<std::size_t>(h)];
            const Sounding ref = sounding_at(segment, bin, carry);
            const HitRole role = rank > 0 ? HitRole::embellish : (bin == 0 ? HitRole::strong : HitRole::main);
            const int note = controls.response_mode == RESPONSE_BASS_DESCEND
                ? choose_bass_descend_note(controls, ref, voice, role, i, segmentCount, rng)
                : choose_output_note(controls, ref, voice, role, rng);
            step.hits[static_cast<std::size_t>(step.hitCount++)] =
                make_hit(controls, note, rank, velocity, static_cast<double>(bin) / static_cast<double>(kTimingBins));

            voice.previousInterval = note - voice.previousOutput;
            voice.previousOutput = note;
            voice.previousRef = ref.low;
            voice.previousPerfect = perfect_interval(note, ref.low);
        }
        sync_primary_from_hits(step);
        out.steps[static_cast<std::size_t>(i)] = step;
        carry = sounding_at(segment, kTimingBins - 1, carry);
    }

    return true;
}

int cycles_between_mutations(const float longRandom)
{
    const float targetCycles = 1.0f + 7.0f * std::pow(1.0f - longRandom, 2.5f);
    return clampi(static_cast<int>(std::ceil(targetCycles - 1e-6f)), 1, 64);
}

void maybe_vary_phrase(EngineState& state)
{
    const Controls controls = effective_controls_for_generation(state.controls);
    const float amount = clampf(controls.long_random, 0.0f, 1.0f);
    if (amount <= 0.0001f || !state.playbackPhrase.ready)
        return;

    const int interval = cycles_between_mutations(amount);
    if ((state.variation.completed_cycles - state.variation.last_mutation_cycle) < interval)
        return;

    state.variation.last_mutation_cycle = state.variation.completed_cycles;
    if (state.variation.mutation_serial < std::numeric_limits<std::int32_t>::max())
        state.variation.mutation_serial += 1;

    Rng rng;
    rng.seed(controls_seed(state.controls) ^
             mix_u32(static_cast<std::uint32_t>(state.variation.completed_cycles)) ^
             mix_u32(static_cast<std::uint32_t>(state.variation.mutation_serial) * 3266489917u));

    for (int i = 0; i < state.playbackPhrase.segmentCount; ++i)
    {
        PhraseStep& step = state.playbackPhrase.steps[static_cast<std::size_t>(i)];
        if (step.hitCount <= 0)
            continue;

        if (rng.nextFloat() < amount * 0.25f)
            step.hits[0].active = !step.hits[0].active;
        for (int hitIndex = 0; hitIndex < step.hitCount; ++hitIndex)
        {
            PhraseHit& hit = step.hits[static_cast<std::size_t>(hitIndex)];
            if (hit.active && rng.nextFloat() < amount * 0.40f)
            {
                const int direction = rng.nextFloat() < 0.5f ? -1 : 1;
                hit.note = static_cast<std::uint8_t>(
                    nearest_scale_note(controls, static_cast<int>(hit.note) + direction * 2, 0, 127));
            }
            // Move a hit a quarter of a segment (two grid bins) into free space; it used to drift by up to 0.09 of a
            // segment, off the grid and into its neighbours.
            if (hit.active && rng.nextFloat() < amount * 0.25f)
            {
                const double moved = hit.onset + (rng.nextFloat() < 0.5f ? -0.25 : 0.25);
                bool clear = moved >= 0.0 && moved <= 0.875 + 1e-9;
                for (int other = 0; other < step.hitCount && clear; ++other)
                {
                    const PhraseHit& neighbour = step.hits[static_cast<std::size_t>(other)];
                    clear = other == hitIndex || !neighbour.active || std::fabs(neighbour.onset - moved) >= 0.25 - 1e-9;
                }
                if (clear)
                    hit.onset = moved;
            }
        }
        std::sort(step.hits.begin(), step.hits.begin() + step.hitCount, [](const PhraseHit& a, const PhraseHit& b) {
            return a.onset < b.onset;
        });
        sync_primary_from_hits(step);
    }
}

void schedule_segment(EngineState& state, const double segmentStartBeat, const double segmentBeats, const int segmentIndex)
{
    state.noteOnPending = false;
    if (!state.playbackPhrase.ready ||
        segmentIndex < 0 ||
        segmentIndex >= state.playbackPhrase.segmentCount)
    {
        return;
    }

    const PhraseStep& step = state.playbackPhrase.steps[static_cast<std::size_t>(segmentIndex)];
    if (!step.active)
        return;

    state.pendingStep = step;
    state.pendingHitActive.fill(false);
    state.noteOnPending = false;
    for (int i = 0; i < step.hitCount && i < kMaxHitsPerSegment; ++i)
    {
        const PhraseHit& hit = step.hits[static_cast<std::size_t>(i)];
        if (!hit.active)
            continue;

        state.pendingHits[static_cast<std::size_t>(i)] = hit;
        state.pendingHitBeat[static_cast<std::size_t>(i)] = segmentStartBeat + hit.onset * segmentBeats;
        state.pendingHitActive[static_cast<std::size_t>(i)] = true;
        state.pendingNoteOnBeat = state.pendingHitBeat[static_cast<std::size_t>(i)];
        state.noteOnPending = true;
    }
}

void handle_boundary(EngineState& state,
                     BlockResult& result,
                     const std::uint32_t frame,
                     const double absBoundaryBeat,
                     const double beatsPerBar,
                     const int segmentCount)
{
    const double segmentBeats = counterpointer_segment_beats_for_controls(state.controls, beatsPerBar);
    const std::int64_t boundaryIndex = static_cast<std::int64_t>(std::llround(absBoundaryBeat / segmentBeats));
    const bool cycleBoundary = segmentCount > 0 ? ((boundaryIndex % segmentCount) == 0) : false;

    if (cycleBoundary)
    {
        if (!state.controls.freeze)
        {
            PhraseState built {};
            if (build_phrase_from_capture(state.capture, segmentCount, state.controls, state.variation, built))
            {
                state.basePhrase = built;
                state.playbackPhrase = built;
            }
        }

        clear_capture(state.capture);
        if (state.variation.completed_cycles < std::numeric_limits<std::int64_t>::max())
            state.variation.completed_cycles += 1;
        maybe_vary_phrase(state);
    }

    if (state.playbackPhrase.ready && state.playbackPhrase.segmentCount == segmentCount)
    {
        const int segment = counterpointer_segment_index_for_time(state.controls,
                                                                  beatsPerBar,
                                                                  segmentCount,
                                                                  absBoundaryBeat + kBeatEpsilon);
        schedule_segment(state, absBoundaryBeat, segmentBeats, segment);
    }
    else
    {
        silence_output(state, result, frame);
    }
}

bool is_note_message(const InputMidiEvent& event)
{
    if (event.size < 2)
        return false;
    const std::uint8_t type = event.data[0] & 0xf0;
    return (type == 0x80 || type == 0x90) && event.size >= 3;
}

void forward_input_event(const EngineState& state, BlockResult& result, const InputMidiEvent& event)
{
    if (state.controls.pass_input)
    {
        appendMidi(result, event);
    }
    else if (!is_note_message(event))
    {
        appendMidi(result, event);
    }
}

void process_timeline_until(EngineState& state,
                            BlockResult& result,
                            const std::uint32_t nframes,
                            const double absBeatsStart,
                            const double absBeatsEnd,
                            double targetBeat,
                            const double beatsPerBar,
                            const int segmentCount,
                            double& cursorBeats,
                            std::int64_t& boundaryIndex,
                            double& nextBoundary)
{
    if (targetBeat < cursorBeats)
        targetBeat = cursorBeats;

    const double segmentBeats = counterpointer_segment_beats_for_controls(state.controls, beatsPerBar);
    while (true)
    {
        const bool boundaryDue = nextBoundary <= targetBeat + kBeatEpsilon;
        bool noteOnDue = false;
        int noteOnIndex = -1;
        double noteOnBeat = targetBeat;
        for (int i = 0; i < kMaxHitsPerSegment; ++i)
        {
            if (!state.pendingHitActive[static_cast<std::size_t>(i)])
                continue;
            const double hitBeat = state.pendingHitBeat[static_cast<std::size_t>(i)];
            if (hitBeat <= targetBeat + kBeatEpsilon && (!noteOnDue || hitBeat < noteOnBeat))
            {
                noteOnDue = true;
                noteOnIndex = i;
                noteOnBeat = hitBeat;
            }
        }
        state.noteOnPending = noteOnDue;
        const bool noteOffDue = state.noteOffPending && state.pendingNoteOffBeat <= targetBeat + kBeatEpsilon;
        if (!boundaryDue && !noteOnDue && !noteOffDue)
            break;

        double markerBeat = targetBeat;
        enum class Marker { Boundary, NoteOn, NoteOff } marker = Marker::Boundary;
        if (boundaryDue &&
            (!noteOnDue || nextBoundary <= noteOnBeat + kBeatEpsilon) &&
            (!noteOffDue || nextBoundary <= state.pendingNoteOffBeat + kBeatEpsilon))
        {
            markerBeat = nextBoundary;
            marker = Marker::Boundary;
        }
        else if (noteOnDue && (!noteOffDue || noteOnBeat <= state.pendingNoteOffBeat + kBeatEpsilon))
        {
            markerBeat = noteOnBeat;
            marker = Marker::NoteOn;
        }
        else
        {
            markerBeat = state.pendingNoteOffBeat;
            marker = Marker::NoteOff;
        }

        if (markerBeat > cursorBeats + 1e-12)
            capture_interval(state, beatsPerBar, segmentCount, cursorBeats, markerBeat);

        const std::uint32_t frame = counterpointer_frame_for_beat(absBeatsStart, absBeatsEnd, nframes, markerBeat);
        if (marker == Marker::Boundary)
        {
            handle_boundary(state, result, frame, markerBeat, beatsPerBar, segmentCount);
            boundaryIndex += 1;
            nextBoundary = static_cast<double>(boundaryIndex) * segmentBeats;
        }
        else if (marker == Marker::NoteOn)
        {
            if (state.activeOutput)
                emit_note_off(result, frame, state.activeOutputNote, state.activeOutputChannel);
            const int channel = resolve_output_channel(state, state.controls.output_channel);
            const PhraseHit& hit = state.pendingHits[static_cast<std::size_t>(noteOnIndex)];
            emit_note_on(result, frame, hit.note, hit.velocity, channel);
            state.activeOutput = true;
            state.activeOutputNote = hit.note;
            state.activeOutputChannel = channel;
            state.pendingHitActive[static_cast<std::size_t>(noteOnIndex)] = false;
            state.noteOnPending = false;
            for (bool active : state.pendingHitActive)
                state.noteOnPending = state.noteOnPending || active;
            state.pendingNoteOffBeat = markerBeat + hit.gate * segmentBeats;
            state.noteOffPending = true;
        }
        else
        {
            silence_output(state, result, frame);
        }

        cursorBeats = markerBeat;
    }

    if (targetBeat > cursorBeats + 1e-12)
    {
        capture_interval(state, beatsPerBar, segmentCount, cursorBeats, targetBeat);
        cursorBeats = targetBeat;
    }
}

void reset_learned_state(EngineState& state)
{
    clear_capture(state.capture);
    clear_phrase(state.basePhrase);
    clear_phrase(state.playbackPhrase);
    state.variation = defaultVariationState();
}

}  // namespace

void activate(EngineState& state)
{
    clear_capture(state.capture);
    clear_held_notes(state);
    state.wasPlaying = false;
    state.lastAbsBeatsStart = 0.0;
    state.lastInputChannel = 1;
    state.activeOutput = false;
    state.activeOutputChannel = 1;
    state.noteOffPending = false;
    state.noteOnPending = false;
    state.pendingHitActive.fill(false);
    state.controlsInitialized = false;
}

void deactivate(EngineState& state)
{
    clear_held_notes(state);
    state.wasPlaying = false;
    state.activeOutput = false;
    state.noteOffPending = false;
    state.noteOnPending = false;
    state.pendingHitActive.fill(false);
}

BlockResult processBlock(EngineState& state,
                         const Controls& rawControls,
                         const TransportSnapshot& transport,
                         const std::uint32_t nframes,
                         const double sampleRate,
                         const InputMidiEvent* const midiEvents,
                         const std::uint32_t midiEventCount)
{
    BlockResult result {};
    state.controls = clampControls(rawControls);

    if (!state.controlsInitialized)
    {
        state.previousControls = state.controls;
        state.controlsInitialized = true;
    }

    const bool learnTriggered = state.controls.action_learn != state.previousControls.action_learn;
    const bool paramsChanged = !phraseControlsMatch(state.controls, state.previousControls);
    const bool longRandomChanged = std::fabs(state.controls.long_random - state.previousControls.long_random) >= 0.0001f;
    if (learnTriggered || paramsChanged)
    {
        silence_output(state, result, 0);
        reset_learned_state(state);
    }
    else if (longRandomChanged)
    {
        state.variation = defaultVariationState();
    }
    state.previousControls = state.controls;

    if (!transport.valid || !transport.playing || transport.bpm <= 0.0 || transport.beatsPerBar <= 0.0 || sampleRate <= 0.0)
    {
        if (state.wasPlaying || state.activeOutput || state.noteOffPending || state.noteOnPending)
            silence_output(state, result, 0);

        clear_held_notes(state);
        state.wasPlaying = false;
        for (std::uint32_t i = 0; i < midiEventCount; ++i)
            forward_input_event(state, result, midiEvents[i]);
        result.ready = state.playbackPhrase.ready;
        return result;
    }

    const int segmentCount = counterpointer_segment_count_for_controls(state.controls, transport.beatsPerBar);
    if ((state.playbackPhrase.ready && state.playbackPhrase.segmentCount != segmentCount) ||
        (state.basePhrase.ready && state.basePhrase.segmentCount != segmentCount))
    {
        silence_output(state, result, 0);
        reset_learned_state(state);
    }

    const double absBeatsStart = transport.bar * transport.beatsPerBar + transport.barBeat;
    const double absBeatsStep = (static_cast<double>(nframes) * transport.bpm) / (60.0 * sampleRate);
    const double absBeatsEnd = absBeatsStart + absBeatsStep;
    const double segmentBeats = counterpointer_segment_beats_for_controls(state.controls, transport.beatsPerBar);
    const bool restart = !state.wasPlaying || (absBeatsStart + kBeatEpsilon < state.lastAbsBeatsStart);
    if (restart)
    {
        silence_output(state, result, 0);
        state.noteOnPending = false;
        state.noteOffPending = false;
    }

    std::int64_t boundaryIndex = static_cast<std::int64_t>(std::ceil((absBeatsStart - kBeatEpsilon) / segmentBeats));
    double nextBoundary = static_cast<double>(boundaryIndex) * segmentBeats;
    double cursorBeats = absBeatsStart;

    for (std::uint32_t i = 0; i < midiEventCount; ++i)
    {
        const InputMidiEvent& event = midiEvents[i];
        if (event.size < 2)
            continue;

        if ((event.data[0] & 0xf0) != 0xf0)
            state.lastInputChannel = static_cast<int>((event.data[0] & 0x0f) + 1);

        const double eventBeats = absBeatsStart +
                                  (static_cast<double>(event.frame) / static_cast<double>(std::max(1u, nframes))) *
                                      absBeatsStep;
        process_timeline_until(state,
                               result,
                               nframes,
                               absBeatsStart,
                               absBeatsEnd,
                               eventBeats,
                               transport.beatsPerBar,
                               segmentCount,
                               cursorBeats,
                               boundaryIndex,
                               nextBoundary);

        forward_input_event(state, result, event);

        const std::uint8_t type = event.data[0] & 0xf0;
        if ((type == 0x90 || type == 0x80) && event.size >= 3)
        {
            const std::uint8_t note = event.data[1] & 0x7f;
            const std::uint8_t velocity = event.data[2] & 0x7f;
            const bool isNoteOn = type == 0x90 && velocity > 0;
            if (isNoteOn)
            {
                state.heldNotes[static_cast<std::size_t>(note)] = true;
                state.heldVelocity[static_cast<std::size_t>(note)] = velocity;
                capture_onset(state, transport.beatsPerBar, segmentCount, eventBeats, note, velocity);
            }
            else
            {
                state.heldNotes[static_cast<std::size_t>(note)] = false;
                state.heldVelocity[static_cast<std::size_t>(note)] = 0;
            }
        }
    }

    process_timeline_until(state,
                           result,
                           nframes,
                           absBeatsStart,
                           absBeatsEnd,
                           absBeatsEnd,
                           transport.beatsPerBar,
                           segmentCount,
                           cursorBeats,
                           boundaryIndex,
                           nextBoundary);

    state.wasPlaying = true;
    state.lastAbsBeatsStart = absBeatsStart;
    result.ready = state.playbackPhrase.ready;
    return result;
}

}  // namespace downspout::counterpointer
