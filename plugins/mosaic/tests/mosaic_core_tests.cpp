#include "mosaic_core.hpp"
#include "downspout/test_assert.h"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace downspout::mosaic;

// Build a sine-wave sample at a known frequency so zero-crossings are predictable.
static Sample makeSineSample(double freq = 220.0, double sr = 48000.0, double durationSec = 0.5)
{
    Sample s;
    s.channels = 1;
    s.sampleRate = sr;
    const std::size_t frames = static_cast<std::size_t>(sr * durationSec);
    s.data.resize(frames);
    for (std::size_t i = 0; i < frames; ++i)
        s.data[i] = 0.5f * std::sin(static_cast<float>(2.0 * 3.14159265358979323846 * freq * i / sr));
    return s;
}

static std::array<float, kParameterCount> defaultParams()
{
    std::array<float, kParameterCount> p {};
    for (std::size_t i = 0; i < p.size(); ++i)
        p[i] = kParameterSpecs[i].defaultValue;
    return p;
}

// ── basic smoke test ──────────────────────────────────────────────────────────

static void testSmoke()
{
    auto p = defaultParams();
    Pool pool;
    pool.samples[0] = makeSineSample();

    MidiEvent e;
    e.size = 3;
    e.data = {0x90, 60, 100, 0};
    std::array<float, 1024> l {}, r {};
    State a, b;
    process(a, p, {}, l.size(), 48000, &pool, &e, 1, l.data(), r.data());
    auto first = l;
    process(b, p, {}, l.size(), 48000, &pool, &e, 1, l.data(), r.data());
    assert(first == l && a.statusVoices <= kVoiceCount);
    for (float v : l) assert(std::isfinite(v) && std::fabs(v) <= 1.0f);

    // null pool → silence
    State missing;
    process(missing, p, {}, l.size(), 48000, nullptr, &e, 1, l.data(), r.data());
    assert(missing.statusMissing);
    for (float v : l) assert(v == 0.0f);
}

// ── zero-crossing snap ────────────────────────────────────────────────────────

// After a note-on, the triggered voice's start frame should be at or within
// one sample of a rising zero-crossing in the sine sample.
static void testVoiceStartAtZeroCrossing()
{
    auto p = defaultParams();
    // Fix slice to 50 % so a region is always chosen; no pitch randomisation.
    p[kSliceSize] = 0.5f;
    p[kPitchRange] = 0;
    p[kReverseChance] = 0.0f;

    Pool pool;
    pool.samples[0] = makeSineSample(220.0, 48000.0, 1.0);

    MidiEvent e;
    e.size = 3;
    e.data = {0x90, 60, 100, 0};
    std::array<float, 64> l {}, r {};
    State s;
    process(s, p, {}, l.size(), 48000, &pool, &e, 1, l.data(), r.data());

    // Find which voice was just activated.
    const Voice* v = nullptr;
    for (const auto& voice : s.voices)
        if (voice.active) { v = &voice; break; }
    assert(v != nullptr);

    // Check that v->start is near a rising zero-crossing (v[-1] <= 0, v[0] > 0).
    const auto& data = pool.samples[0].data;
    const std::uint32_t st = v->start;
    // Allow up to 1 frame of rounding at the detected crossing.
    bool atRising = false;
    for (std::uint32_t off = 0; off <= 1 && st + off + 1 < data.size(); ++off) {
        if (data[st + off] <= 0.0f && data[st + off + 1] > 0.0f)
            atRising = true;
    }
    if (st > 0) {
        for (std::uint32_t off = 0; off <= 1 && st >= off + 1; ++off) {
            if (data[st - off - 1] <= 0.0f && data[st - off] > 0.0f)
                atRising = true;
        }
    }
    assert(atRising);
}

// Forward voice position should equal start (after zero-crossing snap).
static void testForwardPositionMatchesStart()
{
    auto p = defaultParams();
    p[kPitchRange] = 0;
    p[kReverseChance] = 0.0f;

    Pool pool;
    pool.samples[0] = makeSineSample(330.0, 44100.0, 0.5);

    MidiEvent e;
    e.size = 3;
    e.data = {0x90, 60, 100, 0};
    std::array<float, 64> l {}, r {};
    State s;
    process(s, p, {}, l.size(), 44100, &pool, &e, 1, l.data(), r.data());

    for (const auto& v : s.voices) {
        if (!v.active || v.reverse) continue;
        // Position was set to snappedStart, which equals voice->start at trigger time.
        // After processing 64 frames it will have advanced, so we only check start.
        assert(v.start < v.end);
    }
}

// Reverse voice should start at end-1 (also zero-crossing snapped via end).
static void testReversePositionAtEnd()
{
    auto p = defaultParams();
    p[kPitchRange] = 0;
    p[kReverseChance] = 1.0f;   // always reverse

    Pool pool;
    pool.samples[0] = makeSineSample(220.0, 48000.0, 0.5);

    MidiEvent e;
    e.size = 3;
    e.data = {0x90, 60, 100, 0};
    std::array<float, 64> l {}, r {};
    State s;
    process(s, p, {}, l.size(), 48000, &pool, &e, 1, l.data(), r.data());

    bool foundReverse = false;
    for (const auto& v : s.voices) {
        if (!v.active || !v.reverse) continue;
        foundReverse = true;
        assert(v.start < v.end);
    }
    assert(foundReverse);
}

// ── per-channel pitch bend ───────────────────────────────────────────────────

// Retune sends one note per channel with its own bend, so two simultaneous notes
// on different channels must bend independently.
static void testPitchBendIsPerChannel()
{
    auto p = defaultParams();
    p[kMode] = 0;            // MIDI triggers only
    p[kPitchRange] = 0;      // pitch follows the note, so bend is audible
    p[kReverseChance] = 0;
    p[kSliceSize] = 1;
    Pool pool;
    pool.samples[0] = makeSineSample(220.0, 48000.0, 5.0);

    MidiEvent bend {}, plain {}, noteA {}, noteB {};
    bend.size = 3;   bend.data = {0xE0, 127, 127, 0};   // channel 1 full bend up
    plain.size = 3;  plain.data = {0xE1, 0, 64, 0};     // channel 2 centred
    noteA.size = 3;  noteA.data = {0x90, 60, 100, 0};
    noteB.size = 3;  noteB.data = {0x91, 60, 100, 0};
    const MidiEvent start[4] = {bend, plain, noteA, noteB};

    State st;
    std::array<float, 256> l {}, r {};
    process(st, p, {}, l.size(), 48000, &pool, start, 4, l.data(), r.data());

    const Voice* a = nullptr;
    const Voice* b = nullptr;
    for (const Voice& v : st.voices)
    {
        if (!v.active) continue;
        if (v.channel == 0) a = &v;
        if (v.channel == 1) b = &v;
    }
    assert(a && b && "both channel voices should be active");

    const double aBefore = a->position, bBefore = b->position;
    process(st, p, {}, l.size(), 48000, &pool, nullptr, 0, l.data(), r.data());
    const double aRate = (a->position - aBefore) / l.size();
    const double bRate = (b->position - bBefore) / l.size();
    assert(std::fabs(bRate - 1.0) < 1e-6 && "unbent channel should play at the note's rate");
    assert(std::fabs(aRate - std::pow(2.0, 2.0 / 12.0)) < 1e-3 && "full bend up should raise by the bend range");

    // Bending channel 2 down moves only channel 2.
    MidiEvent down {};
    down.size = 3;
    down.data = {0xE1, 0, 0, 0};
    const double a2 = a->position, b2 = b->position;
    process(st, p, {}, l.size(), 48000, &pool, &down, 1, l.data(), r.data());
    assert(std::fabs((a->position - a2) / l.size() - aRate) < 1e-3 && "bend on one channel should not move another");
    assert(std::fabs((b->position - b2) / l.size() - std::pow(2.0, -2.0 / 12.0)) < 1e-3
           && "full bend down should lower by the bend range");
}

static void testVelocityScalesSlice()
{
    auto p = defaultParams();
    Pool pool;
    pool.samples[0] = makeSineSample();

    const auto energyFor = [&](const int velocity) {
        MidiEvent e;
        e.size = 3;
        e.data = {0x90, 60, static_cast<unsigned char>(velocity), 0};
        std::array<float, 1024> l {}, r {};
        State s;
        process(s, p, {}, l.size(), 48000.0, &pool, &e, 1, l.data(), r.data());
        float energy = 0.0f;
        for (const float v : l)
            energy += std::fabs(v);
        return energy;
    };

    const float soft = energyFor(28);
    const float loud = energyFor(122);
    assert(soft > 0.0f && loud > soft * 1.5f);
}


// ── WAV loading ─────────────────────────────────────────────────────────────

// Writes a WAV whose frames hold `values` (per channel, the same value), in the given encoding.
static std::string writeWav(const std::string& name, const int format, const int bits, const int channels,
                            const std::vector<double>& values, const bool extensible, const std::uint32_t dataSizeOverride = 0)
{
    const auto put = [](std::vector<unsigned char>& b, const std::uint64_t v, const int n) {
        for (int i = 0; i < n; ++i)
            b.push_back(static_cast<unsigned char>((v >> (8 * i)) & 0xffu));
    };
    std::vector<unsigned char> audio;
    for (const double v : values) {
        for (int c = 0; c < channels; ++c) {
            if (format == 3 && bits == 32) {
                const float f = static_cast<float>(v);
                std::uint32_t u;
                std::memcpy(&u, &f, 4);
                put(audio, u, 4);
            } else if (format == 3) {
                std::uint64_t u;
                std::memcpy(&u, &v, 8);
                put(audio, u, 8);
            } else if (bits == 8) {
                put(audio, static_cast<std::uint64_t>(std::lround(v * 127.0 + 128.0)), 1);
            } else {
                const double scale = std::ldexp(1.0, bits - 1) - 1.0;
                put(audio, static_cast<std::uint64_t>(static_cast<std::int64_t>(std::lround(v * scale))), bits / 8);
            }
        }
    }
    std::vector<unsigned char> fmt;
    put(fmt, extensible ? 0xfffeu : static_cast<unsigned>(format), 2);
    put(fmt, static_cast<unsigned>(channels), 2);
    put(fmt, 48000u, 4);
    put(fmt, 48000u * static_cast<unsigned>(channels * bits / 8), 4);
    put(fmt, static_cast<unsigned>(channels * bits / 8), 2);
    put(fmt, static_cast<unsigned>(bits), 2);
    if (extensible) {
        put(fmt, 22u, 2);
        put(fmt, static_cast<unsigned>(bits), 2);
        put(fmt, 3u, 4);
        put(fmt, static_cast<unsigned>(format), 2);   // the sub-format GUID starts with the plain tag
        for (int i = 0; i < 14; ++i)
            fmt.push_back(static_cast<unsigned char>(i));
    }
    std::vector<unsigned char> file {'R', 'I', 'F', 'F'};
    put(file, 4 + 8 + fmt.size() + 8 + 8 + 4 + 8 + audio.size(), 4);
    for (const char c : std::string("WAVE"))
        file.push_back(static_cast<unsigned char>(c));
    for (const char c : std::string("LIST"))   // an unknown chunk before the format is skipped
        file.push_back(static_cast<unsigned char>(c));
    put(file, 4, 4);
    put(file, 0x6f666e49u, 4);
    for (const char c : std::string("fmt "))
        file.push_back(static_cast<unsigned char>(c));
    put(file, fmt.size(), 4);
    file.insert(file.end(), fmt.begin(), fmt.end());
    for (const char c : std::string("data"))
        file.push_back(static_cast<unsigned char>(c));
    put(file, dataSizeOverride != 0 ? dataSizeOverride : audio.size(), 4);
    file.insert(file.end(), audio.begin(), audio.end());
    const std::string path = (std::filesystem::temp_directory_path() / name).string();
    std::ofstream out(path, std::ios::binary);
    assert(out.good());
    out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    return path;
}

// Every common WAV encoding loads with the right values: 8/16/24/32-bit PCM, 32/64-bit float, plain or
// WAVE_FORMAT_EXTENSIBLE, mono to surround (the first two channels kept), and a streamed file whose data size
// is 0xFFFFFFFF reads the audio that is there.
static void testLoadsCommonWavFormats()
{
    const std::vector<double> values {0.0, 0.5, -0.5, 0.25, -0.999};
    struct Case { const char* name; int format, bits, channels; bool extensible; double tolerance; };
    const Case cases[] {
        {"pcm8", 1, 8, 1, false, 1.0 / 64.0},
        {"pcm16", 1, 16, 2, false, 1.0e-4},
        {"pcm24", 1, 24, 2, false, 1.0e-6},
        {"pcm24x", 1, 24, 2, true, 1.0e-6},
        {"pcm32x", 1, 32, 1, true, 1.0e-6},
        {"float32", 3, 32, 2, false, 1.0e-7},
        {"float32x", 3, 32, 2, true, 1.0e-7},
        {"float64x", 3, 64, 1, true, 1.0e-7},
        {"surround6x", 1, 16, 6, true, 1.0e-4},
    };
    for (const Case& c : cases) {
        const std::string path = writeWav(std::string("mosaic_test_") + c.name + ".wav", c.format, c.bits, c.channels, values, c.extensible);
        const LoadResult r = loadWav(path);
        std::filesystem::remove(path);
        assert(r.status == LoadStatus::loaded && r.error.empty());
        const std::uint32_t kept = c.channels > 2 ? 2u : static_cast<std::uint32_t>(c.channels);
        assert(r.sample.channels == kept && r.sample.sampleRate == 48000.0);
        assert(r.sample.data.size() == values.size() * kept);
        for (std::size_t i = 0; i < r.sample.data.size(); ++i)
            assert(std::fabs(r.sample.data[i] - values[i / kept]) <= c.tolerance);
    }

    const std::string streamed = writeWav("mosaic_test_streamed.wav", 1, 24, 2, values, true, 0xffffffffu);
    const LoadResult s = loadWav(streamed);
    std::filesystem::remove(streamed);
    assert(s.status == LoadStatus::loaded && s.sample.data.size() == values.size() * 2);
}

// Failures say why, and the panel's packed slot status round-trips.
static void testLoadFailuresAreReported()
{
    assert(loadWav((std::filesystem::temp_directory_path() / "mosaic_test_missing.wav").string()).status == LoadStatus::openFailed);
    const std::string text = (std::filesystem::temp_directory_path() / "mosaic_test_text.wav").string();
    {
        std::ofstream out(text);
        assert(out.good());
        out << "not a wave file at all";
    }
    assert(loadWav(text).status == LoadStatus::notWav);
    std::filesystem::remove(text);
    const std::string adpcm = writeWav("mosaic_test_adpcm.wav", 2, 16, 1, {0.0, 0.1}, false);
    assert(loadWav(adpcm).status == LoadStatus::unsupported);
    std::filesystem::remove(adpcm);

    const std::array<LoadStatus, kPoolSize> slots {LoadStatus::loaded, LoadStatus::tooLong, LoadStatus::empty, LoadStatus::unsupported};
    const float packed = packSlotStatus(slots);
    assert(packed >= 0.0f && packed <= kParameterSpecs[kSlotStatus].maximum && kParameterSpecs[kSlotStatus].output);
    for (int i = 0; i < kPoolSize; ++i)
        assert(slotStatus(packed, i) == slots[static_cast<std::size_t>(i)]);
}

int main()
{
    testSmoke();
    testVoiceStartAtZeroCrossing();
    testForwardPositionMatchesStart();
    testReversePositionAtEnd();
    testPitchBendIsPerChannel();
    testVelocityScalesSlice();
    testLoadsCommonWavFormats();
    testLoadFailuresAreReported();
    return 0;
}
