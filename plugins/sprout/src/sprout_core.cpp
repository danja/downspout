#include "sprout_core.hpp"

#include <algorithm>
#include <cmath>

namespace downspout::sprout {

namespace {

struct PresetDef {
    const char* name;
    const char* rules;
    const char* axiom;
    char lhs[3];
    const char* rhs[3];
};

// F and G are notes, f is a rest, + and - move the pitch, [ and ] branch. Every
// other symbol is a variable that expands but sounds nothing.
constexpr std::array<PresetDef, kBuiltinPresetCount> kPresets {{
    {"Plant", "X; F -> FF; X -> F+[[X]-X]-F[-FX]+X", "X", {'F', 'X', 0}, {"FF", "F+[[X]-X]-F[-FX]+X", ""}},
    {"Koch", "F; F -> F+F-F-F+F", "F", {'F', 0, 0}, {"F+F-F-F+F", "", ""}},
    {"Dragon", "FX; X -> X+YF+; Y -> -FX-Y", "FX", {'X', 'Y', 0}, {"X+YF+", "-FX-Y", ""}},
    {"Sierpinski", "F-G-G; F -> F-G+F+G-F; G -> GG", "F-G-G", {'F', 'G', 0}, {"F-G+F+G-F", "GG", ""}},
    {"Cantor", "F; F -> FfF; f -> fff", "F", {'F', 'f', 0}, {"FfF", "fff", ""}},
    {"Levy", "F; F -> +F--F+", "F", {'F', 0, 0}, {"+F--F+", "", ""}},
    {"Tree", "F; F -> F[+F]F[-F]F", "F", {'F', 0, 0}, {"F[+F]F[-F]F", "", ""}},
}};

constexpr std::array<const char*, kScaleCount> kScaleNames {{
    "Chromatic", "Major", "Ionian #5", "Minor", "Harmonic Minor", "Melodic Minor", "Dorian", "Phrygian",
    "Lydian", "Mixolydian", "Locrian", "Phrygian Dominant", "Neapolitan Major", "Neapolitan Minor",
    "Pentatonic Major", "Pentatonic Minor", "Blues", "Whole Tone", "Altered", "Half-Whole Dim",
    "Whole-Half Dim", "Bebop Dominant", "Bebop Major", "Bebop Minor",
}};

constexpr std::array<std::array<std::uint8_t, 12>, kScaleCount> kIntervals {{
    {{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11}},
    {{0, 2, 4, 5, 7, 9, 11}},
    {{0, 2, 4, 5, 8, 9, 11}},
    {{0, 2, 3, 5, 7, 8, 10}},
    {{0, 2, 3, 5, 7, 8, 11}},
    {{0, 2, 3, 5, 7, 9, 11}},
    {{0, 2, 3, 5, 7, 9, 10}},
    {{0, 1, 3, 5, 7, 8, 10}},
    {{0, 2, 4, 6, 7, 9, 11}},
    {{0, 2, 4, 5, 7, 9, 10}},
    {{0, 1, 3, 5, 6, 8, 10}},
    {{0, 1, 4, 5, 7, 8, 10}},
    {{0, 1, 3, 5, 7, 9, 11}},
    {{0, 1, 3, 5, 7, 8, 11}},
    {{0, 2, 4, 7, 9}},
    {{0, 3, 5, 7, 10}},
    {{0, 3, 5, 6, 7, 10}},
    {{0, 2, 4, 6, 8, 10}},
    {{0, 1, 3, 4, 6, 8, 10}},
    {{0, 1, 3, 4, 6, 7, 9, 10}},
    {{0, 2, 3, 5, 6, 8, 9, 11}},
    {{0, 2, 4, 5, 7, 9, 10, 11}},
    {{0, 2, 4, 5, 7, 8, 9, 11}},
    {{0, 2, 3, 4, 5, 7, 9, 10}},
}};

constexpr std::array<std::uint8_t, kScaleCount> kDegreeCount {{
    12, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 7, 5, 5, 6, 6, 7, 8, 8, 8, 8, 8,
}};

using Rules = std::vector<std::pair<char, std::string>>;

Rules rulesOf(const PresetDef& def)
{
    Rules rules;
    for (int r = 0; r < 3; ++r)
        if (def.lhs[r] != 0) rules.emplace_back(def.lhs[r], def.rhs[r]);
    return rules;
}

std::string expandOnce(const Rules& rules, const std::string& in)
{
    std::string out;
    for (const char c : in) {
        const std::string* replacement = nullptr;
        for (const auto& rule : rules)
            if (rule.first == c) replacement = &rule.second;
        if (replacement != nullptr) out += *replacement;
        else out += c;
    }
    return out;
}

Sequence interpret(const std::string& symbols, const int generation)
{
    Sequence seq;
    seq.generation = generation;
    int unit = 0;
    std::array<int, 33> stack {};
    int depth = 0;
    for (const char c : symbols) {
        switch (c) {
        case 'F':
        case 'G':
            seq.steps.push_back({static_cast<std::int16_t>(unit), static_cast<std::uint8_t>(depth), true});
            break;
        case 'f':
            seq.steps.push_back({static_cast<std::int16_t>(unit), static_cast<std::uint8_t>(depth), false});
            break;
        case '+': unit = std::min(unit + 1, 4096); break;
        case '-': unit = std::max(unit - 1, -4096); break;
        case '[':
            if (depth < 32) stack[static_cast<std::size_t>(depth++)] = unit;
            break;
        case ']':
            if (depth > 0) unit = stack[static_cast<std::size_t>(--depth)];
            break;
        default: break;  // variables
        }
    }
    return seq;
}

// Expands `axiom` generation by generation while the result still fits kMaxSymbols, appending
// each generation's sequence (and, when asked, its symbol string).
void buildLadder(const std::string& axiom, const Rules& rules, std::vector<Sequence>& sequences,
                 std::vector<std::string>* strings)
{
    std::string current = axiom;
    for (int g = 0; g <= kMaxGeneration; ++g) {
        if (g > 0) current = expandOnce(rules, current);
        if (current.size() > kMaxSymbols) break;
        auto seq = interpret(current, g);
        if (seq.steps.size() > kMaxSymbols) break;
        if (strings != nullptr) strings->push_back(current);
        sequences.push_back(std::move(seq));
    }
}

struct Tables {
    // [preset][generation] -> symbol string and sequence, for the generations that fit.
    std::array<std::vector<std::string>, kBuiltinPresetCount> strings;
    std::array<std::vector<Sequence>, kBuiltinPresetCount> sequences;
    Sequence empty;  // what the Custom preset plays when it has no grammar

    Tables()
    {
        for (std::size_t p = 0; p < kPresets.size(); ++p)
            buildLadder(kPresets[p].axiom, rulesOf(kPresets[p]), sequences[p], &strings[p]);
    }
};

const Tables& tables()
{
    static const Tables t;
    return t;
}

float pv(const std::array<float, kParameterCount>& p, const std::uint32_t i)
{
    return downspout::generative::clampParam(p[i], kParameterSpecs[i]);
}

int iv(const std::array<float, kParameterCount>& p, const std::uint32_t i)
{
    return static_cast<int>(std::lround(pv(p, i)));
}

void release(State& s, MidiBlock& out, const std::uint32_t frame)
{
    if (s.activeNote >= 0) {
        out.push(frame, downspout::generative::status(false, s.activeChannel), static_cast<std::uint8_t>(s.activeNote), 0);
        s.activeNote = -1;
    }
}

}  // namespace

const char* presetName(const int preset) noexcept
{
    if (preset >= kPresetCustom) return "Custom";
    return kPresets[static_cast<std::size_t>(std::max(preset, 0))].name;
}

const char* presetRules(const int preset) noexcept
{
    if (preset >= kPresetCustom) return "F; F -> F+F-F-F+F";
    return kPresets[static_cast<std::size_t>(std::max(preset, 0))].rules;
}

const char* scaleName(const int scale) noexcept
{
    return kScaleNames[static_cast<std::size_t>(std::clamp(scale, 0, kScaleCount - 1))];
}

void prepare() { (void)tables(); }

namespace {

bool isLetter(const char c) noexcept { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

bool isSpace(const char c) noexcept { return c == ' ' || c == '\t' || c == '\r'; }

std::string stripSpaces(const std::string& in)
{
    std::string out;
    for (const char c : in)
        if (!isSpace(c)) out += c;
    return out;
}

// Returns the first character of `s` that cannot appear in a symbol string, or 0.
char badSymbol(const std::string& s) noexcept
{
    for (const char c : s)
        if (!isLetter(c) && c != '+' && c != '-' && c != '[' && c != ']') return c;
    return 0;
}

std::string quoted(const char c)
{
    return std::string("'") + c + "'";
}

}  // namespace

CustomParse parseCustom(const std::string& text)
{
    CustomParse result;
    const auto fail = [&result](std::string message) {
        result.error = std::move(message);
        return std::move(result);
    };
    if (text.size() > kMaxCustomText) return fail("too long: at most " + std::to_string(kMaxCustomText) + " characters");

    std::vector<std::string> statements;
    std::string current;
    for (const char c : text) {
        if (c == ';' || c == '\n') {
            statements.push_back(current);
            current.clear();
        } else {
            current += c;
        }
    }
    statements.push_back(current);

    std::string axiom;
    bool haveAxiom = false;
    Rules rules;
    for (const std::string& raw : statements) {
        const std::string statement = stripSpaces(raw);
        if (statement.empty()) continue;
        std::size_t arrow = statement.find("->");
        std::size_t arrowLength = 2;
        if (arrow == std::string::npos) {
            arrow = statement.find('=');
            arrowLength = 1;
        }
        if (arrow == std::string::npos) {
            if (haveAxiom) return fail("only one starting string; a rule is written F -> F+F");
            if (const char bad = badSymbol(statement); bad != 0) return fail("unexpected " + quoted(bad) + " in the starting string");
            axiom = statement;
            haveAxiom = true;
            continue;
        }
        if (!haveAxiom) return fail("start with the starting string, e.g. F, then a ; and the rules");
        const std::string left = statement.substr(0, arrow);
        const std::string right = statement.substr(arrow + arrowLength);
        if (left.size() != 1 || !isLetter(left[0])) return fail("the left side of a rule is one letter, e.g. F -> F+F");
        if (const char bad = badSymbol(right); bad != 0) return fail("unexpected " + quoted(bad) + " in the rule for " + left);
        for (const auto& rule : rules)
            if (rule.first == left[0]) return fail(left + " has two rules");
        if (rules.size() >= kMaxCustomRules) return fail("at most " + std::to_string(kMaxCustomRules) + " rules");
        rules.emplace_back(left[0], right);
    }
    if (!haveAxiom) return fail("type a starting string, e.g. F; F -> F+F-F-F+F");

    auto grammar = std::make_unique<CustomGrammar>();
    grammar->text = text;
    buildLadder(axiom, rules, grammar->sequences, nullptr);
    if (grammar->sequences.empty()) return fail("the starting string is too long");
    result.grammar = std::move(grammar);
    return result;
}

const Sequence& sequenceFor(const int preset, const int generation, const CustomGrammar* custom) noexcept
{
    const std::vector<Sequence>* list = nullptr;
    if (preset >= kPresetCustom) {
        if (custom == nullptr || custom->sequences.empty()) return tables().empty;
        list = &custom->sequences;
    } else {
        list = &tables().sequences[static_cast<std::size_t>(std::max(preset, 0))];
    }
    return (*list)[static_cast<std::size_t>(std::clamp(generation, 0, static_cast<int>(list->size()) - 1))];
}

std::string expansion(const int preset, const int generation)
{
    const auto& list = tables().strings[static_cast<std::size_t>(std::clamp(preset, 0, kBuiltinPresetCount - 1))];
    return list[static_cast<std::size_t>(std::clamp(generation, 0, static_cast<int>(list.size()) - 1))];
}

const std::uint8_t* scaleIntervals(const int scale, int& count) noexcept
{
    const auto index = static_cast<std::size_t>(std::clamp(scale, 0, kScaleCount - 1));
    count = kDegreeCount[index];
    return kIntervals[index].data();
}

int foldDegree(const int degree, const int range) noexcept
{
    const int r = std::max(1, range);
    const int period = 4 * r;
    int u = (degree + r) % period;
    if (u < 0) u += period;
    if (u > 2 * r) u = period - u;
    return u - r;
}

int degreeToNote(const int scale, const int root, const int degree) noexcept
{
    int count = 0;
    const std::uint8_t* intervals = scaleIntervals(scale, count);
    int octave = degree / count;
    int index = degree % count;
    if (index < 0) {
        index += count;
        --octave;
    }
    return std::clamp(root + 12 * octave + intervals[index], 0, 127);
}

int usableGeneration(const int preset, const int generations, const CustomGrammar* custom) noexcept
{
    return sequenceFor(preset, std::clamp(generations, 0, kMaxGeneration), custom).generation;
}

int generationAtBar(const int generations, const int growBars, const std::int64_t bar) noexcept
{
    const int top = std::clamp(generations, 1, kMaxGeneration);
    if (growBars <= 0) return top;
    const std::int64_t g = 1 + std::max<std::int64_t>(0, bar) / growBars;
    return static_cast<int>(std::min<std::int64_t>(g, top));
}

namespace {
constexpr const char* kGridNames[kGridCount] = {"1/32", "1/16T", "1/16", "1/16.", "1/8T", "1/8",
                                                "1/8.", "1/4T", "1/4", "1/4.", "1/2", "1 bar"};
constexpr double kGridQuarters[kGridCount - 1] = {0.125, 1.0 / 6.0, 0.25, 0.375, 1.0 / 3.0, 0.5,
                                                   0.75, 2.0 / 3.0, 1.0, 1.5, 2.0};
}  // namespace

const char* gridName(const int grid) noexcept { return kGridNames[std::clamp(grid, 0, kGridCount - 1)]; }

double gridQuarters(const int grid, const double barQuarters) noexcept
{
    const int g = std::clamp(grid, 0, kGridCount - 1);
    return g == kGridBar ? std::max(0.25, barQuarters) : kGridQuarters[g];
}

void reset(State& s) noexcept { s = {}; }

namespace {

std::int64_t floorDiv(const std::int64_t a, const std::int64_t b) noexcept
{
    std::int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
    return q;
}

// Linear 0-127 -> [min, max] for a parameter, with the spec's own clamping and rounding.
float fromCc(const Param id, const std::uint8_t value) noexcept
{
    const ParamSpec& spec = kParameterSpecs[id];
    const float t = static_cast<float>(std::min<int>(value, 127)) / 127.0f;
    return downspout::generative::clampParam(spec.minimum + t * (spec.maximum - spec.minimum), spec);
}

void setSlot(std::array<bool, 128>& set, int& count, const int note, const bool on) noexcept
{
    auto& slot = set[static_cast<std::size_t>(note)];
    if (slot == on) return;
    slot = on;
    count += on ? 1 : -1;
}

void clearHeld(State& s) noexcept
{
    s.held.fill(false);
    s.heldCount = 0;
}

void clearAll(State& s) noexcept
{
    clearHeld(s);
    s.down.fill(false);
    s.downCount = 0;
}

void noteEvent(State& s, const int note, const bool on, const bool latch) noexcept
{
    if (note < 0 || note > 127) return;
    if (on) {
        // The first note after every key was released starts a new latched chord.
        if (latch && s.downCount == 0) clearHeld(s);
        setSlot(s.down, s.downCount, note, true);
        setSlot(s.held, s.heldCount, note, true);
    } else {
        setSlot(s.down, s.downCount, note, false);
        if (!latch) setSlot(s.held, s.heldCount, note, false);
    }
}

}  // namespace

void handleMidi(State& s, std::array<float, kParameterCount>& params, const MidiEvent* events, const std::uint32_t count) noexcept
{
    const bool latch = iv(params, kPitchSource) == kPitchLatched;
    if (!latch && s.held != s.down) {
        // Leaving Latched (or any other drift): the chord is just the keys that are down.
        s.held = s.down;
        s.heldCount = s.downCount;
    }
    if (events == nullptr) return;
    for (std::uint32_t i = 0; i < count; ++i) {
        const MidiEvent& e = events[i];
        if (e.size < 2) continue;
        const int kind = e.data[0] & 0xf0;
        const int channel = (e.data[0] & 0x0f) + 1;
        const std::uint8_t d1 = e.data[1] & 0x7f;
        const std::uint8_t d2 = e.size > 2 ? static_cast<std::uint8_t>(e.data[2] & 0x7f) : 0;

        const int inputChannel = iv(params, kInputChannel);
        const bool noteChannel = inputChannel == 0 || channel == inputChannel;

        if (kind == 0x90 || kind == 0x80) {
            if (noteChannel) noteEvent(s, d1, kind == 0x90 && d2 > 0, latch);
        } else if (kind == 0xb0) {
            if (noteChannel && (d1 == 120 || d1 == 123)) clearAll(s);

            const int ccChannel = iv(params, kCcChannel);
            if (ccChannel > 0 && channel == ccChannel) {
                switch (d1) {
                case 1: params[kProbability] = fromCc(kProbability, d2); break;
                case 2: params[kGate] = fromCc(kGate, d2); break;
                case 3: params[kRange] = fromCc(kRange, d2); break;
                case 4: params[kGenerations] = fromCc(kGenerations, d2); break;
                default: break;
                }
            }

            const int conductorChannel = iv(params, kConductorCh);
            if (conductorChannel > 0 && channel == conductorChannel) {
                switch (d1) {
                case 21: params[kProbability] = fromCc(kProbability, d2); break;
                case 22: params[kVelocity] = fromCc(kVelocity, d2); break;
                case 23: params[kSeed] = fromCc(kSeed, d2); break;
                case 24: if (d2 == 127) s.restartPending = true; break;
                default: break;
                }
            }
        }
    }
}

int heldDegreeToNote(const State& s, const int degree) noexcept
{
    if (s.heldCount <= 0) return -1;
    const std::int64_t n = s.heldCount;
    const std::int64_t tone = floorDiv(static_cast<std::int64_t>(degree) * n, 7);
    const std::int64_t octave = floorDiv(tone, n);
    const auto index = static_cast<int>(tone - octave * n);
    int seen = 0;
    for (int note = 0; note < 128; ++note) {
        if (!s.held[static_cast<std::size_t>(note)]) continue;
        if (seen++ == index)
            return static_cast<int>(std::clamp<std::int64_t>(note + 12 * octave, 0, 127));
    }
    return -1;
}

MidiBlock process(State& s, const std::array<float, kParameterCount>& p, const Transport& t, const std::uint32_t frames,
                  const double sampleRate, const CustomGrammar* custom) noexcept
{
    MidiBlock out;
    if (!t.valid || !t.playing || frames == 0) {
        release(s, out, 0);
        s.havePosition = false;
        s.lastStep = -1;
        s.lastBar = -1;
        s.restartPending = false;
        s.restartStep = 0;
        return out;
    }

    const double qpf = std::clamp(t.bpm, 1.0, 999.0) / (60.0 * std::max(1.0, sampleRate));
    const double start = downspout::generative::absoluteQuarter(t);
    const double end = start + frames * qpf;
    const double barQ = downspout::generative::barLengthQuarters(t);
    const double grid = gridQuarters(iv(p, kGrid), barQ);

    if (downspout::generative::isDiscontinuity(s.havePosition, s.previousEnd, start)) {
        release(s, out, 0);
        s.lastStep = -1;
        s.lastBar = -1;
        s.restartPending = false;
        s.restartStep = 0;
    }

    // A held note whose gate ends inside this block.
    if (s.activeNote >= 0 && s.offQuarter < end)
        release(s, out, downspout::generative::frameAt(s.offQuarter, start, qpf, frames));

    std::int64_t step = s.lastStep < 0 ? static_cast<std::int64_t>(std::ceil((start - 1e-8) / grid)) : s.lastStep + 1;
    double boundary = step * grid;

    const int preset = iv(p, kPreset);
    const int growBars = iv(p, kGrowBars);
    const int stepSize = iv(p, kStepSize);
    const int range = iv(p, kRange);
    const int scale = iv(p, kScale);
    const int root = iv(p, kRoot);
    const bool heldPitch = iv(p, kPitchSource) >= kPitchHeld;
    const int channel = iv(p, kChannel);
    const int baseVelocity = iv(p, kVelocity);
    const float probability = pv(p, kProbability);
    const double gate = pv(p, kGate);
    const auto seed = static_cast<std::uint64_t>(iv(p, kSeed));

    while (boundary < end - 1e-8) {
        const auto frame = downspout::generative::frameAt(boundary, start, qpf, frames);
        release(s, out, frame);

        const auto bar = static_cast<std::int64_t>(std::floor((boundary + 1e-8) / barQ));
        // Once per bar: take in the generation count, and honour a pending restart.
        bool restartNow = false;
        if (bar != s.lastBar) {
            s.lastBar = bar;
            s.latchedGenerations = iv(p, kGenerations);
            restartNow = s.restartPending;
            s.restartPending = false;
        }
        const int wanted = generationAtBar(usableGeneration(preset, s.latchedGenerations, custom), growBars, bar);
        if (wanted != s.lastGeneration) {
            s.lastGeneration = wanted;
            s.restartStep = 0;  // a new generation restarts the pattern by itself
        }
        const Sequence& seq = sequenceFor(preset, wanted, custom);
        const auto total = static_cast<std::int64_t>(seq.steps.size());
        if (total > 0) {
            // The pattern restarts each time a new generation begins.
            const std::int64_t startBar = growBars > 0 ? static_cast<std::int64_t>(wanted - 1) * growBars : 0;
            const auto startStep = static_cast<std::int64_t>(std::llround(static_cast<double>(startBar) * barQ / grid));
            if (restartNow) s.restartStep = step - startStep;
            std::int64_t pos = (step - startStep - s.restartStep) % total;
            if (pos < 0) pos += total;
            const Step& cell = seq.steps[static_cast<std::size_t>(pos)];
            s.statusLength = static_cast<int>(total);
            s.statusGeneration = seq.generation;
            s.statusStep = static_cast<int>(pos);

            if (cell.note && downspout::generative::randomUnit(seed, static_cast<std::uint64_t>(step)) <= probability) {
                const int degree = foldDegree(cell.unit * stepSize, range);
                const int note = heldPitch ? heldDegreeToNote(s, degree) : degreeToNote(scale, root, degree);
                if (note >= 0) {  // held-notes mode with nothing held is a rest
                    const int velocity = std::clamp(baseVelocity - cell.depth * 10 + (pos == 0 ? 10 : 0), 1, 127);
                    out.push(frame, downspout::generative::status(true, channel), static_cast<std::uint8_t>(note),
                             static_cast<std::uint8_t>(velocity));
                    s.activeNote = note;
                    s.activeChannel = channel;
                    s.offQuarter = boundary + grid * gate;
                    if (s.offQuarter < end)
                        release(s, out, downspout::generative::frameAt(s.offQuarter, start, qpf, frames));
                }
            }
        }
        s.lastStep = step;
        ++step;
        boundary = step * grid;
    }

    s.havePosition = true;
    s.previousEnd = end;
    return out;
}

}  // namespace downspout::sprout
