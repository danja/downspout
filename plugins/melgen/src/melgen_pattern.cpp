#include "melgen_pattern.hpp"

#include "melgen_rng.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace downspout::melgen {
namespace {

struct ScaleDef {
    const int* intervals;
    int count;
};

struct MotifEvent {
    int startStep = 0;
    int durationSteps = 1;
    int degree = 0;
    int velocity = 92;
};

struct Motif {
    std::array<MotifEvent, 64> events {};
    int eventCount = 0;
    int lengthSteps = 0;
};

// Chord roots for Harmony, as scale steps from the tonic; four chords spread evenly across each phrase.
// Order must match the panel's Progression list (MelgenUI.cpp kProgressionNames).
constexpr int kProgressions[kProgressionCount][4] = {
    {0, 3, 4, 0},  // I IV V I
    {0, 5, 3, 4},  // I vi IV V
    {0, 4, 5, 3},  // I V vi IV
    {1, 4, 0, 0},  // ii V I I
    {0, 3, 0, 4},  // I IV I V
    {5, 3, 0, 4},  // vi IV I V
};

constexpr int kScaleMinor[] = {0, 2, 3, 5, 7, 8, 10};
constexpr int kScaleMajor[] = {0, 2, 4, 5, 7, 9, 11};
constexpr int kScaleDorian[] = {0, 2, 3, 5, 7, 9, 10};
constexpr int kScalePhrygian[] = {0, 1, 3, 5, 7, 8, 10};
constexpr int kScalePentMinor[] = {0, 3, 5, 7, 10};
constexpr int kScaleBlues[] = {0, 3, 5, 6, 7, 10};
constexpr int kScaleMixolydian[] = {0, 2, 4, 5, 7, 9, 10};
constexpr int kScaleHarmonicMinor[] = {0, 2, 3, 5, 7, 8, 11};
constexpr int kScalePentMajor[] = {0, 2, 4, 7, 9};
constexpr int kScaleLocrian[] = {0, 1, 3, 5, 6, 8, 10};
constexpr int kScalePhrygianDominant[] = {0, 1, 4, 5, 7, 8, 10};
constexpr int kScaleLydian[] = {0, 2, 4, 6, 7, 9, 11};
constexpr int kScaleMelodicMinor[] = {0, 2, 3, 5, 7, 9, 11};
constexpr int kScaleWholeTone[] = {0, 2, 4, 6, 8, 10};
constexpr int kScaleAltered[] = {0, 1, 3, 4, 6, 8, 10};
constexpr int kScaleHalfWholeDiminished[] = {0, 1, 3, 4, 6, 7, 9, 10};
constexpr int kScaleWholeHalfDiminished[] = {0, 2, 3, 5, 6, 8, 9, 11};
constexpr int kScaleBebopDominant[] = {0, 2, 4, 5, 7, 9, 10, 11};
constexpr int kScaleBebopMajor[] = {0, 2, 4, 5, 7, 8, 9, 11};
constexpr int kScaleBebopMinor[] = {0, 2, 3, 4, 5, 7, 9, 10};
constexpr int kScaleIonian[] = {0, 2, 4, 5, 8, 9, 11};
constexpr int kScaleNeapolitanMajor[] = {0, 1, 3, 5, 7, 9, 11};
constexpr int kScaleNeapolitanMinor[] = {0, 1, 3, 5, 7, 8, 11};

constexpr ScaleDef kScales[] = {
    {kScaleMajor, 7},
    {kScaleIonian, 7},
    {kScaleMinor, 7},
    {kScaleHarmonicMinor, 7},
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
    {kScaleBebopMinor, 8},
};

static_assert((sizeof(kScales) / sizeof(kScales[0])) == static_cast<int>(ScaleId::count),
              "MelGen scale table must match the scale enum");

[[nodiscard]] float clampf(float value, float minValue, float maxValue)
{
    return std::max(minValue, std::min(value, maxValue));
}

[[nodiscard]] int clampi(int value, int minValue, int maxValue)
{
    return std::max(minValue, std::min(value, maxValue));
}

[[nodiscard]] std::int32_t nextGenerationSerial(std::int32_t currentSerial)
{
    return currentSerial >= std::numeric_limits<std::int32_t>::max() ? 1 : currentSerial + 1;
}

[[nodiscard]] ::downspout::Meter resolveMeter(const ::downspout::Meter& meter)
{
    return ::downspout::sanitizeMeter(meter);
}

[[nodiscard]] int contourTargetDegree(const Controls& controls, const float progress, const int maxDegree)
{
    const int mid = maxDegree / 2;
    switch (controls.contour) {
    case ContourId::flat:
        return mid;
    case ContourId::rising:
        return static_cast<int>(std::lround(progress * static_cast<float>(maxDegree)));
    case ContourId::falling:
        return static_cast<int>(std::lround((1.0f - progress) * static_cast<float>(maxDegree)));
    case ContourId::arch:
        return static_cast<int>(std::lround((1.0f - std::fabs(progress * 2.0f - 1.0f)) * static_cast<float>(maxDegree)));
    case ContourId::invertedArch:
        return static_cast<int>(std::lround(std::fabs(progress * 2.0f - 1.0f) * static_cast<float>(maxDegree)));
    case ContourId::wandering:
    case ContourId::count:
        break;
    }
    return mid;
}

[[nodiscard]] int noteFromDegree(const Controls& controls, int degreeIndex)
{
    const ScaleDef& scale = kScales[static_cast<int>(controls.scale)];
    degreeIndex = clampi(degreeIndex, 0, scale.count * 5 - 1);
    const int octave = degreeIndex / scale.count;
    const int degree = degreeIndex % scale.count;
    const int interval = scale.intervals[degree] + 12 * octave;
    return clampi(controls.rootNote + registerOffset(controls.reg) + interval, 0, 127);
}

[[nodiscard]] bool strictFugueMode(const Controls& controls)
{
    return controls.period == PeriodId::callAnswer &&
           controls.structure >= 0.88f &&
           controls.leap <= 0.22f &&
           controls.rest <= 0.25f;
}

[[nodiscard]] bool isJazzColorScale(const ScaleId scale)
{
    switch (scale) {
    case ScaleId::dorian:
    case ScaleId::mixolydian:
    case ScaleId::lydian:
    case ScaleId::melodicMinor:
    case ScaleId::altered:
    case ScaleId::halfWholeDiminished:
    case ScaleId::wholeHalfDiminished:
    case ScaleId::bebopDominant:
    case ScaleId::bebopMajor:
    case ScaleId::bebopMinor:
        return true;
    case ScaleId::minor:
    case ScaleId::major:
    case ScaleId::phrygian:
    case ScaleId::pentMinor:
    case ScaleId::blues:
    case ScaleId::harmonicMinor:
    case ScaleId::pentMajor:
    case ScaleId::locrian:
    case ScaleId::phrygianDominant:
    case ScaleId::wholeTone:
    case ScaleId::ionian:
    case ScaleId::neapolitanMajor:
    case ScaleId::neapolitanMinor:
    case ScaleId::count:
        break;
    }
    return false;
}

// Chromatic colour: only a short, weak-position note that leads straight into the next note may become a
// chromatic approach to it (a semitone below or above; at high Color sometimes the other side, an enclosure).
// So an out-of-key note never lands on a beat, never sustains, and always steps onto a scale note; the
// downbeats and held notes stay in the scale. Every call draws the same three values, so the stream (and every
// later note) is the same whatever Color is set to.
[[nodiscard]] int applyColorToNote(Rng& rng,
                                   const Controls& controls,
                                   const PatternState& pattern,
                                   const int startStep,
                                   const int nextStartStep,
                                   const int baseNote,
                                   const int nextNote,
                                   const bool protectCadence)
{
    const float chanceRoll = rng.nextFloat();
    const float directionRoll = rng.nextFloat();
    const float enclosureRoll = rng.nextFloat();
    const float color = clampf(controls.color, 0.0f, 1.0f);
    if (color <= 0.001f || protectCadence || nextNote < 0) {
        return baseNote;
    }

    const int beatSteps = std::max(1, pattern.stepsPerBeat);
    const bool weakStep = (startStep % beatSteps) != 0;
    const int gap = nextStartStep - startStep;
    if (!weakStep || gap <= 0 || gap > beatSteps) {
        return baseNote;
    }

    float chance = color * 0.8f;
    if (isJazzColorScale(controls.scale)) {
        chance += color * 0.15f;
    }
    if (chanceRoll >= clampf(chance, 0.0f, 0.9f)) {
        return baseNote;
    }

    // Approach from the side the line comes from; a repeated note picks a side.
    int side = baseNote < nextNote ? -1 : baseNote > nextNote ? 1 : (directionRoll < 0.5f ? -1 : 1);
    if (color > 0.7f && enclosureRoll < 0.3f * color) {
        side = -side;
    }
    return clampi(nextNote + side, 0, 127);
}

[[nodiscard]] int phraseLengthStepsFor(const Controls& controls, const PatternState& pattern)
{
    const int bars = clampi(controls.phraseLengthBars, 1, 8);
    return clampi(bars * pattern.stepsPerBar, pattern.stepsPerBeat, pattern.patternSteps);
}

[[nodiscard]] PhraseRole roleForPhrase(const Controls& controls, const int phraseIndex)
{
    switch (controls.period) {
    case PeriodId::aa:
        return phraseIndex == 0 ? PhraseRole::call : PhraseRole::repeat;
    case PeriodId::ab:
        return (phraseIndex % 2) == 0 ? PhraseRole::call : PhraseRole::contrast;
    case PeriodId::aaPrime:
        return phraseIndex == 0 ? PhraseRole::call : PhraseRole::variation;
    case PeriodId::callAnswer:
        return (phraseIndex % 2) == 0 ? PhraseRole::call : PhraseRole::answer;
    case PeriodId::aba:
        if ((phraseIndex % 3) == 0) return PhraseRole::call;
        if ((phraseIndex % 3) == 1) return PhraseRole::contrast;
        return PhraseRole::variation;
    case PeriodId::free:
    case PeriodId::count:
        break;
    }
    return PhraseRole::free;
}

[[nodiscard]] int sourceForPhrase(const Controls& controls, const int phraseIndex)
{
    if (phraseIndex <= 0 || controls.period == PeriodId::free) {
        return -1;
    }
    switch (roleForPhrase(controls, phraseIndex)) {
    case PhraseRole::repeat:
    case PhraseRole::variation:
    case PhraseRole::answer:
        return phraseIndex - 1;
    case PhraseRole::cadence:
    case PhraseRole::contrast:
    case PhraseRole::call:
    case PhraseRole::free:
        break;
    }
    return -1;
}

void appendEvent(PatternState& pattern, const int start, const int duration, const int note, const int velocity)
{
    if (pattern.eventCount >= kMaxEvents || start < 0 || start >= pattern.patternSteps) {
        return;
    }
    NoteEvent& event = pattern.events[pattern.eventCount++];
    event.startStep = start;
    event.durationSteps = clampi(duration, 1, pattern.patternSteps - start);
    event.note = clampi(note, 0, 127);
    event.velocity = clampi(velocity, 1, 127);
}

void appendMotifEvent(Motif& motif, const MotifEvent& event)
{
    if (motif.eventCount >= static_cast<int>(motif.events.size())) {
        return;
    }
    motif.events[motif.eventCount++] = event;
}

[[nodiscard]] int maxDegreeFor(const Controls& controls)
{
    const ScaleDef& scale = kScales[static_cast<int>(controls.scale)];
    return clampi(scale.count - 1 + static_cast<int>(std::lround(controls.range * 17.0f)), 3, scale.count * 4 - 1);
}

// The scale degree nearest `from` whose pitch class is closest to `interval` semitones above the root:
// 0 the tonic, 7 the dominant (or the scale's nearest note to it), 3.5 the mediant.
[[nodiscard]] int nearestFunctionDegree(const Controls& controls, const int from, const float interval, const int maxDegree)
{
    const ScaleDef& scale = kScales[static_cast<int>(controls.scale)];
    float bestFit = 99.0f;
    for (int d = 0; d < scale.count; ++d) {
        bestFit = std::min(bestFit, std::fabs(static_cast<float>(scale.intervals[d]) - interval));
    }
    int best = -1;
    for (int degree = 0; degree <= maxDegree; ++degree) {
        const float fit = std::fabs(static_cast<float>(scale.intervals[degree % scale.count]) - interval);
        if (fit > bestFit + 1.0e-3f) {
            continue;
        }
        if (best < 0 || std::abs(degree - from) < std::abs(best - from)) {
            best = degree;
        }
    }
    return best < 0 ? 0 : best;
}

[[nodiscard]] ContourId mirroredContour(const ContourId contour)
{
    switch (contour) {
    case ContourId::rising: return ContourId::falling;
    case ContourId::falling: return ContourId::rising;
    case ContourId::arch: return ContourId::invertedArch;
    case ContourId::invertedArch: return ContourId::arch;
    case ContourId::flat:
    case ContourId::wandering:
    case ContourId::count:
        break;
    }
    return contour;
}

// A scale-degree interval of this size or larger counts as a leap for Inertia.
constexpr int kInertiaLeapDegrees = 3;

// Every call draws the same values whatever the controls say, so moving a control changes the line by its
// own amount instead of reshuffling every note after the first decision it touches.
[[nodiscard]] int chooseNextDegree(Rng& rng,
                                   const Controls& controls,
                                   const int previous,
                                   const int target,
                                   const int maxDegree,
                                   const int previousInterval)
{
    const float leapRoll = rng.nextFloat();
    const int jumpDraw = rng.nextInt(0, 1023);
    const float jumpDirection = rng.nextFloat();
    const int wander = rng.nextInt(-1, 1);
    const float colorRoll = rng.nextFloat();
    const float colorDirection = rng.nextFloat();
    const float followRoll = rng.nextFloat();
    const float pullRoll = rng.nextFloat();
    const float jitterRoll = rng.nextFloat();
    const int jitter = rng.nextInt(-2, 2);
    const float inertiaLeapRoll = rng.nextFloat();
    const float inertiaStepRoll = rng.nextFloat();

    const float structure = clampf(controls.structure, 0.0f, 1.0f);
    const float color = clampf(controls.color, 0.0f, 1.0f);
    const float leapChance = clampf(controls.leap * (1.15f - structure * 0.55f) + color * 0.08f, 0.0f, 1.0f);
    int degree = previous;

    if (leapRoll < leapChance) {
        const int maxJump = std::max(2, 2 + static_cast<int>(std::lround(controls.range * 7.0f)));
        const int jump = 2 + jumpDraw % (maxJump - 1);
        degree += jumpDirection < 0.5f ? -jump : jump;
    } else {
        const int direction = target > previous ? 1 : (target < previous ? -1 : 0);
        if (colorRoll < color * 0.18f) {
            degree += colorDirection < 0.5f ? -1 : 1;
        } else {
            degree += followRoll < structure ? direction : wander;
        }
    }

    if (pullRoll < structure * 0.35f) {
        degree = static_cast<int>(std::lround(static_cast<float>(degree) * 0.7f + static_cast<float>(target) * 0.3f));
    }
    if (jitterRoll < color * (1.0f - structure) * 0.20f) {
        degree += jitter;
    }

    // Narmour-style inertia: a leap tends to be followed by a move back the other way, a step by another
    // step in the same direction.
    if (controls.inertia > 0.0f && previousInterval != 0) {
        const int move = degree - previous;
        const int sign = previousInterval > 0 ? 1 : -1;
        if (std::abs(previousInterval) >= kInertiaLeapDegrees) {
            if (inertiaLeapRoll < controls.inertia * 0.85f) {
                const int size = move == 0 ? 1 : std::min(std::abs(move), std::abs(previousInterval) - 1);
                degree = previous - sign * std::max(1, size);
            }
        } else if (std::abs(previousInterval) == 1 && move != 0 && move * sign < 0) {
            if (inertiaStepRoll < controls.inertia * 0.6f) {
                degree = previous + sign * std::min(std::abs(move), 2);
            }
        }
    }

    return clampi(degree, 0, maxDegree);
}

// ---- Rhythm ---------------------------------------------------------------------------------------------------
// Onsets move by the grid's eighth (an eighth-note triplet on 1/16T), by a beat, or (on 1/16 and 1/16T, more
// often as Density rises) by one step. Every candidate position draws the same four values. Durations are not
// drawn: Hold sets each note's share of the gap to the next onset, so Hold changes lengths and nothing else.
void generateRhythm(Rng& rng, const Controls& controls, const PatternState& pattern, Motif& motif)
{
    const int spb = std::max(1, pattern.stepsPerBeat);
    const bool triplet = spb % 3 == 0;
    const int unit = spb == 1 ? 1 : (triplet ? spb / 3 : spb / 2);
    const int fine = unit > 1 ? unit / 2 : 0;
    const float density = clampf(controls.density, 0.0f, 1.0f);
    const float fineChance = fine > 0 ? 0.55f * density * density : 0.0f;
    const float beatChance = clampf(0.45f - 0.40f * density, 0.05f, 0.45f);

    for (int step = 0; step < motif.lengthSteps;) {
        const float restRoll = rng.nextFloat();
        const float hitRoll = rng.nextFloat();
        const float moveRoll = rng.nextFloat();
        const int velocityJitter = rng.nextInt(-6, 9);

        const bool strong = (step % spb) == 0;
        const float restChance = clampf(controls.rest * (strong ? 0.45f : 1.15f), 0.0f, 0.9f);
        const float hitChance = clampf(density * (strong ? 1.35f : 0.85f), 0.02f, 0.98f);
        // A phrase starts on its downbeat unless Rest is high.
        const bool onset = (step == 0 && controls.rest < 0.6f) || (restRoll >= restChance && hitRoll < hitChance);
        if (onset) {
            const int accent = strong ? static_cast<int>(std::lround(controls.accent * 22.0f)) : 0;
            appendMotifEvent(motif, {step, 1, 0, 82 + accent + velocityJitter});
        }
        step += moveRoll < fineChance ? fine : (moveRoll < fineChance + beatChance ? spb : unit);
    }
    if (motif.eventCount == 0) {
        appendMotifEvent(motif, {0, 1, 0, 96});
    }
}

// The strict fugue subject: even spacing, a fixed degree line.
void generateFugueSubject(Rng& rng, const Controls& controls, const PatternState& pattern, const int phraseIndex, const int maxDegree,
                          Motif& motif)
{
    constexpr int kSubjectDegrees[] = {0, 1, 2, 4, 3, 2, 1, 0};
    const int beatSteps = std::max(1, pattern.stepsPerBeat);
    const int spacing = controls.density >= 0.78f ? std::max(1, beatSteps / 2) : beatSteps;
    const int phraseLift = (phraseIndex % 2) == 0 ? 0 : 4;
    for (int step = 0, subjectIndex = 0; step < motif.lengthSteps; step += spacing, ++subjectIndex) {
        const float skipRoll = rng.nextFloat();
        if (controls.density < 0.95f && subjectIndex > 0 && (subjectIndex % 5) == 4 && skipRoll > controls.density) {
            continue;
        }
        const int degree = clampi(kSubjectDegrees[subjectIndex % static_cast<int>(std::size(kSubjectDegrees))] + phraseLift, 0, maxDegree);
        const bool strong = (step % beatSteps) == 0;
        const int accent = strong ? static_cast<int>(std::lround(controls.accent * 22.0f)) : 0;
        appendMotifEvent(motif, {step, 1, degree, 86 + accent});
    }
    if (motif.eventCount == 0) {
        appendMotifEvent(motif, {0, 1, 0, 96});
    }
}

// ---- Pitch ----------------------------------------------------------------------------------------------------

void generatePitches(Rng& rng, const Controls& controls, Motif& motif, const int phraseIndex, const ContourId contour)
{
    Controls shaped = controls;
    shaped.contour = contour;
    const int maxDegree = maxDegreeFor(controls);
    int degree = contourTargetDegree(shaped, phraseIndex % 2 == 0 ? 0.12f : 0.36f, maxDegree);
    int lastInterval = 0;
    for (int i = 0; i < motif.eventCount; ++i) {
        MotifEvent& event = motif.events[static_cast<std::size_t>(i)];
        const float progress = motif.lengthSteps > 1 ? static_cast<float>(event.startStep) / static_cast<float>(motif.lengthSteps - 1) : 0.0f;
        const int target = contourTargetDegree(shaped, progress, maxDegree);
        const int before = degree;
        degree = chooseNextDegree(rng, controls, degree, target, maxDegree, lastInterval);
        lastInterval = degree - before;
        event.degree = degree;
    }
}

// Repeat, variation and answer phrases: the source's rhythm (compressed or expanded for those answers) and its
// degrees, shifted, inverted or nudged. Pitch draws come from `pitch`, so New rhythm keeps them.
[[nodiscard]] Motif deriveMotif(Rng& pitch, const Controls& controls, const PatternState& pattern, const Motif& source, const PhraseRole role)
{
    Motif motif = source;
    motif.lengthSteps = phraseLengthStepsFor(controls, pattern);

    const int maxDegree = maxDegreeFor(controls);
    const bool strictFugueAnswer = strictFugueMode(controls) && role == PhraseRole::answer;
    const int transposeDraw = pitch.nextInt(1, 3);
    const float invertRoll = pitch.nextFloat();
    const int shift = strictFugueAnswer ? 4 :
        (controls.answer == AnswerId::transpose ? transposeDraw : (role == PhraseRole::answer ? 2 : 0));
    const bool invert = controls.answer == AnswerId::invert ||
                        (strictFugueAnswer ? controls.color >= 0.75f
                                           : (role == PhraseRole::answer && invertRoll < controls.structure * 0.25f));
    const float mutation = strictFugueAnswer ? clampf(controls.color * 0.08f, 0.0f, 1.0f)
                                             : clampf(1.0f - controls.structure + controls.color * 0.25f, 0.0f, 1.0f);
    const int center = maxDegree / 2;

    for (int i = 0; i < motif.eventCount; ++i) {
        const float mutateRoll = pitch.nextFloat();
        const int nudge = pitch.nextInt(-2, 2);
        const int velocityJitter = pitch.nextInt(-5, 5);
        MotifEvent& event = motif.events[static_cast<std::size_t>(i)];
        if (role == PhraseRole::answer && controls.answer == AnswerId::compress) {
            event.startStep = event.startStep / 2;
        } else if (role == PhraseRole::answer && controls.answer == AnswerId::expand) {
            event.startStep = std::min(motif.lengthSteps - 1, event.startStep * 2);
        }
        if (invert) {
            event.degree = center - (event.degree - center);
        }
        event.degree += shift;
        if (role == PhraseRole::variation && i >= motif.eventCount - 2) {
            event.degree += nudge;
        } else if (mutateRoll < mutation * 0.35f) {
            event.degree += nudge;
        }
        event.degree = clampi(event.degree, 0, maxDegree);
        event.velocity = clampi(event.velocity + velocityJitter, 1, 127);
    }
    // Compressing or expanding can put two onsets on one step: keep the first.
    int kept = 0;
    for (int i = 0; i < motif.eventCount; ++i) {
        if (kept > 0 && motif.events[static_cast<std::size_t>(i)].startStep <= motif.events[static_cast<std::size_t>(kept - 1)].startStep) {
            continue;
        }
        motif.events[static_cast<std::size_t>(kept++)] = motif.events[static_cast<std::size_t>(i)];
    }
    motif.eventCount = kept;
    return motif;
}

// The phrase's last note lands on the tonic, dominant or mediant nearest the note before it (it used to drop to
// degree 0, the lowest tonic in the range, and "degree 4" is not the fifth of a pentatonic or blues scale).
void applyCadence(const Controls& controls, Motif& motif, const PhraseRole role)
{
    if (motif.eventCount <= 0 || controls.cadence <= 0.001f) {
        return;
    }
    const bool strongEnding = role == PhraseRole::answer || role == PhraseRole::variation || role == PhraseRole::cadence ||
                              controls.period == PeriodId::aa;
    const float strength = strongEnding ? controls.cadence : controls.cadence * 0.45f;
    if (strength < 0.15f) {
        return;
    }
    MotifEvent& last = motif.events[static_cast<std::size_t>(motif.eventCount - 1)];
    const int from = motif.eventCount > 1 ? motif.events[static_cast<std::size_t>(motif.eventCount - 2)].degree : last.degree;
    float function = 3.5f;
    if (strictFugueMode(controls) && role == PhraseRole::answer) {
        function = 7.0f;
    } else if (strength > 0.74f) {
        function = 0.0f;
    } else if (strength > 0.42f) {
        function = 7.0f;
    }
    last.degree = nearestFunctionDegree(controls, from, function, maxDegreeFor(controls));
}

// A phrase starts near where the previous one ended, and the loop's last phrase also ends near where the first
// begins (the loop wraps). The whole phrase moves by octaves, as far as the range allows, to keep each join within
// a fifth where it can: its shape and pitch classes (so its cadence and chords) are kept. Phrases used to place
// themselves without looking back: 35 % of phrase starts at the default form leapt more than a fifth (60 % on
// Free), against 4 % of steps within a phrase, and a quarter of default loops wrapped by more than an octave.
void joinPhrase(const Controls& controls, const Motif& previous, Motif& motif, const Motif* wrapsInto, const int maxDegree)
{
    if (previous.eventCount <= 0 || motif.eventCount <= 0) {
        return;
    }
    const int octave = std::max(1, kScales[static_cast<int>(controls.scale)].count);
    const int end = noteFromDegree(controls, previous.events[static_cast<std::size_t>(previous.eventCount - 1)].degree);
    const int start = noteFromDegree(controls, motif.events[0].degree);
    const int last = noteFromDegree(controls, motif.events[static_cast<std::size_t>(motif.eventCount - 1)].degree);
    const int wrapTarget = wrapsInto != nullptr && wrapsInto->eventCount > 0 ? noteFromDegree(controls, wrapsInto->events[0].degree) : -1;

    int lowest = maxDegree, highest = 0;
    for (int i = 0; i < motif.eventCount; ++i) {
        lowest = std::min(lowest, motif.events[static_cast<std::size_t>(i)].degree);
        highest = std::max(highest, motif.events[static_cast<std::size_t>(i)].degree);
    }
    const auto excess = [](const int leap) { return std::max(0, std::abs(leap) - 7); };
    int best = 0;
    int bestCost = std::numeric_limits<int>::max();
    for (int k = -(lowest / octave); k <= (maxDegree - highest) / octave; ++k) {
        int cost = excess(start + 12 * k - end);
        if (wrapTarget >= 0) {
            cost += excess(wrapTarget - (last + 12 * k));
        }
        if (cost < bestCost || (cost == bestCost && std::abs(k) < std::abs(best))) {
            best = k;
            bestCost = cost;
        }
    }
    if (best == 0) {
        return;
    }
    for (int i = 0; i < motif.eventCount; ++i) {
        motif.events[static_cast<std::size_t>(i)].degree += best * octave;
    }
}

void sortEvents(PatternState& pattern)
{
    std::sort(pattern.events.begin(), pattern.events.begin() + pattern.eventCount, [](const NoteEvent& a, const NoteEvent& b) {
        if (a.startStep == b.startStep) {
            return a.durationSteps < b.durationSteps;
        }
        return a.startStep < b.startStep;
    });
}

[[nodiscard]] std::uint32_t phraseSeed(const Controls& controls, const std::int32_t serial, const int phrase, const std::uint32_t salt)
{
    std::uint32_t h = controls.seed * 0x9E3779B1u ^ static_cast<std::uint32_t>(serial) * 2654435761u ^
                      static_cast<std::uint32_t>(phrase + 1) * 2246822519u ^ salt;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    return h;
}

// Builds the whole pattern from the controls and two serials: the rhythm serial seeds every phrase's onsets,
// the note serial every pitch choice. The same controls and serials always give the same pattern.
// Implied harmony: the Progression's four chords are spread evenly across the phrase. With probability Harmony,
// a note on a beat, or one followed by at least a beat before the next onset, moves to the nearest note of the
// chord under it (one scale step at most: chord notes are every other step). The phrase's last note is left to
// Cadence. Harmony draws from its own stream, two values per note, so Harmony 0 leaves the line exactly as it was
// and moving Harmony changes only which notes move.
[[nodiscard]] std::array<int, 64> harmonisedDegrees(const Controls& controls,
                                                    const PatternState& pattern,
                                                    const Motif& motif,
                                                    const std::int32_t noteSerial,
                                                    const int phrase)
{
    std::array<int, 64> degrees {};
    for (int i = 0; i < motif.eventCount; ++i) {
        degrees[static_cast<std::size_t>(i)] = motif.events[static_cast<std::size_t>(i)].degree;
    }
    const float harmony = clampf(controls.harmony, 0.0f, 1.0f);
    if (harmony <= 0.0f) {
        return degrees;
    }

    Rng rng;
    rng.seed(phraseSeed(controls, noteSerial, phrase, 0x4841524Du));
    const int stepsInScale = std::max(1, kScales[static_cast<int>(controls.scale)].count);
    const int spb = std::max(1, pattern.stepsPerBeat);
    const int length = std::max(1, motif.lengthSteps);
    const int maxDegree = maxDegreeFor(controls);
    const int* progression = kProgressions[clampi(controls.progression, 0, kProgressionCount - 1)];
    const auto isChordTone = [stepsInScale](const int degree, const int root) {
        const int offset = ((degree - root) % stepsInScale + stepsInScale) % stepsInScale;
        return offset == 0 || offset == 2 || offset == 4;
    };

    for (int i = 0; i < motif.eventCount; ++i) {
        const float applyRoll = rng.nextFloat();
        const float directionRoll = rng.nextFloat();
        if (i == motif.eventCount - 1) {
            continue;  // the cadence note
        }
        const MotifEvent& event = motif.events[static_cast<std::size_t>(i)];
        const int nextStart = motif.events[static_cast<std::size_t>(i + 1)].startStep;
        const bool onBeat = event.startStep % spb == 0;
        const bool exposed = nextStart - event.startStep >= spb;
        if ((!onBeat && !exposed) || applyRoll >= harmony) {
            continue;
        }
        const int slot = clampi(event.startStep * 4 / length, 0, 3);
        const int root = progression[slot] % stepsInScale;
        int& degree = degrees[static_cast<std::size_t>(i)];
        if (isChordTone(degree, root)) {
            continue;
        }
        // Of the nearest chord notes, take the one closer to the previous note, so a move never widens a leap
        // it can avoid; a tie (or the first note) goes the way the roll says.
        const int previous = i > 0 ? degrees[static_cast<std::size_t>(i - 1)] : degree;
        int best = degree;
        int bestCost = 1 << 20;
        for (const int move : {-1, 1, -2, 2}) {
            const int candidate = degree + move;
            if (candidate < 0 || candidate > maxDegree || !isChordTone(candidate, root)) {
                continue;
            }
            const int towardsRoll = (move < 0) == (directionRoll < 0.5f) ? 0 : 1;
            const int cost = std::abs(move) * 1000 + std::abs(candidate - previous) * 10 + towardsRoll;
            if (cost < bestCost) {
                best = candidate;
                bestCost = cost;
            }
        }
        degree = best;
    }
    return degrees;
}

void buildPattern(PatternState& pattern, const Controls& controls, const ::downspout::Meter& meter, const std::int32_t rhythmSerial,
                  const std::int32_t noteSerial, const std::int32_t generationSerial)
{
    pattern = PatternState {};
    pattern.version = kPatternStateVersion;
    pattern.generationSerial = generationSerial;
    pattern.rhythmSerial = rhythmSerial;
    pattern.noteSerial = noteSerial;
    pattern.stepsPerBeat = stepsPerBeatForSubdivision(controls.subdivision);
    pattern.meter = resolveMeter(meter);
    pattern.stepsPerBar = ::downspout::meterStepsPerBar(pattern.meter, pattern.stepsPerBeat);
    pattern.patternSteps = clampi(controls.lengthBeats * pattern.stepsPerBeat, 1, kMaxPatternSteps);

    const int phraseLength = phraseLengthStepsFor(controls, pattern);
    const int phraseCount = clampi((pattern.patternSteps + phraseLength - 1) / phraseLength, 1, kMaxPhrases);
    pattern.phraseCount = phraseCount;
    const int maxDegree = maxDegreeFor(controls);
    const bool fugue = strictFugueMode(controls);

    std::array<Motif, kMaxPhrases> motifs {};
    for (int phrase = 0; phrase < phraseCount; ++phrase) {
        const int start = phrase * phraseLength;
        const PhraseRole role = roleForPhrase(controls, phrase);
        const int source = sourceForPhrase(controls, phrase);
        pattern.phrases[static_cast<std::size_t>(phrase)] = {start, std::min(phraseLength, pattern.patternSteps - start), role, source};

        Rng rhythm;
        rhythm.seed(phraseSeed(controls, rhythmSerial, phrase, 0x52485954u));
        Rng pitch;
        pitch.seed(phraseSeed(controls, noteSerial, phrase, 0x4E4F5445u));
        Motif& motif = motifs[static_cast<std::size_t>(phrase)];
        if (source >= 0 && source < phrase && controls.structure > 0.05f) {
            motif = deriveMotif(pitch, controls, pattern, motifs[static_cast<std::size_t>(source)], role);
        } else {
            motif = Motif {};
            motif.lengthSteps = phraseLengthStepsFor(controls, pattern);
            if (fugue) {
                generateFugueSubject(rhythm, controls, pattern, phrase, maxDegree, motif);
            } else {
                generateRhythm(rhythm, controls, pattern, motif);
                // A contrasting phrase runs the contour the other way.
                generatePitches(pitch, controls, motif, phrase,
                                role == PhraseRole::contrast ? mirroredContour(controls.contour) : controls.contour);
            }
        }
        applyCadence(controls, motif, role);
        if (phrase > 0 && !fugue) {
            const bool lastPhrase = phrase == phraseCount - 1;
            joinPhrase(controls, motifs[static_cast<std::size_t>(phrase - 1)], motif, lastPhrase ? &motifs[0] : nullptr, maxDegree);
        }
    }

    for (int phrase = 0; phrase < phraseCount; ++phrase) {
        const Motif& motif = motifs[static_cast<std::size_t>(phrase)];
        const int phraseStart = pattern.phrases[static_cast<std::size_t>(phrase)].startStep;
        const std::array<int, 64> degrees = harmonisedDegrees(controls, pattern, motif, noteSerial, phrase);
        Rng colour;
        colour.seed(phraseSeed(controls, noteSerial, phrase, 0x434F4C52u));
        bool previousColoured = false;  // the note an approach targets must stay in the scale
        for (int i = 0; i < motif.eventCount; ++i) {
            const MotifEvent& event = motif.events[static_cast<std::size_t>(i)];
            const int baseNote = noteFromDegree(controls, degrees[static_cast<std::size_t>(i)]);
            const bool hasNext = i + 1 < motif.eventCount;
            const int nextNote = hasNext ? noteFromDegree(controls, degrees[static_cast<std::size_t>(i + 1)]) : -1;
            const int nextStart = hasNext ? motif.events[static_cast<std::size_t>(i + 1)].startStep : motif.lengthSteps;
            const bool protectCadence = i == motif.eventCount - 1 && controls.cadence > 0.20f;
            const int note = applyColorToNote(colour, controls, pattern, event.startStep, nextStart, baseNote, nextNote,
                                              protectCadence || previousColoured);
            previousColoured = note != baseNote;
            appendEvent(pattern, phraseStart + event.startStep, 1, note, event.velocity);
        }
    }
    sortEvents(pattern);

    // Lengths: Hold's share of the gap to the next onset (at most two beats of it). With Cadence above 0.4 a
    // phrase's last note holds to the end of the phrase, up to a bar.
    const int spb = std::max(1, pattern.stepsPerBeat);
    for (int i = 0; i < pattern.eventCount; ++i) {
        NoteEvent& event = pattern.events[static_cast<std::size_t>(i)];
        const int next = i + 1 < pattern.eventCount ? pattern.events[static_cast<std::size_t>(i + 1)].startStep : pattern.patternSteps;
        const int gap = std::max(1, next - event.startStep);
        const int phrase = clampi(event.startStep / std::max(1, phraseLength), 0, phraseCount - 1);
        const int phraseEnd = std::min(pattern.patternSteps, (phrase + 1) * phraseLength);
        if (next >= phraseEnd && controls.cadence > 0.4f) {
            event.durationSteps = clampi(std::min(gap, pattern.stepsPerBar), 1, pattern.patternSteps - event.startStep);
        } else {
            const float share = 0.35f + 0.65f * clampf(controls.hold, 0.0f, 1.0f);
            event.durationSteps = clampi(static_cast<int>(std::lround(static_cast<float>(std::min(gap, 2 * spb)) * share)), 1, gap);
        }
    }
}

}  // namespace

Controls clampControls(const Controls& raw)
{
    Controls controls = raw;
    controls.rootNote = clampi(controls.rootNote, 0, 127);
    controls.scale = static_cast<ScaleId>(clampi(static_cast<int>(controls.scale), 0, static_cast<int>(ScaleId::count) - 1));
    controls.channel = clampi(controls.channel, 1, 16);
    controls.lengthBeats = clampi(controls.lengthBeats, kMinLengthBeats, kMaxLengthBeats);
    controls.phraseLengthBars = clampi(controls.phraseLengthBars, 1, 8);
    controls.subdivision = static_cast<SubdivisionId>(clampi(static_cast<int>(controls.subdivision), 0, static_cast<int>(SubdivisionId::count) - 1));
    controls.period = static_cast<PeriodId>(clampi(static_cast<int>(controls.period), 0, static_cast<int>(PeriodId::count) - 1));
    controls.contour = static_cast<ContourId>(clampi(static_cast<int>(controls.contour), 0, static_cast<int>(ContourId::count) - 1));
    controls.answer = static_cast<AnswerId>(clampi(static_cast<int>(controls.answer), 0, static_cast<int>(AnswerId::count) - 1));
    controls.density = clampf(controls.density, 0.0f, 1.0f);
    controls.reg = clampi(controls.reg, 0, 4);
    controls.hold = clampf(controls.hold, 0.0f, 1.0f);
    controls.accent = clampf(controls.accent, 0.0f, 1.0f);
    controls.structure = clampf(controls.structure, 0.0f, 1.0f);
    controls.range = clampf(controls.range, 0.0f, 1.0f);
    controls.leap = clampf(controls.leap, 0.0f, 1.0f);
    controls.inertia = clampf(controls.inertia, 0.0f, 1.0f);
    controls.rest = clampf(controls.rest, 0.0f, 1.0f);
    controls.cadence = clampf(controls.cadence, 0.0f, 1.0f);
    controls.color = clampf(controls.color, 0.0f, 1.0f);
    controls.harmony = clampf(controls.harmony, 0.0f, 1.0f);
    controls.progression = clampi(controls.progression, 0, kProgressionCount - 1);
    controls.vary = clampf(controls.vary, 0.0f, 1.0f);
    controls.follow = clampf(controls.follow, 0.0f, 1.0f);
    controls.seed = std::max<std::uint32_t>(1u, controls.seed);
    return controls;
}

bool structuralControlsChanged(const Controls& a, const Controls& b)
{
    return a.rootNote != b.rootNote ||
           a.scale != b.scale ||
           a.lengthBeats != b.lengthBeats ||
           a.phraseLengthBars != b.phraseLengthBars ||
           a.subdivision != b.subdivision ||
           a.period != b.period ||
           a.contour != b.contour ||
           a.answer != b.answer ||
           a.density != b.density ||
           a.reg != b.reg ||
           a.hold != b.hold ||
           a.accent != b.accent ||
           a.structure != b.structure ||
           a.range != b.range ||
           a.leap != b.leap ||
           a.inertia != b.inertia ||
           a.rest != b.rest ||
           a.cadence != b.cadence ||
           a.color != b.color ||
           a.harmony != b.harmony ||
           a.progression != b.progression ||
           a.seed != b.seed;
}

int stepsPerBeatForSubdivision(const SubdivisionId subdivision)
{
    switch (subdivision) {
    case SubdivisionId::quarter: return 1;
    case SubdivisionId::eighth: return 2;
    case SubdivisionId::sixteenthTriplet: return 6;
    case SubdivisionId::sixteenth:
    case SubdivisionId::count:
        break;
    }
    return 4;
}

int registerOffset(const int reg)
{
    return (clampi(reg, 0, 4) - 1) * 12;
}

int nearestScaleNote(const Controls& rawControls, const int targetNote, const int minNote, const int maxNote)
{
    const Controls controls = clampControls(rawControls);
    const int lo = clampi(std::min(minNote, maxNote), 0, 127);
    const int hi = clampi(std::max(minNote, maxNote), 0, 127);
    const int target = clampi(targetNote, lo, hi);
    const ScaleDef& scale = kScales[static_cast<int>(controls.scale)];
    const int rootPc = (controls.rootNote % 12 + 12) % 12;

    int best = target;
    int bestDistance = 128;
    for (int note = lo; note <= hi; ++note) {
        const int interval = ((note - rootPc) % 12 + 12) % 12;
        bool inScale = false;
        for (int i = 0; i < scale.count; ++i) {
            if (scale.intervals[i] == interval) {
                inScale = true;
                break;
            }
        }
        if (!inScale) {
            continue;
        }

        const int distance = std::abs(note - target);
        if (distance < bestDistance || (distance == bestDistance && std::abs(note - controls.rootNote) < std::abs(best - controls.rootNote))) {
            best = note;
            bestDistance = distance;
        }
    }

    return best;
}

void regeneratePattern(PatternState& pattern,
                       const Controls& rawControls,
                       const ::downspout::Meter& meter,
                       const bool regenRhythm,
                       const bool regenNotes)
{
    const Controls controls = clampControls(rawControls);
    const PatternState previous = pattern;
    // Patterns saved before the serials existed carry only the generation serial.
    std::int32_t rhythmSerial = previous.rhythmSerial > 0 ? previous.rhythmSerial : std::max(0, previous.generationSerial);
    std::int32_t noteSerial = previous.noteSerial > 0 ? previous.noteSerial : std::max(0, previous.generationSerial);
    if (regenRhythm || rhythmSerial <= 0) {
        rhythmSerial = nextGenerationSerial(rhythmSerial);
    }
    if (regenNotes || noteSerial <= 0) {
        noteSerial = nextGenerationSerial(noteSerial);
    }
    const bool fresh = regenRhythm || regenNotes || previous.generationSerial <= 0;
    const std::int32_t generation = fresh ? nextGenerationSerial(previous.generationSerial) : previous.generationSerial;
    buildPattern(pattern, controls, meter, rhythmSerial, noteSerial, generation);
}

namespace {

[[nodiscard]] bool isScaleNote(const Controls& controls, const int note)
{
    const ScaleDef& scale = kScales[static_cast<int>(controls.scale)];
    const int interval = ((note - controls.rootNote) % 12 + 12) % 12;
    for (int i = 0; i < scale.count; ++i) {
        if (scale.intervals[i] == interval) {
            return true;
        }
    }
    return false;
}

}  // namespace

void partialNoteMutation(PatternState& pattern, const Controls& rawControls, const float strength)
{
    const Controls controls = clampControls(rawControls);
    if (pattern.eventCount <= 0) {
        regeneratePattern(pattern, controls, pattern.meter, true, true);
        return;
    }

    // The same rhythm with another note serial: the same phrase logic (contour, answers, cadences), so each
    // replaced note is one the line could have had. It used to pick any degree in the range at random, which
    // doubled the mean interval. The serials stay put, so a re-fit returns to the line before the mutation.
    const std::int32_t rhythmSerial = pattern.rhythmSerial > 0 ? pattern.rhythmSerial : std::max(1, pattern.generationSerial);
    const std::int32_t noteSerial = pattern.noteSerial > 0 ? pattern.noteSerial : std::max(1, pattern.generationSerial);
    PatternState candidate;
    buildPattern(candidate, controls, pattern.meter, rhythmSerial, noteSerial ^ (pattern.generationSerial * 7919 + 104729),
                 pattern.generationSerial);

    Rng rng;
    rng.seed(controls.seed ^ (static_cast<std::uint32_t>(pattern.generationSerial) * 747796405u) ^
             (static_cast<std::uint32_t>(pattern.eventCount) * 2891336453u));
    const float chance = clampf(strength, 0.0f, 1.0f);
    for (int i = 0; i < pattern.eventCount; ++i) {
        const float roll = rng.nextFloat();
        const NoteEvent* replacement = nullptr;
        for (int j = 0; j < candidate.eventCount; ++j) {
            if (candidate.events[static_cast<std::size_t>(j)].startStep == pattern.events[static_cast<std::size_t>(i)].startStep) {
                replacement = &candidate.events[static_cast<std::size_t>(j)];
                break;
            }
        }
        if (roll < chance && replacement != nullptr) {
            pattern.events[static_cast<std::size_t>(i)].note = replacement->note;
        }
    }

    // Mixing two lines note by note can leave a chromatic approach before a note it was not aimed at. Keep
    // Color's contract: an out-of-key note must step by a semitone onto an in-key note, or it returns to the scale.
    for (int i = 0; i < pattern.eventCount; ++i) {
        NoteEvent& event = pattern.events[static_cast<std::size_t>(i)];
        if (isScaleNote(controls, event.note)) {
            continue;
        }
        const bool resolves = i + 1 < pattern.eventCount &&
                              std::abs(pattern.events[static_cast<std::size_t>(i + 1)].note - event.note) == 1 &&
                              isScaleNote(controls, pattern.events[static_cast<std::size_t>(i + 1)].note);
        if (!resolves) {
            event.note = nearestScaleNote(controls, event.note, event.note - 2, event.note + 2);
        }
    }
    pattern.generationSerial = nextGenerationSerial(pattern.generationSerial);
}

}  // namespace downspout::melgen
