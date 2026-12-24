#pragma once

// Part of the C++ port of Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.

#include <array>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace downspout::sam::gecko {

// ── The numbers of the voice "man 3" ───────────────────────────────────────
//
// Geckospeach (third_party/geckospeach, by danbri) keeps its voice in data/man3.json and data/man3.bin, and the CMU
// Pronouncing Dictionary in data/words.txt. All three are embedded in the binary (cmake/EmbedFile.cmake) and read
// once, on first use, by model(). In the JSON file a part with "from" is a matrix of signed bytes in man3.bin, times
// a scale for each row (or column); Matrix holds those values as doubles, as geckospeach.js Speaker does.

struct Matrix {
    int rows = 0;
    int cols = 0;
    std::vector<double> values;  // rows * cols, one row after another
    std::vector<double> bias;    // rows, or empty
};

// The small networks of the timing part: two layers with a short cut (geckospeach.js answer()).
struct Net {
    Matrix first;
    Matrix second;
    Matrix last;
    Matrix direct;
};

struct VowelData {
    bool hasShape = false;          // the glides AW, AY, OY have only lengths
    std::array<double, 6> shape {}; // q0 q1 q2 q3 lipAp lipLen
    std::array<double, 6> late {};
    double seconds[2][3] {};        // [small word][stress]
};

struct Release {
    double depth = 0.0;
    double a = 0.0;
    double b = 0.0;
};

struct Dip {
    std::vector<int> contexts;
    Matrix values;  // 5 for each context
};

struct OutputSpec {
    std::string name;
    bool hasRange = false;
    double low = 0.0;
    double high = 0.0;
};

struct Wander {
    double walk = 0.0, white = 0.0, keep = 0.0, run = 0.0, start = 0.0, nStart = 0.0, end = 0.0, nEnd = 0.0;
};

struct Model {
    // voice
    int slices = 48;
    int places = 43;
    double returnPhase = 0.0;
    double humLevel = 0.0;
    double roomLevel = 0.0;
    double burst[2] {};
    std::array<double, 48> pulseBase {};
    std::array<std::array<double, 48>, 4> pulseShapes {};
    std::array<std::array<double, 4>, 9> pulseWeights {};
    std::array<double, 24> microphone {}, breath {}, hiss {}, room {};

    // mouth network
    std::map<std::string, std::array<double, 16>> phoneCodes;
    std::vector<OutputSpec> outputs;  // 29
    Matrix first, around, second, last;
    std::vector<double> planGain;
    double mouthPitch = 1.0;
    double mouthMid = 0.0;

    std::map<std::string, VowelData> vowels;

    // timing
    std::vector<Net> pause, pauseLength, length, pitch, melody;
    double melodyMiddle = 0.0;
    double melodyGain = 1.0;
    std::vector<std::array<double, 10>> ends;
    std::map<std::string, std::vector<double>> endShares;
    Wander wander;
    std::vector<int> exampleSentences;
    Matrix examplePitch;      // 4 for each example syllable
    Matrix exampleSignature;  // 2 for each example syllable (7-bit parts of a 14-bit pattern)
    double dipScale = 0.0;
    std::map<std::string, Dip> dips;

    std::map<std::string, std::map<std::string, Release>> releases;

    // "word SOUNDS +ending ..." lines in the order of the alphabet, ending with '\n'
    std::string_view dictionary;
};

// The voice, read on first use (thread-safe). Reading takes some tens of milliseconds: call it from a worker thread.
[[nodiscard]] const Model& model();

}  // namespace downspout::sam::gecko
