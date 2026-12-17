#include "drumkit_engine.hpp"

#include <array>
#include "downspout/test_assert.h"
#include <cmath>
#include <cstdint>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

namespace {

float renderEnergy(downspout::drumkit::Engine& engine, const int frames)
{
    float energy = 0.0f;
    for (int i = 0; i < frames; ++i)
    {
        const auto frame = engine.processStereo();
        energy += std::fabs(frame.left) + std::fabs(frame.right);
    }
    return energy;
}

void noteOn(downspout::drumkit::Engine& engine, const std::uint8_t note, const std::uint8_t velocity = 110)
{
    const std::uint8_t data[] = {0x99, note, velocity};
    engine.handleMidi(data, 3);
}

void allNotesOff(downspout::drumkit::Engine& engine)
{
    const std::uint8_t data[] = {0xb0, 123, 0};
    engine.handleMidi(data, 3);
}

void kickRendersAudio()
{
    downspout::drumkit::Engine engine {48000.0f};
    noteOn(engine, 36);
    assert(renderEnergy(engine, 512) > 0.01f);
}

void kickPitchMapsToExtendedLowRange()
{
    const float minimum = downspout::drumkit::normalizedKickPitchToHz(0.0f);
    const float defaultPitch = downspout::drumkit::normalizedKickPitchToHz(0.35f);
    const float maximum = downspout::drumkit::normalizedKickPitchToHz(1.0f);

    assert(std::fabs(minimum - 30.0f) < 0.001f);
    assert(defaultPitch > 98.0f && defaultPitch < 100.0f);
    assert(std::fabs(maximum - 250.0f) < 0.001f);
}

void mutedKickDoesNotTrigger()
{
    downspout::drumkit::Engine engine {48000.0f};
    engine.setInstrumentMuted(downspout::drumkit::InstrumentId::Kick, true);
    noteOn(engine, 36);
    assert(renderEnergy(engine, 512) < 0.0001f);

    engine.setInstrumentMuted(downspout::drumkit::InstrumentId::Kick, false);
    noteOn(engine, 36);
    assert(renderEnergy(engine, 512) > 0.01f);
}

// Every instrument: solo passes it and silences the rest, mute wins over solo, clearing solo restores all.
void soloPassesOnlySoloedInstruments()
{
    namespace dk = downspout::drumkit;
    const auto hit = [](dk::Engine& engine, const dk::InstrumentSpec& spec) {
        engine.reset();
        noteOn(engine, spec.midiNote);
        return renderEnergy(engine, 2048);
    };
    for (const auto& soloed : dk::kInstrumentSpecs) {
        dk::Engine engine {48000.0f};
        engine.setInstrumentSoloed(soloed.id, true);
        for (const auto& spec : dk::kInstrumentSpecs) {
            const float energy = hit(engine, spec);
            assert(spec.id == soloed.id ? energy > 0.01f : energy < 0.0001f);
        }
        engine.setInstrumentMuted(soloed.id, true);
        assert(hit(engine, soloed) < 0.0001f);
        engine.setInstrumentMuted(soloed.id, false);

        // A second solo adds to the first.
        const auto& other = dk::kInstrumentSpecs[(static_cast<std::size_t>(soloed.id) + 1) % dk::kInstrumentCount];
        engine.setInstrumentSoloed(other.id, true);
        assert(hit(engine, soloed) > 0.01f && hit(engine, other) > 0.01f);

        engine.setInstrumentSoloed(soloed.id, false);
        engine.setInstrumentSoloed(other.id, false);
        for (const auto& spec : dk::kInstrumentSpecs)
            assert(hit(engine, spec) > 0.01f);
    }
}

// Soloing cuts a ringing voice at once, and it does not resume when the solo is cleared.
void soloCutsRingingVoices()
{
    namespace dk = downspout::drumkit;
    dk::Engine engine {48000.0f};
    engine.setParameter(dk::kParamMasterReverb, 0.0f);
    noteOn(engine, 51);
    assert(renderEnergy(engine, 256) > 0.01f);
    engine.setInstrumentSoloed(dk::InstrumentId::Kick, true);
    (void)renderEnergy(engine, 9600);
    engine.setInstrumentSoloed(dk::InstrumentId::Kick, false);
    assert(renderEnergy(engine, 512) < 0.001f);
}

void kickTransientAddsAttackEnergy()
{
    downspout::drumkit::Engine dry {48000.0f};
    dry.setParameter(downspout::drumkit::kParamMasterReverb, 0.0f);
    dry.setParameter(downspout::drumkit::kParamKickDrive, 0.0f);
    dry.setParameter(downspout::drumkit::kParamKickPunch, 0.0f);
    dry.setParameter(downspout::drumkit::kParamKickTransient, 0.0f);
    noteOn(dry, 36);
    const float dryAttack = renderEnergy(dry, 96);

    downspout::drumkit::Engine transient {48000.0f};
    transient.setParameter(downspout::drumkit::kParamMasterReverb, 0.0f);
    transient.setParameter(downspout::drumkit::kParamKickDrive, 0.0f);
    transient.setParameter(downspout::drumkit::kParamKickPunch, 0.0f);
    transient.setParameter(downspout::drumkit::kParamKickTransient, 1.0f);
    noteOn(transient, 36);
    const float transientAttack = renderEnergy(transient, 96);

    assert(transientAttack > dryAttack * 1.05f);
}

void closedHatChokesOpenHatEvenWhenClosedHatMuted()
{
    downspout::drumkit::Engine engine {48000.0f};
    engine.setParameter(downspout::drumkit::kParamMasterReverb, 0.0f);
    engine.setInstrumentMuted(downspout::drumkit::InstrumentId::ClosedHH, true);

    noteOn(engine, 46);
    const float openEnergy = renderEnergy(engine, 96);
    noteOn(engine, 42);
    const float postChokeEnergy = renderEnergy(engine, 512);

    assert(openEnergy > 0.001f);
    assert(postChokeEnergy < openEnergy * 5.0f);
}

void allNotesOffStopsVoices()
{
    downspout::drumkit::Engine engine {48000.0f};
    engine.setParameter(downspout::drumkit::kParamMasterReverb, 0.0f);
    noteOn(engine, 51);
    assert(renderEnergy(engine, 64) > 0.001f);
    allNotesOff(engine);
    assert(renderEnergy(engine, 256) < 0.0001f);
}

void fixedVelocityVoicesRespondToNoteOnVelocity()
{
    constexpr std::array<std::uint8_t, 4> notes {{39, 41, 42, 46}};  // clap, crash, closed/open hats
    for (const std::uint8_t note : notes)
    {
        downspout::drumkit::Engine soft {48000.0f};
        soft.setParameter(downspout::drumkit::kParamMasterReverb, 0.0f);
        noteOn(soft, note, 24);
        const float softEnergy = renderEnergy(soft, 1024);

        downspout::drumkit::Engine loud {48000.0f};
        loud.setParameter(downspout::drumkit::kParamMasterReverb, 0.0f);
        noteOn(loud, note, 124);
        const float loudEnergy = renderEnergy(loud, 1024);

        assert(softEnergy > 0.0f && loudEnergy > softEnergy * 1.5f);
    }
}

void metalDefaultsToDryTone()
{
    constexpr std::array<std::pair<std::uint8_t, std::uint32_t>, 9> targets {{
        {39, downspout::drumkit::kParamClapMetal},
        {40, downspout::drumkit::kParamSnareMetal},
        {41, downspout::drumkit::kParamCrashMetal},
        {42, downspout::drumkit::kParamClosedHHMetal},
        {45, downspout::drumkit::kParamTom1Metal},
        {46, downspout::drumkit::kParamOpenHHMetal},
        {50, downspout::drumkit::kParamTom2Metal},
        {52, downspout::drumkit::kParamCowbellMetal},
        {53, downspout::drumkit::kParamClaveMetal},
    }};

    for (const auto& target : targets)
    {
        downspout::drumkit::Engine defaultMetal {48000.0f};
        defaultMetal.setParameter(downspout::drumkit::kParamMasterReverb, 0.0f);
        noteOn(defaultMetal, target.first);
        const float defaultEnergy = renderEnergy(defaultMetal, 768);

        downspout::drumkit::Engine explicitZero {48000.0f};
        explicitZero.setParameter(downspout::drumkit::kParamMasterReverb, 0.0f);
        explicitZero.setParameter(target.second, 0.0f);
        noteOn(explicitZero, target.first);
        const float zeroEnergy = renderEnergy(explicitZero, 768);

        assert(std::fabs(defaultEnergy - zeroEnergy) < 0.000001f);
    }
}

void metalChangesTargetVoices()
{
    constexpr std::array<std::pair<std::uint8_t, std::uint32_t>, 9> targets {{
        {39, downspout::drumkit::kParamClapMetal},
        {40, downspout::drumkit::kParamSnareMetal},
        {41, downspout::drumkit::kParamCrashMetal},
        {42, downspout::drumkit::kParamClosedHHMetal},
        {45, downspout::drumkit::kParamTom1Metal},
        {46, downspout::drumkit::kParamOpenHHMetal},
        {50, downspout::drumkit::kParamTom2Metal},
        {52, downspout::drumkit::kParamCowbellMetal},
        {53, downspout::drumkit::kParamClaveMetal},
    }};

    for (const auto& target : targets)
    {
        downspout::drumkit::Engine dry {48000.0f};
        dry.setParameter(downspout::drumkit::kParamMasterReverb, 0.0f);
        dry.setParameter(target.second, 0.0f);
        noteOn(dry, target.first);

        downspout::drumkit::Engine metal {48000.0f};
        metal.setParameter(downspout::drumkit::kParamMasterReverb, 0.0f);
        metal.setParameter(target.second, 1.0f);
        noteOn(metal, target.first);

        float difference = 0.0f;
        for (int i = 0; i < 768; ++i)
        {
            const auto dryFrame = dry.processStereo();
            const auto metalFrame = metal.processStereo();
            difference += std::fabs(dryFrame.left - metalFrame.left);
            difference += std::fabs(dryFrame.right - metalFrame.right);
        }
        assert(difference > 0.05f);
    }
}


// --- v0.2: eight controls per voice -------------------------------------------------------------------------------

namespace dk = downspout::drumkit;

struct NewControl {
    std::uint32_t parameter;
    std::uint8_t note;
};

// Held independently of the parameter table: every v0.2 control and the note of the voice it belongs to.
constexpr std::array<NewControl, 50> kNewControls {{
    {dk::kParamKickFold, 36}, {dk::kParamKickShell, 36}, {dk::kParamKickTunnel, 36},
    {dk::kParamClapDecay, 39}, {dk::kParamClapScatter, 39}, {dk::kParamClapRoom, 39}, {dk::kParamClapRing, 39},
    {dk::kParamClapFold, 39},
    {dk::kParamSnareDecay, 40}, {dk::kParamSnareRattle, 40}, {dk::kParamSnareRing, 40}, {dk::kParamSnareTube, 40},
    {dk::kParamSnareFold, 40},
    {dk::kParamCrashSwell, 41}, {dk::kParamCrashBell, 41}, {dk::kParamCrashWobble, 41}, {dk::kParamCrashSizzle, 41},
    {dk::kParamCrashFold, 41},
    {dk::kParamClosedHHPitch, 42}, {dk::kParamClosedHHSpread, 42}, {dk::kParamClosedHHBell, 42},
    {dk::kParamClosedHHFold, 42}, {dk::kParamClosedHHGrit, 42},
    {dk::kParamTom1Sweep, 45}, {dk::kParamTom1Head, 45}, {dk::kParamTom1Tube, 45}, {dk::kParamTom1Buzz, 45},
    {dk::kParamTom1Fold, 45},
    {dk::kParamOpenHHPitch, 46}, {dk::kParamOpenHHSpread, 46}, {dk::kParamOpenHHBell, 46}, {dk::kParamOpenHHFold, 46},
    {dk::kParamOpenHHGrit, 46},
    {dk::kParamTom2Sweep, 50}, {dk::kParamTom2Head, 50}, {dk::kParamTom2Tube, 50}, {dk::kParamTom2Buzz, 50},
    {dk::kParamTom2Fold, 50},
    {dk::kParamBashGong, 51}, {dk::kParamBashScream, 51},
    {dk::kParamCowbellDetune, 52}, {dk::kParamCowbellBell, 52}, {dk::kParamCowbellRing, 52}, {dk::kParamCowbellBend, 52},
    {dk::kParamCowbellFold, 52},
    {dk::kParamClaveWood, 53}, {dk::kParamClaveRatchet, 53}, {dk::kParamClaveBend, 53}, {dk::kParamClaveTube, 53},
    {dk::kParamClaveGrit, 53},
}};

std::vector<float> renderLeft(dk::Engine& engine, const int frames)
{
    std::vector<float> out(static_cast<std::size_t>(frames));
    for (float& sample : out)
        sample = engine.processStereo().left;
    return out;
}

std::vector<float> renderNote(const std::uint8_t note, const std::vector<std::pair<std::uint32_t, float>>& settings,
                              const int frames, const float sampleRate = 48000.0f)
{
    dk::Engine engine {sampleRate};
    engine.setParameter(dk::kParamMasterReverb, 0.0f);
    for (const auto& setting : settings)
        engine.setParameter(setting.first, setting.second);
    noteOn(engine, note);
    return renderLeft(engine, frames);
}

// RMS of the difference relative to the RMS of the reference.
double relativeDifference(const std::vector<float>& reference, const std::vector<float>& other)
{
    double diff = 0.0;
    double ref = 0.0;
    for (std::size_t i = 0; i < reference.size(); ++i) {
        const double d = static_cast<double>(reference[i]) - static_cast<double>(other[i]);
        diff += d * d;
        ref += static_cast<double>(reference[i]) * static_cast<double>(reference[i]);
    }
    return std::sqrt(diff / std::max(ref, 1.0e-12));
}

void newControlsAreAppendedAfterTheTrigOutputs()
{
    assert(dk::kParamKickFold == dk::kParamClaveTrig + 1);
    assert(dk::kParamKickSolo == dk::kParamClaveTrig + 1 + kNewControls.size());
    assert(dk::kParameterCount == dk::kParamKickSolo + dk::kInstrumentCount);
    for (std::size_t i = 0; i < kNewControls.size(); ++i) {
        const auto& spec = dk::kParameterSpecs[kNewControls[i].parameter];
        assert(kNewControls[i].parameter == dk::kParamKickFold + i);
        assert(!spec.output && !spec.boolean);
        assert(spec.minimum == 0.0f && spec.maximum == 1.0f);
    }
}

// Moving a control away and back to its default restores the v0.1 voice exactly (tails cleared, constants restored).
void newControlsAtDefaultLeaveTheOriginalVoice()
{
    for (const NewControl& control : kNewControls) {
        const float def = dk::kParameterSpecs[control.parameter].defaultValue;
        const std::vector<float> original = renderNote(control.note, {}, 24000);
        const std::vector<float> restored =
            renderNote(control.note, {{control.parameter, def < 0.5f ? 1.0f : 0.0f}, {control.parameter, def}}, 24000);
        assert(original == restored);
    }
}

// Each new control audibly changes its own voice at the end of its range furthest from the default.
void everyNewControlChangesItsVoice()
{
    for (const NewControl& control : kNewControls) {
        const float def = dk::kParameterSpecs[control.parameter].defaultValue;
        const float far = def < 0.5f ? 1.0f : 0.0f;
        const std::vector<float> original = renderNote(control.note, {}, 96000);
        const std::vector<float> moved = renderNote(control.note, {{control.parameter, far}}, 96000);
        const double difference = relativeDifference(original, moved);
        if (difference < 0.25)
            std::cerr << dk::kParameterSpecs[control.parameter].name << " moved the voice by only " << difference << "\n";
        assert(difference >= 0.25);
    }
}

// The anchored mappings hit the original constants exactly at their defaults.
void anchoredMappingsReproduceTheOriginalConstants()
{
    assert(dk::snareDecaySeconds(0.4f) == 0.17f);
    assert(dk::clapDecaySeconds(0.4f) == 0.3f);
    assert(dk::crashSwellSeconds(0.0f) == 0.005f);
    assert(dk::hatPitchRatio(0.5f) == 1.0f);
    assert(dk::tomSweepScale(0.25f) == 1.0f);
    assert(dk::cowbellRatio(0.3f) == 1.45f);
    assert(std::fabs(dk::hatPitchRatio(0.0f) - 0.25f) < 1.0e-5f && std::fabs(dk::hatPitchRatio(1.0f) - 4.0f) < 1.0e-4f);
    assert(dk::tomSweepScale(0.0f) == 0.0f && std::fabs(dk::tomSweepScale(1.0f) - 8.0f) < 1.0e-5f);
}

// Every new control across its full range, set before the hit and swept while the voice rings, stays finite and
// inside the output clamp.
void newControlsStayFiniteAcrossTheirRange()
{
    for (const NewControl& control : kNewControls) {
        for (int step = 0; step <= 8; ++step) {
            const float value = static_cast<float>(step) / 8.0f;
            for (const float sampleRate : {44100.0f, 96000.0f}) {
                const std::vector<float> out = renderNote(control.note, {{control.parameter, value}}, 12000, sampleRate);
                for (const float sample : out)
                    assert(std::isfinite(sample) && std::fabs(sample) <= 1.0f);
            }
        }
        dk::Engine engine {48000.0f};
        noteOn(engine, control.note);
        for (int block = 0; block < 96; ++block) {
            engine.setParameter(control.parameter, static_cast<float>(block % 17) / 16.0f);
            for (const float sample : renderLeft(engine, 256))
                assert(std::isfinite(sample) && std::fabs(sample) <= 1.0f);
        }
    }
}

// With every one of a voice's controls at maximum (the longest rings, the most feedback) the voice still decays to
// silence: the resonators are stable and stop instead of idling in denormals.
void maximalVoicesDecayToSilence()
{
    for (const auto& instrument : dk::kInstrumentSpecs) {
        std::vector<std::pair<std::uint32_t, float>> settings;
        // The parameter-name prefix of this voice ("Closed HH"), taken from one of its new controls.
        std::string prefix;
        for (const NewControl& control : kNewControls)
            if (control.note == instrument.midiNote) {
                prefix = dk::kParameterSpecs[control.parameter].name;
                prefix = prefix.substr(0, prefix.rfind(' ') + 1);
                break;
            }
        assert(!prefix.empty());
        for (std::uint32_t p = 0; p < dk::kParameterCount; ++p) {
            const auto& spec = dk::kParameterSpecs[p];
            const std::string name = spec.name;
            if (spec.output || spec.boolean || p == instrument.levelParam || p == instrument.panParam)
                continue;
            if (name.rfind(prefix, 0) == 0)
                settings.emplace_back(p, spec.maximum);
        }
        assert(settings.size() >= 7);
        const std::vector<float> out = renderNote(static_cast<std::uint8_t>(instrument.midiNote), settings, 48000 * 20);
        double early = 0.0;
        double late = 0.0;
        for (std::size_t i = 0; i < out.size(); ++i) {
            assert(std::isfinite(out[i]));
            const double e = static_cast<double>(out[i]) * static_cast<double>(out[i]);
            if (i < 48000)
                early += e;
            if (i >= out.size() - 48000)
                late += e;
        }
        assert(early > 1.0);
        assert(late < 1.0e-9);
    }
}

// v0.1 crash bands were clamped to 20 Hz (a sub-bass rumble); the fixed crash is a bright noise cymbal.
void crashIsBrightNoise()
{
    const std::vector<float> out = renderNote(41, {}, 48000);
    int crossings = 0;
    for (std::size_t i = 1; i < out.size(); ++i)
        if ((out[i] > 0.0f) != (out[i - 1] > 0.0f))
            ++crossings;
    assert(crossings / 2 > 3000);
}

// Ratchet re-strikes the clave: the second 100 ms holds hits that a single clave has long finished.
void claveRatchetRestrikes()
{
    const auto energyBetween = [](const std::vector<float>& out, const std::size_t from, const std::size_t to) {
        double e = 0.0;
        for (std::size_t i = from; i < to; ++i)
            e += static_cast<double>(out[i]) * static_cast<double>(out[i]);
        return e;
    };
    const std::vector<float> single = renderNote(53, {{dk::kParamClaveDecay, 0.0f}}, 48000);
    const std::vector<float> ratchet = renderNote(53, {{dk::kParamClaveDecay, 0.0f}, {dk::kParamClaveRatchet, 1.0f}}, 48000);
    assert(energyBetween(ratchet, 4800, 9600) > 20.0 * energyBetween(single, 4800, 9600) + 0.01);
}


// Energies (sum of squares, both channels, 1.5 s at velocity 100, default master) rendered by drumkit v0.1 before the
// v0.2 controls existed: with every v0.1 control at its default, and with each v0.1 control set to
// min + range * fmod(index * 0.37, 1). The v0.2 controls at their defaults must reproduce them.
double v01Energy(const std::uint8_t note, const bool varied)
{
    dk::Engine engine {48000.0f};
    if (varied)
        for (std::uint32_t i = 0; i < dk::kParamKickFold; ++i) {
            const auto& spec = dk::kParameterSpecs[i];
            if (spec.output || spec.boolean)
                continue;
            const float t = std::fmod(static_cast<float>(i) * 0.37f, 1.0f);
            engine.setParameter(i, spec.minimum + (spec.maximum - spec.minimum) * t);
        }
    noteOn(engine, note, 100);
    double energy = 0.0;
    for (int i = 0; i < 72000; ++i) {
        const auto frame = engine.processStereo();
        energy += static_cast<double>(frame.left) * frame.left + static_cast<double>(frame.right) * frame.right;
    }
    return energy;
}

void defaultsReproduceVersion01()
{
    constexpr std::array<std::pair<std::uint8_t, double>, 11> defaults {{
        {36, 1374.65511},
        {39, 125.613208},
        {40, 277.527155},
        {41, 6.81448472},
        {42, 138.750857},
        {45, 479.352134},
        {46, 1192.16403},
        {50, 471.200709},
        {51, 1444.63813},
        {52, 685.259389},
        {53, 69.9571884},
    }};
    constexpr std::array<std::pair<std::uint8_t, double>, 11> varied {{
        {36, 1233.55847},
        {39, 201.432705},
        {40, 2279.88457},
        {41, 7.496739},
        {42, 1.59247788},
        {45, 1867.35837},
        {46, 197.995},
        {50, 2342.71748},
        {51, 58.0112258},
        {52, 3053.86676},
        {53, 45.6536174},
    }};
    for (const auto& [note, expected] : defaults) {
        if (note == 41)
            continue;  // the crash's 20 Hz band bug is fixed in v0.2 (crashIsBrightNoise)
        assert(std::fabs(v01Energy(note, false) / expected - 1.0) < 1.0e-4);
    }
    for (const auto& [note, expected] : varied) {
        if (note == 41)
            continue;
        assert(std::fabs(v01Energy(note, true) / expected - 1.0) < 1.0e-4);
    }
}

} // namespace

int main()
{
    kickRendersAudio();
    kickPitchMapsToExtendedLowRange();
    mutedKickDoesNotTrigger();
    soloPassesOnlySoloedInstruments();
    soloCutsRingingVoices();
    kickTransientAddsAttackEnergy();
    closedHatChokesOpenHatEvenWhenClosedHatMuted();
    allNotesOffStopsVoices();
    fixedVelocityVoicesRespondToNoteOnVelocity();
    metalDefaultsToDryTone();
    metalChangesTargetVoices();
    newControlsAreAppendedAfterTheTrigOutputs();
    anchoredMappingsReproduceTheOriginalConstants();
    newControlsAtDefaultLeaveTheOriginalVoice();
    defaultsReproduceVersion01();
    everyNewControlChangesItsVoice();
    newControlsStayFiniteAcrossTheirRange();
    maximalVoicesDecayToSilence();
    crashIsBrightNoise();
    claveRatchetRestrikes();

    std::cout << "drumkit core tests passed\n";
    return 0;
}
