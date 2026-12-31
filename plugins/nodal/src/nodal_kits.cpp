#include "nodal_kits.hpp"

namespace downspout::nodal {
namespace {

struct Kit {
    const char* name;
    const char* hint;
    float pieces[kPieces][kControls - 1];      // every control but Note, in the order of the parameter table
    float room[4];                             // room, size, walls, mics
};

// Skins:  size depth tension lower shell beater spot damping ring drop wires level pan
// Metals: size thickness bell hammer open beater spot damping ring bloom rivets level pan
constexpr Kit kKits[] = {
    {"Studio", "A clean five-piece kit. Click further out on a drum and hear its rings give way to lines.", {
        {56, 45, 760, 0.9f, 0, 0.42f, 0.15f, 0.42f, 0.8f, 0.42f, 0, 3.7f, 0},
        {35.6f, 14, 4030, 1.25f, 0, 0.78f, 0.28f, 0.22f, 0.9f, 0.18f, 0.62f, -2.3f, -0.08f},
        {25.4f, 20, 1400, 1.2f, 0, 0.62f, 0.35f, 0.14f, 1, 0.34f, 0, -2, -0.3f},
        {30.5f, 23, 1280, 1.2f, 0, 0.62f, 0.35f, 0.14f, 1, 0.34f, 0, -2, 0.2f},
        {40.6f, 38, 1160, 1.15f, 0, 0.6f, 0.35f, 0.15f, 1.1f, 0.34f, 0, -3, 0.42f},
        {35.6f, 1.1f, 0.35f, 0.45f, 0.8f, 0.85f, 0.75f, 0, 1, 0.4f, 0, -3.2f, -0.4f},
        {43, 0.9f, 0.4f, 0.5f, 1, 0.75f, 0.95f, 0, 1, 0.75f, 0, -4.3f, -0.45f},
        {51, 1.7f, 0.45f, 0.35f, 1, 0.9f, 0.6f, 0, 1.1f, 0.25f, 0, -4.7f, 0.45f},
        {25.4f, 0.8f, 0.35f, 0.5f, 1, 0.75f, 0.95f, 0, 0.8f, 0.55f, 0, -4.6f, 0.55f}},
        {0.22f, 7, 0.42f, 0.3f}},
    {"Jazz", "Small, open drums tuned high. The ride has rivets. Try notes 53 and 59 for its bell and edge.", {
        {46, 36, 1830, 1.1f, 0, 0.3f, 0.25f, 0.1f, 1.1f, 0.2f, 0, 0.4f, 0},
        {35.6f, 14, 5250, 1.4f, 0, 0.75f, 0.35f, 0.08f, 1.1f, 0.1f, 0.5f, -1.8f, -0.08f},
        {25.4f, 20, 2810, 1.3f, 0, 0.7f, 0.4f, 0.03f, 1.2f, 0.15f, 0, -1.1f, -0.3f},
        {30.5f, 20, 2440, 1.3f, 0, 0.7f, 0.4f, 0.03f, 1.2f, 0.15f, 0, -2.9f, 0.2f},
        {35.6f, 35, 1830, 1.3f, 0, 0.68f, 0.4f, 0.03f, 1.2f, 0.15f, 0, -4, 0.42f},
        {35.6f, 0.8f, 0.35f, 0.7f, 0.85f, 0.85f, 0.7f, 0, 1.2f, 0.45f, 0, -4.2f, -0.4f},
        {46, 0.75f, 0.35f, 0.75f, 1, 0.7f, 0.9f, 0, 1.3f, 0.7f, 0, -1.5f, -0.45f},
        {56, 1.15f, 0.4f, 0.75f, 1, 0.85f, 0.65f, 0, 1.3f, 0.4f, 0.55f, -7.8f, 0.45f},
        {20, 0.65f, 0.3f, 0.5f, 1, 0.75f, 0.95f, 0, 0.9f, 0.5f, 0, -5.4f, 0.55f}},
        {0.3f, 9, 0.35f, 0.55f}},
    {"Arena", "Big shells hit hard, in a big room. Turn Room Size down to move them back indoors.", {
        {61, 51, 630, 0.8f, 0, 0.62f, 0.12f, 0.35f, 0.9f, 0.55f, 0, 2.6f, 0},
        {35.6f, 20, 3050, 1.2f, 0, 0.88f, 0.35f, 0.12f, 1.1f, 0.35f, 0.75f, -3.6f, -0.08f},
        {33, 28, 1100, 1.1f, 0, 0.75f, 0.3f, 0.08f, 1.2f, 0.5f, 0, -2.8f, -0.35f},
        {40.6f, 36, 950, 1.1f, 0, 0.72f, 0.3f, 0.08f, 1.2f, 0.5f, 0, -3.4f, 0.2f},
        {46, 46, 850, 1.05f, 0, 0.7f, 0.3f, 0.08f, 1.3f, 0.5f, 0, -3.5f, 0.45f},
        {38, 1.4f, 0.4f, 0.35f, 0.75f, 0.95f, 0.95f, 0, 1, 0.5f, 0, -5.6f, -0.4f},
        {51, 1.05f, 0.45f, 0.4f, 1, 0.85f, 0.97f, 0, 1.2f, 0.95f, 0, -21.3f, -0.5f},
        {56, 2.4f, 0.55f, 0.25f, 1, 1, 0.45f, 0, 1.1f, 0.3f, 0, -5.6f, 0.5f},
        {48, 0.75f, 0.1f, 1, 1, 0.85f, 0.95f, 0, 0.6f, 1, 0, -12, 0.55f}},
        {0.42f, 22, 0.6f, 0.45f}},
    {"Dub", "Low, dead and close. The snare has no lower ring; Tom 2 and Floor swoop when they are hit hard.", {
        {56, 40, 520, 0.7f, 0, 0.22f, 0.1f, 0.6f, 0.8f, 0.6f, 0, 4.9f, 0},
        {33, 16, 3540, 1, 0, 0.7f, 0.2f, 0.5f, 0.7f, 0.35f, 0.4f, -0.9f, -0.05f},
        {25.4f, 18, 1500, 1, 2, 0.5f, 0.45f, 0.25f, 1, 0.6f, 0, -2.1f, -0.35f},
        {33, 24, 1100, 0.8f, 0, 0.5f, 0.3f, 0.2f, 1.2f, 0.75f, 0, -1.4f, 0.25f},
        {43, 40, 760, 0.75f, 0, 0.45f, 0.25f, 0.2f, 1.3f, 0.8f, 0, -2.3f, 0.45f},
        {33, 1.2f, 0.4f, 0.3f, 0.6f, 0.7f, 0.6f, 0.05f, 0.8f, 0.25f, 0, -3.9f, -0.35f},
        {41, 1, 0.4f, 0.5f, 1, 0.6f, 0.9f, 0.1f, 0.8f, 0.5f, 0, 0.5f, -0.45f},
        {48, 1.9f, 0.5f, 0.3f, 1, 0.8f, 0.4f, 0.05f, 0.8f, 0.15f, 0, -4.9f, 0.4f},
        {28, 0.9f, 0.4f, 0.4f, 1, 0.6f, 0.9f, 0, 1, 0.5f, 0.6f, -5.9f, 0.55f}},
        {0.38f, 16, 0.75f, 0.15f}},
    {"Hands", "Congas, djembes and frame drums, played with soft fingers. Middle for bass, edge for the open tone.", {
        {56, 9, 900, 1, 2, 0.35f, 0.3f, 0.06f, 1.2f, 0.4f, 0, -3.5f, 0},
        {24, 32, 3300, 1, 2, 0.72f, 0.85f, 0.04f, 1.1f, 0.12f, 0, 4.9f, -0.15f},
        {27, 72, 3700, 1, 2, 0.55f, 0.75f, 0.05f, 1.1f, 0.1f, 0, 3.5f, -0.35f},
        {30, 74, 2900, 1, 2, 0.52f, 0.7f, 0.05f, 1.1f, 0.1f, 0, 1.8f, 0.2f},
        {40, 8, 1300, 1, 2, 0.4f, 0.55f, 0.05f, 1.3f, 0.35f, 0.25f, -4.1f, 0.45f},
        {15, 0.8f, 0.2f, 0.8f, 0.7f, 0.6f, 0.95f, 0, 0.6f, 0.3f, 1, -10.4f, -0.4f},
        {35, 0.6f, 0.2f, 0.9f, 1, 0.4f, 0.9f, 0, 1, 0.7f, 0.5f, 0.1f, -0.5f},
        {15, 5.5f, 0.8f, 0.05f, 1, 0.9f, 0.8f, 0, 0.8f, 0, 0, -3.3f, 0.4f},
        {18, 3, 0.9f, 0.1f, 1, 0.8f, 0.85f, 0, 1.2f, 0, 0, 0.5f, 0.6f}},
        {0.25f, 8, 0.5f, 0.45f}},
    {"Orchestra", "Three kettledrums, a concert snare and a tam-tam. Hits near the edge of a kettledrum sing longest.", {
        {81, 50, 3400, 1, 1, 0.18f, 0.72f, 0, 2.4f, 0.05f, 0, -4.7f, -0.25f},
        {35.6f, 13, 5120, 1.3f, 0, 0.8f, 0.3f, 0.05f, 1, 0.08f, 0.7f, -1.8f, 0},
        {58, 40, 6200, 1, 1, 0.24f, 0.74f, 0, 2.25f, 0.04f, 0, -2.9f, 0.05f},
        {66, 44, 5000, 1, 1, 0.22f, 0.74f, 0, 2.25f, 0.04f, 0, -3.1f, 0.2f},
        {74, 47, 4000, 1, 1, 0.2f, 0.73f, 0, 2.4f, 0.04f, 0, -3.6f, 0.4f},
        {46, 1.1f, 0.45f, 0.35f, 0.9f, 0.55f, 0.9f, 0, 1.2f, 0.65f, 0, -5.3f, -0.4f},
        {51, 1.05f, 0.45f, 0.4f, 1, 0.4f, 0.92f, 0, 1.5f, 0.95f, 0, -5.8f, -0.5f},
        {17, 5.5f, 0.2f, 0.02f, 1, 0.95f, 0.8f, 0, 3, 0, 0, -3.6f, 0.5f},
        {100, 2.6f, 0.12f, 0.9f, 1, 0.08f, 0.3f, 0, 1.6f, 1, 0, -3.3f, 0.6f}},
        {0.5f, 30, 0.55f, 0.7f}},
    {"Gongs", "Every metal is a tuned plate or a gong. Play softly: the Bloom of the big ones needs time to climb.", {
        {75, 30, 1300, 1, 1, 0.12f, 0.4f, 0.02f, 2.7f, 0.2f, 0, -3, 0},
        {40, 10, 1800, 1, 2, 0.3f, 0.5f, 0.05f, 1.3f, 0.2f, 0, -2.1f, -0.2f},
        {45, 25, 2400, 1, 1, 0.2f, 0.6f, 0, 2.4f, 0.1f, 0, -0.9f, -0.35f},
        {52, 30, 2100, 1, 1, 0.2f, 0.6f, 0, 2.4f, 0.1f, 0, -2.5f, 0.2f},
        {60, 35, 1700, 1, 1, 0.18f, 0.6f, 0, 2.55f, 0.1f, 0, -3.6f, 0.4f},
        {30, 4, 0.5f, 0.05f, 1, 0.3f, 0.3f, 0, 2.5f, 0.2f, 0, -5, -0.5f},
        {80, 2.2f, 0.35f, 0.15f, 1, 0.12f, 0.2f, 0, 2, 0.9f, 0, -2.8f, -0.4f},
        {40, 4.5f, 0.6f, 0.03f, 1, 0.25f, 0.25f, 0, 2.8f, 0.15f, 0, -6.5f, 0.45f},
        {130, 2.4f, 0.2f, 0.5f, 1, 0.05f, 0.25f, 0, 2, 1, 0, -6.4f, 0.3f}},
        {0.4f, 18, 0.6f, 0.6f}},
    {"Pocket", "Toy drums, bottle tops and saucers. Everything is under 25 cm.", {
        {24, 12, 850, 1, 0, 0.6f, 0.25f, 0.2f, 1, 0.5f, 0, -0.1f, 0},
        {18, 6, 3170, 1.2f, 0, 0.9f, 0.4f, 0.1f, 1, 0.2f, 0.7f, -3.4f, -0.1f},
        {15, 8, 2100, 1, 2, 0.85f, 0.4f, 0.05f, 1.2f, 0.3f, 0, -1.5f, -0.4f},
        {17, 10, 1700, 1, 2, 0.85f, 0.4f, 0.05f, 1.2f, 0.3f, 0, -2.9f, 0.2f},
        {20, 12, 1300, 1, 2, 0.8f, 0.35f, 0.05f, 1.2f, 0.4f, 0, -3.2f, 0.45f},
        {15, 0.4f, 0.2f, 0.7f, 0.75f, 1, 0.8f, 0, 0.6f, 0.2f, 0.3f, -3.3f, -0.4f},
        {16, 0.4f, 0.15f, 1, 1, 0.9f, 0.95f, 0, 0.6f, 0.6f, 0.8f, -4, -0.5f},
        {15, 2.4f, 0.5f, 0.1f, 1, 1, 0.7f, 0, 0.7f, 0, 0, -4.4f, 0.45f},
        {15, 0.9f, 0.6f, 0.6f, 1, 0.95f, 0.9f, 0, 0.5f, 0.2f, 0, 2.6f, 0.55f}},
        {0.15f, 3, 0.3f, 0.4f}},
    {"Impossible", "Metre-wide drums and sheet steel you could stand on. Not to be moved without help.", {
        {100, 100, 1100, 0.6f, 0, 0.5f, 0.3f, 0.05f, 1.6f, 0.9f, 0, -6.6f, 0},
        {90, 20, 7930, 2, 0, 0.9f, 0.55f, 0.05f, 1.3f, 0.5f, 0.9f, -6.3f, -0.1f},
        {70, 100, 3000, 0.5f, 2, 0.8f, 0.7f, 0, 2, 0.8f, 0, -8, -0.4f},
        {85, 100, 2600, 0.5f, 2, 0.8f, 0.7f, 0, 2, 0.8f, 0, -8.5f, 0.25f},
        {100, 60, 1800, 0.4f, 1, 0.6f, 0.6f, 0, 3.3f, 0.9f, 0.3f, -8.7f, 0.45f},
        {110, 0.5f, 0.1f, 1, 0.7f, 0.9f, 0.9f, 0, 1.4f, 0.8f, 0.3f, -5.6f, -0.5f},
        {130, 0.6f, 0, 1, 1, 0.7f, 0.8f, 0, 1.8f, 1, 0, -0, -0.4f},
        {120, 6, 0.1f, 0.1f, 1, 0.9f, 0.5f, 0, 2, 0.4f, 0, -5.5f, 0.4f},
        {130, 1.2f, 0.6f, 0.8f, 1, 0.4f, 0.6f, 0, 2.4f, 1, 0.7f, -14.6f, 0.5f}},
        {0.45f, 38, 0.85f, 0.5f}},
};

constexpr std::array<float, kPieces> kNotes {{36, 38, 48, 45, 41, 42, 49, 51, 52}};

}  // namespace

int kitCount() { return static_cast<int>(std::size(kKits)); }
const char* kitName(const int kit) { return kKits[kit].name; }
const char* kitHint(const int kit) { return kKits[kit].hint; }

void applyKit(const int kit, Values& v)
{
    const Kit& k = kKits[kit];
    for (int p = 0; p < kPieces; ++p) {
        for (int c = 0; c < kControls - 1; ++c) {
            const int i = pieceIndex(p, c);
            v[static_cast<std::size_t>(i)] = clampValue(valueSpec(i), k.pieces[p][c]);
        }
        for (int n = 0; n < kNodes; ++n) v[static_cast<std::size_t>(pieceIndex(p, kNode1 + n))] = 1.0f;
    }
    v[static_cast<std::size_t>(globalIndex(kRoomMix))] = k.room[0];
    v[static_cast<std::size_t>(globalIndex(kRoomSize))] = k.room[1];
    v[static_cast<std::size_t>(globalIndex(kWalls))] = k.room[2];
    v[static_cast<std::size_t>(globalIndex(kMics))] = k.room[3];
}

const Values& defaultValues()
{
    static const Values values = [] {
        Values v {};
        for (int i = 0; i < kValueCount; ++i) v[static_cast<std::size_t>(i)] = valueSpec(i).defaultValue;
        for (int p = 0; p < kPieces; ++p) v[static_cast<std::size_t>(pieceIndex(p, kNote))] = kNotes[static_cast<std::size_t>(p)];
        applyKit(0, v);
        return v;
    }();
    return values;
}

}  // namespace downspout::nodal
