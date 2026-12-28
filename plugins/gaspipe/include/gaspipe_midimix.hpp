#pragma once

#include "gaspipe_params.hpp"

#include <array>
#include <bitset>
#include <cstdint>

// The Akai MIDImix as GasPipe's front panel: which control does what on each page, knob pickup, and the 18 LEDs.
// No audio and no host code in here. The map is the MIDImix's factory preset (see docs/midimix.md).

namespace downspout::gaspipe {

// Factory CC numbers: [row][column].
inline constexpr std::array<std::array<int, kColumns>, kRows> kKnobCc {{
    {{16, 20, 24, 28, 46, 50, 54, 58}},
    {{17, 21, 25, 29, 47, 51, 55, 59}},
    {{18, 22, 26, 30, 48, 52, 56, 60}},
}};
inline constexpr std::array<int, kColumns> kFaderCc {{19, 23, 27, 31, 49, 53, 57, 61}};
inline constexpr int kMasterCc = 62;
// Factory note numbers. SOLO held makes the MUTE row send its second set.
inline constexpr int kNoteMute = 1, kNoteSoloMute = 2, kNoteRec = 3;   // + 3 x column
inline constexpr int kNoteBankLeft = 25, kNoteBankRight = 26, kNoteSolo = 27;

// LED bits: MUTE 0-7, REC 8-15, BANK LEFT, BANK RIGHT. SOLO has no light.
inline constexpr int kLedMute = 0, kLedRec = 8, kLedBankLeft = 16, kLedBankRight = 17, kLedCount = 18;
[[nodiscard]] constexpr int ledNote(const int led) noexcept
{
    return led < kLedRec ? kNoteMute + 3 * led : led < kLedBankLeft ? kNoteRec + 3 * (led - kLedRec) : led == kLedBankLeft ? kNoteBankLeft : kNoteBankRight;
}

inline constexpr int kControlCount = kKnobs + kColumns + 1;   // knobs (column x 3 + row), faders, master
// Control number for a CC, or -1.
[[nodiscard]] int controlForCc(int cc) noexcept;

struct ShortMessage {
    std::uint8_t status = 0, data1 = 0, data2 = 0;
};

// What the lights need to know besides the control values.
struct LedInputs {
    std::array<float, kLfos> lfoPhase {};
    int scene = 0;               // last scene recalled or stored, 0 = none
    unsigned storedScenes = 0;   // scenes holding something the player stored
};

class MidiMix {
public:
    using Changed = std::bitset<kValueCount>;

    void reset() noexcept;   // forgets held buttons and knob positions; relights every LED

    // True if the message was one of the MIDImix's and has been dealt with. Changes `values`, marks them in `changed`, and adds
    // one-shot actions to `requests` (a bit per Request).
    bool handle(const ShortMessage& m, Values& values, Changed& changed, unsigned& requests) noexcept;

    void advance(double seconds) noexcept;
    [[nodiscard]] std::uint32_t leds(const Values& values, const LedInputs& in) const noexcept;

    // The next LED message to send, if one is due. Call until it returns false. Changes go first; a slow walk over all 18
    // then repeats them, so a MIDImix plugged in late catches up.
    bool nextLed(std::uint32_t wanted, bool enabled, int channel, ShortMessage& out) noexcept;

    [[nodiscard]] bool soloHeld() const noexcept { return solo_; }
    // The control being guided to its value: control x 2 + (1 = turn up), or -1.
    [[nodiscard]] int guide() const noexcept { return guideLeft_ > 0.0 ? guideControl_ * 2 + (guideUp_ ? 1 : 0) : -1; }

    static constexpr double kGuideSeconds = 0.8;
    static constexpr double kLedGap = 0.0015;      // seconds between messages: about what a MIDI cable carries
    static constexpr double kRefreshGap = 0.12;

private:
    struct Knob {
        float position = -1.0f;   // last seen, 0-1; negative = never
        int parameter = -1;       // what it last wrote
        float written = -1.0f;    // the normalised value it left there
    };
    void knob(int control, int cc, Values& values, Changed& changed) noexcept;
    void button(int note, bool down, Values& values, Changed& changed, unsigned& requests) noexcept;

    std::array<Knob, kControlCount> knobs_ {};
    bool solo_ = false;
    unsigned recHeld_ = 0;
    int guideControl_ = 0;
    bool guideUp_ = false;
    double guideLeft_ = 0.0, clock_ = 0.0;
    double ledWait_ = 0.0, refreshWait_ = 0.0;
    std::uint32_t sent_ = 0, unknown_ = (1u << kLedCount) - 1u;
    int refresh_ = 0;
    bool wasEnabled_ = false;
};

}  // namespace downspout::gaspipe
