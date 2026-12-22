#pragma once
#include "paddy_params.hpp"
#include <complex>
#include <cstdint>
#include <vector>

namespace paddy {
struct Stereo {
    double l = 0, r = 0;
    void add(Stereo x, double gain = 1) {
        l += x.l * gain;
        r += x.r * gain;
    }
};

struct Partial {
    double hz, damping;
};
inline constexpr std::array<Partial, 10> bell {{
    {1487.6, 2}, {1490.8, 2}, {2891.8, 3}, {2898.1, 2}, {3593.8, 4},
    {3594.0, 4}, {4854.4, 2}, {4855.9, 3}, {6048.2, 3}, {6060.8, 3}
}};
inline double weight(unsigned i, float decay)
{
    return bell[i].hz * bell[i].damping / (1487.6 * 2) * 100 / decay;
}
inline double envelope(double fraction, double w)
{
    return std::exp(-std::log(1000.) * fraction * w);
}

class Engine {
public:
    void prepare(double sampleRate);
    void reset();
    void set(unsigned i, float v);
    float get(unsigned i) const { return patch[i]; }
    void midi(int status, int key, int velocity);
    void render(float* left, float* right, unsigned frames);
    void audition();

private:
    struct Mode {
        std::complex<double> wave, step, crest;
        double level = 0, attackFactor = 1, decayFactor = 1, rate = 1;
        Stereo gain;
    };
    struct Voice {
        std::array<Mode, 10> modes{};
        std::uint64_t serial = 0;
        int channel = 0, key = 0;
        bool down = false, held = false, fading = false;
        int64_t time = 0, rise = 0, ring = 0;
        double fade = 1, fadeFactor = 1, magnitude = 0;
        double accent = 0, filter = 0, dc = 0, cutoff = 0;
        void damp(double seconds, double sr);
        Stereo tick(double sr, double width);
    };
    struct Delay {
        std::vector<double> data;
        unsigned index = 0;
        double low = 0, feedback = 0;
    };
    void start(int channel, int key, int velocity, bool held);
    void updateRoom();
    Stereo room(Stereo dry);
    Patch patch = defaults();
    std::array<Voice, 16> voices{}, tails{};
    std::array<Delay, 8> lines{};
    std::array<bool, 16> pedal{};
    std::uint64_t sequence = 0;
    double sr = 48000, smoothing = 0, width = 0, mix = 0, gain = 0, targetGain = 0;
    double damping = 0, peak = 0;
};
} // namespace paddy
