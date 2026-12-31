#include "nodal_engine.hpp"

#include "nodal_denormals.hpp"
#include "nodal_vec4.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace downspout::nodal {
namespace {

constexpr double kTau = 6.28318530717958647692;
constexpr float kQuiet = 1.0e-7f;              // -140 dB: a mode this small may stop
constexpr double kReferenceForce = 0.75;

[[nodiscard]] float decibels(const float db) { return db <= -39.99f ? 0.0f : std::pow(10.0f, db / 20.0f); }

[[nodiscard]] float noise(std::uint32_t& state)
{
    state ^= state << 13; state ^= state >> 17; state ^= state << 5;
    return static_cast<float>(static_cast<std::int32_t>(state)) * (1.0f / 2147483648.0f);
}

// Straight up to 0.8, then bends so that nothing passes 1.
[[nodiscard]] float ceiling(const float x)
{
    const float a = std::fabs(x);
    if (a <= 0.8f) return x;
    const float over = (a - 0.8f) / 0.2f;
    return std::copysign(0.8f + 0.2f * over / (1.0f + over), x);
}

constexpr int kRestoreWrites = 40;                       // no hand moves this many controls within one block
}  // namespace

Engine::Engine() { values_ = defaultValues(); }

double Engine::chance() { return 0.5 + 0.5 * static_cast<double>(noise(random_)); }

void Engine::prepare(const double sampleRate)
{
    rate_ = std::clamp(sampleRate, 8000.0, 768000.0);
    prepareTables();
    room_.prepare(rate_);
    prepared_ = true;
    for (int p = 0; p < kPieces; ++p) rebuild(p);
    reset();
}

void Engine::reset()
{
    for (int p = 0; p < kPieces; ++p) {
        Bank& b = banks_[static_cast<std::size_t>(p)];
        b.re.fill(0.0f);
        b.im.fill(0.0f);
        b.push = {};
        b.awake.fill(false);
        b.hold.fill(1.0f);
        b.stretch = 0.0;
        b.open = b.openTarget = p == kHat ? 0.0 : 1.0;
        b.activity = b.buzz = 0.0f;
        b.wire = {};
        b.lastSpot = control(p, kSpot);
        b.lastAngle = 0.6f;
        b.nextPush = 0;
        b.asleep = true;
        b.held = b.damped = false;
        b.noise = 0x9E3779B9u + 2654435761u * static_cast<std::uint32_t>(p + 1);
        b.noiseAbove = b.noise ^ 0x5BD1E995u;
        airNow_[static_cast<std::size_t>(p)].fill(0.0f);
        airBefore_[static_cast<std::size_t>(p)].fill(0.0f);
        b.gainL = b.gainR = -1.0f;                          // taken straight from the controls at the first tick
    }
    if (prepared_) { room_.set(global(kRoomSize), global(kWalls)); room_.reset(); }
    meter_ = {};
    placeCc_ = {{-1.0f, -1.0f, -1.0f}};
    pedal_ = -1.0f;
    volume_ = decibels(global(kVolume));
    random_ = 0x1234567u;
    phase_ = buildWait_ = nextBuild_ = 0;
}

void Engine::setParameter(const int index, const float v)
{
    if (index < 0 || index >= kInputCount) return;
    writes_.fetch_add(1, std::memory_order_relaxed);
    if (index < kValueCount) {
        const float next = clampValue(valueSpec(index), v);
        float& now = values_[static_cast<std::size_t>(index)];
        if (now == next) return;
        now = next;
        if (index < kGlobalStart) {
            const int c = index % kPieceParams, p = index / kPieceParams;
            const bool shapes = c != kSpot && c != kLevel && c != kPan && c != kNote && !(isSkin(p) ? c == kDrop || c == kWires : c == kOpen || c == kBloom || c == kRivets);
            if (shapes) banks_[static_cast<std::size_t>(p)].dirty = true;
        }
        return;
    }
    if (index < kStrikeStart) { panel_[static_cast<std::size_t>(index - kPanelStart)] = std::isfinite(v) ? v : 0.0f; return; }
    requests_[static_cast<std::size_t>(index - kStrikeStart)].set(v);
}

float Engine::parameter(const int index) const
{
    if (index < 0 || index >= kParameterCount) return 0.0f;
    if (index < kValueCount) return value(index);
    if (index < kStrikeStart) return panel_[static_cast<std::size_t>(index - kPanelStart)];
    if (index < kInputCount) return requests_[static_cast<std::size_t>(index - kStrikeStart)].value();
    const int s = index - kStatusStart;
    if (s < kStatusSpot) return banks_[static_cast<std::size_t>(s)].activity;
    if (s < kStatusAngle) return banks_[static_cast<std::size_t>(s - kStatusSpot)].lastSpot;
    if (s < kStatusMeterL) return banks_[static_cast<std::size_t>(s - kStatusAngle)].lastAngle;
    if (s <= kStatusMeterR) return meter_[static_cast<std::size_t>(s - kStatusMeterL)];
    return static_cast<float>(banks_[kHat].open);
}

int Engine::awakeModes() const
{
    int n = 0;
    for (const Bank& b : banks_)
        if (!b.asleep) n += kLanes * static_cast<int>(std::count(b.awake.begin(), b.awake.end(), true));
    return n;
}

void Engine::rebuild(const int piece)
{
    Bank& b = banks_[static_cast<std::size_t>(piece)];
    const int before = b.model.count;
    buildModel(piece, values_.data() + pieceIndex(piece, 0), rate_, b.model);
    for (int i = 0; i < b.model.count; ++i) {
        const auto s = static_cast<std::size_t>(i);
        const double w = kTau * b.model.hz[s] / rate_, r = std::exp(-b.model.fade[s] / rate_);
        b.omega[s] = static_cast<float>(w);
        b.cosine[s] = static_cast<float>(r * std::cos(w));
        b.sine[s] = static_cast<float>(r * std::sin(w));
    }
    for (int i = b.model.count; i < before; ++i) b.re[static_cast<std::size_t>(i)] = b.im[static_cast<std::size_t>(i)] = 0.0f;
    for (int c = 0; c < kMaxModes / kLanes; ++c) {
        const auto s = static_cast<std::size_t>(c);
        if (c * kLanes >= b.model.count) b.awake[s] = false;
        b.hasAir[s] = false;
        for (int l = 0; l < kLanes; ++l) b.hasAir[s] = b.hasAir[s] || b.model.air[static_cast<std::size_t>(c * kLanes + l)] != 0.0f;
    }
    // A push that is under way has gains for the old shape; it is over within milliseconds, so it keeps them.
    b.dirty = false;
}

void Engine::strike(const int piece, const double spot, const double angle, const double force)
{
    Bank& b = banks_[static_cast<std::size_t>(piece)];
    if (b.dirty) rebuild(piece);
    // Two hits can overlap. A third takes the slot that is nearer its end.
    int slot = b.nextPush;
    if (b.push[static_cast<std::size_t>(slot)].left > b.push[static_cast<std::size_t>(1 - slot)].left) slot = 1 - slot;
    b.nextPush = 1 - slot;
    const double f = std::clamp(force, 0.0, 1.5);
    const Contact contact = contactOf(piece, control(piece, kBeater), f);
    strikeAt(piece, b.model, spot, angle, contact.patch, b.gains[static_cast<std::size_t>(slot)].data());
    Push& push = b.push[static_cast<std::size_t>(slot)];
    push.length = push.left = std::max(2, static_cast<int>(contact.seconds * rate_ + 0.5));
    push.touch = std::max(2, static_cast<int>(contact.seconds * kTouchLength * rate_ + 0.5));
    const double total = std::pow(f / kReferenceForce, 1.5) * 2.0;
    push.height = static_cast<float>((1.0 - kFirstTouch) * total / push.length);
    push.touchHeight = static_cast<float>(kFirstTouch * total / push.touch);
    b.lastSpot = static_cast<float>(spot);
    b.lastAngle = static_cast<float>(angle);
    b.asleep = false;
}

NoteTarget Engine::targetOf(const int note) const
{
    const bool general = global(kNoteMap) < 0.5f;
    for (int p = 0; p < kPieces; ++p) {
        if (static_cast<int>(control(p, kNote)) != note) continue;
        if (p == kHat && general && note == 42) return {p, Touch::Closed};
        return {p, Touch::Spot};
    }
    if (!general) return {};
    switch (note) {
    case 35: case 36: return {kKick, Touch::Spot};
    case 38: return {kSnare, Touch::Spot};
    case 40: return {kSnare, Touch::Rim};
    case 37: return {kSnare, Touch::SideStick};
    case 48: return {kTom1, Touch::Spot};
    case 50: return {kTom1, Touch::Rim};
    case 45: case 47: return {kTom2, Touch::Spot};
    case 41: case 43: return {kFloor, Touch::Spot};
    case 42: return {kHat, Touch::Closed};
    case 22: return {kHat, Touch::ClosedEdge};
    case 44: return {kHat, Touch::Foot};
    case 46: return {kHat, Touch::OpenHat};
    case 26: return {kHat, Touch::OpenEdge};
    case 49: case 57: return {kCrash, Touch::Spot};
    case 51: return {kRide, Touch::Spot};
    case 53: return {kRide, Touch::Bell};
    case 59: return {kRide, Touch::Edge};
    case 52: case 55: return {kSpare, Touch::Spot};
    default: return {};
    }
}

void Engine::playNote(const int note, const float velocity)
{
    const NoteTarget target = targetOf(note);
    if (target.piece < 0) return;
    const int p = target.piece;
    Bank& b = banks_[static_cast<std::size_t>(p)];
    double spot = control(p, kSpot);
    const float place = p == kSnare ? placeCc_[0] : p == kRide ? placeCc_[1] : p == kTom1 || p == kTom2 || p == kFloor ? placeCc_[2] : -1.0f;
    if (place >= 0.0f) spot += (0.95 - spot) * place;
    const double dynamics = global(kDynamics);
    double force = kReferenceForce + (velocity - kReferenceForce) * dynamics;

    switch (target.touch) {
    case Touch::Rim: case Touch::SideStick: spot = 1.0; break;
    case Touch::Bell: spot = 0.10; break;
    case Touch::Edge: case Touch::ClosedEdge: case Touch::OpenEdge: spot = 0.98; break;
    default: break;
    }
    if (target.touch == Touch::SideStick) force *= 0.55;
    if (p == kHat && pedal_ < 0.0f) {
        switch (target.touch) {
        case Touch::Closed: case Touch::ClosedEdge: case Touch::Foot: b.openTarget = 0.0; break;
        default: b.openTarget = control(p, kOpen); break;
        }
    }
    if (target.touch == Touch::Foot) force *= 0.5;

    const double wander = global(kWander);
    double angle = 0.6;
    if (wander > 0.0) {
        spot += 0.35 * wander * (chance() - 0.5) * 2.0;
        angle += 6.0 * wander * (chance() - 0.5);
        force *= 1.0 + 0.25 * wander * (chance() - 0.5);
        if (target.touch != Touch::Rim && target.touch != Touch::SideStick) spot = std::min(spot, 0.99);
    }
    strike(p, std::clamp(std::fabs(spot), 0.0, 1.0), angle, force);
    if (target.touch == Touch::SideStick) b.damped = true;
    else if (p == kSnare) b.damped = false;
}

void Engine::handle(const MidiMessage& m)
{
    const int kind = m.status & 0xF0;
    if (kind == 0x90 && m.data2 > 0) { playNote(m.data1 & 127, static_cast<float>(m.data2 & 127) / 127.0f); return; }
    if (kind == 0xA0) {
        // Electronic kits send this while a hand holds the cymbal.
        const NoteTarget target = targetOf(m.data1 & 127);
        if (target.piece >= 0) banks_[static_cast<std::size_t>(target.piece)].held = m.data2 >= 48;
        return;
    }
    if (kind != 0xB0) return;
    const float amount = static_cast<float>(m.data2 & 127) / 127.0f;
    switch (m.data1) {
    case 4:                                                     // hi-hat pedal: 127 is down
        if (pedal_ < 0.0f && m.data2 == 0) break;               // a pedal that has never moved is not there
        pedal_ = amount;
        banks_[kHat].openTarget = 1.0 - static_cast<double>(amount);
        break;
    case 16: placeCc_[0] = amount; break;
    case 17: placeCc_[1] = amount; break;
    case 18: placeCc_[2] = amount; break;
    case 120: case 123:
        for (Bank& b : banks_) { b.re.fill(0.0f); b.im.fill(0.0f); b.push = {}; b.buzz = 0.0f; b.awake.fill(false); }
        room_.reset();
        break;
    default: break;
    }
}

// What the others sound like from this piece, kept within bounds.
float Engine::heard(const int piece, const int at) const
{
    float x = 0.0f;
    for (int p = 0; p < kPieces; ++p)
        if (p != piece) x += airBefore_[static_cast<std::size_t>(p)][static_cast<std::size_t>(at)];
    return x / (1.0f + std::fabs(x));
}

// Once every kBlock samples, counted from reset, whatever sizes of buffer the host sends.
void Engine::tick()
{
    std::swap(airNow_, airBefore_);
    for (auto& a : airNow_) a.fill(0.0f);
    room_.set(global(kRoomSize), global(kWalls));

    if (buildWait_ > 0) --buildWait_;
    else
        for (int n = 0; n < kPieces; ++n) {
            const int p = (nextBuild_ + n) % kPieces;
            if (!banks_[static_cast<std::size_t>(p)].dirty) continue;
            rebuild(p);
            nextBuild_ = (p + 1) % kPieces;
            buildWait_ = 2;                                     // one piece at a time, so a new kit is not one long block
            break;
        }

    const double seconds = kBlock / rate_;
    // Is there anything for a skin to answer? Decided here so that the size of the host's buffers cannot matter.
    for (int p = 0; p < kSkins; ++p) {
        Bank& b = banks_[static_cast<std::size_t>(p)];
        float most = 0.0f;
        for (int n = 0; n < kBlock; ++n) most = std::max(most, std::fabs(heard(p, n)));
        b.hears = global(kRingTogether) > 0.0f && most > 1.0e-5f;
        if (b.hears) b.asleep = false;
    }
    for (int p = 0; p < kPieces; ++p) {
        Bank& b = banks_[static_cast<std::size_t>(p)];
        const float level = decibels(control(p, kLevel)), pan = control(p, kPan);
        const float l = level * std::min(1.0f, 1.0f - pan), r = level * std::min(1.0f, 1.0f + pan);
        if (b.gainL < 0.0f) { b.gainL = l; b.gainR = r; }
        b.gainL += 0.12f * (l - b.gainL);
        b.gainR += 0.12f * (r - b.gainR);
        if (p == kHat) { if (pedal_ < 0.0f && global(kNoteMap) > 0.5f) b.openTarget = control(p, kOpen); }
        else b.openTarget = isSkin(p) ? 1.0 : control(p, kOpen);
        b.open += (b.openTarget - b.open) * (1.0 - std::exp(-seconds / 0.006));

        if (b.asleep) { b.activity = 0.0f; continue; }

        // Rest every group of modes that has died away, and add up what is left.
        double energy = 0.0, stretch = 0.0;
        const bool pushed = b.push[0].left > 0 || b.push[1].left > 0;
        bool any = pushed || b.hears || b.buzz > 1.0e-6f;
        const int groups = b.model.count / kLanes;
        for (int c = 0; c < groups; ++c) {
            const auto g = static_cast<std::size_t>(c);
            if (!b.awake[g]) continue;
            float top = 0.0f, sum = 0.0f, pull = 0.0f;
            for (int i = c * kLanes; i < (c + 1) * kLanes; ++i) {
                const auto s = static_cast<std::size_t>(i);
                const float q = b.re[s] * b.re[s] + b.im[s] * b.im[s];
                const float out = std::fabs(b.model.left[s]) + std::fabs(b.model.right[s]);
                top = std::max(top, std::max(q * out * out, q * b.model.motion[s] * b.model.motion[s]));
                sum += q * out * out;
                pull += q * b.model.motion[s] * b.model.motion[s];
            }
            energy += sum;
            stretch += pull;
            if (top < kQuiet * kQuiet && !pushed) {
                b.awake[g] = false;
                for (int i = c * kLanes; i < (c + 1) * kLanes; ++i) b.re[static_cast<std::size_t>(i)] = b.im[static_cast<std::size_t>(i)] = 0.0f;
            } else any = true;
        }
        b.activity = static_cast<float>(std::sqrt(energy));
        b.asleep = !any;

        double extra[kTiers] = {0.0, 0.0, 0.0};
        if (b.held) for (double& e : extra) e += isSkin(p) ? 30.0 : 45.0;
        if (b.damped) for (double& e : extra) e += 90.0;
        if (isSkin(p)) {
            // A skin that swings is pulled tighter, so a hard hit starts sharp and falls to its note.
            const double drop = control(p, kDrop), want = 1.1 * drop * drop * stretch / (1.0 + 0.7 * stretch);
            b.stretch += (want - b.stretch) * (1.0 - std::exp(-seconds / 0.002));
        } else {
            const double shut = std::pow(1.0 - b.open, 3.0);    // the other cymbal, or a hand, takes the sound away
            extra[0] += 34.0 * shut; extra[1] += 40.0 * shut; extra[2] += 46.0 * shut;
        }
        for (int t = 0; t < kTiers; ++t) b.hold[static_cast<std::size_t>(t)] = static_cast<float>(std::exp(-extra[t] / rate_));
    }
    volume_ += 0.12f * (decibels(global(kVolume)) - volume_);
    const float fall = static_cast<float>(std::exp(-seconds / 0.25));
    meter_[0] *= fall;
    meter_[1] *= fall;
}

// Eight damped rotations side by side, in two groups of four so that one can start while the other is still being worked.
// The rows of left, right and motion hold four partial sums for each sample; total() adds them up.
template <int Feeds>
void Engine::ringChunk(Bank& b, const int first, const int frames, const Feed* feeds, const float stretch, const float hold, float* left, float* right, float* motion)
{
    constexpr int kGroups = kLanes / 4;
    Vec4 re[kGroups], im[kGroups], c[kGroups], s[kGroups], wl[kGroups], wr[kGroups], wm[kGroups], g[Feeds > 0 ? Feeds : 1][kGroups];
    for (int k = 0; k < kGroups; ++k) {
        const auto i = static_cast<std::size_t>(first + 4 * k);
        re[k] = load(&b.re[i]);
        im[k] = load(&b.im[i]);
        // Turn a little further each sample when the piece is pulled tighter. The angle is small, so a short series does.
        const Vec4 d = load(&b.omega[i]) * all(stretch), d2 = d * d;
        const Vec4 turnC = all(1.0f) - d2 * (all(0.5f) - d2 * all(1.0f / 24.0f)), turnS = d * (all(1.0f) - d2 * all(1.0f / 6.0f));
        const Vec4 cosine = load(&b.cosine[i]), sine = load(&b.sine[i]);
        c[k] = all(hold) * (cosine * turnC - sine * turnS);
        s[k] = all(hold) * (sine * turnC + cosine * turnS);
        wl[k] = load(&b.model.left[i]);
        wr[k] = load(&b.model.right[i]);
        wm[k] = load(&b.model.motion[i]);
        for (int f = 0; f < Feeds; ++f) g[f][k] = load(feeds[f].gain + i);
    }
    for (int n = 0; n < frames; ++n) {
        Vec4 sumL = load(left + 4 * n), sumR = load(right + 4 * n), sumM = load(motion + 4 * n);
        for (int k = 0; k < kGroups; ++k) {
            Vec4 a = re[k] * c[k] - im[k] * s[k];
            im[k] = re[k] * s[k] + im[k] * c[k];
            for (int f = 0; f < Feeds; ++f) a = a + g[f][k] * all(feeds[f].signal[n]);
            re[k] = a;
            sumL = sumL + a * wl[k];
            sumR = sumR + a * wr[k];
            sumM = sumM + im[k] * wm[k];
        }
        store(left + 4 * n, sumL);
        store(right + 4 * n, sumR);
        store(motion + 4 * n, sumM);
    }
    for (int k = 0; k < kGroups; ++k) {
        const auto i = static_cast<std::size_t>(first + 4 * k);
        store(&b.re[i], re[k]);
        store(&b.im[i], im[k]);
    }
}

void Engine::ringRange(Bank& b, const int first, const int last, const int frames, const Feed* feeds, const int feedCount, const int airFeed,
                       const float stretch, const float hold, float* left, float* right, float* motion)
{
    for (int i = first; i < last; i += kLanes) {
        const auto g = static_cast<std::size_t>(i / kLanes);
        // The air reaches only the lowest patterns; its feed is always the last one.
        const int count = airFeed >= 0 && !b.hasAir[g] ? feedCount - 1 : feedCount;
        if (count > 0) b.awake[g] = true;
        if (!b.awake[g]) continue;
        switch (count) {
        case 0: ringChunk<0>(b, i, frames, feeds, stretch, hold, left, right, motion); break;
        case 1: ringChunk<1>(b, i, frames, feeds, stretch, hold, left, right, motion); break;
        case 2: ringChunk<2>(b, i, frames, feeds, stretch, hold, left, right, motion); break;
        default: ringChunk<3>(b, i, frames, feeds, stretch, hold, left, right, motion); break;
        }
    }
}

void Engine::renderPiece(const int piece, const int phase, const int frames, float* left, float* right)
{
    Bank& b = banks_[static_cast<std::size_t>(piece)];
    alignas(32) std::array<std::array<float, kBlock>, 2> force;
    alignas(32) std::array<float, kBlock> air, climb;
    std::array<Feed, 3> feeds {};
    int pushes = 0;

    // What the others sound like from here, one block late: a quarter of a metre through the air.
    const bool airy = isSkin(piece) && b.hears;
    if (airy)
        for (int n = 0; n < frames; ++n) air[static_cast<std::size_t>(n)] = 0.8f * global(kRingTogether) * heard(piece, phase + n);
    if (b.asleep) return;

    for (int k = 0; k < 2; ++k) {
        Push& push = b.push[static_cast<std::size_t>(k)];
        if (push.left <= 0) continue;
        auto& f = force[static_cast<std::size_t>(k)];
        for (int n = 0; n < frames; ++n) {
            const int at = push.length - push.left;
            if (push.left > 0) {
                const float s = std::sin(3.14159265f * (static_cast<float>(at) + 0.5f) / static_cast<float>(push.length));
                f[static_cast<std::size_t>(n)] = push.height * s * s;
                if (at < push.touch) {
                    const float t = std::sin(3.14159265f * (static_cast<float>(at) + 0.5f) / static_cast<float>(push.touch));
                    f[static_cast<std::size_t>(n)] += push.touchHeight * t * t;
                }
                --push.left;
            } else f[static_cast<std::size_t>(n)] = 0.0f;
        }
        feeds[static_cast<std::size_t>(pushes++)] = {b.gains[static_cast<std::size_t>(k)].data(), f.data()};
    }

    alignas(32) std::array<float, kBlock * 4> sumL {}, sumR {}, sumM {};
    const auto total = [frames](const std::array<float, kBlock * 4>& from, float* to) {
        for (int n = 0; n < frames; ++n) {
            float x = 0.0f;
            for (int l = 0; l < 4; ++l) x += from[static_cast<std::size_t>(n * 4 + l)];
            to[n] = x;
        }
    };
    alignas(32) std::array<float, kBlock> motion;

    if (isSkin(piece)) {
        int count = pushes, airFeed = -1;
        if (airy) { airFeed = count; feeds[static_cast<std::size_t>(count++)] = {b.model.air.data(), air.data()}; }
        ringRange(b, 0, b.model.count, frames, feeds.data(), count, airFeed, static_cast<float>(b.stretch), b.hold[0], sumL.data(), sumR.data(), sumM.data());
        total(sumL, left);
        total(sumR, right);
        const float wires = control(piece, kWires);
        if (wires > 0.0f || b.buzz > 1.0e-6f) {
            // The wires lie on the lower head and rattle for as long as it moves enough to throw them.
            total(sumM, motion.data());
            const float rise = static_cast<float>(1.0 - std::exp(-1.0 / (0.0008 * rate_)));
            const float fall = static_cast<float>(1.0 - std::exp(-1.0 / ((0.045 + 0.05 * wires) * rate_)));
            const float low = static_cast<float>(1.0 - std::exp(-kTau * 1300.0 / rate_)), high = static_cast<float>(1.0 - std::exp(-kTau * std::min(6000.0, 0.4 * rate_) / rate_));
            for (int n = 0; n < frames; ++n) {
                const float move = std::fabs(motion[static_cast<std::size_t>(n)]);
                b.buzz += (move > b.buzz ? rise : fall) * (move - b.buzz);
                const float thrown = std::max(0.0f, b.buzz - 0.004f);
                const float loud = 0.62f * wires * thrown / std::sqrt(thrown + 0.12f) * (0.55f + 0.45f * std::min(1.0f, move / (b.buzz + 1.0e-6f)));
                const auto hiss = [&](std::array<float, 3>& f) {
                    f[0] += high * (noise(b.noise) - f[0]);
                    f[1] += high * (f[0] - f[1]);
                    f[2] += low * (f[1] - f[2]);
                    return f[1] - f[2];
                };
                const float both = hiss(b.wire[0]), side = hiss(b.wire[1]);
                left[n] += loud * (both + 0.6f * side);
                right[n] += loud * (both - 0.6f * side);
            }
        }
        return;
    }

    // A metal's energy climbs: what the low modes do together bends the plate, and that shakes the ones above.
    const float bloom = control(piece, kBloom) * std::sqrt(control(piece, kBloom)), rivets = control(piece, kRivets);
    const float open = static_cast<float>(b.open), gap = 0.03f + 0.9f * open * open;
    const float scale = static_cast<float>(48000.0 / rate_);
    // Each step up has its own noise, so that cutting a block in two leaves the order of the draws alone.
    const auto lift = [&](const std::array<float, kBlock * 4>& from, std::uint32_t& random) {
        total(from, motion.data());
        for (int n = 0; n < frames; ++n) {
            const float u = motion[static_cast<std::size_t>(n)], size = std::fabs(u);
            float x = bloom * u * u * u / (1.0f + 0.6f * u * u) * (0.026f + 0.017f * noise(random));   // driven hard, a plate turns chaotic
            if (open < 0.98f && size > gap) x += 0.016f * std::copysign(std::min(size - gap, 1.0f), u) * (0.4f + 0.6f * noise(random));
            if (rivets > 0.0f && size > 0.003f) x += 0.012f * rivets * noise(random) * size / std::sqrt(size + 0.05f);
            climb[static_cast<std::size_t>(n)] = scale * x;
        }
    };
    for (int t = 0; t < kTiers; ++t) {
        const auto s = static_cast<std::size_t>(t);
        int count = pushes;
        std::array<float, kBlock * 4> own {};
        if (t > 0) feeds[static_cast<std::size_t>(count++)] = {b.model.drive.data(), climb.data()};
        ringRange(b, b.model.tier[s], b.model.tier[s + 1], frames, feeds.data(), count, -1, 0.0f, b.hold[s], sumL.data(), sumR.data(), own.data());
        if (t + 1 < kTiers) lift(own, t == 0 ? b.noise : b.noiseAbove);
    }
    total(sumL, left);
    total(sumR, right);
}

void Engine::process(float* left, float* right, const std::uint32_t frames, const MidiMessage* midi, const int midiCount)
{
    const NoDenormals guard;
    if (!prepared_) { std::fill(left, left + frames, 0.0f); std::fill(right, right + frames, 0.0f); return; }
    // A project restored into a running plugin brings its old counts along with every setting. Those are not hits.
    if (writes_.exchange(0, std::memory_order_relaxed) > kRestoreWrites) restoring_ = 0.15;
    const bool pressed = restoring_ <= 0.0;
    restoring_ -= frames / rate_;
    for (int p = 0; p < kPieces; ++p)
        if (requests_[static_cast<std::size_t>(p)].take() && pressed) {
            if (p == kHat && pedal_ < 0.0f) banks_[kHat].openTarget = control(kHat, kOpen);
            banks_[static_cast<std::size_t>(p)].damped = false;
            strike(p, std::clamp(panel_[kPanelSpot], 0.0f, 1.0f), panel_[kPanelAngle], std::clamp(panel_[kPanelForce], 0.05f, 1.0f));
        }
    if (requests_[kPieces].take() && pressed) handle({0, 0xB0, 120, 0});

    int next = 0;
    for (std::uint32_t at = 0; at < frames;) {
        while (next < midiCount && midi[next].frame <= at) handle(midi[next++]);
        if (phase_ == 0) tick();
        std::uint32_t n = std::min<std::uint32_t>(frames - at, static_cast<std::uint32_t>(kBlock - phase_));
        if (next < midiCount) n = std::min(n, std::max<std::uint32_t>(1, midi[next].frame - at));
        const int count = static_cast<int>(n);

        alignas(32) std::array<float, kBlock> l, r, mixL {}, mixR {}, mono;
        const float mics = global(kMics), width = global(kWidth), room = global(kRoomMix);
        const float close = std::cos(1.5707963f * mics), over = 1.5f * std::sin(1.5707963f * mics);
        for (int p = 0; p < kPieces; ++p) {
            Bank& b = banks_[static_cast<std::size_t>(p)];
            l.fill(0.0f);
            r.fill(0.0f);
            renderPiece(p, phase_, count, l.data(), r.data());
            if (b.asleep) continue;
            const float gainL = b.gainL * close, gainR = b.gainR * close, level = 0.5f * (b.gainL + b.gainR);
            for (int i = 0; i < count; ++i) {
                const auto s = static_cast<std::size_t>(i);
                const float mid = 0.5f * (l[s] + r[s]), side = 0.5f * width * (l[s] - r[s]);
                mixL[s] += gainL * (mid + side);
                mixR[s] += gainR * (mid - side);
                airNow_[static_cast<std::size_t>(p)][static_cast<std::size_t>(phase_ + i)] = mid;
                mono[s] = level * l[s];
            }
            room_.add(p, mono.data(), count);
        }
        room_.finish(mixL.data(), mixR.data(), count, over, 0.9f * room);
        for (int i = 0; i < count; ++i) {
            const auto s = static_cast<std::size_t>(i);
            const float a = ceiling(volume_ * mixL[s]), c = ceiling(volume_ * mixR[s]);
            left[at + static_cast<std::uint32_t>(i)] = a;
            right[at + static_cast<std::uint32_t>(i)] = c;
            meter_[0] = std::max(meter_[0], std::fabs(a));
            meter_[1] = std::max(meter_[1], std::fabs(c));
        }
        at += n;
        phase_ = (phase_ + count) % kBlock;
    }
}

}  // namespace downspout::nodal
