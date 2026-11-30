#include "energise_core.hpp"

#include "energise_analysis.hpp"
#include "energise_demo.hpp"
#include "energise_params.hpp"
#include "energise_quantise.hpp"
#include "energise_render.hpp"
#include "energise_serialization.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace downspout::energise {
namespace {

constexpr std::size_t index(const ParamId id) noexcept { return static_cast<std::size_t>(id); }

constexpr std::array<ParamId, kRequestCount> kRequestParameters = {{
    ParamId::captureRequest, ParamId::analyseRequest, ParamId::renderRequest,
    ParamId::abSwap, ParamId::undoRequest, ParamId::redoRequest,
    ParamId::exportMidiRequest, ParamId::demoRequest, ParamId::eventEditRequest,
}};

constexpr std::array<std::uint8_t, kClassCount> kMidiNotes = {{
    36, 38, 39, 37, 42, 46, 51, 49, 45, 47, 50, 56, 36,
}};

// Controls consumed by renderBreak(). Groove/quantise controls are deliberately
// excluded: changing them needs a fresh Analyse/Quantise, not just a re-render.
[[nodiscard]] constexpr bool affectsRender(const ParamId id) noexcept
{
    switch (id) {
    case ParamId::transientLevel:
    case ParamId::bodyLevel:
    case ParamId::residualLevel:
    case ParamId::saturation:
    case ParamId::variation:
    case ParamId::outputTrim:
    case ParamId::clickTone:
    case ParamId::bodyTune:
    case ParamId::snapBalance:
    case ParamId::muteMask:
    case ParamId::soloMask:
    case ParamId::seed:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] float finiteOr(const float value, const float fallback) noexcept
{
    return std::isfinite(value) ? value : fallback;
}

[[nodiscard]] double finiteOr(const double value, const double fallback) noexcept
{
    return std::isfinite(value) ? value : fallback;
}

}  // namespace

float clampValue(const float v, const float lo, const float hi) noexcept
{
    if (!std::isfinite(v))
        return lo;
    return std::clamp(v, lo, hi);
}

int clampInt(const int v, const int lo, const int hi) noexcept
{
    return std::clamp(v, lo, hi);
}

const char* className(const DrumClass cls) noexcept
{
    const auto i = static_cast<std::size_t>(cls);
    return i < kClassNames.size() ? kClassNames[i] : "Unknown";
}

DrumClass classFromIndex(const int value) noexcept
{
    if (value < 0 || value >= static_cast<int>(kClassCount))
        return DrumClass::Unknown;
    return static_cast<DrumClass>(value);
}

std::uint8_t midiNoteForClass(const DrumClass cls) noexcept
{
    const auto i = static_cast<std::size_t>(cls);
    return i < kMidiNotes.size() ? kMidiNotes[i] : 36u;
}

double gridStepSeconds(const GrooveMap& groove) noexcept
{
    return 60.0 / std::max(1.0, groove.bpm) / std::max(1, groove.gridDivisionsPerBeat);
}

double beatSeconds(const HostPosition& position) noexcept
{
    const double bpm = finiteOr(position.bpm, 120.0);
    const double beatType = finiteOr(position.beatType, 4.0f);
    return 60.0 / std::max(1.0, bpm) * 4.0 / std::max(1.0, beatType);
}

double barSeconds(const HostPosition& position) noexcept
{
    const float beatsPerBar = std::isfinite(position.beatsPerBar) ? position.beatsPerBar : 4.0f;
    return beatSeconds(position) * std::max(1.0, static_cast<double>(beatsPerBar));
}

double beatInBar(const HostPosition& position) noexcept
{
    const float beatsPerBar = std::isfinite(position.beatsPerBar) ? position.beatsPerBar : 4.0f;
    const double beat = std::clamp(static_cast<double>(position.beat) - 1.0, 0.0,
                                   std::max(0.0, static_cast<double>(beatsPerBar) - 1.0));
    const double ticksPerBeat = finiteOr(position.ticksPerBeat, 1920.0);
    const double tick = std::clamp(finiteOr(position.tick, 0.0), 0.0, std::max(1.0, ticksPerBeat));
    return std::min(static_cast<double>(beatsPerBar), beat + tick / std::max(1.0, ticksPerBeat));
}

double absoluteBeats(const HostPosition& position) noexcept
{
    const float beatsPerBar = std::isfinite(position.beatsPerBar) ? position.beatsPerBar : 4.0f;
    return static_cast<double>(position.bar - 1) * static_cast<double>(beatsPerBar)
           + beatInBar(position);
}

double barStartBeats(const HostPosition& position) noexcept
{
    const float beatsPerBar = std::isfinite(position.beatsPerBar) ? position.beatsPerBar : 4.0f;
    return static_cast<double>(position.bar - 1) * static_cast<double>(beatsPerBar);
}

double nextBarBeats(const HostPosition& position) noexcept
{
    const float beatsPerBar = std::isfinite(position.beatsPerBar) ? position.beatsPerBar : 4.0f;
    return barStartBeats(position) + static_cast<double>(beatsPerBar);
}

double secondsToNextBar(const HostPosition& position) noexcept
{
    const float beatsPerBar = std::isfinite(position.beatsPerBar) ? position.beatsPerBar : 4.0f;
    return std::max(0.0, static_cast<double>(beatsPerBar) - beatInBar(position)) * beatSeconds(position);
}

int effectiveCaptureBars(const HostPosition& position, const int requestedBars) noexcept
{
    const int bars = clampInt(requestedBars, kMinCaptureBars, kMaxCaptureBars);
    const double oneBar = barSeconds(position);
    if (!(oneBar > 0.0))
        return bars;
    const int fitting = static_cast<int>(std::floor(static_cast<double>(kMaxCaptureSeconds) / oneBar));
    return std::max(1, std::min(bars, fitting));
}

std::size_t captureFramesForBars(const int sampleRate, const HostPosition& position,
                                 const int requestedBars) noexcept
{
    if (sampleRate <= 0)
        return 0;
    const int bars = effectiveCaptureBars(position, requestedBars);
    const double seconds = std::min(static_cast<double>(kMaxCaptureSeconds), barSeconds(position) * bars);
    const auto rate = static_cast<std::size_t>(sampleRate);
    return std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(seconds * static_cast<double>(rate))));
}

GrooveMap grooveFromHost(const HostPosition& position, const int gridDivisions, const float swing)
{
    GrooveMap groove {};
    groove.bpm = std::clamp(finiteOr(position.bpm, 120.0), 1.0, 400.0);
    groove.phaseSec = 0.0;  // capture always starts on a bar line
    groove.gridDivisionsPerBeat = std::clamp(gridDivisions, 1, 32);
    groove.swing = clampValue(swing, 0.0f, 1.0f);
    groove.drift.clear();
    groove.confidence = position.valid ? 1.0f : 0.5f;
    return groove;
}

Processor::Processor()
{
    for (std::size_t i = 0; i < kParameterCount; ++i)
        params_[i] = kParameterSpecs[i].defaultValue;

    for (std::size_t i = 0; i < lastRequests_.size(); ++i)
        lastRequests_[i] = static_cast<std::uint32_t>(std::lround(params_[index(kRequestParameters[i])]));

    groove_.gridDivisionsPerBeat = gridDivisions(static_cast<int>(params_[index(ParamId::grid)]));
    hostGroove_ = grooveFromHost(HostPosition {}, groove_.gridDivisionsPerBeat, params_[index(ParamId::swing)]);
    settings_.swing = params_[index(ParamId::swing)];
}

void Processor::reset()
{
    for (std::size_t i = 0; i < kParameterCount; ++i)
        params_[i] = kParameterSpecs[i].defaultValue;
    groove_ = GrooveMap {};
    groove_.gridDivisionsPerBeat = gridDivisions(static_cast<int>(params_[index(ParamId::grid)]));
    hostGroove_ = grooveFromHost(HostPosition {}, groove_.gridDivisionsPerBeat, params_[index(ParamId::swing)]);
    settings_ = RenderSettings {};
    settings_.swing = params_[index(ParamId::swing)];
    events_.clear();
    capture_ = CaptureBuffer {};
    rendered_ = RenderedBuffer {};
    undoStack_.clear();
    redoStack_.clear();
    state_ = ProcessorState::Idle;
    progress_ = 0.0f;
    renderReady_ = false;
    renderDirty_ = false;
    showingRender_ = false;
    selected_ = -1;
    playhead_ = 0.0;
    sampleRate_ = capture_.sampleRate;
    waveform_.fill(0.0f);
    for (std::size_t i = 0; i < lastRequests_.size(); ++i)
        lastRequests_[i] = 0;
}

void Processor::activate(const int sampleRate)
{
    if (sampleRate > 0)
        sampleRate_ = sampleRate;
    playhead_ = 0.0;
    progress_ = 0.0f;
}

void Processor::syncSettings()
{
    settings_.quantiseStrength = params_[index(ParamId::quantiseStrength)];
    settings_.ghostStrength = params_[index(ParamId::ghostStrength)];
    settings_.swing = params_[index(ParamId::swing)];
    settings_.humanise = params_[index(ParamId::humanise)];
    settings_.driftAllowance = params_[index(ParamId::driftAllowance)];
    settings_.transientLevel = params_[index(ParamId::transientLevel)];
    settings_.bodyLevel = params_[index(ParamId::bodyLevel)];
    settings_.residualLevel = params_[index(ParamId::residualLevel)];
    settings_.saturation = params_[index(ParamId::saturation)];
    settings_.variation = params_[index(ParamId::variation)];
    settings_.outputTrim = params_[index(ParamId::outputTrim)];
    settings_.clickTone = params_[index(ParamId::clickTone)];
    settings_.bodyTune = params_[index(ParamId::bodyTune)];
    settings_.snapBalance = params_[index(ParamId::snapBalance)];
    groove_.swing = settings_.swing;
    groove_.gridDivisionsPerBeat = gridDivisions(static_cast<int>(params_[index(ParamId::grid)]));
    hostGroove_.gridDivisionsPerBeat = groove_.gridDivisionsPerBeat;
    hostGroove_.swing = settings_.swing;
}

void Processor::loadClassParamsFromSettings()
{
    const DrumClass cls = selected_ >= 0 && selected_ < static_cast<int>(events_.size())
                              ? events_[static_cast<std::size_t>(selected_)].primary
                              : DrumClass::Unknown;
    const auto i = static_cast<std::size_t>(cls);
    params_[index(ParamId::offsetSelectedMs)] = settings_.classOffsetsMs[i];
    params_[index(ParamId::gainSelected)] = settings_.classGains[i];
}

void Processor::applyClassParamsToSettings()
{
    const DrumClass cls = selected_ >= 0 && selected_ < static_cast<int>(events_.size())
                              ? events_[static_cast<std::size_t>(selected_)].primary
                              : DrumClass::Unknown;
    const auto i = static_cast<std::size_t>(cls);
    settings_.classOffsetsMs[i] = params_[index(ParamId::offsetSelectedMs)];
    settings_.classGains[i] = params_[index(ParamId::gainSelected)];
}

void Processor::applyEventEdit()
{
    const int slot = static_cast<int>(std::lround(params_[index(ParamId::selectedEvent)]));
    if (slot < 0 || slot >= static_cast<int>(events_.size()))
        return;
    DrumEvent edited = events_[static_cast<std::size_t>(slot)];
    edited.primary = classFromIndex(static_cast<int>(std::lround(params_[index(ParamId::editClass)])));
    const double length = static_cast<double>(capture_.left.size()) / std::max(1, capture_.sampleRate);
    edited.quantisedTime = std::clamp(static_cast<double>(params_[index(ParamId::editTime)]), 0.0, length);
    edited.velocity = clampValue(params_[index(ParamId::editVelocity)], 0.0f, 1.0f);
    edited.ghost = params_[index(ParamId::editGhost)] >= 0.5f;
    setEvent(edited.id, edited);
}

void Processor::setParameter(const std::uint32_t id, const float raw)
{
    if (id >= kParameterCount)
        return;
    const ParamSpec& spec = kParameterSpecs[id];
    if (spec.output)
        return;
    float value = finiteOr(raw, spec.defaultValue);
    value = clampValue(value, spec.minimum, spec.maximum);
    if (spec.integer)
        value = std::round(value);
    params_[id] = value;

    if (id == index(ParamId::offsetSelectedMs) || id == index(ParamId::gainSelected))
        applyClassParamsToSettings();
    if (id == index(ParamId::selectedEvent)) {
        const int slot = static_cast<int>(std::lround(value));
        selected_ = events_.empty() ? -1 : std::clamp(slot, 0, static_cast<int>(events_.size()) - 1);
        loadClassParamsFromSettings();
    }
    syncSettings();
    if (renderReady_ && affectsRender(static_cast<ParamId>(id)))
        renderDirty_ = true;
}

float Processor::parameter(const std::uint32_t id) const
{
    if (id >= kParameterCount)
        return 0.0f;
    if (id < kInputParameterCount)
        return params_[id];

    switch (static_cast<ParamId>(id)) {
    case ParamId::status:
        return static_cast<float>(state_);
    case ParamId::progress:
        return progress_;
    case ParamId::eventCount:
        return static_cast<float>(events_.size());
    case ParamId::selectedClass: {
        if (selected_ < 0 || selected_ >= static_cast<int>(events_.size()))
            return static_cast<float>(DrumClass::Unknown);
        return static_cast<float>(events_[static_cast<std::size_t>(selected_)].primary);
    }
    case ParamId::selectedConfidence: {
        if (selected_ < 0 || selected_ >= static_cast<int>(events_.size()))
            return 0.0f;
        return events_[static_cast<std::size_t>(selected_)].confidence;
    }
    case ParamId::renderReady:
        return renderReady_ ? 1.0f : 0.0f;
    case ParamId::abSide:
        return showingRender_ ? 1.0f : 0.0f;
    case ParamId::tempoBpm:
        return params_[index(ParamId::bbtValid)] >= 0.5f
                   ? static_cast<float>(hostGroove_.bpm)
                   : static_cast<float>(groove_.bpm);
    case ParamId::bbtValid:
        return params_[index(ParamId::bbtValid)];
    default:
        break;
    }

    if (id >= index(ParamId::waveStart) && id < index(ParamId::eventStart))
        return waveform_[id - index(ParamId::waveStart)];

    if (id >= index(ParamId::eventStart)) {
        const std::size_t offset = id - index(ParamId::eventStart);
        const std::size_t slot = offset / kEventFields;
        const std::size_t field = offset % kEventFields;
        const std::size_t page = static_cast<std::size_t>(std::max(0, static_cast<int>(std::lround(params_[index(ParamId::eventPage)]))));
        const std::size_t eventIndex = page * kVisibleEvents + slot;
        if (eventIndex >= events_.size()) {
            if (field == 1)
                return static_cast<float>(DrumClass::Unknown);
            return 0.0f;
        }
        const DrumEvent& event = events_[eventIndex];
        switch (field) {
        case 0: return static_cast<float>(event.sourceTime);
        case 1: return static_cast<float>(event.primary);
        case 2: return event.velocity;
        case 3: return event.confidence;
        case 4: return static_cast<float>(event.quantisedTime);
        case 5: return event.ghost ? 1.0f : 0.0f;
        default: return 0.0f;
        }
    }
    return 0.0f;
}

void Processor::setHostGrid(const double bpm, const double phaseSec)
{
    hostGroove_.bpm = std::clamp(finiteOr(bpm, 120.0), 1.0, 400.0);
    hostGroove_.phaseSec = finiteOr(phaseSec, 0.0);
    hostGroove_.gridDivisionsPerBeat = gridDivisions(static_cast<int>(params_[index(ParamId::grid)]));
    hostGroove_.swing = params_[index(ParamId::swing)];
    hostGroove_.drift.clear();
    hostGroove_.confidence = 1.0f;
}

void Processor::setHostBbtValid(const bool valid) noexcept
{
    params_[index(ParamId::bbtValid)] = valid ? 1.0f : 0.0f;
}

RequestActions Processor::takeRequests()
{
    static constexpr std::array<ParamId, kRequestCount> kRequests = {{
        ParamId::captureRequest, ParamId::analyseRequest, ParamId::renderRequest,
        ParamId::abSwap, ParamId::undoRequest, ParamId::redoRequest,
        ParamId::exportMidiRequest, ParamId::demoRequest, ParamId::eventEditRequest,
    }};
    RequestActions actions {};
    bool* flags[kRequestCount] = {&actions.capture, &actions.analyse, &actions.render,
                                  &actions.abSwap, &actions.undo, &actions.redo,
                                  &actions.exportMidi, &actions.demo, &actions.eventEdit};
    for (std::size_t i = 0; i < kRequests.size(); ++i) {
        const auto value = static_cast<std::uint32_t>(std::lround(params_[index(kRequests[i])]));
        *flags[i] = value != lastRequests_[i];
        lastRequests_[i] = value;
    }
    if (actions.eventEdit)
        applyEventEdit();
    return actions;
}

void Processor::pushUndo()
{
    Snapshot snapshot {};
    snapshot.events = events_;
    snapshot.groove = groove_;
    snapshot.settings = settings_;
    snapshot.state = state_;
    snapshot.selected = selected_;
    snapshot.showingRender = showingRender_;
    undoStack_.push_back(std::move(snapshot));
    if (undoStack_.size() > 32)
        undoStack_.erase(undoStack_.begin());
    redoStack_.clear();
}

void Processor::updateWaveform()
{
    waveform_.fill(0.0f);
    const bool useRender = showingRender_ && renderReady_;
    const std::vector<float>& left = useRender ? rendered_.left : capture_.left;
    const std::vector<float>& right = useRender ? rendered_.right : capture_.right;
    const std::size_t frames = std::min(left.size(), right.size());
    if (frames == 0)
        return;
    for (std::size_t i = 0; i < waveform_.size(); ++i) {
        const std::size_t begin = frames * i / waveform_.size();
        const std::size_t end = std::max(begin + 1, frames * (i + 1) / waveform_.size());
        float peak = 0.0f;
        float last = 0.0f;
        for (std::size_t j = begin; j < end && j < frames; ++j) {
            const float sample = 0.5f * (left[j] + right[j]);
            if (std::fabs(sample) > peak)
                peak = std::fabs(sample);
            last = sample;
        }
        waveform_[i] = last < 0.0f ? -peak : peak;
    }
}

void Processor::invalidateRender()
{
    rendered_ = RenderedBuffer {};
    renderReady_ = false;
    renderDirty_ = false;
    if (state_ == ProcessorState::Rendered)
        state_ = ProcessorState::Quantised;
    showingRender_ = false;
    updateWaveform();
}

bool Processor::capture(const CaptureBuffer& buffer)
{
    if (buffer.sampleRate <= 0 || buffer.left.empty() || buffer.right.empty()) {
        state_ = ProcessorState::Error;
        return false;
    }
    const std::size_t limit = static_cast<std::size_t>(buffer.sampleRate) * static_cast<std::size_t>(kMaxCaptureSeconds);
    CaptureBuffer clipped {};
    clipped.sampleRate = buffer.sampleRate;
    clipped.left.assign(buffer.left.begin(), buffer.left.begin() + std::min(buffer.left.size(), limit));
    clipped.right.assign(buffer.right.begin(), buffer.right.begin() + std::min(buffer.right.size(), limit));

    pushUndo();
    capture_ = std::move(clipped);
    sampleRate_ = capture_.sampleRate;
    events_.clear();
    groove_ = hostGroove_;
    groove_.gridDivisionsPerBeat = gridDivisions(static_cast<int>(params_[index(ParamId::grid)]));
    groove_.phaseSec = 0.0;  // captured from a bar line
    groove_.drift.clear();
    settings_ = RenderSettings {};
    syncSettings();
    rendered_ = RenderedBuffer {};
    renderReady_ = false;
    renderDirty_ = false;
    showingRender_ = false;
    selected_ = -1;
    playhead_ = 0.0;
    progress_ = 1.0f;
    state_ = ProcessorState::Captured;
    updateWaveform();
    return true;
}

bool Processor::makeDemo(const int sampleRate, const std::uint32_t seed)
{
    // The fixture break is synthesised at 120 BPM, so its locked grid is 120.
    setHostGrid(120.0, 0.0);
    return capture(makeDemoBreak(sampleRate > 0 ? sampleRate : 48000, seed));
}

bool Processor::analyse()
{
    if (state_ != ProcessorState::Captured && state_ != ProcessorState::Quantised && state_ != ProcessorState::Rendered) {
        state_ = ProcessorState::Error;
        return false;
    }
    GrooveMap groove = groove_;
    groove.drift.clear();  // hard lock: never refit or drift from host BPM
    std::vector<DrumEvent> events {};
    if (!analyseCaptureWithGroove(capture_, groove, events)) {
        state_ = ProcessorState::Error;
        return false;
    }
    pushUndo();
    groove_ = std::move(groove);
    events_ = std::move(events);
    groove_.swing = settings_.swing;
    state_ = ProcessorState::Analysed;
    progress_ = 1.0f;
    renderReady_ = false;
    renderDirty_ = false;
    showingRender_ = false;
    selected_ = events_.empty() ? -1 : 0;
    params_[index(ParamId::selectedEvent)] = selected_ < 0 ? 0.0f : static_cast<float>(selected_);
    loadClassParamsFromSettings();
    return true;
}

bool Processor::quantise()
{
    if (state_ != ProcessorState::Analysed && state_ != ProcessorState::Quantised && state_ != ProcessorState::Rendered) {
        state_ = ProcessorState::Error;
        return false;
    }
    syncSettings();
    pushUndo();
    const double seconds = static_cast<double>(capture_.left.size()) / std::max(1, capture_.sampleRate);
    quantiseEvents(events_, groove_, settings_, static_cast<std::uint32_t>(std::lround(params_[index(ParamId::seed)])), seconds);
    state_ = ProcessorState::Quantised;
    progress_ = 1.0f;
    invalidateRender();
    return true;
}

bool Processor::render()
{
    if (state_ == ProcessorState::Analysed && !quantise())
        return false;
    if (state_ != ProcessorState::Quantised && state_ != ProcessorState::Rendered) {
        state_ = ProcessorState::Error;
        return false;
    }
    syncSettings();
    const std::uint16_t mutes = static_cast<std::uint16_t>(std::lround(params_[index(ParamId::muteMask)]));
    const std::uint16_t solos = static_cast<std::uint16_t>(std::lround(params_[index(ParamId::soloMask)]));
    rendered_ = renderBreak(capture_, events_, settings_,
                            static_cast<std::uint32_t>(std::lround(params_[index(ParamId::seed)])),
                            mutes, solos, params_[index(ParamId::outputTrim)]);
    if (rendered_.left.empty()) {
        state_ = ProcessorState::Error;
        return false;
    }
    renderReady_ = true;
    state_ = ProcessorState::Rendered;
    progress_ = 1.0f;
    updateWaveform();
    return true;
}

bool Processor::renderIfDirty()
{
    if (!renderDirty_)
        return false;
    renderDirty_ = false;
    if (!renderReady_)
        return false;
    return render();
}

bool Processor::setEvent(const std::uint32_t id, const DrumEvent& event)
{
    const auto it = std::find_if(events_.begin(), events_.end(), [id](const DrumEvent& e) { return e.id == id; });
    if (it == events_.end())
        return false;
    pushUndo();
    *it = event;
    if (state_ == ProcessorState::Rendered)
        invalidateRender();
    loadClassParamsFromSettings();
    return true;
}

bool Processor::selectEvent(const int eventIndex)
{
    if (!events_.empty() && (eventIndex < -1 || eventIndex >= static_cast<int>(events_.size())))
        return false;
    selected_ = events_.empty() ? -1 : std::min(eventIndex, static_cast<int>(events_.size()) - 1);
    params_[index(ParamId::selectedEvent)] = selected_ < 0 ? 0.0f : static_cast<float>(selected_);
    loadClassParamsFromSettings();
    return true;
}

void Processor::setAbSide(const bool rendered)
{
    if (!renderReady_ && rendered)
        return;
    showingRender_ = rendered;
    updateWaveform();
}

void Processor::toggleMute(const DrumClass cls)
{
    const auto bit = classBit(cls);
    auto& mask = params_[index(ParamId::muteMask)];
    const auto current = static_cast<std::uint16_t>(std::lround(mask));
    mask = static_cast<float>((current & bit) != 0u ? (current & static_cast<std::uint16_t>(~bit)) : (current | bit));
    if (renderReady_)
        invalidateRender();
}

void Processor::toggleSolo(const DrumClass cls)
{
    const auto bit = classBit(cls);
    auto& mask = params_[index(ParamId::soloMask)];
    const auto current = static_cast<std::uint16_t>(std::lround(mask));
    mask = static_cast<float>((current & bit) != 0u ? (current & static_cast<std::uint16_t>(~bit)) : (current | bit));
    if (renderReady_)
        invalidateRender();
}

bool Processor::undo()
{
    if (undoStack_.empty())
        return false;
    Snapshot current {};
    current.events = events_;
    current.groove = groove_;
    current.settings = settings_;
    current.state = state_;
    current.selected = selected_;
    current.showingRender = showingRender_;
    const Snapshot restore = std::move(undoStack_.back());
    undoStack_.pop_back();
    redoStack_.push_back(std::move(current));
    events_ = restore.events;
    groove_ = restore.groove;
    settings_ = restore.settings;
    state_ = restore.state;
    selected_ = restore.selected;
    showingRender_ = restore.showingRender;
    params_[index(ParamId::selectedEvent)] = selected_ < 0 ? 0.0f : static_cast<float>(selected_);
    syncSettings();
    renderReady_ = state_ == ProcessorState::Rendered;
    rendered_ = renderReady_ ? rendered_ : RenderedBuffer {};
    loadClassParamsFromSettings();
    updateWaveform();
    return true;
}

bool Processor::redo()
{
    if (redoStack_.empty())
        return false;
    Snapshot current {};
    current.events = events_;
    current.groove = groove_;
    current.settings = settings_;
    current.state = state_;
    current.selected = selected_;
    current.showingRender = showingRender_;
    const Snapshot restore = std::move(redoStack_.back());
    redoStack_.pop_back();
    undoStack_.push_back(std::move(current));
    events_ = restore.events;
    groove_ = restore.groove;
    settings_ = restore.settings;
    state_ = restore.state;
    selected_ = restore.selected;
    showingRender_ = restore.showingRender;
    params_[index(ParamId::selectedEvent)] = selected_ < 0 ? 0.0f : static_cast<float>(selected_);
    syncSettings();
    renderReady_ = state_ == ProcessorState::Rendered;
    loadClassParamsFromSettings();
    updateWaveform();
    return true;
}

void Processor::advancePlayhead(const double seconds)
{
    const bool useRender = showingRender_ && renderReady_;
    const std::size_t frames = useRender ? rendered_.left.size() : capture_.left.size();
    const int rate = useRender ? rendered_.sampleRate : capture_.sampleRate;
    if (rate <= 0 || frames == 0) {
        playhead_ = 0.0;
        return;
    }
    const double length = static_cast<double>(frames) / static_cast<double>(rate);
    playhead_ = length > 0.0 ? std::fmod(playhead_ + seconds, length) : 0.0;
}

std::vector<MidiMessage> Processor::exportMidi() const
{
    const std::uint16_t solos = static_cast<std::uint16_t>(std::lround(params_[index(ParamId::soloMask)]));
    const bool anySolo = solos != 0u;
    std::vector<MidiMessage> messages {};
    if (capture_.sampleRate <= 0 || capture_.left.empty())
        return messages;

    // Short, grid-aware gates: channel-10 percussion needs a note-off or many
    // hosts/synths never release the voice and the loop sounds silent or stuck.
    const double gate = std::clamp(gridStepSeconds(groove_) * 0.75, 0.02, 0.08);
    const std::uint32_t lastFrame = static_cast<std::uint32_t>(capture_.left.size()) - 1u;
    for (const DrumEvent& event : events_) {
        if (event.muted)
            continue;
        const auto bit = classBit(event.primary);
        if ((solos & bit) == 0u && anySolo)
            continue;
        const double start = std::clamp(event.quantisedTime, 0.0,
                                        static_cast<double>(lastFrame) / capture_.sampleRate);
        const double end = std::min(start + gate,
                                    static_cast<double>(lastFrame) / capture_.sampleRate);

        MidiMessage noteOn {};
        noteOn.frame = static_cast<std::uint32_t>(std::lround(start * capture_.sampleRate));
        noteOn.status = 0x99;  // note on, channel 10
        noteOn.note = midiNoteForClass(event.primary);
        const float velocity = event.velocity * (event.ghost ? 0.6f : 1.0f);
        noteOn.velocity = static_cast<std::uint8_t>(std::clamp(std::lround(velocity * 127.0f), 1L, 127L));
        messages.push_back(noteOn);

        MidiMessage noteOff = noteOn;
        noteOff.frame = static_cast<std::uint32_t>(std::lround(end * capture_.sampleRate));
        noteOff.status = 0x89;  // note off, channel 10
        noteOff.velocity = 0;
        messages.push_back(noteOff);
    }
    std::sort(messages.begin(), messages.end(), [](const MidiMessage& a, const MidiMessage& b) {
        if (a.frame != b.frame)
            return a.frame < b.frame;
        // At an identical frame, note-on must precede note-off.
        return (a.status & 0xf0) > (b.status & 0xf0);
    });
    return messages;
}

std::string Processor::serialize() const
{
    StateData data {};
    data.state = state_;
    data.capture = capture_;
    data.rendered = renderReady_ ? rendered_ : RenderedBuffer {};
    data.events = events_;
    data.groove = groove_;
    data.settings = settings_;
    for (std::size_t i = 0; i < kPersistentParameterCount; ++i)
        data.params[i] = params_[i];
    data.paramsPresent = true;
    data.selected = selected_;
    data.eventPage = static_cast<int>(std::lround(params_[index(ParamId::eventPage)]));
    data.showingRender = showingRender_;
    return serializeState(data);
}

bool Processor::deserialize(const std::string& text)
{
    const auto loaded = deserializeState(text);
    if (!loaded)
        return false;
    const StateData& data = *loaded;
    if (data.capture.sampleRate <= 0 || data.capture.left.size() != data.capture.right.size())
        return false;

    // Restore controls first. DPF restores ordinary parameters after this call,
    // but a host that only restores custom state still gets the saved settings.
    if (data.paramsPresent) {
        for (std::size_t i = 0; i < kPersistentParameterCount; ++i) {
            const ParamSpec& spec = kParameterSpecs[i];
            const float value = std::clamp(finiteOr(data.params[i], spec.defaultValue),
                                           spec.minimum, spec.maximum);
            params_[i] = spec.integer ? std::round(value) : value;
        }
    }

    capture_ = data.capture;
    rendered_ = data.rendered;
    events_ = data.events;
    if (events_.size() > kMaxEvents)
        events_.resize(kMaxEvents);
    groove_ = data.groove;
    hostGroove_ = data.groove;
    settings_ = data.settings;

    // Mirror restored settings back into the parameter table before calling
    // syncSettings(); otherwise the old params overwrite the saved settings.
    params_[index(ParamId::quantiseStrength)] = settings_.quantiseStrength;
    params_[index(ParamId::ghostStrength)] = settings_.ghostStrength;
    params_[index(ParamId::swing)] = settings_.swing;
    params_[index(ParamId::humanise)] = settings_.humanise;
    params_[index(ParamId::driftAllowance)] = settings_.driftAllowance;
    params_[index(ParamId::transientLevel)] = settings_.transientLevel;
    params_[index(ParamId::bodyLevel)] = settings_.bodyLevel;
    params_[index(ParamId::residualLevel)] = settings_.residualLevel;
    params_[index(ParamId::saturation)] = settings_.saturation;
    params_[index(ParamId::variation)] = settings_.variation;
    params_[index(ParamId::outputTrim)] = settings_.outputTrim;
    params_[index(ParamId::clickTone)] = settings_.clickTone;
    params_[index(ParamId::bodyTune)] = settings_.bodyTune;
    params_[index(ParamId::snapBalance)] = settings_.snapBalance;
    params_[index(ParamId::grid)] = static_cast<float>(gridIndexFromDivisions(groove_.gridDivisionsPerBeat));
    params_[index(ParamId::eventPage)] = static_cast<float>(
        std::clamp(data.eventPage, 0, static_cast<int>((kMaxEvents - 1) / kVisibleEvents)));
    syncSettings();

    state_ = data.state;
    if (capture_.left.empty()) {
        state_ = ProcessorState::Idle;
        events_.clear();
        rendered_ = RenderedBuffer {};
        if (capture_.sampleRate <= 0)
            capture_.sampleRate = sampleRate_ > 0 ? sampleRate_ : 48000;
    }
    if (state_ == ProcessorState::Rendered && rendered_.left.empty())
        state_ = ProcessorState::Quantised;
    renderReady_ = !rendered_.left.empty() && state_ == ProcessorState::Rendered;
    renderDirty_ = false;
    showingRender_ = renderReady_ && data.showingRender;
    selected_ = data.selected >= 0 && data.selected < static_cast<int>(events_.size()) ? data.selected : -1;
    sampleRate_ = capture_.sampleRate;
    playhead_ = 0.0;
    progress_ = 1.0f;
    undoStack_.clear();
    redoStack_.clear();
    for (std::size_t i = 0; i < kRequestCount; ++i) {
        const ParamId id = kRequestParameters[i];
        lastRequests_[i] = static_cast<std::uint32_t>(std::lround(params_[index(id)]));
    }
    loadClassParamsFromSettings();
    updateWaveform();
    return true;
}

}  // namespace downspout::energise
