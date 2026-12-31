#include "nodal_room.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::nodal {
namespace {
constexpr double kSoundSpeed = 343.0;
// No two lengths share a short common multiple; the average is 1.
constexpr std::array<double, 8> kRatios {{0.612, 0.727, 0.846, 0.937, 1.043, 1.151, 1.279, 1.405}};
constexpr double kLongest = 0.20;      // seconds of delay any line or path can need
}

void Room::prepare(const double sampleRate)
{
    rate_ = sampleRate;
    std::size_t n = 1;
    while (n < static_cast<std::size_t>(kLongest * rate_) + 64) n <<= 1;
    mask_ = lineMask_ = n - 1;
    scatterL_.assign(n, 0.0f);
    scatterR_.assign(n, 0.0f);
    send_.assign(n, 0.0f);
    lines_.assign(kLines, std::vector<float>(n, 0.0f));
    size_ = walls_ = -1.0f;
    reset();
}

void Room::reset()
{
    std::fill(scatterL_.begin(), scatterL_.end(), 0.0f);
    std::fill(scatterR_.begin(), scatterR_.end(), 0.0f);
    std::fill(send_.begin(), send_.end(), 0.0f);
    for (auto& line : lines_) std::fill(line.begin(), line.end(), 0.0f);
    dull_.fill(0.0f);
    write_.fill(0);
    length_ = target_;
    at_ = 0;
}

void Room::set(const float size, const float walls)
{
    if (size == size_ && walls == walls_) return;
    const bool first = size_ < 0.0f;
    size_ = size;
    walls_ = walls;
    const double w = size, d = 1.2 * size, h = std::clamp(1.6 + 0.25 * size, 2.0, 12.0);
    const double volume = w * d * h, surface = 2.0 * (w * d + w * h + d * h);
    const double soak = 0.45 * std::pow(0.09, static_cast<double>(walls));         // blankets to bare concrete
    seconds_ = std::clamp(0.161 * volume / (surface * soak + 0.004 * volume), 0.08, 9.0);
    const double bounce = std::sqrt(1.0 - soak);
    const double mean = std::clamp(4.0 * volume / surface / kSoundSpeed, 0.004, 0.13);
    for (int i = 0; i < kLines; ++i) {
        const auto s = static_cast<std::size_t>(i);
        target_[s] = std::min(mean * kRatios[s], kLongest * 0.95) * rate_;
        back_[s] = static_cast<float>(std::pow(10.0, -3.0 * target_[s] / rate_ / seconds_));
    }
    if (first) length_ = target_;
    dullness_ = static_cast<float>(1.0 - std::exp(-2.0 * 3.14159265 * (2500.0 + 7500.0 * walls) / rate_));

    // The drummer sits a third of the way in.
    const std::array<std::array<double, 2>, 2> mics {{{{-0.75, 0.3}}, {{0.75, 0.3}}}};
    const double x0 = -0.5 * w, x1 = 0.5 * w, y0 = -std::min(1.6, d / 3.0), y1 = d + y0;
    const double nearest = 0.6;
    for (int p = 0; p < kPieces; ++p) {
        const Place& at = kPlaces[static_cast<std::size_t>(p)];
        const double x = std::clamp(at.x, x0 + 0.05, x1 - 0.05), y = std::clamp(at.y, y0 + 0.05, y1 - 0.05);
        const std::array<std::array<double, 2>, kPaths> from {{{{x, y}}, {{2.0 * x0 - x, y}}, {{2.0 * x1 - x, y}}, {{x, 2.0 * y0 - y}}, {{x, 2.0 * y1 - y}}}};
        for (int k = 0; k < kPaths; ++k)
            for (int c = 0; c < 2; ++c) {
                const double distance = std::sqrt(std::pow(mics[static_cast<std::size_t>(c)][0] - from[static_cast<std::size_t>(k)][0], 2.0) + std::pow(mics[static_cast<std::size_t>(c)][1] - from[static_cast<std::size_t>(k)][1], 2.0) + std::pow(1.95 - at.z, 2.0));
                Path& path = paths_[static_cast<std::size_t>(p)][static_cast<std::size_t>(k)];
                path.delay[c] = static_cast<int>(std::min((distance - nearest) / kSoundSpeed, kLongest * 0.95) * rate_ + 0.5);
                if (path.delay[c] < 0) path.delay[c] = 0;
                path.gain[c] = static_cast<float>((k == 0 ? 1.0 : bounce) / std::max(nearest, distance));
            }
    }
}

void Room::add(const int piece, const float* sound, const int frames)
{
    for (const Path& path : paths_[static_cast<std::size_t>(piece)]) {
        const std::size_t l = at_ + static_cast<std::size_t>(path.delay[0]), r = at_ + static_cast<std::size_t>(path.delay[1]);
        for (int i = 0; i < frames; ++i) {
            scatterL_[(l + static_cast<std::size_t>(i)) & mask_] += path.gain[0] * sound[i];
            scatterR_[(r + static_cast<std::size_t>(i)) & mask_] += path.gain[1] * sound[i];
        }
    }
    for (int i = 0; i < frames; ++i) send_[(at_ + static_cast<std::size_t>(i)) & mask_] += sound[i];
}

void Room::finish(float* left, float* right, const int frames, const float overheadGain, const float tailGain)
{
    for (int i = 0; i < frames; ++i) {
        const std::size_t at = (at_ + static_cast<std::size_t>(i)) & mask_;
        const float l = scatterL_[at], r = scatterR_[at], in = send_[at];
        scatterL_[at] = scatterR_[at] = send_[at] = 0.0f;

        std::array<float, kLines> out;
        float sum = 0.0f;
        for (int n = 0; n < kLines; ++n) {
            const auto s = static_cast<std::size_t>(n);
            length_[s] += 0.0004 * (target_[s] - length_[s]);
            const double back = length_[s];
            const auto whole = static_cast<std::size_t>(back);
            const float part = static_cast<float>(back - static_cast<double>(whole));
            const std::vector<float>& line = lines_[s];
            const float a = line[(write_[s] - whole) & lineMask_], b = line[(write_[s] - whole - 1) & lineMask_];
            dull_[s] += dullness_ * (a + part * (b - a) - dull_[s]);
            out[s] = dull_[s];
            sum += out[s];
        }
        sum *= 2.0f / static_cast<float>(kLines);
        for (int n = 0; n < kLines; ++n) {
            const auto s = static_cast<std::size_t>(n);
            const float feed = (n & 1) != 0 ? 0.6f * l + 0.25f * in : 0.6f * r + 0.25f * in;
            lines_[s][write_[s]] = (out[s] - sum) * back_[s] + ((n & 2) != 0 ? -feed : feed);
            write_[s] = (write_[s] + 1) & lineMask_;
        }
        left[i] += overheadGain * l + tailGain * (out[0] - out[2] + out[4] - out[6]);
        right[i] += overheadGain * r + tailGain * (out[1] - out[3] + out[5] - out[7]);
    }
    at_ = (at_ + static_cast<std::size_t>(frames)) & mask_;
}

}  // namespace downspout::nodal
