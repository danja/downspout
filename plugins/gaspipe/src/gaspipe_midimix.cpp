#include "gaspipe_midimix.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::gaspipe {

int controlForCc(const int cc) noexcept
{
    if (cc == kMasterCc) return kKnobs + kColumns;
    for (int c = 0; c < kColumns; ++c) {
        if (kFaderCc[static_cast<std::size_t>(c)] == cc) return kKnobs + c;
        for (int r = 0; r < kRows; ++r)
            if (kKnobCc[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)] == cc) return c * kRows + r;
    }
    return -1;
}

namespace {

[[nodiscard]] int intAt(const Values& v, const int index) noexcept { return static_cast<int>(std::lround(v[static_cast<std::size_t>(index)])); }
[[nodiscard]] bool onAt(const Values& v, const int index) noexcept { return v[static_cast<std::size_t>(index)] >= 0.5f; }

void write(Values& v, MidiMix::Changed& changed, const int index, const float value) noexcept
{
    const auto i = static_cast<std::size_t>(index);
    if (v[i] == value) return;
    v[i] = value;
    changed.set(i);
}

void toggle(Values& v, MidiMix::Changed& changed, const int index) noexcept { write(v, changed, index, onAt(v, index) ? 0.0f : 1.0f); }

[[nodiscard]] int leadPipe(const unsigned mask) noexcept
{
    for (int p = 0; p < kPipes; ++p)
        if ((mask >> p) & 1u) return p;
    return 0;
}

}  // namespace

void MidiMix::reset() noexcept
{
    knobs_.fill(Knob {});
    solo_ = false;
    recHeld_ = 0;
    guideLeft_ = 0.0;
    unknown_ = (1u << kLedCount) - 1u;
    refresh_ = 0;
}

void MidiMix::advance(const double seconds) noexcept
{
    clock_ = std::fmod(clock_ + seconds, 3600.0);
    guideLeft_ = std::max(0.0, guideLeft_ - seconds);
    ledWait_ = std::max(0.0, ledWait_ - seconds);
    refreshWait_ = std::max(0.0, refreshWait_ - seconds);
}

void MidiMix::knob(const int control, const int cc, Values& values, Changed& changed) noexcept
{
    const auto page = static_cast<Page>(std::clamp(intAt(values, globalIndex(kPage)), 0, 2));
    const auto mask = static_cast<unsigned>(std::max(1, intAt(values, globalIndex(kEditMask))));
    const bool isKnob = control < kKnobs;
    const int parameter = isKnob ? knobParameter(page, control / kRows, control % kRows, leadPipe(mask)) : faderParameter(control - kKnobs);
    const ControlSpec& spec = valueSpec(parameter);
    const float position = static_cast<float>(cc) / 127.0f;
    const float current = toNormalized(spec, values[static_cast<std::size_t>(parameter)]);
    Knob& k = knobs_[static_cast<std::size_t>(control)];

    // The knob owns the parameter for as long as nothing else moves it. Otherwise it has to reach or cross the value first.
    const bool owns = k.parameter == parameter && std::fabs(k.written - current) < 1.0e-3f;
    const bool there = std::fabs(position - current) < 2.0f / 127.0f;
    const bool crossed = k.position >= 0.0f && (k.position - current) * (position - current) <= 0.0f;
    k.position = position;
    if (!owns && !there && !crossed && !solo_ && onAt(values, globalIndex(kPickup))) {
        guideControl_ = control;
        guideUp_ = position < current;
        guideLeft_ = kGuideSeconds;
        return;
    }
    if (guideControl_ == control) guideLeft_ = 0.0;
    const float value = fromNormalized(spec, position);
    if (isKnob && page == Page::Pipe) {
        for (int p = 0; p < kPipes; ++p)
            if ((mask >> p) & 1u) write(values, changed, pipeIndex(p, control), value);
    } else {
        write(values, changed, parameter, value);
    }
    k.parameter = parameter;
    k.written = toNormalized(spec, value);
}

void MidiMix::button(const int note, const bool down, Values& values, Changed& changed, unsigned& requests) noexcept
{
    if (note == kNoteSolo) { solo_ = down; return; }
    const int page = std::clamp(intAt(values, globalIndex(kPage)), 0, 2);
    if (note == kNoteBankLeft || note == kNoteBankRight) {
        const int other = static_cast<int>(note == kNoteBankLeft ? Page::Motion : Page::Space);
        if (down) write(values, changed, globalIndex(kPage), static_cast<float>(page == other ? 0 : other));
        return;
    }
    const int column = (note - 1) / 3, row = (note - 1) % 3;
    if (row == 0 || row == 1) {
        // Gust and Choke are held. Either MUTE note releases them, in case SOLO was pressed or let go in between.
        if (!down) {
            if (column == 5) write(values, changed, globalIndex(kGust), 0.0f);
            if (column == 6) write(values, changed, globalIndex(kChoke), 0.0f);
            return;
        }
        const bool second = row == 1 || solo_;
        if (column < kPipes) toggle(values, changed, second ? globalIndex(kSolo1 + column) : pipeIndex(column, kPipeOn));
        else if (second) requests |= 1u << (kStrike + column - 4);
        else if (column == 4) toggle(values, changed, globalIndex(kDrone));
        else if (column == 5) write(values, changed, globalIndex(kGust), 1.0f);
        else if (column == 6) write(values, changed, globalIndex(kChoke), 1.0f);
        else toggle(values, changed, globalIndex(kFreeze));
        return;
    }

    const unsigned bit = 1u << column;
    if (!down) { recHeld_ &= ~bit; return; }
    if (solo_) {
        requests |= 1u << (column < kScenes ? kRecall1 + column : kStore1 + column - kScenes);
        return;
    }
    if (page == static_cast<int>(Page::Pipe)) {
        if (column < kPipes) {
            // Alone it picks a pipe. With another pipe's button still down, it joins or leaves the group.
            const auto mask = static_cast<unsigned>(intAt(values, globalIndex(kEditMask)));
            unsigned next = bit;
            if ((recHeld_ & 15u) != 0) next = (mask ^ bit) & 15u;
            if (next == 0) next = bit;
            write(values, changed, globalIndex(kEditMask), static_cast<float>(next));
        } else {
            const auto mask = static_cast<unsigned>(intAt(values, globalIndex(kEditMask)));
            for (int p = 0; p < kPipes; ++p)
                if ((mask >> p) & 1u) write(values, changed, pipeIndex(p, kMouth), static_cast<float>(column - 4));
        }
    } else if (page == static_cast<int>(Page::Motion)) {
        toggle(values, changed, lfoIndex(column % kLfos, column < kLfos ? kLfoSync : kLfoRetrig));
    } else if (column < 4) {
        write(values, changed, globalIndex(kTopology), static_cast<float>(column));
    } else if (column < 7) {
        write(values, changed, globalIndex(kVoiceMode), static_cast<float>(column - 4));
    } else {
        toggle(values, changed, globalIndex(kLegato));
    }
    recHeld_ |= bit;
}

bool MidiMix::handle(const ShortMessage& m, Values& values, Changed& changed, unsigned& requests) noexcept
{
    const int channel = intAt(values, globalIndex(kControllerCh));
    if (channel == 0 || (m.status & 0x0f) != channel - 1) return false;
    const int kind = m.status & 0xf0;
    if (kind == 0xb0) {
        const int control = controlForCc(m.data1);
        if (control < 0) return false;
        knob(control, m.data2, values, changed);
        return true;
    }
    if ((kind == 0x90 || kind == 0x80) && m.data1 >= 1 && m.data1 <= kNoteSolo) {
        button(m.data1, kind == 0x90 && m.data2 > 0, values, changed, requests);
        return true;
    }
    return false;
}

std::uint32_t MidiMix::leds(const Values& v, const LedInputs& in) const noexcept
{
    std::uint32_t on = 0;
    const auto light = [&](const int led, const bool lit) { if (lit) on |= 1u << led; };
    const int page = std::clamp(intAt(v, globalIndex(kPage)), 0, 2);
    light(kLedBankLeft, page == static_cast<int>(Page::Motion));
    light(kLedBankRight, page == static_cast<int>(Page::Space));

    if (solo_) {
        for (int i = 0; i < 4; ++i) {
            light(kLedMute + i, onAt(v, globalIndex(kSolo1 + i)));
            light(kLedRec + i, in.scene == i + 1);
            light(kLedRec + 4 + i, ((in.storedScenes >> i) & 1u) != 0);
        }
    } else {
        bool solo = false;
        for (int p = 0; p < kPipes; ++p) solo |= onAt(v, globalIndex(kSolo1 + p));
        for (int p = 0; p < kPipes; ++p) {
            light(kLedMute + p, onAt(v, pipeIndex(p, kPipeOn)) && (!solo || onAt(v, globalIndex(kSolo1 + p))));
            light(kLedMute + 4 + p, onAt(v, globalIndex(kDrone + p)));
        }
        const int mask = intAt(v, globalIndex(kEditMask));
        for (int i = 0; i < 4; ++i) {
            if (page == static_cast<int>(Page::Pipe)) {
                light(kLedRec + i, ((mask >> i) & 1) != 0);
                light(kLedRec + 4 + i, intAt(v, pipeIndex(leadPipe(static_cast<unsigned>(mask)), kMouth)) == i);
            } else if (page == static_cast<int>(Page::Motion)) {
                // Each LFO blinks at its own speed; a synced one gives the shorter flash.
                light(kLedRec + i, in.lfoPhase[static_cast<std::size_t>(i)] < (onAt(v, lfoIndex(i, kLfoSync)) ? 0.2f : 0.5f));
                light(kLedRec + 4 + i, onAt(v, lfoIndex(i, kLfoRetrig)));
            } else {
                light(kLedRec + i, intAt(v, globalIndex(kTopology)) == i);
                light(kLedRec + 4 + i, i < 3 ? intAt(v, globalIndex(kVoiceMode)) == i : onAt(v, globalIndex(kLegato)));
            }
        }
    }

    if (guideLeft_ > 0.0) {
        // MUTE blinks for "turn up", REC for "turn down"; the master fader borrows the BANK lights.
        const int column = guideControl_ < kKnobs ? guideControl_ / kRows : guideControl_ - kKnobs;
        const int up = column < kColumns ? kLedMute + column : kLedBankRight;
        const int down = column < kColumns ? kLedRec + column : kLedBankLeft;
        const bool blink = std::fmod(clock_, 0.16) < 0.08;
        on &= ~((1u << up) | (1u << down));
        light(guideUp_ ? up : down, blink);
    }
    return on;
}

bool MidiMix::nextLed(const std::uint32_t wanted, const bool enabled, const int channel, ShortMessage& out) noexcept
{
    if (enabled && !wasEnabled_) unknown_ = (1u << kLedCount) - 1u;
    wasEnabled_ = enabled;
    if (ledWait_ > 0.0 || channel == 0) return false;
    const std::uint32_t target = enabled ? wanted : 0u;
    const std::uint32_t due = enabled ? ((target ^ sent_) | unknown_) : (sent_ & ~unknown_);   // switched off: put out what was lit
    int led = -1;
    for (int i = 0; i < kLedCount && led < 0; ++i)
        if ((due >> i) & 1u) led = i;
    if (led < 0) {
        if (!enabled || refreshWait_ > 0.0) return false;
        led = refresh_;
        refresh_ = (refresh_ + 1) % kLedCount;
        refreshWait_ = kRefreshGap;
    }
    const std::uint32_t bit = 1u << led;
    const bool lit = (target & bit) != 0;
    sent_ = lit ? sent_ | bit : sent_ & ~bit;
    unknown_ &= ~bit;
    ledWait_ = kLedGap;
    out = {static_cast<std::uint8_t>(0x90 | (channel - 1)), static_cast<std::uint8_t>(ledNote(led)), static_cast<std::uint8_t>(lit ? 127 : 0)};
    return true;
}

}  // namespace downspout::gaspipe
