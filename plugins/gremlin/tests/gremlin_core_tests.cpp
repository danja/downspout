#include "gremlin_processor.hpp"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>

namespace {

// Coarse half-octave log-magnitude fingerprint used to assert that the modes and
// scenes stay audibly distinct. Comparing band shape rather than hand-weighted
// scalars (rms/zero-crossings/roughness) keeps the check tied to timbre and
// independent of the shipping parameter defaults, which are a product decision
// and change more often than the synthesis paths do.
constexpr std::size_t kBandCount = 16;
constexpr float kLowestBandHz = 60.0f;
constexpr std::size_t kAnalysisStart = 1024;
constexpr float kMagnitudeFloor = 1.0e-9f;

// Minimum spectral distance required between any two modes, and between the
// musical and extreme scenes.
constexpr float kModeSeparation = 0.06f;
constexpr float kSceneSeparation = 0.06f;

struct Signature {
    std::array<float, kBandCount> bands {};
    float peak = 0.0f;
};

bool nearlyEqual(const float a, const float b, const float epsilon = 1.0e-5f)
{
    return std::fabs(a - b) <= epsilon;
}

void require(const bool condition, const char* message)
{
    if (!condition)
    {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

bool containsMidi(const downspout::gremlin::MidiMessage* events,
                  const std::uint32_t count,
                  const std::uint8_t status,
                  const std::uint8_t data1,
                  const std::uint8_t data2)
{
    for (std::uint32_t i = 0; i < count; ++i)
    {
        if (events[i].size == 3 &&
            events[i].data[0] == status &&
            events[i].data[1] == data1 &&
            events[i].data[2] == data2)
        {
            return true;
        }
    }
    return false;
}

// Goertzel magnitude for one bin over the analysis window.
double bandMagnitude(const std::array<float, 4096>& left,
                     const std::array<float, 4096>& right,
                     const double frequencyHz,
                     const double sampleRate)
{
    const std::size_t count = left.size() - kAnalysisStart;
    const double omega = 2.0 * 3.14159265358979323846 * frequencyHz / sampleRate;
    const double coeff = 2.0 * std::cos(omega);

    double q1 = 0.0;
    double q2 = 0.0;
    for (std::size_t i = 0; i < count; ++i)
    {
        const double sample = 0.5 * (static_cast<double>(left[kAnalysisStart + i])
                                   + static_cast<double>(right[kAnalysisStart + i]));
        const double q0 = coeff * q1 - q2 + sample;
        q2 = q1;
        q1 = q0;
    }

    const double power = q1 * q1 + q2 * q2 - coeff * q1 * q2;
    return std::sqrt(std::max(0.0, power)) / static_cast<double>(count);
}

Signature measureRenderedSignature(const std::array<float, 4096>& left,
                                   const std::array<float, 4096>& right,
                                   const double sampleRate = 48000.0)
{
    Signature signature {};

    for (std::size_t i = kAnalysisStart; i < left.size(); ++i)
        signature.peak = std::max(signature.peak, std::max(std::fabs(left[i]), std::fabs(right[i])));

    for (std::size_t band = 0; band < kBandCount; ++band)
    {
        const double frequency = static_cast<double>(kLowestBandHz)
                               * std::pow(2.0, static_cast<double>(band) * 0.5);
        const double magnitude = frequency < sampleRate * 0.45
                               ? bandMagnitude(left, right, frequency, sampleRate)
                               : 0.0;
        signature.bands[band] = static_cast<float>(std::log10(magnitude + kMagnitudeFloor));
    }

    return signature;
}

// Mean-removed cosine distance: 0 means identical band shape, larger means more
// timbral difference. Removing the mean discards overall level so the check is
// about spectrum rather than loudness.
float spectralDistance(const Signature& a, const Signature& b)
{
    double meanA = 0.0;
    double meanB = 0.0;
    for (std::size_t i = 0; i < kBandCount; ++i)
    {
        meanA += a.bands[i];
        meanB += b.bands[i];
    }
    meanA /= static_cast<double>(kBandCount);
    meanB /= static_cast<double>(kBandCount);

    double dot = 0.0;
    double normA = 0.0;
    double normB = 0.0;
    for (std::size_t i = 0; i < kBandCount; ++i)
    {
        const double x = static_cast<double>(a.bands[i]) - meanA;
        const double y = static_cast<double>(b.bands[i]) - meanB;
        dot += x * y;
        normA += x * x;
        normB += y * y;
    }

    if (normA <= 0.0 || normB <= 0.0)
        return 0.0f;

    return static_cast<float>(1.0 - dot / std::sqrt(normA * normB));
}

void printSignature(const char* label, const std::size_t index, const Signature& signature)
{
    std::cerr << label << ' ' << index << " peak=" << signature.peak << " bands=[";
    for (std::size_t i = 0; i < kBandCount; ++i)
        std::cerr << signature.bands[i] << (i + 1 < kBandCount ? ", " : "");
    std::cerr << "]\n";
}

Signature renderModeSignature(const std::size_t mode)
{
    using downspout::gremlin::LiveParamId;
    using downspout::gremlin::MidiMessage;
    using downspout::gremlin::Processor;

    Processor processor;
    processor.init(48000.0);
    processor.setLiveParameter(LiveParamId::mode, static_cast<float>(mode));

    MidiMessage noteOn {};
    noteOn.size = 3;
    noteOn.data[0] = 0x90;
    noteOn.data[1] = 60;
    noteOn.data[2] = 108;

    std::array<float, 4096> left {};
    std::array<float, 4096> right {};
    processor.processBlock(left.data(), right.data(), static_cast<std::uint32_t>(left.size()), &noteOn, 1);

    return measureRenderedSignature(left, right);
}

Signature renderSceneSignature(const downspout::gremlin::SceneId scene)
{
    using downspout::gremlin::MidiMessage;
    using downspout::gremlin::Processor;

    Processor processor;
    processor.init(48000.0);
    processor.loadScene(scene);

    MidiMessage noteOn {};
    noteOn.size = 3;
    noteOn.data[0] = 0x90;
    noteOn.data[1] = 60;
    noteOn.data[2] = 112;

    std::array<float, 4096> left {};
    std::array<float, 4096> right {};
    processor.processBlock(left.data(), right.data(), static_cast<std::uint32_t>(left.size()), &noteOn, 1);
    return measureRenderedSignature(left, right);
}


// Pitch bend is per MIDI channel (Retune sends one note per channel). Gremlin is a
// single source, so the bend of the channel that played the note is the one heard.
void checkPitchBendIsPerChannel()
{
    using downspout::gremlin::MidiMessage;
    using downspout::gremlin::Processor;

    const auto send = [](Processor& p, const std::uint8_t status, const std::uint8_t d1, const std::uint8_t d2) {
        MidiMessage m {};
        m.size = 3;
        m.data[0] = status;
        m.data[1] = d1;
        m.data[2] = d2;
        float l[16] {};
        float r[16] {};
        p.processBlock(l, r, 16, &m, 1);
    };
    const auto hz = [](const int note) { return 440.0f * std::pow(2.0f, (note - 69) / 12.0f); };
    const float fullBend = std::pow(2.0f, 2.0f / 12.0f);

    Processor p;
    p.init(48000.0);

    send(p, 0xE3, 127, 127);  // channel 4 full bend up, before its note
    send(p, 0x93, 60, 100);
    require(nearlyEqual(p.currentFrequency() / hz(60), fullBend, 0.002f),
            "gremlin full bend up should raise the note by 2 semitones");

    send(p, 0xE5, 0, 0);  // channel 6 full bend down: not the sounding channel
    require(nearlyEqual(p.currentFrequency() / hz(60), fullBend, 0.002f),
            "gremlin bend on another channel should not move the note");

    send(p, 0x95, 62, 100);  // now channel 6 plays, with its own bend
    require(nearlyEqual(p.currentFrequency() / hz(62), 1.0f / fullBend, 0.002f),
            "gremlin should apply the bend of the channel that played the note");

    // RPN 0 sets the range per channel.
    send(p, 0xB5, 101, 0);
    send(p, 0xB5, 100, 0);
    send(p, 0xB5, 6, 12);
    require(nearlyEqual(p.currentFrequency() / hz(62), 0.5f, 0.005f),
            "gremlin RPN 0 should set the bend range");

    // A note-off on another channel does not release the sounding note.
    send(p, 0x84, 62, 0);
    require(nearlyEqual(p.currentFrequency() / hz(62), 0.5f, 0.005f),
            "gremlin note-off on another channel should be ignored");
}

// Measure the sustained motor pulses separately from the note attack.
void checkMechanicalMotion()
{
    using namespace downspout::gremlin;
    auto processor = std::make_unique<Processor>();
    processor->init(48000);
    processor->setLiveParameter(LiveParamId::mode, 1.0f);
    MidiMessage on {};
    on.size = 3;
    on.data[0] = 0x90;
    on.data[1] = 60;
    on.data[2] = 108;

    for (const int rate : {44100, 48000, 96000, 192000})
    {
        processor->setSampleRate(rate);
        const auto render = [&](int block) {
            processor->activate();
            require(processor->getLiveParameter(LiveParamId::mode) == 1.0f,
                    "gremlin activation must keep Servo selected");
            std::vector<float> audio(static_cast<std::size_t>(rate * 2));
            std::vector<float> right(static_cast<std::size_t>(block));
            for (int i = 0; i < rate * 2; i += block)
            {
                const auto n = static_cast<std::uint32_t>(std::min(block, rate * 2 - i));
                processor->processBlock(audio.data() + i, right.data(), n, &on, i == 0 ? 1 : 0);
            }
            return audio;
        };
        const auto held = render(127);
        const auto repeated = render(512);
        require(held == repeated, "gremlin strikes must repeat independently of host block size");

        double sum = 0, squares = 0;
        const int window = rate / 50;
        for (int i = 10; i < 100; ++i)
        {
            double power = 0;
            for (int j = 0; j < window; ++j)
            {
                const float sample = held[static_cast<std::size_t>(i * window + j)];
                require(std::isfinite(sample) && std::abs(sample) < 1, "invalid gremlin sample");
                power += sample * sample;
            }
            const double level = 10 * std::log10(power / window);
            sum += level;
            squares += level * level;
        }
        const double variance = squares / 90 - (sum / 90) * (sum / 90);
        require(variance > 0.35 * 0.35, "held Servo should have distinct mechanical accents");
    }
}

}  // namespace

int main()
{
    using downspout::gremlin::ActionId;
    using downspout::gremlin::LiveParamId;
    using downspout::gremlin::MidiMessage;
    using downspout::gremlin::Processor;
    using downspout::gremlin::SceneId;

    Processor processor;
    processor.init(48000.0);

    require(nearlyEqual(processor.getLiveParameter(LiveParamId::mode), 0.0f), "gremlin default mode mismatch");

    processor.loadScene(SceneId::rust);
    require(nearlyEqual(processor.getLiveParameter(LiveParamId::mode), 2.0f), "gremlin rust scene mode mismatch");
    require(processor.getStatus().currentScene == static_cast<std::uint32_t>(SceneId::rust), "gremlin rust scene status mismatch");

    processor.triggerAction(ActionId::panic);
    require(!processor.getMomentary(downspout::gremlin::MomentaryId::freeze), "gremlin panic should clear momentaries");

    MidiMessage cc {};
    cc.size = 3;
    cc.data[0] = 0xB0;
    cc.data[1] = downspout::gremlin::kMacroFaderCCs[0];
    cc.data[2] = 127;
    float left[16] {};
    float right[16] {};
    processor.processBlock(left, right, 16, &cc, 1);
    require(nearlyEqual(processor.getMacro(downspout::gremlin::MacroId::source), 1.0f), "gremlin macro CC mapping mismatch");

    std::array<MidiMessage, Processor::kMaxOutputMidiEvents> ledEvents {};
    std::uint32_t ledEventCount = 0;
    processor.processBlock(left, right, 16, nullptr, 0, ledEvents.data(), &ledEventCount, ledEvents.size());
    require(containsMidi(ledEvents.data(), ledEventCount, 0x90, downspout::gremlin::kRecArmNotes[2], 127),
            "gremlin LED feedback should light current mode");

    MidiMessage muteDown {};
    muteDown.size = 3;
    muteDown.data[0] = 0x90;
    muteDown.data[1] = downspout::gremlin::kMuteNotes[0];
    muteDown.data[2] = 127;
    ledEventCount = 0;
    processor.processBlock(left, right, 16, &muteDown, 1, ledEvents.data(), &ledEventCount, ledEvents.size());
    require(containsMidi(ledEvents.data(), ledEventCount, 0x90, downspout::gremlin::kMuteNotes[0], 127),
            "gremlin LED feedback should light held momentary");

    processor.setLiveParameter(LiveParamId::mode, 4.0f);
    ledEventCount = 0;
    processor.processBlock(left, right, 16, nullptr, 0, ledEvents.data(), &ledEventCount, ledEvents.size());
    require(containsMidi(ledEvents.data(), ledEventCount, 0x90, downspout::gremlin::kBankLeftNote, 127),
            "gremlin LED feedback should indicate extended mode on bank LED");

    MidiMessage noteOn {};
    noteOn.size = 3;
    noteOn.data[0] = 0x90;
    noteOn.data[1] = 60;
    noteOn.data[2] = 100;

    float synthLeft[512] {};
    float synthRight[512] {};
    processor.processBlock(synthLeft, synthRight, 512, &noteOn, 1);

    float peak = 0.0f;
    for (int i = 0; i < 512; ++i)
        peak = std::max(peak, std::max(std::fabs(synthLeft[i]), std::fabs(synthRight[i])));

    require(peak > 0.01f, "gremlin should emit audio after note-on");

    for (std::size_t mode = 0; mode < downspout::gremlin::kModeCount; ++mode)
    {
        Processor modeProcessor;
        modeProcessor.init(48000.0);
        modeProcessor.setLiveParameter(LiveParamId::mode, static_cast<float>(mode));
        modeProcessor.processBlock(synthLeft, synthRight, 512, &noteOn, 1);

        float modePeak = 0.0f;
        for (int i = 0; i < 512; ++i)
            modePeak = std::max(modePeak, std::max(std::fabs(synthLeft[i]), std::fabs(synthRight[i])));

        require(modePeak > 0.005f, "gremlin mode should emit audio after note-on");
    }

    std::array<Signature, downspout::gremlin::kModeCount> signatures {};
    for (std::size_t mode = 0; mode < downspout::gremlin::kModeCount; ++mode)
        signatures[mode] = renderModeSignature(mode);

    for (std::size_t mode = 0; mode < downspout::gremlin::kModeCount; ++mode)
    {
        float nearest = 999.0f;
        std::size_t nearestMode = mode;
        for (std::size_t other = 0; other < downspout::gremlin::kModeCount; ++other)
        {
            if (mode == other)
                continue;
            const float distance = spectralDistance(signatures[mode], signatures[other]);
            if (distance < nearest)
            {
                nearest = distance;
                nearestMode = other;
            }
        }
        if (nearest <= kModeSeparation)
        {
            std::cerr << "nearest spectral distance for mode " << mode << " was " << nearest
                      << " against mode " << nearestMode << " (threshold " << kModeSeparation << ")\n";
            printSignature("mode", mode, signatures[mode]);
            printSignature("mode", nearestMode, signatures[nearestMode]);
        }
        require(nearest > kModeSeparation, "gremlin mode signatures should remain separated");
    }

    const Signature musicalScene = renderSceneSignature(SceneId::melt);
    const Signature extremeScene = renderSceneSignature(SceneId::tunnel);
    require(musicalScene.peak > 0.005f, "gremlin musical scene should emit audio");
    require(extremeScene.peak > 0.005f, "gremlin extreme scene should emit audio");

    const float sceneDistance = spectralDistance(musicalScene, extremeScene);
    if (sceneDistance <= kSceneSeparation)
    {
        std::cerr << "musical/extreme scene spectral distance was " << sceneDistance
                  << " (threshold " << kSceneSeparation << ")\n";
        printSignature("scene", 0, musicalScene);
        printSignature("scene", 1, extremeScene);
    }
    require(sceneDistance > kSceneSeparation,
            "gremlin musical and extreme scenes should remain audibly separated");

    float monoOnly[128] {};
    processor.processBlock(monoOnly, nullptr, 128, nullptr, 0);
    float monoPeak = 0.0f;
    for (float sample : monoOnly)
        monoPeak = std::max(monoPeak, std::fabs(sample));

    require(monoPeak > 0.001f, "gremlin mono-output render should still emit audio");

    // The host re-activates on playback start and changes sample rate: neither may
    // discard the patch.
    {
        Processor patched;
        patched.init(48000.0);
        patched.setLiveParameter(LiveParamId::damage, 0.77f);
        patched.setMasterTrim(0.31f);
        patched.activate();
        require(nearlyEqual(patched.getLiveParameter(LiveParamId::damage), 0.77f),
                "gremlin activate should keep the patch");
        patched.setSampleRate(96000.0);
        require(nearlyEqual(patched.getLiveParameter(LiveParamId::damage), 0.77f),
                "gremlin sample-rate change should keep the patch");
        require(nearlyEqual(patched.getMasterTrim(), 0.31f),
                "gremlin sample-rate change should keep master trim");
        float l[128] {};
        float r[128] {};
        patched.processBlock(l, r, 128, nullptr, 0);
    }

    checkPitchBendIsPerChannel();
    checkMechanicalMotion();

    return 0;
}
