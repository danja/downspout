#include "loopdelay_core.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::loopdelay {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr std::uint32_t kClockStride = 32;
constexpr int kTaps = 16;
constexpr int kHalfTaps = kTaps / 2;
constexpr int kPhases = 256;
constexpr double kMinimumTap = kHalfTaps + 1.0;
constexpr std::uint32_t kOverdubLag = 16;
constexpr double kMaximumRepitch = 4.0;

float clampValue(const float value, const std::uint32_t index) noexcept
{
    return downspout::generative::clampParam(value, kParameterSpecs[index]);
}

int choiceOf(const Parameters& parameters, const std::uint32_t index) noexcept
{
    return static_cast<int>(std::lround(parameters.values[index]));
}

// Windowed-sinc reader. Whole-sample positions come back untouched.
struct SincTable {
    std::array<std::array<float, kTaps>, kPhases + 1> rows {};

    SincTable()
    {
        constexpr double pi = 3.14159265358979323846;
        for (int phase = 0; phase <= kPhases; ++phase) {
            const double fraction = static_cast<double>(phase) / kPhases;
            double sum = 0.0;
            std::array<double, kTaps> row {};
            for (int tap = 0; tap < kTaps; ++tap) {
                const double x = tap - (kHalfTaps - 1) - fraction;
                const double sinc = std::fabs(x) < 1.0e-9 ? 1.0 : std::sin(pi * x) / (pi * x);
                const double w = std::clamp(x / kHalfTaps, -1.0, 1.0);
                const double window = 0.42 + 0.5 * std::cos(pi * w) + 0.08 * std::cos(2.0 * pi * w);
                row[static_cast<std::size_t>(tap)] = sinc * window;
                sum += sinc * window;
            }
            for (int tap = 0; tap < kTaps; ++tap)
                rows[static_cast<std::size_t>(phase)][static_cast<std::size_t>(tap)]
                    = static_cast<float>(row[static_cast<std::size_t>(tap)] / sum);
        }
    }
};

const SincTable kSinc;

// cell(i) returns the stereo sample at integer index i.
template <typename Cell>
StereoSample readFractional(const double position, Cell&& cell) noexcept
{
    const double whole = std::floor(position);
    const std::int64_t first = static_cast<std::int64_t>(whole);
    const float phase = static_cast<float>((position - whole) * kPhases);
    const int row = std::min(static_cast<int>(phase), kPhases - 1);
    const float blend = phase - static_cast<float>(row);
    if (row == 0 && blend < 1.0e-3f)
        return cell(first);
    const auto& a = kSinc.rows[static_cast<std::size_t>(row)];
    const auto& b = kSinc.rows[static_cast<std::size_t>(row) + 1u];
    StereoSample result;
    for (int tap = 0; tap < kTaps; ++tap) {
        const std::size_t t = static_cast<std::size_t>(tap);
        const float weight = a[t] + (b[t] - a[t]) * blend;
        const StereoSample sample = cell(first + tap - (kHalfTaps - 1));
        result.left += sample.left * weight;
        result.right += sample.right * weight;
    }
    return result;
}

// Decaying tails stop here rather than in slow denormal arithmetic.
float flush(const float value) noexcept
{
    return std::fabs(value) < 1.0e-15f ? 0.0f : value;
}

float finite(const float value) noexcept
{
    return std::isfinite(value) ? value : 0.0f;
}

float saturate(const float value) noexcept
{
    return flush(std::tanh(std::clamp(finite(value), -4.0f, 4.0f)));
}

// Loop memory is exact below 0.8, so a held loop does not wear down each pass.
float softLimit(const float value) noexcept
{
    const float x = finite(value);
    const float size = std::fabs(x);
    if (size <= 0.8f)
        return flush(x);
    return std::copysign(0.8f + 0.2f * std::tanh((size - 0.8f) * 5.0f), x);
}

float transparentOutput(const float value) noexcept
{
    return std::clamp(finite(value), -1.0f, 1.0f);
}

float dcBlock(const float input, float& previousInput, float& previousOutput) noexcept
{
    const float output = input - previousInput + 0.995f * previousOutput;
    previousInput = input;
    previousOutput = flush(finite(output));
    return previousOutput;
}

float outputGain(const float decibels) noexcept
{
    return std::pow(10.0f, decibels / 20.0f);
}

float smoothing(const double seconds, const double sampleRate) noexcept
{
    return 1.0f - std::exp(static_cast<float>(-1.0 / (seconds * sampleRate)));
}

struct FilterSettings {
    float tone = 1.0f;
    float lowCut = 0.0f;
};

StereoSample filterRepeat(RepeatFilter& filter, const StereoSample in, const FilterSettings& settings) noexcept
{
    filter.lowpass.left = flush(filter.lowpass.left + (in.left - filter.lowpass.left) * settings.tone);
    filter.lowpass.right = flush(filter.lowpass.right + (in.right - filter.lowpass.right) * settings.tone);
    if (settings.lowCut <= 0.0f) {
        filter.lowCut = {};
        return filter.lowpass;
    }
    filter.lowCut.left = flush(filter.lowCut.left + (filter.lowpass.left - filter.lowCut.left) * settings.lowCut);
    filter.lowCut.right = flush(filter.lowCut.right + (filter.lowpass.right - filter.lowCut.right) * settings.lowCut);
    return {filter.lowpass.left - filter.lowCut.left, filter.lowpass.right - filter.lowCut.right};
}

bool usableTempo(const double bpm) noexcept
{
    return std::isfinite(bpm) && bpm > 0.0;
}

const Transport& meterOf(const State& state, const Transport& transport) noexcept
{
    return transport.valid ? transport : state.heldTransport;
}

double tempoOf(const State& state, const Transport& transport) noexcept
{
    if (transport.valid && usableTempo(transport.bpm))
        return std::clamp(transport.bpm, 5.0, 1000.0);
    return state.heldBpm > 0.0 ? state.heldBpm : 120.0;
}

double beatQuarters(const Transport& transport) noexcept
{
    return transport.beatType > 0.0 ? 4.0 / transport.beatType : 1.0;
}

double syncQuarters(const int choice, const int feel, const Transport& transport, const double bpm) noexcept
{
    const double beat = beatQuarters(transport);
    const double bar = beat * std::max(1.0, transport.beatsPerBar);
    double quarters = 0.0;
    switch (std::clamp(choice, 0, kSyncChoiceCount - 1)) {
    case 0: quarters = 0.25; break; // 1 sixteenth note: fixed regardless of beat type
    case 1: quarters = beat * 0.5; break;
    case 2: quarters = beat; break;
    case 3: quarters = beat * 2.0; break;
    case 4: quarters = bar; break;
    case 5: quarters = bar * 2.0; break;
    default: quarters = bar * 4.0; break;
    }
    if (feel == 1)
        quarters *= 1.5;
    else if (feel == 2)
        quarters *= 2.0 / 3.0;
    // Too long for the memory at this tempo: halve it, so it stays musical.
    while (quarters * 60.0 / bpm > kMaximumDelaySeconds)
        quarters *= 0.5;
    return quarters;
}

Length wantedLength(const State& state, const Parameters& parameters, const Transport& transport) noexcept
{
    const double bpm = tempoOf(state, transport);
    Length length;
    length.sync = parameters.values[kTimeMode] >= 0.5f;
    if (length.sync) {
        const int choice = state.timeMidiActive
            ? static_cast<int>(std::lround(state.timeMidiValue * (kSyncChoiceCount - 1)))
            : choiceOf(parameters, kSyncLength);
        length.quarters = syncQuarters(choice, choiceOf(parameters, kFeel), meterOf(state, transport), bpm);
        length.frames = length.quarters * 60.0 / bpm * state.sampleRate;
        return length;
    }
    constexpr double minimum = 20.0;
    constexpr double maximum = 4000.0;
    const double milliseconds = state.timeMidiActive
        ? minimum * std::pow(maximum / minimum, static_cast<double>(state.timeMidiValue))
        : static_cast<double>(parameters.values[kFreeTimeMs]);
    length.frames = milliseconds * 0.001 * state.sampleRate;
    return length;
}

bool sameSetting(const Length& a, const Length& b) noexcept
{
    if (a.sync != b.sync)
        return false;
    return a.sync ? std::fabs(a.quarters - b.quarters) < 1.0e-9 : std::fabs(a.frames - b.frames) < 0.5;
}

void hideNextStep(State& state) noexcept
{
    state.declickPending = true;
}

// ---- Delay line -------------------------------------------------------------

void emptyDelayLine(State& state) noexcept
{
    state.validFrames = 0;
    state.recordGain = 0.0f;
    hideNextStep(state);
}

StereoSample readDelay(const State& state, const double delay) noexcept
{
    const std::int64_t size = state.bufferFrames;
    const double position = static_cast<double>(state.writeHead) - delay + static_cast<double>(size);
    const std::int64_t head = static_cast<std::int64_t>(state.writeHead) + size;
    return readFractional(position, [&](const std::int64_t index) noexcept -> StereoSample {
        const std::int64_t age = head - index;
        if (age < 1 || age > static_cast<std::int64_t>(state.validFrames))
            return {};
        const std::int64_t wrapped = index >= size ? index - size : index;
        const std::size_t cell = static_cast<std::size_t>(wrapped < 0 ? wrapped + size : wrapped);
        return {state.leftBuffer[cell], state.rightBuffer[cell]};
    });
}

// How many frames before `frame` the musical clock stood `quarters` lower.
double framesBack(const State& state, const std::uint64_t frame, const double clockAtFrame,
                  const double quarters, const double quartersPerFrame) noexcept
{
    const double steady = quarters / quartersPerFrame;
    if (static_cast<double>(state.framesAtThisTempo) >= steady)
        return steady;
    const double target = clockAtFrame - quarters;
    const std::uint64_t size = state.clockHistory.size();
    const std::uint64_t newest = state.frameCount / kClockStride;
    const std::uint64_t oldest = newest >= size ? newest - size + 1u : 0u;
    const auto at = [&](const std::uint64_t index) noexcept { return state.clockHistory[index % size]; };
    if (newest <= oldest || target <= at(oldest))
        return steady;
    std::uint64_t low = oldest;
    std::uint64_t high = newest;
    while (low < high) {
        const std::uint64_t middle = (low + high + 1u) / 2u;
        if (at(middle) <= target)
            low = middle;
        else
            high = middle - 1u;
    }
    const double start = at(low);
    const double rate = low < newest ? (at(low + 1u) - start) / kClockStride : quartersPerFrame;
    const double found = static_cast<double>(low * kClockStride) + (target - start) / std::max(rate, 1.0e-12);
    return static_cast<double>(frame) - found;
}

void updateTap(State& state, const Length& wanted, const bool followTempo, const FilterSettings& filter,
               const double quartersPerFrame) noexcept
{
    // The tone filter delays each repeat slightly; read that much earlier.
    const double filterDelay = (1.0 - filter.tone) / filter.tone;
    if (!state.tapReady)
        state.filterDelay = filterDelay;
    state.filterDelay += (filterDelay - state.filterDelay)
        * (1.0 - std::exp(-static_cast<double>(kClockStride) / (0.1 * state.sampleRate)));
    const double maximum = static_cast<double>(state.bufferFrames - kTaps);
    const auto settle = [&](const double frames) noexcept {
        return std::clamp(std::round(frames - state.filterDelay), kMinimumTap, maximum);
    };

    const bool changed = !sameSetting(state.tapLength, wanted);
    if (!state.tapReady) {
        state.tapReady = true;
        state.tapLength = wanted;
        state.tapDelay = settle(wanted.frames);
        state.tapStep = 0.0;
        return;
    }
    const double steady = settle(wanted.frames);
    // A new musical length, or a new tempo when not following it, crossfades
    // between two reads. That keeps pitch, where a sweep would warble.
    const bool swapSource = changed && (wanted.sync || state.tapLength.sync);
    const bool renew = !changed && wanted.sync && !followTempo && std::fabs(steady - state.tapDelay) > 2.0;
    if (swapSource || renew) {
        if (state.tapFade > 0.0f) {
            state.tapStep = 0.0;
            return;
        }
        state.fadingTapDelay = state.tapDelay;
        state.tapFade = 1.0f;
        state.tapLength = wanted;
        state.tapDelay = steady;
        state.tapStep = 0.0;
        return;
    }
    state.tapLength = wanted;

    double target = steady;
    if (!wanted.sync) {
        // Free time glides like tape, then lands exactly.
        target = state.tapDelay + (steady - state.tapDelay)
            * (1.0 - std::exp(-static_cast<double>(kClockStride) / (0.040 * state.sampleRate)));
        if (std::fabs(steady - target) < 0.5)
            target = steady;
    } else if (followTempo && static_cast<double>(state.framesAtThisTempo) < wanted.frames) {
        const double exact = framesBack(state, state.frameCount + kClockStride,
                                        state.clock + quartersPerFrame * kClockStride,
                                        wanted.quarters, quartersPerFrame);
        target = std::clamp(exact - state.filterDelay, kMinimumTap, maximum);
    }
    state.tapStep = (target - state.tapDelay) / kClockStride;
}

// ---- Loop -------------------------------------------------------------------

std::int64_t wrapCell(const State& state, const std::int64_t cell) noexcept
{
    const std::int64_t length = state.loopLength;
    const std::int64_t wrapped = cell % length;
    return wrapped < 0 ? wrapped + length : wrapped;
}

double wrapPosition(const double position, const double length) noexcept
{
    const double wrapped = position - std::floor(position / length) * length;
    return wrapped >= length ? 0.0 : wrapped;
}

bool isCaptured(const State& state, const std::int64_t cell) noexcept
{
    return state.stamps[static_cast<std::size_t>(cell)] == state.loopStamp;
}

std::uint32_t joinFrames(const State& state) noexcept
{
    return std::min(static_cast<std::uint32_t>(state.preRoll.size()), state.loopLength / 4u);
}

// The tail of the loop fades towards the sound that preceded its first cell, so
// the wrap is continuous while the attack on the downbeat stays untouched.
StereoSample joinTail(const State& state, const std::int64_t cell, const StereoSample input) noexcept
{
    const std::uint32_t join = joinFrames(state);
    const std::int64_t distance = wrapCell(state, static_cast<std::int64_t>(state.loopStartCell) - cell);
    if (distance < 1 || distance > static_cast<std::int64_t>(join))
        return input;
    const StereoSample before = state.preRoll[state.preRoll.size() - static_cast<std::size_t>(distance)];
    const float weight = 1.0f - static_cast<float>(distance - 1) / static_cast<float>(join);
    return {input.left + (before.left - input.left) * weight, input.right + (before.right - input.right) * weight};
}

struct LoopSettings {
    float memory = 0.0f;
    float overdub = 0.0f;
    float declickDecay = 0.0f;
    FilterSettings filter {};
};

// Overdubs land a few cells behind the reader, so interpolated reads never
// straddle old and new content.
void commitOverdubs(State& state, const std::uint32_t keep, const LoopSettings& settings) noexcept
{
    constexpr std::uint32_t capacity = 64;
    while (state.pendingCount > keep) {
        const PendingOverdub& pending = state.pendingOverdub[
            (state.pendingHead + capacity - state.pendingCount) % capacity];
        const std::size_t index = pending.cell;
        const StereoSample input = pending.input;
        const StereoSample kept = filterRepeat(state.memoryFilter,
            {state.leftBuffer[index], state.rightBuffer[index]}, settings.filter);
        state.leftBuffer[index] = softLimit(kept.left * settings.memory + input.left * settings.overdub);
        state.rightBuffer[index] = softLimit(kept.right * settings.memory + input.right * settings.overdub);
        --state.pendingCount;
    }
}

void writeCell(State& state, const std::int64_t runningCell, const StereoSample input,
               const LoopSettings& settings) noexcept
{
    const std::int64_t cell = wrapCell(state, runningCell);
    const std::size_t index = static_cast<std::size_t>(cell);
    if (isCaptured(state, cell)) {
        state.pendingOverdub[state.pendingHead] = {static_cast<std::uint32_t>(cell), input};
        state.pendingHead = (state.pendingHead + 1u) % static_cast<std::uint32_t>(state.pendingOverdub.size());
        ++state.pendingCount;
        commitOverdubs(state, std::min(kOverdubLag, state.loopLength / 4u), settings);
        return;
    }
    commitOverdubs(state, 0, settings);
    StereoSample stored = joinTail(state, cell, input);
    stored.left = softLimit(stored.left + state.captureOffset.left);
    stored.right = softLimit(stored.right + state.captureOffset.right);
    state.captureOffset.left = flush(state.captureOffset.left * settings.declickDecay);
    state.captureOffset.right = flush(state.captureOffset.right * settings.declickDecay);
    state.leftBuffer[index] = stored.left;
    state.rightBuffer[index] = stored.right;
    state.stamps[index] = state.loopStamp;
    (void)filterRepeat(state.memoryFilter, stored, settings.filter);
}

StereoSample readLoop(const State& state, const double position) noexcept
{
    return readFractional(position, [&](const std::int64_t index) noexcept -> StereoSample {
        const std::int64_t cell = wrapCell(state, index);
        if (!isCaptured(state, cell))
            return {};
        return {state.leftBuffer[static_cast<std::size_t>(cell)], state.rightBuffer[static_cast<std::size_t>(cell)]};
    });
}

void moveLoopTo(State& state, const double position) noexcept
{
    state.loopPosition = wrapPosition(position, state.loopLength);
    state.loopPreviousPosition = state.loopPosition;
    state.loopWrittenCell = static_cast<std::int64_t>(std::ceil(state.loopPosition)) - 1;
    state.loopPositionError = 0.0;
}

void beginLoopCapture(State& state, const Length& length, const double bpm, const double phase) noexcept
{
    state.loopLength = static_cast<std::uint32_t>(std::clamp<double>(
        std::round(length.frames), 4.0, static_cast<double>(state.bufferFrames - 1u)));
    state.loopLengthSetting = length;
    state.loopBpm = bpm;
    if (++state.loopStamp == 0u) {
        std::fill(state.stamps.begin(), state.stamps.end(), std::uint16_t {0});
        state.loopStamp = 1u;
    }
    moveLoopTo(state, std::round(phase * state.loopLength));
    state.loopStartCell = static_cast<std::uint32_t>(state.loopPosition);
    for (std::size_t index = 0; index < state.preRoll.size(); ++index)
        state.preRoll[index] = state.inputHistory[(state.inputHistoryHead + index) % state.inputHistory.size()];
    state.loopContentDelay = 0.0;
    state.captureOffset = {};
    state.pendingCount = 0;
    state.loopDefined = true;
    if (state.loopWasPlaying)
        hideNextStep(state);
    state.loopWasPlaying = false;
    state.clearRequested = false;
}

double captureGridQuarters(const int choice, const Length& length, const Transport& meter) noexcept
{
    switch (choice) {
    case 1: return beatQuarters(meter);
    case 2: return downspout::generative::barLengthQuarters(meter);
    default: return length.quarters;
    }
}

} // namespace

Parameters::Parameters()
{
    for (std::size_t index = 0; index < values.size(); ++index)
        values[index] = kParameterSpecs[index].defaultValue;
}

Parameters clampParameters(const Parameters& raw) noexcept
{
    Parameters result = raw;
    for (std::uint32_t index = 0; index < kParameterCount; ++index)
        result.values[index] = clampValue(raw.values[index], index);
    return result;
}

void prepare(State& state, double sampleRate)
{
    sampleRate = std::clamp(sampleRate, 1000.0, 384000.0);
    const std::uint32_t frames
        = static_cast<std::uint32_t>(std::ceil(sampleRate * kMaximumDelaySeconds)) + 64u;
    if (state.bufferFrames == frames && std::fabs(state.sampleRate - sampleRate) < 0.001)
        return;
    state.sampleRate = sampleRate;
    state.bufferFrames = frames;
    state.leftBuffer.assign(frames, 0.0f);
    state.rightBuffer.assign(frames, 0.0f);
    state.stamps.assign(frames, 0u);
    state.clockHistory.assign(frames / kClockStride + 2u, 0.0);
    const std::size_t join = static_cast<std::size_t>(std::max(4.0, sampleRate * 0.005));
    state.inputHistory.assign(join, {});
    state.preRoll.assign(join, {});
    reset(state);
}

void reset(State& state) noexcept
{
    // Everything but the allocations goes back to its starting value. The
    // buffers need no wiping: validFrames and the stamps say what is in use.
    State fresh;
    fresh.leftBuffer.swap(state.leftBuffer);
    fresh.rightBuffer.swap(state.rightBuffer);
    fresh.stamps.swap(state.stamps);
    fresh.clockHistory.swap(state.clockHistory);
    fresh.inputHistory.swap(state.inputHistory);
    fresh.preRoll.swap(state.preRoll);
    fresh.bufferFrames = state.bufferFrames;
    fresh.sampleRate = state.sampleRate;
    std::fill(fresh.stamps.begin(), fresh.stamps.end(), std::uint16_t {0});
    std::fill(fresh.inputHistory.begin(), fresh.inputHistory.end(), StereoSample {});
    state = std::move(fresh);
}

void requestClear(State& state) noexcept
{
    state.clearRequested = true;
}

void releaseMidiTakeover(State& state) noexcept
{
    state.timeMidiActive = false;
    state.feedbackMidiActive = false;
    state.producerActive = false;
}

bool handleMidi(State& state, const std::uint8_t* data, const std::uint32_t size,
                const bool midiEnabled, const int controlChannel,
                const bool requireProducerGate) noexcept
{
    if (!midiEnabled || data == nullptr || size < 3 || (data[0] & 0xf0u) != 0xb0u)
        return false;
    const std::uint8_t controller = data[1] & 0x7fu;
    const int messageChannel = (data[0] & 0x0fu) + 1;
    if (controlChannel != 0 && std::clamp(controlChannel, 1, 16) != messageChannel)
        return false;
    if (controller == kProducerLifecycleController) {
        state.producerActive = (data[2] & 0x7fu) >= 64;
        if (!state.producerActive)
            releaseMidiTakeover(state);
        return true;
    }
    if (requireProducerGate && !state.producerActive)
        return false;
    const float value = static_cast<float>(data[2] & 0x7fu) / 127.0f;
    if (controller == kTimeController) {
        state.timeMidiValue = value;
        state.timeMidiActive = true;
        state.producerActive = true;
        return true;
    }
    if (controller == kFeedbackController) {
        state.feedbackMidiValue = value;
        state.feedbackMidiActive = true;
        state.producerActive = true;
        return true;
    }
    return false;
}

Transport correctVst3Meter(const Transport& transport) noexcept
{
    if (!transport.valid || transport.beatType <= 0.0 || transport.beatsPerBar <= 0.0)
        return transport;
    const double real = transport.beatsPerBar * 4.0 / transport.beatType;
    const double reported = std::floor(real);
    if (reported < 1.0 || real == reported)
        return transport;
    const double quarters = (transport.bar + transport.barBeat / transport.beatsPerBar) * reported;
    Transport corrected = transport;
    corrected.bar = std::floor(quarters / real);
    corrected.barBeat = (quarters - corrected.bar * real) * transport.beatType / 4.0;
    return corrected;
}

float effectiveDelayMilliseconds(const State& state,
                                 const Parameters& rawParameters,
                                 const Transport& transport) noexcept
{
    const Length length = wantedLength(state, clampParameters(rawParameters), transport);
    return static_cast<float>(length.frames / state.sampleRate * 1000.0);
}

float effectiveFeedback(const State& state, const Parameters& rawParameters) noexcept
{
    const Parameters parameters = clampParameters(rawParameters);
    return state.feedbackMidiActive ? state.feedbackMidiValue : parameters.values[kFeedback];
}

OutputStatus process(State& state,
                     const Parameters& rawParameters,
                     const Transport& transport,
                     const std::uint32_t frames,
                     const AudioBlock& audio,
                     const MidiControlEvent* midiEvents,
                     const std::uint32_t midiEventCount) noexcept
{
    OutputStatus status;
    if (frames == 0 || state.bufferFrames < 2)
        return status;
    const Parameters parameters = clampParameters(rawParameters);
    const double sampleRate = state.sampleRate;

    // ---- Host clock
    const double bpm = tempoOf(state, transport);
    if (state.heldBpm > 0.0 && bpm != state.heldBpm)
        state.framesAtThisTempo = 0;
    else if (state.heldBpm <= 0.0)
        state.framesAtThisTempo = std::uint64_t {1} << 40u; // no earlier tempo to honour
    state.heldBpm = bpm;
    if (transport.valid)
        state.heldTransport = transport;
    const Transport& meter = meterOf(state, transport);
    const double quartersPerFrame = bpm / (60.0 * sampleRate);
    const bool hostRunning = transport.valid && transport.playing;
    const bool hostStopped = transport.valid && !transport.playing;
    const double songStart = transport.valid ? downspout::generative::absoluteQuarter(transport) : 0.0;

    // ---- Settings
    const int mode = choiceOf(parameters, kMode);
    if (state.previousMode != mode) {
        if (state.previousMode >= 0) {
            state.loopDefined = false;
            state.loopWasPlaying = false;
            state.pendingCount = 0;
            emptyDelayLine(state);
        }
        state.previousMode = mode;
    }
    const float mix = parameters.values[kMix];
    const float pingPongTarget = parameters.values[kPingPong];
    const float overdubTarget = parameters.values[kOverdub];
    const float trim = outputGain(parameters.values[kOutputDb]);
    const float duck = parameters.values[kDuck];
    const bool midiEnabled = parameters.values[kMidiEnabled] >= 0.5f;
    const int controlChannel = choiceOf(parameters, kControlChannel);
    const bool requireProducerGate = parameters.values[kRequireProducerGate] >= 0.5f;
    const bool followTempo = choiceOf(parameters, kTempoChange) == 0;
    const bool silent = choiceOf(parameters, kOnStop) == 1 && hostStopped;
    const int captureStart = choiceOf(parameters, kCaptureStart);

    const float tone = parameters.values[kTone];
    const float cutoff = std::min(450.0f + tone * tone * 17500.0f, static_cast<float>(sampleRate * 0.45));
    FilterSettings filter;
    filter.tone = 1.0f - std::exp(-2.0f * kPi * cutoff / static_cast<float>(sampleRate));
    const float lowCut = parameters.values[kLowCut];
    if (lowCut > kParameterSpecs[kLowCut].minimum)
        filter.lowCut = 1.0f - std::exp(-2.0f * kPi * lowCut / static_cast<float>(sampleRate));

    const float feedbackSmoothing = smoothing(0.020, sampleRate);
    const float controlSmoothing = smoothing(0.010, sampleRate);
    const float duckAttack = smoothing(0.005, sampleRate);
    const float duckRelease = smoothing(0.250, sampleRate);
    const float declickDecay = 1.0f - smoothing(0.003, sampleRate);
    const float tapFadeStep = static_cast<float>(1.0 / (0.030 * sampleRate));
    const float shortFadeStep = static_cast<float>(1.0 / (0.010 * sampleRate));

    Length wanted = wantedLength(state, parameters, transport);
    float targetFeedback = effectiveFeedback(state, parameters);
    if (!state.smoothingInitialized) {
        state.smoothingInitialized = true;
        state.smoothedFeedback = targetFeedback;
        state.smoothedMix = mix;
        state.smoothedTrim = trim;
        state.smoothedPingPong = pingPongTarget;
        state.smoothedOverdub = overdubTarget;
    }

    // ---- Keep the loop on the song position
    const bool locked = hostRunning && wanted.sync;
    double loopStep = 1.0;
    const auto prepareLoopStep = [&](const double songQuarter, const bool blockStart) noexcept {
        loopStep = 1.0;
        if (!state.loopDefined || !state.loopLengthSetting.sync)
            return;
        const double length = state.loopLength;
        const double exact = length * quartersPerFrame / state.loopLengthSetting.quarters;
        // Within a sample per pass of the captured tempo, play whole samples and
        // slip one when due. Otherwise the loop is resampled to the new tempo.
        const bool nominal = std::fabs(exact - 1.0) * length < 1.0;
        loopStep = nominal ? 1.0 : exact;
        if (nominal)
            state.loopPosition = std::round(state.loopPosition);
        if (!blockStart || !hostRunning) {
            state.loopLocked = state.loopLocked && hostRunning;
            return;
        }
        const double target = wrapPosition(songQuarter / state.loopLengthSetting.quarters, 1.0) * length
            + state.loopContentDelay;
        double error = target - state.loopPosition;
        error -= std::round(error / length) * length;
        if (!state.loopLocked || std::fabs(error) > std::min(sampleRate * 0.003, length * 0.25)) {
            if (std::fabs(error) >= 1.0) {
                commitOverdubs(state, 0, {state.smoothedFeedback, state.smoothedOverdub, declickDecay, filter});
                moveLoopTo(state, nominal ? std::round(target) : target);
                if (state.loopWasPlaying)
                    hideNextStep(state);
            }
            state.loopPositionError = 0.0;
            state.loopLocked = true;
            return;
        }
        // Averaged, because some hosts report position in coarse ticks.
        state.loopPositionError += (error - state.loopPositionError)
            * (1.0 - std::exp(-static_cast<double>(frames) / (0.25 * sampleRate)));
        if (!nominal) {
            loopStep += state.loopPositionError / (0.25 * sampleRate);
        } else if (std::fabs(state.loopPositionError) >= 1.0) {
            const double slip = std::trunc(state.loopPositionError);
            state.loopPosition += slip; // may pass either end; the frame loop wraps it
            state.loopPositionError -= slip;
            if (state.loopWasPlaying)
                hideNextStep(state);
        }
    };
    if (mode == 1)
        prepareLoopStep(songStart, true);

    std::uint32_t eventIndex = 0;
    for (std::uint32_t frame = 0; frame < frames; ++frame) {
        bool controlsMoved = false;
        while (midiEvents != nullptr && eventIndex < midiEventCount
               && midiEvents[eventIndex].frame <= frame) {
            controlsMoved |= handleMidi(state, midiEvents[eventIndex].data.data(),
                                        midiEvents[eventIndex].size, midiEnabled,
                                        controlChannel, requireProducerGate);
            ++eventIndex;
        }
        if (controlsMoved) {
            wanted = wantedLength(state, parameters, transport);
            targetFeedback = effectiveFeedback(state, parameters);
        }
        state.smoothedFeedback += (targetFeedback - state.smoothedFeedback) * feedbackSmoothing;
        state.smoothedMix += (mix - state.smoothedMix) * controlSmoothing;
        state.smoothedTrim += (trim - state.smoothedTrim) * controlSmoothing;
        state.smoothedPingPong += (pingPongTarget - state.smoothedPingPong) * controlSmoothing;
        state.smoothedOverdub += (overdubTarget - state.smoothedOverdub) * controlSmoothing;

        const bool stride = state.frameCount % kClockStride == 0u;
        if (stride)
            state.clockHistory[(state.frameCount / kClockStride) % state.clockHistory.size()] = state.clock;

        const StereoSample input {audio.leftIn != nullptr ? finite(audio.leftIn[frame]) : 0.0f,
                                  audio.rightIn != nullptr ? finite(audio.rightIn[frame]) : 0.0f};
        const float inputSize = std::max(std::fabs(input.left), std::fabs(input.right));
        status.inputPeak = std::max(status.inputPeak, inputSize);
        state.duckEnvelope = flush(state.duckEnvelope + (inputSize - state.duckEnvelope)
            * (inputSize > state.duckEnvelope ? duckAttack : duckRelease));

        // Silence fades out, but returns at once so the first beat keeps its attack.
        if (silent)
            state.stopGain = std::max(0.0f, state.stopGain - shortFadeStep);
        else if (state.stopGain < 1.0f) {
            state.stopGain = 1.0f;
            hideNextStep(state);
        }
        const bool halted = state.stopGain <= 0.0f;

        StereoSample wet;
        bool dryPassing = false; // the wet path is only handing the input through
        if (mode == 0) {
            if (state.clearRequested) {
                state.clearRequested = false;
                emptyDelayLine(state);
            }
            if (halted) {
                state.validFrames = 0;
            } else {
                if (stride || !state.tapReady)
                    updateTap(state, wanted, followTempo, filter, quartersPerFrame);
                wet = readDelay(state, state.tapDelay);
                if (state.tapFade > 0.0f) {
                    const StereoSample old = readDelay(state, state.fadingTapDelay);
                    wet.left += (old.left - wet.left) * state.tapFade;
                    wet.right += (old.right - wet.right) * state.tapFade;
                    state.tapFade = std::max(0.0f, state.tapFade - tapFadeStep);
                }
                state.tapDelay += state.tapStep;
                wet = filterRepeat(state.outputFilter, wet, filter);

                // Ping-pong steers the mono-ised drive into the left line and swaps
                // the feedback returns, so repeats alternate L, R, L, R. At zero the
                // two lines are independent.
                const float pingPong = state.smoothedPingPong;
                const float mono = (input.left + input.right) * 0.5f;
                const float feedback = std::min(0.985f, state.smoothedFeedback);
                const float driveLeft = (input.left + (mono - input.left) * pingPong) * state.recordGain;
                const float driveRight = input.right * (1.0f - pingPong) * state.recordGain;
                state.recordGain = std::min(1.0f, state.recordGain + shortFadeStep);
                state.leftBuffer[state.writeHead]
                    = saturate(driveLeft + (wet.left + (wet.right - wet.left) * pingPong) * feedback);
                state.rightBuffer[state.writeHead]
                    = saturate(driveRight + (wet.right + (wet.left - wet.right) * pingPong) * feedback);
                state.writeHead = state.writeHead + 1u == state.bufferFrames ? 0u : state.writeHead + 1u;
                state.validFrames = std::min(state.validFrames + 1u, state.bufferFrames);
            }
            status.state = 0;
        } else {
            const LoopSettings settings {std::clamp(state.smoothedFeedback, 0.0f, 1.0f),
                                         state.smoothedOverdub, declickDecay, filter};
            const double song = songStart + frame * quartersPerFrame;
            if (state.clearRequested && state.loopDefined) {
                state.loopDefined = false;
                state.pendingCount = 0;
                if (state.loopWasPlaying)
                    hideNextStep(state);
                state.loopWasPlaying = false;
            }
            const double repitch = state.loopBpm > 0.0 ? bpm / state.loopBpm : 1.0;
            const bool tempoMoved = wanted.sync
                && (followTempo ? repitch > kMaximumRepitch || repitch * kMaximumRepitch < 1.0
                                : std::fabs(repitch - 1.0) > 5.0e-4);
            state.loopArmed = !state.loopDefined || tempoMoved
                || !sameSetting(state.loopLengthSetting, wanted);
            const bool waits = wanted.sync && transport.valid && captureStart != 0;
            if (state.loopArmed && !waits) {
                beginLoopCapture(state, wanted, bpm, locked ? wrapPosition(song / wanted.quarters, 1.0) : 0.0);
                state.loopLocked = locked;
                state.loopArmed = false;
                prepareLoopStep(song, false);
            } else if (state.loopArmed && hostRunning) {
                // Start on the next grid line, or on one that passed under 2 ms ago.
                const double grid = captureGridQuarters(captureStart, wanted, meter);
                const double place = song + 0.5 * quartersPerFrame;
                if (place - std::floor(place / grid) * grid < quartersPerFrame * 0.002 * sampleRate) {
                    beginLoopCapture(state, wanted, bpm, wrapPosition(song / wanted.quarters, 1.0));
                    state.loopLocked = true;
                    state.loopArmed = false;
                    prepareLoopStep(song, false);
                }
            }

            wet = input;
            dryPassing = true;
            state.loopCapturing = false;
            if (state.loopDefined && !halted) {
                const std::int64_t here = wrapCell(state, static_cast<std::int64_t>(std::floor(state.loopPosition)));
                const bool playing = isCaptured(state, here);
                // A pass that waited for the song does not go on recording once it stops.
                const bool holding = !playing && waits && hostStopped;
                if (holding) {
                    if (state.loopWasPlaying)
                        hideNextStep(state);
                    state.loopWasPlaying = false;
                } else {
                    if (playing && !state.loopWasPlaying && here != static_cast<std::int64_t>(state.loopStartCell))
                        hideNextStep(state);
                    if (!playing && state.loopWasPlaying) {
                        hideNextStep(state);
                        const std::size_t before = static_cast<std::size_t>(wrapCell(state, here - 1));
                        commitOverdubs(state, 0, settings);
                        state.captureOffset = {state.leftBuffer[before] - input.left,
                                               state.rightBuffer[before] - input.right};
                    }
                    if (playing) {
                        wet = filterRepeat(state.outputFilter, readLoop(state, state.loopPosition), filter);
                        dryPassing = false;
                    } else {
                        wet = joinTail(state, here, input);
                        (void)filterRepeat(state.outputFilter, wet, filter);
                    }
                    // Fill every cell passed since the last frame.
                    const double from = state.loopPreviousPosition;
                    const double span = state.loopPosition - from;
                    const std::int64_t last = static_cast<std::int64_t>(std::floor(state.loopPosition));
                    for (std::int64_t cell = state.loopWrittenCell + 1; cell <= last; ++cell) {
                        const float part = span > 1.0e-9
                            ? static_cast<float>(std::clamp((static_cast<double>(cell) - from) / span, 0.0, 1.0)) : 1.0f;
                        writeCell(state, cell, {
                            state.previousInput.left + (input.left - state.previousInput.left) * part,
                            state.previousInput.right + (input.right - state.previousInput.right) * part}, settings);
                        state.loopWrittenCell = cell;
                    }
                    // Each pass through the tone filter leaves the recording a
                    // little later in its cells; the reader moves on to match.
                    if (playing)
                        state.loopContentDelay += (1.0 - filter.tone) / filter.tone * loopStep / state.loopLength;
                    state.loopWasPlaying = playing;
                    state.loopCapturing = !playing;
                    state.loopPreviousPosition = state.loopPosition;
                    state.loopPosition += loopStep;
                    if (state.loopPosition >= state.loopLength) {
                        state.loopPosition -= state.loopLength;
                        state.loopPreviousPosition -= state.loopLength;
                        state.loopWrittenCell -= state.loopLength;
                    }
                }
            }
            if (halted && state.loopWasPlaying) {
                wet = {};
                dryPassing = false;
            }
            status.state = state.loopArmed ? 3 : state.loopCapturing || !state.loopWasPlaying ? 1 : 2;
            status.loopProgress = state.loopDefined
                ? static_cast<float>(std::clamp(state.loopPosition / state.loopLength, 0.0, 1.0)) : 0.0f;
        }

        state.previousInput = input;
        state.inputHistory[state.inputHistoryHead] = input;
        state.inputHistoryHead = state.inputHistoryHead + 1u == state.inputHistory.size()
            ? 0u : state.inputHistoryHead + 1u;

        if (state.declickPending) {
            state.declick = {state.lastWet.left - wet.left, state.lastWet.right - wet.right};
            state.declickPending = false;
        }
        wet.left += state.declick.left;
        wet.right += state.declick.right;
        state.declick.left = flush(state.declick.left * declickDecay);
        state.declick.right = flush(state.declick.right * declickDecay);
        if (!dryPassing) {
            wet.left *= state.stopGain;
            wet.right *= state.stopGain;
        }
        state.lastWet = wet;

        wet.left = dcBlock(wet.left, state.dcInput.left, state.dcOutput.left);
        wet.right = dcBlock(wet.right, state.dcInput.right, state.dcOutput.right);
        // Full ducking is reached when the input is about -12 dBFS.
        const float ducked = dryPassing ? 1.0f : 1.0f - duck * std::min(1.0f, state.duckEnvelope * 4.0f);
        const float dryGain = 1.0f - state.smoothedMix;
        const float wetGain = state.smoothedMix * ducked;
        const float outputLeft = transparentOutput((input.left * dryGain + wet.left * wetGain) * state.smoothedTrim);
        const float outputRight = transparentOutput((input.right * dryGain + wet.right * wetGain) * state.smoothedTrim);
        if (audio.leftOut != nullptr)
            audio.leftOut[frame] = outputLeft;
        if (audio.rightOut != nullptr)
            audio.rightOut[frame] = outputRight;
        status.outputPeak = std::max(status.outputPeak,
            std::max(std::fabs(outputLeft), std::fabs(outputRight)));

        state.clock += quartersPerFrame;
        ++state.frameCount;
        ++state.framesAtThisTempo;
    }
    status.delayMs = static_cast<float>(wanted.frames / sampleRate * 1000.0);
    status.feedback = targetFeedback;
    status.timeMidi = state.timeMidiActive;
    status.feedbackMidi = state.feedbackMidiActive;
    status.producerActive = state.producerActive;
    status.lock = !wanted.sync || !transport.valid ? 0 : hostRunning ? 2 : 1;
    return status;
}

} // namespace downspout::loopdelay
