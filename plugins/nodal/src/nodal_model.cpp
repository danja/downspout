#include "nodal_model.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

// Written from the textbook physics: a round membrane loaded by air (Fletcher and Rossing, The Physics of Musical
// Instruments, chapters 3, 18 and 20), potential flow between two heads, and a thin free plate stiffened by its curve.
// docs/design.md gives the formulas and says which numbers are measured, which are published and which are chosen.

namespace downspout::nodal {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTau = 2.0 * kPi;
constexpr double kAirDensity = 1.2, kSoundSpeed = 343.0;
constexpr double kSkinMass = 0.32;                 // kg/m2, a single-ply drum head
constexpr double kKettleMass = 0.262;              // the thinner ones that kettledrums wear
constexpr double kPlateSpeed = 3620.0;             // m/s in bronze: sqrt(E / (density (1 - nu^2)))
constexpr double kShellSpeed = 3410.0;             // the same without Poisson's ratio
constexpr double kSkinReach = 36.0;                // skin patterns are kept up to this Bessel zero
constexpr int kStickModes = 40;
constexpr int kExactPlateModes = 296;              // above this the plate's patterns are drawn by chance, as dense as real ones
constexpr double kClimb[kTiers] = {0.0, 0.35, 1.45};   // how strongly a tier answers; set by comparing crashes with recordings
constexpr double kReferenceSpot = 0.35, kReferenceForce = 0.75;

[[nodiscard]] double sq(const double x) { return x * x; }

// A fixed number between 0 and 1 for each pair of integers, so every model comes out the same each time.
[[nodiscard]] double chance(const std::uint32_t a, const std::uint32_t b)
{
    std::uint32_t h = a * 0x9E3779B1u + b * 0x85EBCA77u + 0x27D4EB2Fu;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return (static_cast<double>(h) + 0.5) / 4294967296.0;
}
[[nodiscard]] double bell(const std::uint32_t a, const std::uint32_t b)
{
    return std::sqrt(-2.0 * std::log(chance(a, b))) * std::cos(kTau * chance(a, b + 7919u));
}

// J_m(x) by downward recurrence.
double besselSlow(const int order, const double x)
{
    if (x < 1.0e-9) return order == 0 ? 1.0 : 0.0;
    const int top = std::max(order, static_cast<int>(x));
    int k = 2 * ((top + 20 + static_cast<int>(std::sqrt(50.0 * (top + 1)))) / 2);
    double above = 0.0, here = 1.0e-300, sum = 0.0, wanted = 0.0;
    for (; k > 0; --k) {
        const double below = 2.0 * k / x * here - above;
        above = here;
        here = below;
        if (k - 1 == order) wanted = here;
        if ((k - 1) % 2 == 0) sum += (k == 1 ? 1.0 : 2.0) * here;
        if (std::fabs(here) > 1.0e200) { here *= 1.0e-200; above *= 1.0e-200; sum *= 1.0e-200; wanted *= 1.0e-200; }
    }
    return wanted / sum;
}

// How the air around a pattern moves with it. Outside, `outside` times what an endless skin would drag along. Inside, the
// shell's walls allow only patterns of their own; `walls` are their wave numbers times the radius, `share` how much of the
// skin's motion each one takes, and `piston` the part that just pumps the air up and down (rings only).
struct AirLoad { double outside = 1.0, piston = 0.0; int count = 0; std::array<double, 6> walls {}, share {}; };

AirLoad airLoad(const int m, const double zero, const double slope)
{
    AirLoad a;
    a.piston = m == 0 ? 4.0 / (zero * zero) : 0.0;
    if (zero > 16.0) {                                  // fine patterns do not notice the walls
        a.count = 1;
        a.walls[0] = zero;
        a.share[0] = 1.0 - a.piston;
        return a;
    }
    // Air that cannot be squeezed, over a skin set in a wide board: 2 z^3 times the integral of (J_m(x) / (z^2 - x^2))^2.
    double sum = 0.0;
    constexpr double step = 0.05;
    for (double x = 0.5 * step; x < 60.0; x += step) {
        const double d = zero * zero - x * x;
        sum += step * sq(std::fabs(d) < 0.06 * zero ? slope / (2.0 * zero) : besselSlow(m, x) / d);
    }
    a.outside = 2.0 * zero * zero * zero * sum;
    // The walls' own patterns have no sideways flow at the wall: zeros of the derivative of J_m.
    const auto flow = [m](const double x) { return m == 0 ? -besselSlow(1, x) : besselSlow(m - 1, x) - m / x * besselSlow(m, x); };
    std::array<std::array<double, 2>, 24> found {};
    int n = 0;
    for (double x = std::max(0.5, 0.9 * m); x < zero + 20.0 && n < 24; x += 0.1) {
        double low = x, high = x + 0.1, atLow = flow(low);
        if (atLow * flow(high) >= 0.0) continue;
        for (int i = 0; i < 40; ++i) {
            const double middle = 0.5 * (low + high), value = flow(middle);
            if (atLow * value <= 0.0) high = middle; else { low = middle; atLow = value; }
        }
        found[static_cast<std::size_t>(n++)] = {4.0 * sq(zero / (zero * zero - low * low)) / (1.0 - sq(m / low)), low};
    }
    std::sort(found.begin(), found.begin() + n, [](const auto& p, const auto& q) { return p[0] > q[0]; });
    a.count = std::min<int>(n, static_cast<int>(a.walls.size()));
    double total = 1.0e-12;
    for (int i = 0; i < a.count; ++i) total += found[static_cast<std::size_t>(i)][0];
    for (int i = 0; i < a.count; ++i) {
        a.share[static_cast<std::size_t>(i)] = found[static_cast<std::size_t>(i)][0] * (1.0 - a.piston) / total;   // the few left out are spread over these
        a.walls[static_cast<std::size_t>(i)] = found[static_cast<std::size_t>(i)][1];
    }
    return a;
}

constexpr int kTableOrders = 42;
constexpr double kTableStep = 0.04, kTableEnd = 44.0;

struct SkinMode { int across, rings; double zero, slope; AirLoad air; };      // slope: J_(m+1) at the zero
struct PlateMode { int across, rings; bool twin; double number; };

struct Tables {
    std::vector<float> bessel;
    int columns = 0;
    std::vector<SkinMode> skin;
    std::vector<PlateMode> plate;

    Tables()
    {
        columns = static_cast<int>(kTableEnd / kTableStep) + 2;
        bessel.resize(static_cast<std::size_t>(kTableOrders * columns));
        for (int m = 0; m < kTableOrders; ++m)
            for (int i = 0; i < columns; ++i)
                bessel[static_cast<std::size_t>(m * columns + i)] = static_cast<float>(besselSlow(m, i * kTableStep));

        for (int m = 0; m < kTableOrders - 1; ++m) {
            int rings = 0;
            for (double x = std::max(0.5, 1.0 * m); x < kSkinReach; x += 0.1) {
                double low = x, high = x + 0.1, atLow = besselSlow(m, low);
                if (atLow * besselSlow(m, high) >= 0.0) continue;
                for (int i = 0; i < 48; ++i) {
                    const double middle = 0.5 * (low + high), value = besselSlow(m, middle);
                    if (atLow * value <= 0.0) high = middle; else { low = middle; atLow = value; }
                }
                const double slope = besselSlow(m + 1, low);
                skin.push_back({m, ++rings, low, slope, airLoad(m, low, slope)});
            }
        }
        std::sort(skin.begin(), skin.end(), [](const SkinMode& a, const SkinMode& b) { return a.zero < b.zero; });

        for (int m = 0; m < 60; ++m)
            for (int n = m < 2 ? 1 : 0; n < 30; ++n) {
                const double number = plateNumber(m, n);
                if (number > 60.0) break;
                plate.push_back({m, n, false, number});
                if (m > 0) plate.push_back({m, n, true, number});
            }
        std::stable_sort(plate.begin(), plate.end(), [](const PlateMode& a, const PlateMode& b) { return a.number < b.number; });
        plate.resize(kExactPlateModes);
    }
};

const Tables& tables()
{
    static const Tables t;
    return t;
}

// The force of a hit, seen from a mode at f: a rounded push lasting `seconds`, with the sharper first touch in front.
double push(const double f, const double seconds)
{
    const auto one = [&](const double x) { return 1.0 / (1.0 + sq(1.3 * x) + sq(sq(0.95 * x))); };
    return (1.0 - kFirstTouch) * one(f * seconds) + kFirstTouch * one(f * seconds * kTouchLength);
}

// The ear hears little below 40 Hz; used only to keep one size about as loud as another.
double heard(const double f) { return f * f / (f * f + 90.0 * 90.0); }

void clear(Model& m)
{
    m.hz.fill(0.0f); m.fade.fill(1000.0f); m.left.fill(0.0f); m.right.fill(0.0f); m.motion.fill(0.0f); m.air.fill(0.0f);
    m.drive.fill(0.0f); m.unit.fill(0.0f); m.order.fill(0.0f); m.axis.fill(0.0f);
    m.across.fill(0); m.rings.fill(0); m.twin.fill(0); m.node.fill(kNodes - 1); m.stick.fill(0);
}

int skinNode(const int across, const int rings)
{
    for (int i = 0; i < kNodes - 1; ++i)
        if (kSkinNodes[static_cast<std::size_t>(i)][0] == across && kSkinNodes[static_cast<std::size_t>(i)][1] == rings) return i;
    return kNodes - 1;
}

// Brings a hit of the reference force and place to a set loudness, and its motion to 1.
void level(const int piece, const float beater, Model& model, const double loudness)
{
    std::array<float, kMaxModes> gains;
    const Contact contact = contactOf(piece, beater, kReferenceForce);
    strikeAt(piece, model, isSkin(piece) ? kReferenceSpot : 0.75, 0.6, contact.patch, gains.data());
    double sound = 0.0, motion = 0.0;
    for (int i = 0; i < model.count; ++i) {
        const auto s = static_cast<std::size_t>(i);
        const double q = gains[s] * push(model.hz[s], contact.seconds);
        sound += sq(q) * (sq(model.left[s]) + sq(model.right[s])) * heard(model.hz[s]);
        motion += sq(q * model.motion[s]);
    }
    const double fit = loudness / std::sqrt(sound + 1.0e-30);
    const double still = 1.0 / (std::sqrt(motion + 1.0e-30) * fit);
    for (int i = 0; i < model.count; ++i) {
        model.unit[static_cast<std::size_t>(i)] *= static_cast<float>(fit);
        model.motion[static_cast<std::size_t>(i)] *= static_cast<float>(still);
    }
}

void buildSkin(const int piece, const float* v, const double rate, Model& M)
{
    const double a = v[kSize] / 200.0, L = v[kDepth] / 100.0, area = kPi * a * a;
    const double tension = v[kTension], lower = tension * v[kLowerHead];
    const Shell shell = static_cast<Shell>(static_cast<int>(v[kShell]));
    const double muffle = v[kDamping], ring = v[kRing];
    const double top = std::min(16000.0, 0.40 * rate);
    const auto seed = static_cast<std::uint32_t>(piece + 1);

    int slot = 0, best = -1;
    const auto add = [&](const SkinMode& s, const double omega, const double u1, const double u2, const double mass, const bool noted) {
        const double f = omega / kTau, k = s.zero / a, k0 = omega / kSoundSpeed;
        // Sound carried away. The head moves a volume of air (rings only); lines across cancel it, less so when the piece
        // is large beside the wave. A second head moving the same way cancels it too, and so does an open back.
        double source = u1;
        if (shell == Shell::TwoHeads) source = std::fabs(u1 - u2) + std::fabs(u1 + u2) * std::min(1.0, 0.5 * k0 * L);
        if (shell == Shell::Open) source = u1 * k0 * (L + 0.6 * a) / std::sqrt(1.0 + sq(k0 * (L + 0.6 * a)));
        const double lines = std::pow(std::min(1.0, k0 * a / (s.across + 1.0)), 2.0 * s.across);
        const double small = kAirDensity * sq(omega) * area * 4.0 / sq(s.zero) / (8.0 * kPi * kSoundSpeed) * sq(source) * lines;
        const double most = 0.35 * kAirDensity * kSoundSpeed / mass;
        const double carried = small * most / (small + most);
        const double lost = 1.2 + 0.034 * f / (1.0 + f / 2500.0) + sq(muffle) * (30.0 + 0.10 * f / (1.0 + f / 5000.0)) + (s.across == 0 && s.rings == 1 ? 1.5 : 0.0);
        for (int twin = 0; twin < (s.across > 0 ? 2 : 1); ++twin) {
            if (slot >= kMaxSkinModes - kStickModes) return;
            const auto i = static_cast<std::size_t>(slot++);
            const std::uint32_t name = static_cast<std::uint32_t>(s.across * 64 + s.rings);
            const double split = s.across > 0 ? (twin != 0 ? -1.0 : 1.0) * (0.0008 + 0.0022 * chance(name, seed)) : 0.0;
            const double hz = f * (1.0 + split);
            M.across[i] = static_cast<std::int16_t>(s.across);
            M.rings[i] = static_cast<std::int16_t>(s.rings);
            M.twin[i] = static_cast<std::uint8_t>(twin);
            M.order[i] = static_cast<float>(s.zero);
            M.axis[i] = static_cast<float>(kTau * chance(name, seed + 100u));
            M.node[i] = static_cast<std::uint8_t>(skinNode(s.across, s.rings));
            M.fade[i] = static_cast<float>((carried + lost) / ring);
            const double norm = area * sq(s.slope) * (s.across > 0 ? 0.5 : 1.0);
            const bool fits = hz < top;
            M.hz[i] = static_cast<float>(fits ? hz : top);
            M.unit[i] = static_cast<float>(fits ? u1 / norm : 0.0);
            // Two microphones over opposite sides near the rim, a hand's width up, and what the room gets.
            const double close = 2.4 * u1 * omega / k * std::exp(-0.085 * k) * besselJ(s.across, 0.72 * s.zero);
            const double far = 0.035 * std::sqrt(carried * mass * norm / area) * std::sqrt(omega) * (besselJ(s.across, 0.72 * s.zero) < 0.0 ? -1.0 : 1.0);
            const auto side = [&](const double angle) {
                const double around = s.across * (angle - M.axis[i]) - (twin != 0 ? 0.5 * kPi : 0.0);
                return (close * std::cos(around) + far * (s.across > 0 ? std::cos(around * 0.5 + 0.4) : 1.0)) * v[kNode1 + M.node[i]];
            };
            M.left[i] = static_cast<float>(side(-0.5));
            M.right[i] = static_cast<float>(side(0.5));
            M.motion[i] = static_cast<float>(1.0 / s.zero);                 // how far it swings; the low patterns do most of it
            M.air[i] = static_cast<float>(s.across < 3 && s.rings < 3 && noted ? 1.0 : 0.0);
            if (best < 0 && noted && s.rings == 1 && s.across == (shell == Shell::Kettle ? 1 : 0)) best = static_cast<int>(i);
        }
    };

    for (const SkinMode& s : tables().skin) {
        const double k = s.zero / a;
        const double stiff = tension * k * k, stiff2 = lower * k * k;
        const double weight = shell == Shell::Kettle ? kKettleMass : kSkinMass;
        const double chase = std::min(0.8, stiff / weight / sq(k * kSoundSpeed));        // near the speed of sound the air piles up
        const double outside = kAirDensity / k * s.air.outside / std::sqrt(1.0 - chase);
        // Air pumped in and out of a closed shell acts as a spring, on rings only.
        const double spring = s.across == 0 ? kAirDensity * sq(kSoundSpeed) / L * s.air.piston : 0.0;
        double own = 0.0, shared = 0.0, open = kAirDensity * (L + 0.6 * a) * s.air.piston;
        for (int i = 0; i < s.air.count; ++i) {
            const double wall = s.air.walls[static_cast<std::size_t>(i)] / a, wl = std::min(20.0, wall * L);
            const double mass = kAirDensity / wall * s.air.share[static_cast<std::size_t>(i)];
            own += mass / std::tanh(wl);
            shared -= mass / std::sinh(wl);
            open += mass * std::tanh(wl);
        }
        own += kAirDensity * L / 3.0 * s.air.piston;
        shared += kAirDensity * L / 6.0 * s.air.piston;
        if (shell == Shell::TwoHeads) {
            const double m1 = weight + outside + own, m12 = shared;
            const double k1 = stiff + spring, k2 = stiff2 + spring, k12 = -spring;
            const double A = m1 * m1 - m12 * m12, B = m1 * (k1 + k2) - 2.0 * m12 * k12, C = k1 * k2 - k12 * k12;
            const double root = std::sqrt(std::max(0.0, B * B - 4.0 * A * C));
            const bool joined = s.zero < 9.0;                          // above this each head minds its own business
            // Order by how much the struck head takes part, so that a slot keeps its meaning as the tuning moves.
            for (int i = 0; i < (joined ? 2 : 1); ++i) {
                const double squared = (i == 0 ? B - root : B + root) / (2.0 * A);
                double u1 = k2 - squared * m1, u2 = -(k12 - squared * m12);
                const double v1 = -(k12 - squared * m12), v2 = k1 - squared * m1;
                if (std::hypot(v1, v2) > std::hypot(u1, u2)) { u1 = v1; u2 = v2; }
                const double mass = m1 * (u1 * u1 + u2 * u2) + 2.0 * m12 * u1 * u2;
                const double g = 1.0 / std::sqrt(mass);
                if (joined) add(s, std::sqrt(std::max(1.0, squared)), std::fabs(u1 * g), u1 < 0.0 ? -u2 * g : u2 * g, 1.0, i == 0);
                else add(s, std::sqrt(stiff / m1), 1.0 / std::sqrt(m1), 0.0, 1.0, true);
            }
        } else {
            const double mass = weight + outside + (shell == Shell::Kettle ? own : open);
            add(s, std::sqrt((stiff + (shell == Shell::Kettle ? spring : 0.0)) / mass), 1.0 / std::sqrt(mass), 0.0, 1.0, true);
        }
    }
    M.listed = slot;
    M.pitch = best >= 0 ? M.hz[static_cast<std::size_t>(best)] : 0.0;

    // Stick and shell. Neither has patterns on the skin: they are short, and matter most for hard beaters and at the rim.
    const double hard = v[kBeater];
    slot = kMaxSkinModes - kStickModes;
    const double typical = [&] { double sum = 0.0; int n = 0; for (int i = 0; i < std::min(24, M.listed); ++i) { sum += sq(M.unit[static_cast<std::size_t>(i)] * M.left[static_cast<std::size_t>(i)]) + 1.0e-20; ++n; } return std::sqrt(sum / std::max(1, n)); }();
    for (int n = 0; n < kStickModes; ++n, ++slot) {
        const auto i = static_cast<std::size_t>(slot);
        const bool stick = n < 26;
        const double u = stick ? (n + chance(static_cast<std::uint32_t>(n), seed + 30u)) / 26.0 : (n - 26 + 0.7 * chance(static_cast<std::uint32_t>(n), seed + 31u)) / 14.0;
        const double hz = std::min(top, stick ? 900.0 * std::pow(13.0, u) : (0.36 / (2.0 * a)) * 520.0 * std::pow(7.0, u));
        M.hz[i] = static_cast<float>(hz);
        M.fade[i] = static_cast<float>(stick ? 210.0 + 260.0 * u : (46.0 + 40.0 * u) * (1.0 + 2.0 * muffle));
        M.stick[i] = stick ? 1 : 2;
        M.node[i] = kNodes - 1;
        const double sign = chance(static_cast<std::uint32_t>(n), seed + 32u) < 0.5 ? -1.0 : 1.0, lean = chance(static_cast<std::uint32_t>(n), seed + 33u) - 0.5;
        M.unit[i] = static_cast<float>(typical * (stick ? 0.05 * std::pow(8.0, hard) * std::pow(0.45, u) : 0.10));
        M.left[i] = static_cast<float>(sign * (1.0 - 0.6 * lean));
        M.right[i] = static_cast<float>(sign * (1.0 + 0.6 * lean));
    }
    M.count = kMaxSkinModes;
    M.tier = {0, M.count, M.count, M.count};
    // The nodes are turned down after the loudness is matched, or turning one down would turn the others up.
    std::array<float, kNodes> nodes;
    for (int n = 0; n < kNodes; ++n) nodes[static_cast<std::size_t>(n)] = v[kNode1 + n];
    Model::Row left = M.left, right = M.right;
    for (int i = 0; i < M.listed; ++i) {
        const auto s = static_cast<std::size_t>(i);
        const float n = nodes[M.node[s]];
        if (n > 1.0e-6f) { M.left[s] /= n; M.right[s] /= n; }
        else { M.left[s] = M.right[s] = 0.0f; }
    }
    level(piece, v[kBeater], M, 0.60);
    M.left = left;
    M.right = right;
    double strongest = 1.0e-12;
    for (int i = 0; i < M.listed; ++i) strongest = std::max(strongest, static_cast<double>(std::fabs(left[static_cast<std::size_t>(i)]) + std::fabs(right[static_cast<std::size_t>(i)])));
    // Sound from outside moves a pattern about as well as the pattern makes sound. Dividing by how long it rings keeps
    // the answer below the call, so two pieces can never wind each other up (see docs/design.md).
    for (int i = 0; i < M.listed; ++i) {
        const auto s = static_cast<std::size_t>(i);
        const double out = 0.5 * (left[s] + right[s]);
        M.air[s] *= static_cast<float>(2.0 * M.fade[s] / rate * out / strongest / strongest);
    }
}

void buildMetal(const int piece, const float* v, const double rate, Model& M)
{
    const double a = v[kSize] / 200.0, h = v[kThickness] / 1000.0, hammer = v[kHammer], ring = v[kRing];
    const double unitHz = h * kPlateSpeed / std::sqrt(12.0) / (kTau * a * a);          // f = unitHz * number^2
    // A bowed plate is a piece of a shell: every pattern with a ring in it has to stretch the metal.
    const double height = 0.05 * v[kBell] * (v[kSize] / 45.0);
    const double curved = height > 1.0e-5 ? kShellSpeed * 2.0 * height / (a * a) / kTau : 0.0;
    const double top = std::min(16000.0, 0.44 * rate);
    const double total = top / unitHz / 4.0;                                           // how many patterns a plate this size has
    const auto seed = static_cast<std::uint32_t>(piece + 11);
    const auto& exact = tables().plate;
    const int used = static_cast<int>(std::clamp(total, 8.0, static_cast<double>(kMaxModes)));
    const double thin = std::sqrt(h / 0.001), damp = v[kDamping];

    M.count = (used + kLanes - 1) / kLanes * kLanes;
    M.listed = used;
    M.pitch = 0.0;
    for (int slot = 0; slot < used; ++slot) {
        const auto i = static_cast<std::size_t>(slot);
        const auto name = static_cast<std::uint32_t>(slot);
        double number, weight = 1.0;
        if (slot < kExactPlateModes) {
            const PlateMode& p = exact[i];
            number = p.number;
            M.across[i] = static_cast<std::int16_t>(p.across);
            M.rings[i] = static_cast<std::int16_t>(p.rings);
            M.twin[i] = p.twin ? 1 : 0;
            M.axis[i] = static_cast<float>(kTau * chance(static_cast<std::uint32_t>(p.across * 64 + p.rings), seed));
        } else {
            // More patterns than there is time for: take them evenly from all the rest and make each a little louder.
            const double low = 4.0 * kExactPlateModes, step = std::max(4.0, (4.0 * total - low) / (used - kExactPlateModes));
            number = std::sqrt(low + step * (slot - kExactPlateModes + chance(name, seed + 1u)));
            weight = std::sqrt(step / 4.0);
            // Lines across: the more there are, the fewer patterns have them.
            double across = chance(name, seed + 2u);
            across = across * (1.0 - 0.36 * (1.0 - across));
            across = 1.0 - std::sqrt(std::max(0.0, 1.0 - across));
            M.across[i] = static_cast<std::int16_t>(std::floor(number * across));
            M.rings[i] = static_cast<std::int16_t>(std::max(1.0, std::floor((number - M.across[i]) / kPi)));
            M.twin[i] = static_cast<std::uint8_t>(slot & 1);
            M.axis[i] = static_cast<float>(kTau * chance(name, seed + 3u));
        }
        const double flat = unitHz * number * number;
        double f = M.rings[i] > 0 ? std::hypot(flat, curved) : flat;
        f *= 1.0 + (0.0015 + 0.05 * hammer) * (chance(name, seed + 4u) - 0.5) + (M.twin[i] != 0 ? -1.0 : 1.0) * (0.0005 + 0.012 * hammer) * chance(name, seed + 5u);
        const bool fits = f < top && f > 15.0;
        f = std::clamp(f, 15.0, top);
        M.order[i] = static_cast<float>(number);
        M.hz[i] = static_cast<float>(f);
        const double khz = f / 1000.0;
        // Bronze loses little; most of what high patterns lose is sound, which they are good at throwing off.
        const double carried = 0.18 * std::pow(khz, 1.15) / thin * (f / (f + 350.0));
        const double lost = 0.60 + 0.24 * khz;
        M.fade[i] = static_cast<float>((carried + lost + sq(damp) * (22.0 + 9.0 * khz)) / ring);
        int band = 0;
        while (band < kNodes - 1 && f >= kMetalNodeEdges[static_cast<std::size_t>(band)]) ++band;
        M.node[i] = static_cast<std::uint8_t>(band);
        const double loud = weight * std::sqrt(carried) * (fits ? 1.0 : 0.0);
        const double both = bell(name, seed + 6u);
        const double softly = 0.55 + 0.45 * hammer;                    // an even plate throws its patterns out evenly
        const auto side = [&](const std::uint32_t salt) { return loud * (0.8 * both + 0.6 * bell(name, salt)) * softly + loud * (1.0 - softly) * (both < 0.0 ? -1.0 : 1.0); };
        M.left[i] = static_cast<float>(side(seed + 7u));
        M.right[i] = static_cast<float>(side(seed + 8u));
        M.unit[i] = static_cast<float>(fits ? weight : 0.0);
        M.motion[i] = static_cast<float>(fits ? weight * bell(name, seed + 9u) / std::sqrt(1.0 + khz) : 0.0);
    }
    const auto edge = [&](const double hz) {
        int at = 0;
        while (at < used && M.hz[static_cast<std::size_t>(at)] < hz) ++at;
        return std::min(M.count, (at + kLanes / 2) / kLanes * kLanes);
    };
    M.tier = {0, edge(1100.0), edge(3800.0), M.count};
    if (M.tier[2] < M.tier[1]) M.tier[2] = M.tier[1];
    level(piece, v[kBeater], M, 0.22);
    for (int i = 0; i < used; ++i) {
        const auto s = static_cast<std::size_t>(i);
        // Energy climbing from below arrives at every pattern alike, whatever was hit.
        M.drive[s] = static_cast<float>(M.unit[s] * bell(static_cast<std::uint32_t>(i), seed + 12u) * std::sqrt(1.0 / (1.0 + sq(M.hz[s] / 9000.0))));
    }
    // Match each tier's answer to the piece's own loudness, so that the climb is as strong under a soft mallet as under a stick.
    for (int t = 1; t < kTiers; ++t) {
        double answer = 1.0e-30;
        for (int i = M.tier[static_cast<std::size_t>(t)]; i < M.tier[static_cast<std::size_t>(t + 1)]; ++i) {
            const auto s = static_cast<std::size_t>(i);
            answer += sq(M.drive[s]) * (sq(M.left[s]) + sq(M.right[s]));
        }
        const float fit = static_cast<float>(std::min(kClimb[t] / std::sqrt(answer), 1.0e6));
        for (int i = M.tier[static_cast<std::size_t>(t)]; i < M.tier[static_cast<std::size_t>(t + 1)]; ++i) M.drive[static_cast<std::size_t>(i)] *= fit;
    }
    for (int i = 0; i < used; ++i) {
        const auto s = static_cast<std::size_t>(i);
        const float n = v[kNode1 + M.node[s]];
        M.left[s] *= n;
        M.right[s] *= n;
    }
    for (int i = 0; i < used; ++i)
        if (M.across[static_cast<std::size_t>(i)] == 0 || M.rings[static_cast<std::size_t>(i)] == 0) { M.pitch = M.hz[static_cast<std::size_t>(i)]; break; }
}

}  // namespace

double besselJ(const int order, const double x)
{
    if (x < 0.0) return (order % 2 == 0 ? 1.0 : -1.0) * besselJ(order, -x);
    if (order < kTableOrders && x < kTableEnd) {
        const Tables& t = tables();
        const double at = x / kTableStep;
        const auto i = static_cast<std::size_t>(at);
        const float* row = t.bessel.data() + order * t.columns;
        return row[i] + (row[i + 1] - row[i]) * (at - static_cast<double>(i));
    }
    // Far out, the wave has settled into a cosine whose phase is known.
    const double inside = x * x - static_cast<double>(order) * order;
    if (inside < 2.0 * x) {
        const double crest = 0.45 / std::cbrt(std::max(x, 0.5 * order));            // never at zero: order is large here
        return inside > 0.0 ? crest : crest * std::exp(-std::min(40.0, std::pow(-inside, 1.5) / (3.0 * static_cast<double>(order) * order + 1.0)));
    }
    const double root = std::sqrt(inside);
    return std::sqrt(2.0 / (kPi * root)) * std::cos(root - order * std::acos(order / x) - 0.25 * kPi);
}

double skinZero(const int across, const int rings)
{
    for (const SkinMode& s : tables().skin)
        if (s.across == across && s.rings == rings) return s.zero;
    return 0.0;
}

double skinShape(const int across, const int rings, const double r) { return besselJ(across, skinZero(across, rings) * r); }

// Patterns with a ring: the wave has to fit between the middle and the free edge a whole number of times.
// Patterns with lines only live at the edge, and their wave is a little shorter than the count of lines alone would give.
double plateNumber(const int across, const int rings)
{
    const double m = across;
    if (rings == 0) return m + 0.9 - 1.2 / std::max(1.0, m);
    const double wanted = kPi * rings;
    double low = m, high = m + wanted + 4.0 + 3.0 * std::cbrt(m) * rings;
    for (int i = 0; i < 60; ++i) {
        const double x = 0.5 * (low + high);
        const double phase = std::sqrt(std::max(0.0, x * x - m * m)) - (m > 0.0 ? m * std::acos(std::min(1.0, m / x)) : 0.0);
        if (phase < wanted) low = x; else high = x;
    }
    return 0.5 * (low + high);
}

void prepareTables() { static_cast<void>(tables()); }

Contact contactOf(const int piece, const float beater, const double force)
{
    const double b = std::clamp(static_cast<double>(beater), 0.0, 1.0), f = std::max(0.02, force);
    // From a soft mallet to a bare stick. Harder hits squeeze the tip and leave sooner.
    const double slow = isSkin(piece) ? 0.011 : 0.0035, quick = isSkin(piece) ? 0.0011 : 0.00012;
    return {slow * std::pow(quick / slow, b) * std::pow(f / kReferenceForce, -0.25), 0.028 * std::pow(0.10, b)};
}

void strikeAt(const int piece, const Model& model, const double spot, const double angle, const double patch, float* gains)
{
    const double r = std::clamp(spot, 0.0, 1.0);
    if (isSkin(piece)) {
        // The skin does not move at the very rim, so a hit there still catches a little of it.
        const double at = std::min(r, 0.965);
        const double rim = std::max(0.0, r - 0.8) / 0.2;
        const double skin = 1.0 - 0.5 * rim;
        for (int i = 0; i < model.count; ++i) {
            const auto s = static_cast<std::size_t>(i);
            if (model.stick[s] != 0) {
                gains[i] = static_cast<float>(model.unit[s] * (model.stick[s] == 1 ? 1.0 + 0.6 * r : 0.25 + 0.5 * r + 7.0 * rim * rim));
                continue;
            }
            if (i >= model.listed) { gains[i] = 0.0f; continue; }
            const double around = model.across[s] * (angle - model.axis[s]) - (model.twin[s] != 0 ? 0.5 * kPi : 0.0);
            const double wide = std::min(3.0, model.order[s] * patch * 6.0);           // about radius 17 cm; exact size matters little
            gains[i] = static_cast<float>(skin * model.unit[s] * besselJ(model.across[s], model.order[s] * at) * std::cos(around) * (1.0 - wide * wide / 14.0));
        }
        return;
    }
    for (int i = 0; i < model.count; ++i) {
        const auto s = static_cast<std::size_t>(i);
        if (i >= model.listed) { gains[i] = 0.0f; continue; }
        const double number = model.order[s];
        const int m = model.across[s];
        const double free = std::exp(-std::min(30.0, number * (1.0 - r)));
        double shape;
        if (model.rings[s] == 0) {
            shape = std::sqrt(m + 1.0) * std::pow(std::max(r, 1.0e-4), m);
        } else {
            const double wave = std::sqrt(0.5 * kPi * number) * besselJ(m, number * r);
            shape = wave + 0.7 * free * (wave < 0.0 ? -1.0 : 1.0);                     // the free edge swings further
        }
        const double around = m * (angle - model.axis[s]) - (model.twin[s] != 0 ? 0.5 * kPi : 0.0);
        const double wide = number * patch * 4.5;
        gains[i] = static_cast<float>(model.unit[s] * shape * std::cos(around) / (1.0 + 0.12 * wide * wide));
    }
}

void buildModel(const int piece, const float* values, const double sampleRate, Model& model)
{
    clear(model);
    if (isSkin(piece)) buildSkin(piece, values, sampleRate, model);
    else buildMetal(piece, values, sampleRate, model);
}

}  // namespace downspout::nodal
