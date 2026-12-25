// Part of the C++ port of Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.

#include "gecko_core.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::sam::gecko {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kSqrt1_2 = 0.70710678118654752440;
constexpr double kSpeedOfSound = 35000.0;  // cm/s, in warm wet air
constexpr double kLoss = 0.999;            // what stays of a wave after one slice, without the friction of narrow places

constexpr std::size_t kMicrophoneTaps = 512;
constexpr std::size_t kBreathTaps = 256;
constexpr std::size_t kHissTaps = 128;
constexpr std::size_t kRoomTaps = 512;
constexpr std::size_t kBandTaps = 256;

// JavaScript's Math.round for the positive values used here.
[[nodiscard]] int roundJs(const double v) noexcept { return static_cast<int>(std::floor(v + 0.5)); }

// From 0 to 1 with a soft start and a soft end.
[[nodiscard]] double halfWave(const double u) noexcept
{
    return 0.5 - 0.5 * std::cos(kPi * std::max(0.0, std::min(1.0, u)));
}

// 1 at the place, 0 from `width` away.
[[nodiscard]] double nearTo(const double x, const double place, const double width) noexcept
{
    return 1.0 - halfWave(std::fabs(x - place) / width);
}

// Between slices with areas a and b: the part of a wave that turns round.
[[nodiscard]] double border(const double a, const double b) noexcept { return (a - b) / (a + b); }

[[nodiscard]] double angle(const double hz, const double fs) noexcept
{
    return (2.0 * kPi * std::min(hz, fs * 0.45)) / fs;
}

}  // namespace

// ── Filters ────────────────────────────────────────────────────────────────

std::array<double, 5> passFilter(const bool high, const double hz, const double fs) noexcept
{
    const double c = std::cos(angle(hz, fs));
    const double a = std::sin(angle(hz, fs)) / (2.0 * kSqrt1_2);
    const double b = high ? (1.0 + c) / 2.0 / (1.0 + a) : (1.0 - c) / 2.0 / (1.0 + a);
    return {b, (high ? -(1.0 + c) : 1.0 - c) / (1.0 + a), b, (-2.0 * c) / (1.0 + a), (1.0 - a) / (1.0 + a)};
}

std::array<double, 5> bandFilter(const double hz, const double width, const double fs) noexcept
{
    const double r = std::exp((-kPi * width) / fs);
    return {(1.0 - r * r) * 0.5, 0.0, 0.0, -2.0 * r * std::cos(angle(hz, fs)), r * r};
}

std::array<double, 5> peakFilter(const double hz, const double dB, const double fs) noexcept
{
    const double g = std::pow(10.0, dB / 40.0);
    const double a = std::sin(angle(hz, fs)) / (2.0 * 1.57998);  // 1.57998: how sharp the peak is (Q)
    const double c = (-2.0 * std::cos(angle(hz, fs))) / (1.0 + a / g);
    return {(1.0 + a * g) / (1.0 + a / g), c, (1.0 - a * g) / (1.0 + a / g), c, (1.0 - a / g) / (1.0 + a / g)};
}

void LongFilter::load(const std::vector<double>& h) noexcept
{
    const std::size_t n = std::min(h.size(), taps.size());
    std::copy_n(h.begin(), n, taps.begin());
    std::fill(taps.begin() + static_cast<std::ptrdiff_t>(n), taps.end(), 0.0);
}

void LongFilter::clear() noexcept
{
    std::fill(memory.begin(), memory.end(), 0.0);
    i = 0;
}

double LongFilter::run(const double x) noexcept
{
    const std::size_t n = taps.size();
    i = (i != 0 ? i : n) - 1;
    memory[i] = x;
    memory[i + n] = x;
    const double* h = taps.data();
    const double* z = memory.data() + i;
    double s = 0.0;
    for (std::size_t j = 0; j < n; j += 4)
        s += h[j] * z[j] + h[j + 1] * z[j + 1] + h[j + 2] * z[j + 2] + h[j + 3] * z[j + 3];
    return s;
}

// ── Set-up ─────────────────────────────────────────────────────────────────

void Synth::prepare(const double fs, const int slices)
{
    fs_ = fs;
    maxSlices_ = slices;
    buildTube(slices);  // the longest one: later ones fit in its memory

    breathColour_.prepare(kBreathTaps);
    breathBands_.prepare(kBandTaps);
    hissColour_.prepare(kHissTaps);
    microphone_.prepare(kMicrophoneTaps);
    roomColour_.prepare(kRoomTaps);

    breathLow_.set(bandFilter(2500.0, 3000.0, fs));
    breathHigh_.set(passFilter(true, 2000.0, fs));
    speed500Hz_ = 1.0 - std::exp((-2.0 * kPi * 500.0) / fs);
    top1_.set(passFilter(false, 8312.352, fs));
    top2_.set(passFilter(false, 8312.352, fs));
    skinSpeed_ = 1.0 - std::exp((-2.0 * kPi * 401.628) / fs);  // six times: at 200 Hz half of the power is left
}

void Synth::buildTube(const int n)
{
    n_ = n;
    slice_ = kSpeedOfSound / (2.0 * fs_);  // length of a slice, cm
    const auto row = [](std::vector<double>& v, const int size) { v.assign(static_cast<std::size_t>(size), 0.0); };
    for (auto* v : {&right_, &left_, &toRight_, &toLeft_, &root_, &turned_, &passed_, &loss_, &turnedFrom_,
                    &passedFrom_, &lossFrom_, &turnedBy_, &passedBy_, &lossBy_})
        row(*v, n + 1);

    const auto share = [n](const double x) { return roundJs(n * x); };
    nose_ = Joint {};
    nose_.at = share(0.4);
    const auto pocket = [&](Pocket& p, const int at, const int length) {
        p.at = at;
        p.i = 0;
        p.waves.assign(static_cast<std::size_t>(2 * length), 0.0);
        p.loss = std::pow(kLoss, 2 * length);
    };
    pocket(larynxPocket_, share(0.14), share(0.13));
    pocket(tonguePocket_, share(0.762035), share(0.238891));
    // A soft wall at each third border that has no other branch.
    walls_.clear();
    for (int i = 3; i < n; i += 3)
        if (i != nose_.at && i != larynxPocket_.at)
            walls_.push_back(i);
    while (std::find(walls_.begin(), walls_.end(), tonguePocket_.at) != walls_.end() || tonguePocket_.at == nose_.at)
        ++tonguePocket_.at;
    const int w = static_cast<int>(walls_.size());
    for (auto* v : {&wallArea_, &wallRoot_, &wallLeft_, &wallRight_, &wallShare_})
        row(*v, w);
    row(wallFrom_, 3 * w);
    row(wallBy_, 3 * w);
    row(wallIn_, 2 * w);
    row(wallOut_, 2 * w);
    // The wall is a mass (1.5 g/cm2) with friction (1000 dyn s/cm3): stiff for high sounds, soft for low ones.
    const double c = (fs_ * 1.5) / 1000.0;
    wall0_ = c / (1.0 + c);
    wall1_ = -c / (1.0 + c);
    wall2_ = (1.0 - c) / (1.0 + c);

    // The tongue bends the tube in six waves (q0 to q5, cm), less near the two ends.
    waves_.assign(static_cast<std::size_t>(n), Wave {});
    for (int i = 0; i < n; ++i) {
        const double u = ((i + 0.5) / n - 0.08) / (0.99 - 0.08);
        Wave& wave = waves_[static_cast<std::size_t>(i)];
        wave.taper = u > 0.0 && u < 1.0 ? std::min({1.0, 4.0 * u, 6.0 * (1.0 - u)}) : 0.0;
        for (int k = 0; k < 6; ++k)
            wave.w[k] = std::cos((k + 1) * kPi * u);
    }
    row(widths_, n);
    row(areas_, n);
    openness_.assign(static_cast<std::size_t>(n), 1.0);
    open_ = 0.0;

    // The nose: 0.64 of the length of the mouth, wide in the middle (areas in cm2).
    const int m = share(0.64);
    noseAreasAtRest_.assign(static_cast<std::size_t>(m), 0.0);
    for (int i = 0; i < m; ++i) {
        const double x = static_cast<double>(i) / m;
        const double width = std::min(1.9, x < 0.5 ? 0.4 + 1.6 * 2.0 * x : 0.5 + 1.5 * 2.0 * (1.0 - x));
        noseAreasAtRest_[static_cast<std::size_t>(i)] = width * width;
    }
    nostril_ = std::sqrt(noseAreasAtRest_[static_cast<std::size_t>(m - 1)]);
    for (auto* v : {&noseRight_, &noseLeft_, &noseTurned_, &nosePassed_, &noseLoss_, &noseAreas_})
        row(*v, m);
    resetTube();
}

void Synth::resetTube() noexcept
{
    half_ = 0;
    lipEcho_ = 0.0;
    for (auto* v : {&right_, &left_, &toRight_, &toLeft_, &root_, &turned_, &turnedFrom_, &passedFrom_, &lossFrom_,
                    &turnedBy_, &passedBy_, &lossBy_, &wallArea_, &wallRoot_, &wallLeft_, &wallRight_, &wallShare_,
                    &wallFrom_, &wallBy_, &wallIn_, &wallOut_, &noseRight_, &noseLeft_, &noseTurned_, &nosePassed_})
        std::fill(v->begin(), v->end(), 0.0);
    std::fill(passed_.begin(), passed_.end(), 1.0);
    std::fill(loss_.begin(), loss_.end(), kLoss);
    lipIn_[0] = lipIn_[1] = lipOut_[0] = lipOut_[1] = 0.0;
    for (Pocket* p : {&larynxPocket_, &tonguePocket_}) {
        std::fill(p->waves.begin(), p->waves.end(), 0.0);
        p->i = 0;
        p->a = p->b = p->c = p->share = 0.0;
    }
    nose_.a = nose_.b = nose_.c = nose_.share = 0.0;
    std::copy(noseAreasAtRest_.begin(), noseAreasAtRest_.end(), noseAreas_.begin());
    for (std::size_t i = 0; i < noseAreas_.size(); ++i)
        noseLoss_[i] = lossOf(noseAreas_[i]);
    for (int i = 2; i < static_cast<int>(noseAreas_.size()); ++i)
        noseBorder(i);
    noseArea_ = 0.0;
    lip0_ = lip1_ = lip2_ = 0.0;
}

void Synth::noseBorder(const int i) noexcept
{
    const auto u = static_cast<std::size_t>(i);
    const double k = border(noseAreas_[u - 1], noseAreas_[u]);
    noseTurned_[u] = k;
    nosePassed_[u] = std::sqrt(1.0 - k * k);
}

// What stays of a wave after one slice: friction at the walls is larger in a narrow tube.
double Synth::lossOf(const double area) const noexcept
{
    const double radius = std::max(0.05, std::sqrt(area / kPi));
    return kLoss * std::exp((-0.003 * slice_) / radius);
}

void Synth::start(const Score& score, const PulseView& pulses, const std::int64_t startSample, const Head& head) noexcept
{
    score_ = &score;
    pulses_ = pulses;
    const int slices = std::max(16, roundJs(score.slices * head.length));
    if (score.fs != fs_ || slices > maxSlices_ || score.steps < 2) {
        score_ = nullptr;  // prepared for another sample rate or a shorter head: silent
        return;
    }
    if (slices != n_)
        buildTube(slices);
    if (head.open != open_) {
        open_ = head.open;
        for (int i = 0; i < n_; ++i)
            openness_[static_cast<std::size_t>(i)] = std::exp(-open_ * std::cos(kPi * (i + 0.5) / n_));
    }
    sample_ = std::max<std::int64_t>(0, startSample) / kBlock * kBlock;
    seed_ = 7;
    stop_ = 0;
    folds_ = Folds {};
    gain_ = Gain {};
    resetTube();
    for (Biquad* b : {&breathLow_, &breathHigh_, &peak_, &top1_, &top2_})
        b->clear();
    peak_.set({1.0, 0.0, 0.0, 0.0, 0.0});
    breathColour_.load(score.filters.breath);
    breathBands_.load(score.filters.bands[0]);
    hissColour_.load(score.filters.hiss);
    microphone_.load(score.filters.microphone);
    roomColour_.load(score.filters.room);
    for (LongFilter* f : {&breathColour_, &breathBands_, &hissColour_, &microphone_, &roomColour_})
        f->clear();
    belowTop_ = below500Hz_ = lastRush_ = room_ = 0.0;
    std::fill(std::begin(skin_), std::end(skin_), 0.0);
    humLevel_ = 0.251638 * std::exp(score.humLevel);
    roomLevel_ = 0.002105 * std::exp(score.roomLevel);
}

// Noise from -1 to 1 (xorshift). The same start gives the same noise, so a text always sounds the same.
double Synth::random() noexcept
{
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return (static_cast<double>(seed_) / 4294967296.0) * 2.0 - 1.0;
}

// The value of a track at time t (s): on a straight line between two steps.
double Synth::valueAt(const Track track, const double t) const noexcept
{
    const std::vector<float>& v = score_->tracks[static_cast<std::size_t>(track)];
    const double u = std::max(0.0, t / kStep);
    const std::size_t i = std::min(v.size() - 2, static_cast<std::size_t>(std::floor(u)));
    const double f = std::min(1.0, u - static_cast<double>(i));
    return static_cast<double>(v[i]) * (1.0 - f) + static_cast<double>(v[i + 1]) * f;
}

// ── The core loop: one sample of sound ─────────────────────────────────────

double Synth::nextSample() noexcept
{
    if (score_ == nullptr || pulses_.count < 2)
        return 0.0;

    // 0. The mouth moves: a new aim each 32 samples (0.7 ms), and a small part of the way at each sample.
    const auto inBlock = static_cast<int>(sample_ % kBlock);
    if (inBlock == 0)
        nextShape();
    glide(static_cast<double>(inBlock + 1) / kBlock);

    // 1. The vocal folds open and close, about 100 times in a second. Each time, one pulse of pressure.
    const double pulse = foldPulse(static_cast<double>(sample_) / fs_);
    const double flow = folds_.flow;
    const double voiced = folds_.voiced;

    // 2. Breath: noise from the folds. It is stronger while they are open.
    const double open = 1.0 - voiced + voiced * (0.3 + 0.7 * flow);
    const double low = breathLow_.run(random() * open) * gain_.breathLow;
    const double high = breathHigh_.run(random() * open) * gain_.breathHigh;
    const double colouredBreath = breathColour_.run(low + high);
    const double throat = pulse + colouredBreath + breathBands_.run(random()) * open;

    // 3. Hiss: air that rushes through a narrow place, for S, F, T and similar sounds.
    belowTop_ += (random() * (1.0 - 0.25 * voiced * (1.0 - flow)) - belowTop_) * gain_.hissCorner;
    below500Hz_ += (belowTop_ - below500Hz_) * speed500Hz_;
    const double rush = belowTop_ - below500Hz_;
    const double rough = peak_.run((rush - lastRush_) * gain_.hissLevel);
    const double hiss = hissColour_.run(top2_.run(top1_.run(rough)));
    lastRush_ = rush;

    // 4. The tube. A wave needs half a sample for one slice, so there are two steps.
    double mouth = tubeStep(throat, hiss * gain_.hissInside, gain_.hissPlace);
    mouth += tubeStep(throat, 0.0, 0.0);

    // 5. A part of the pulse goes through the skin, as a dull hum. You hear it when the mouth is shut (B, D, G).
    double hum = pulse;
    for (double& s : skin_) {
        s += (hum - s) * skinSpeed_;
        hum = s;
    }

    // 6. What leaves the head, then the colour of the microphone and the quiet noise of a room.
    const double sound = 0.6 * ((mouth * 0.5 + hiss * gain_.hissOutside) * valve() + hum * humLevel_);
    room_ += (random() - room_) * 0.15;
    ++sample_;
    return microphone_.run(sound) + roomColour_.run(room_) * roomLevel_;
}

// The pulse at time t. Each period has its own shape: slack (breathy) or tight (sharp).
double Synth::foldPulse(const double t) noexcept
{
    const PulseView& p = pulses_;
    const std::size_t last = p.count - 1;
    while (folds_.period < last - 1 && p.times[folds_.period + 1] <= t)
        ++folds_.period;
    const std::size_t k = folds_.period;
    const double f = (t - p.times[k]) / (p.times[k + 1] - p.times[k]);  // place between two closings, 0 to 1
    const double part = std::max(0.0, std::min(1.0, f));

    // a pulse starts before its closing
    const double nearValue = std::max(0.0, std::min(static_cast<double>(last), std::floor(static_cast<double>(k) + f + 0.65)));
    const auto nearIndex = static_cast<std::size_t>(nearValue);
    if (static_cast<std::int64_t>(nearIndex) != folds_.shapeOf) {
        folds_.shapeOf = static_cast<std::int64_t>(nearIndex);
        // The model of Liljencrants and Fant, with one number: Rd = slackness, 0.3 (tight) to 2.7 (slack).
        const double Rd = std::min(2.7, std::max(0.3, static_cast<double>(p.slack[nearIndex])));
        const double Rk = 0.224 + 0.118 * Rd;
        const double Ra = std::max(0.002, (-0.01 + 0.048 * Rd) * score_->returnPhase);
        const double Rg = ((Rk / 4.0) * (0.5 + 1.2 * Rk)) / (0.11 * Rd - Ra * (0.5 + 1.2 * Rk));
        PulseShape& s = folds_.shape;
        s.opens = 1.0 / (2.0 * Rg);
        s.closes = s.opens + s.opens * Rk;
        s.fall = 1.0 / Ra;
        s.shift = std::exp(-s.fall * (1.0 - s.closes));
        // The growth of the open part, so that the sum over the period is zero.
        const double rest = ((1.0 / s.fall) * (s.shift - 1.0) + (1.0 - s.closes) * s.shift) / (1.0 - s.shift);
        s.turn = kPi / s.opens;
        const double sine = std::sin(s.turn * s.closes);
        const double area = (-kPi * sine * ((s.closes - s.opens) / 2.0 - rest)) / (s.opens * 2.0);
        s.growth = std::log(area > 0.02 ? area : 0.02) / (s.opens / 2.0 - s.closes);
        s.size = -1.0 / (sine * std::exp(s.growth * s.closes));
        folds_.size = std::exp(std::max(-12.0, std::min(3.0, static_cast<double>(p.level[nearIndex]))));
    }
    const PulseShape& s = folds_.shape;
    const double u = std::max(0.0, std::min(1.0, static_cast<double>(k) + f - nearValue + s.closes));
    folds_.flow = 0.0;
    if (u < s.opens) {
        const double v = std::sin((0.5 * kPi * u) / s.opens);
        folds_.flow = v * v;
    } else if (u < s.closes) {
        const double v = std::cos((0.5 * kPi * (u - s.opens)) / (s.closes - s.opens));
        folds_.flow = v * v;
    }

    const auto voicedAt = [&p](const std::size_t i) {
        return std::min(1.0, 5.0 * std::exp(static_cast<double>(p.level[i])));
    };
    folds_.voiced = voicedAt(k) * (1.0 - part) + voicedAt(k + 1) * part;
    const double shaped = u > s.closes ? (-std::exp(-s.fall * (u - s.closes)) + s.shift) / (1.0 - s.shift)
                                       : s.size * std::exp(s.growth * u) * std::sin(s.turn * u);
    return shaped * folds_.size + ownPulse(k, part);
}

// What the pulse of this voice has more than the model: five curves over one period, mixed anew for each pulse.
double Synth::ownPulse(const std::size_t k, const double part) const noexcept
{
    const double place = std::min(0.9999, part) * 256.0;
    const auto i = static_cast<std::size_t>(std::floor(place));
    const double u = place - static_cast<double>(i);
    double sum = 0.0;
    for (std::size_t j = 0; j < 5; ++j) {
        const double size = static_cast<double>(pulses_.weights[5 * k + j]) * (1.0 - part) +
                            static_cast<double>(pulses_.weights[5 * k + j + 5]) * part;
        const auto& shape = score_->pulseShapes[j];
        sum += size * (shape[i] * (1.0 - u) + shape[i + 1] * u);
    }
    return sum;
}

// Each 0.7 ms: the shape of the mouth at the end of the next block, and the loudness of the noises at its middle.
void Synth::nextShape() noexcept
{
    const Score& score = *score_;
    const double end = static_cast<double>(sample_ + kBlock) / fs_;
    const double nose = valueAt(tVelum, end);
    areasAt(end);
    setShape(areas_.data(), nose < 1e-4 ? 0.0 : nose, valueAt(tLat, end));

    const double middle = (static_cast<double>(sample_) + kBlock / 2.0) / fs_;
    const auto at = [this, middle](const Track track) { return valueAt(track, middle); };
    gain_.breathLow = std::exp(at(tAsp));
    gain_.breathHigh = std::exp(at(tHf));
    gain_.hissInside = std::exp(at(tFr));
    gain_.hissOutside = std::exp(at(tFout));
    gain_.hissPlace = std::max(1.0, std::min(static_cast<double>(n_ - 1), at(tPlace) * n_ - 0.5));
    const double corner = at(tFc);  // Hz
    gain_.hissCorner = 1.0 - std::exp((-2.0 * kPi * std::min(corner, fs_ * 0.45)) / fs_);
    gain_.hissLevel = std::pow(1e4 / corner, 0.85);
    peak_.set(peakFilter(at(tPk), at(tDb), fs_));

    std::vector<double>& taps = breathBands_.taps;
    std::fill(taps.begin(), taps.end(), 0.0);
    for (std::size_t k = 0; k < 5; ++k) {
        const double size = 0.5 * std::exp(at(static_cast<Track>(tN0 + static_cast<int>(k))));
        const std::vector<double>& band = score.filters.bands[k];
        for (std::size_t i = 0; i < taps.size(); ++i)
            taps[i] += size * band[i];
    }
}

// P, T, K, B, D, G, CH, JH: the mouth is shut for up to 40 ms, then opens in 1.5 ms. The first few ms are louder
// without voice (P: the burst), a little weaker with voice (B). 1 = open.
double Synth::valve() noexcept
{
    const std::vector<Stop>& stops = score_->stops;
    if (stops.empty())
        return 1.0;
    const double t = static_cast<double>(sample_) / fs_;
    while (stop_ < stops.size() - 1 && t >= stops[stop_ + 1].from)
        ++stop_;
    double size = 1.0;
    for (std::size_t k = stop_ > 0 ? stop_ - 1 : 0; k <= stop_ && k < stops.size(); ++k) {
        const Stop& s = stops[k];
        const double release = s.open - 0.00125;
        const double shut = std::max(s.from, release - 0.04);
        if (t < shut)
            continue;
        if (t < release + 0.00075) {
            const double down = halfWave((t - shut) / std::min(0.008, 0.5 * (release - shut)));
            const double up = halfWave((t - release + 0.00075) / 0.0015);
            size *= 1.0 - (1.0 - std::pow(10.0, -s.depth / 20.0)) * down * (1.0 - up);
        } else {
            size *= 1.0 + (std::exp(score_->burst[s.voiced]) - 1.0) * std::exp(-std::max(t - release, 0.0) / 0.004);
        }
    }
    return size;
}

// ── The mouth: from the places of the tongue and the lips to the width of each slice ──

// At time t. Places go from 0 (vocal folds) to 1 (lips). tip and body: how near the tongue is, 1 = it touches.
void Synth::areasAt(const double t) noexcept
{
    const int n = n_;
    const double q0 = valueAt(tQ0, t), q1 = valueAt(tQ1, t), q2 = valueAt(tQ2, t), q3 = valueAt(tQ3, t);
    const double q4 = valueAt(tQ4, t), q5 = valueAt(tQ5, t);
    const double lips = valueAt(tLipAp, t), lipLength = valueAt(tLipLen, t);
    const double tipPlace = valueAt(tTipPlace, t), tip = valueAt(tTipDeg, t);
    const double bodyPlace = valueAt(tBodyPlace, t), body = valueAt(tBodyDeg, t);
    for (int i = 0; i < n; ++i) {
        const double x = (i + 0.5) / n;
        double d = 1.7;  // cm, at rest
        if (x < 0.13)
            d = 0.5 + (x / 0.13) * 0.1;  // the larynx is narrow
        else if (x < 0.18)
            d = 0.6 + ((x - 0.13) / 0.05) * 1.1;
        const Wave& w = waves_[static_cast<std::size_t>(i)];
        d += (q0 * w.w[0] + q1 * w.w[1] + q2 * w.w[2] + q3 * w.w[3] + q4 * w.w[4] + q5 * w.w[5]) * w.taper;
        d = std::max(0.08, d * openness_[static_cast<std::size_t>(i)]);
        if (body > 0.0)
            d *= std::max(0.0, 1.0 - body * nearTo(x, bodyPlace, 0.11));
        if (tip > 0.0)
            d *= std::max(0.0, 1.0 - tip * nearTo(x, tipPlace, 0.06));
        // the part of this slice in the lips
        const double inLips = std::min(1.0, std::max(0.0, static_cast<double>(i + 1) / n - (1.0 - lipLength)) * n);
        d = d * (1.0 - inLips) + std::min(d, std::max(0.0, lips)) * inLips;
        widths_[static_cast<std::size_t>(i)] = d;
        areas_[static_cast<std::size_t>(i)] = d * d + 2.5e-5;
    }
}

// ── The tube ───────────────────────────────────────────────────────────────

// Between two shapes the borders, the losses and the walls move in straight lines: f = 0 to 1.
void Synth::glide(const double f) noexcept
{
    for (int i = 0; i < n_; ++i) {
        const auto u = static_cast<std::size_t>(i);
        turned_[u] = turnedFrom_[u] + turnedBy_[u] * f;
        passed_[u] = passedFrom_[u] + passedBy_[u] * f;
        loss_[u] = lossFrom_[u] + lossBy_[u] * f;
    }
    for (std::size_t j = 0, m = 0; j < wallArea_.size(); ++j, m += 3) {
        const double area = wallArea_[j] = wallFrom_[m] + wallBy_[m] * f;
        const double a = wallLeft_[j] = wallFrom_[m + 1] + wallBy_[m + 1] * f;
        const double b = wallRight_[j] = wallFrom_[m + 2] + wallBy_[m + 2] * f;
        wallRoot_[j] = std::sqrt(area);
        wallShare_[j] = 2.0 / (a * a + b * b + area);
    }
}

// A new shape: areas of the slices, of the way into the nose and of the pocket beside the tongue, all in cm2.
void Synth::setShape(const double* areas, const double noseArea, const double tongueArea) noexcept
{
    const int n = n_;
    const auto aim = [](const double now, std::vector<double>& from, std::vector<double>& by, const std::size_t i,
                        const double to) {
        from[i] = now;
        by[i] = to - now;
    };
    for (int i = 0; i < n; ++i) {
        const auto u = static_cast<std::size_t>(i);
        root_[u] = std::sqrt(areas[i]);
        aim(loss_[u], lossFrom_, lossBy_, u, lossOf(areas[i]));
        if (i == 0)
            continue;
        const double k = border(areas[i - 1], areas[i]);
        aim(turned_[u], turnedFrom_, turnedBy_, u, k);
        aim(passed_[u], passedFrom_, passedBy_, u, std::sqrt(1.0 - k * k));
    }
    for (std::size_t j = 0; j < walls_.size(); ++j) {
        const std::size_t m = 3 * j;
        const auto at = static_cast<std::size_t>(walls_[j]);
        const double around = 2.0 * std::sqrt(kPi * std::max(1.0, (areas[at - 1] + areas[at]) / 2.0));  // cm round the tube
        const double area = (0.7 * 1.14e-3 * kSpeedOfSound * around * 3.0 * slice_) / 1000.0;  // as if it was a tube
        aim(wallArea_[j], wallFrom_, wallBy_, m, area);
        aim(wallLeft_[j], wallFrom_, wallBy_, m + 1, root_[at - 1]);
        aim(wallRight_[j], wallFrom_, wallBy_, m + 2, root_[at]);
    }
    const auto join = [&](auto& j, const double area) {
        const auto at = static_cast<std::size_t>(j.at);
        j.a = root_[at - 1];
        j.b = root_[at];
        j.c = std::sqrt(area);
        j.share = 2.0 / (areas[at - 1] + areas[at] + area);
    };
    join(nose_, noseArea);
    join(larynxPocket_, 0.6);
    join(tonguePocket_, tongueArea);
    noseArea_ = noseAreas_[0] = noseArea;
    noseBorder(1);
    noseLoss_[0] = lossOf(std::max(noseArea, 0.05));

    // The air in front of the lips: a mass and a resistance side by side (Flanagan 1972).
    const double mass = (8.0 * std::sqrt(std::max(1e-4, areas[n - 1]))) / (3.0 * std::pow(kPi, 1.5) * kSpeedOfSound);
    const double resistance = 128.0 / (9.0 * kPi * kPi);
    const double k = 2.0 * fs_ * mass;
    const double d = k * (resistance + 1.0) + resistance;
    lip0_ = (k * (resistance - 1.0) - resistance) / d;
    lip1_ = (-k * (resistance - 1.0) - resistance) / d;
    lip2_ = (-k * (resistance + 1.0) + resistance) / d;
}

// A third way at border i: the pressure is equal in all three, so each gets back what makes that true.
double Synth::branch(const int i, const double a, const double b, const double c, const double share,
                     const double back) noexcept
{
    const auto u = static_cast<std::size_t>(i);
    const double before = right_[u - 1];
    const double after = left_[u];
    const double pressure = (a * before + b * after + c * back) * share;
    toRight_[u] = b * pressure - after;
    toLeft_[u] = a * pressure - before;
    return c * pressure - back;
}

// The two waves in slice i are right[i] and left[i]: pressure times the square root of the area. Every wave moves by
// one slice. throat: pressure from the folds. hiss: noise at a place in the tube.
double Synth::tubeStep(const double throat, const double hiss, const double place) noexcept
{
    const int n = n_;
    const auto un = static_cast<std::size_t>(n);

    // The hiss pushes forward and pulls back, at a place between two slices.
    const auto at = static_cast<std::size_t>(std::floor(place));
    const double part = place - static_cast<double>(at);
    const double push = root_[at] * 0.5 * hiss * (1.0 - part);
    const double push2 = part > 0.0 ? root_[at + 1] * 0.5 * hiss * part : 0.0;
    if (hiss != 0.0)
        left_[at] -= push;
    if (push2 != 0.0)
        left_[at + 1] -= push2;

    // The two ends: the vocal folds send 90 % back, the lips send back their echo of the last step.
    toRight_[0] = left_[0] * 0.9 + throat * root_[0];
    toLeft_[un] = lipEcho_;

    // Each border of two slices: a part of the wave passes and a part turns round. This loop makes the vowels.
    for (std::size_t i = 1; i < un; ++i) {
        toRight_[i] = passed_[i] * right_[i - 1] - turned_[i] * left_[i];
        toLeft_[i] = turned_[i] * right_[i - 1] + passed_[i] * left_[i];
    }

    // At some borders there is a third way. The soft walls of the mouth take a part of the low sounds:
    half_ ^= 1;  // filters look two steps back: their memory has one place for each half sample
    const auto half = static_cast<std::size_t>(half_);
    for (std::size_t j = 0; j < walls_.size(); ++j) {
        const std::size_t m = 2 * j + half;
        const double wave = branch(walls_[j], wallLeft_[j], wallRight_[j], wallRoot_[j], wallShare_[j], wallOut_[m]);
        wallOut_[m] = wall0_ * wave + wall1_ * wallIn_[m] - wall2_ * wallOut_[m];
        wallIn_[m] = wave;
    }
    // the nose (open for M, N and NG), a small pocket beside the larynx, and the pocket beside the tongue in an L.
    double intoNose = -noseLeft_[0];  // the nose is shut: all of its wave turns round
    if (noseArea_ > 1e-9)
        intoNose = joint(nose_, noseLeft_[0]);
    larynxPocket_.turn(joint(larynxPocket_, larynxPocket_.back()));
    tonguePocket_.turn(joint(tonguePocket_, tonguePocket_.back()));

    if (hiss != 0.0)
        toRight_[at] += push;
    if (push2 != 0.0)
        toRight_[at + 1] += push2;

    // Move, and lose a little to friction: more in a narrow slice.
    for (std::size_t i = 0; i < un; ++i) {
        right_[i] = toRight_[i] * loss_[i];
        left_[i] = toLeft_[i + 1] * loss_[i];
    }

    // The lips: low sounds turn back, high sounds leave. What leaves is what we hear.
    const double out = right_[un - 1];
    lipEcho_ = lip0_ * out + lip1_ * lipIn_[half] - lip2_ * lipOut_[half];
    lipIn_[half] = out;
    lipOut_[half] = lipEcho_;
    const double fromLips = (out - lipEcho_) * root_[un - 1] * 0.33;  // 0.33 and 3.85 are only levels
    return (fromLips + noseStep(intoNose)) * 3.85;
}

// The nose: a second tube. Only its first slice, the way in, changes its shape. The nostrils send 90 % back.
double Synth::noseStep(const double first) noexcept
{
    const std::size_t n = noseRight_.size();
    double coming = first;  // the wave that goes into slice i from the left
    for (std::size_t i = 0; i < n; ++i) {
        const double here = noseRight_[i];
        const double back = i + 1 < n ? noseTurned_[i + 1] * here + nosePassed_[i + 1] * noseLeft_[i + 1] : here * -0.9;
        const double next = i + 1 < n ? nosePassed_[i + 1] * here - noseTurned_[i + 1] * noseLeft_[i + 1] : 0.0;
        noseRight_[i] = coming * noseLoss_[i];
        noseLeft_[i] = back * noseLoss_[i];
        coming = next;
    }
    return noseRight_[n - 1] * 1.9 * nostril_ * 0.33 * 0.944273;  // 0.944273: level of the nose
}

}  // namespace downspout::sam::gecko
