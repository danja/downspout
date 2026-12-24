// Part of the C++ port of Geckospeach by Dan Brickley (danbri.org), github.com/danbri/glitchcan-minigam.
// See third_party/geckospeach/README.md.

#include "gecko_model.hpp"

#include "../../../third_party/nlohmann/json.hpp"

#include <cstddef>
#include <cstdint>
#include <stdexcept>

namespace downspout::sam::gecko {

// Embedded by cmake/EmbedFile.cmake; each is followed by a zero byte.
extern const unsigned char kMan3Json[];
extern const std::size_t kMan3Json_size;
extern const unsigned char kMan3Bin[];
extern const std::size_t kMan3Bin_size;
extern const unsigned char kWords[];
extern const std::size_t kWords_size;

namespace {

using nlohmann::json;

// geckospeach.js Speaker: a matrix is { from, rows, cols, scale, bias }; its values are signed bytes in man3.bin,
// times scale[row] when there is one scale for each row, else scale[col].
Matrix matrixOf(const json& v)
{
    Matrix m;
    m.rows = v.at("rows").get<int>();
    m.cols = v.at("cols").get<int>();
    const auto from = v.at("from").get<std::size_t>();
    const std::size_t count = static_cast<std::size_t>(m.rows) * static_cast<std::size_t>(m.cols);
    if (from + count > kMan3Bin_size)
        throw std::runtime_error("man3.bin is too short");
    std::vector<double> scale;
    if (v.contains("scale") && v.at("scale").is_array())
        scale = v.at("scale").get<std::vector<double>>();
    m.values.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        const auto q = static_cast<std::int8_t>(kMan3Bin[from + i]);
        double s = 1.0;
        if (!scale.empty())
            s = scale.size() == static_cast<std::size_t>(m.rows) ? scale[i / static_cast<std::size_t>(m.cols)]
                                                                  : scale[i % static_cast<std::size_t>(m.cols)];
        m.values[i] = static_cast<double>(q) * s;
    }
    if (v.contains("bias"))
        m.bias = v.at("bias").get<std::vector<double>>();
    return m;
}

std::vector<Net> netsOf(const json& list)
{
    std::vector<Net> out;
    for (const json& n : list)
        out.push_back({matrixOf(n.at("first")), matrixOf(n.at("second")), matrixOf(n.at("last")),
                       matrixOf(n.at("direct"))});
    return out;
}

template <std::size_t N>
std::array<double, N> arrayOf(const json& v)
{
    std::array<double, N> a {};
    if (v.size() != N)
        throw std::runtime_error("man3.json: unexpected list length");
    for (std::size_t i = 0; i < N; ++i)
        a[i] = v.at(i).get<double>();
    return a;
}

Model load()
{
    const json all = json::parse(reinterpret_cast<const char*>(kMan3Json),
                                 reinterpret_cast<const char*>(kMan3Json) + kMan3Json_size);
    Model m;

    const json& voice = all.at("voice");
    m.slices = voice.at("slices").get<int>();
    m.places = voice.at("places").get<int>();
    m.returnPhase = voice.at("returnPhase").get<double>();
    m.humLevel = voice.at("humLevel").get<double>();
    m.roomLevel = voice.at("roomLevel").get<double>();
    m.burst[0] = voice.at("burst").at(0).get<double>();
    m.burst[1] = voice.at("burst").at(1).get<double>();
    const json& pulse = voice.at("pulse");
    m.pulseBase = arrayOf<48>(pulse.at("base"));
    for (std::size_t k = 0; k < 4; ++k)
        m.pulseShapes[k] = arrayOf<48>(pulse.at("shapes").at(k));
    for (std::size_t k = 0; k < 9; ++k)
        m.pulseWeights[k] = arrayOf<4>(pulse.at("weights").at(k));
    const json& colours = voice.at("colours");
    m.microphone = arrayOf<24>(colours.at("microphone"));
    m.breath = arrayOf<24>(colours.at("breath"));
    m.hiss = arrayOf<24>(colours.at("hiss"));
    m.room = arrayOf<24>(colours.at("room"));

    const json& mouth = all.at("mouth");
    for (const auto& [p, code] : mouth.at("phones").items())
        m.phoneCodes[p] = arrayOf<16>(code);
    for (const json& o : mouth.at("outputs")) {
        OutputSpec spec;
        spec.name = o.at("name").get<std::string>();
        if (o.contains("range")) {
            spec.hasRange = true;
            spec.low = o.at("range").at(0).get<double>();
            spec.high = o.at("range").at(1).get<double>();
        }
        m.outputs.push_back(spec);
    }
    m.first = matrixOf(mouth.at("first"));
    m.around = matrixOf(mouth.at("around"));
    m.second = matrixOf(mouth.at("second"));
    m.last = matrixOf(mouth.at("last"));
    m.planGain = mouth.at("planGain").get<std::vector<double>>();
    m.mouthPitch = mouth.at("pitch").get<double>();
    m.mouthMid = mouth.at("mid").get<double>();

    for (const auto& [p, v] : all.at("vowels").items()) {
        VowelData d;
        if (v.contains("shape")) {
            d.hasShape = true;
            d.shape = arrayOf<6>(v.at("shape"));
            d.late = arrayOf<6>(v.at("late"));
        }
        for (std::size_t f = 0; f < 2; ++f)
            for (std::size_t s = 0; s < 3; ++s)
                d.seconds[f][s] = v.at("seconds").at(f).at(s).get<double>();
        m.vowels[p] = d;
    }

    const json& timing = all.at("timing");
    m.pause = netsOf(timing.at("pause"));
    m.pauseLength = netsOf(timing.at("pauseLength"));
    m.length = netsOf(timing.at("length"));
    m.pitch = netsOf(timing.at("pitch"));
    m.melody = netsOf(timing.at("melody"));
    m.melodyMiddle = timing.at("melodyMiddle").get<double>();
    m.melodyGain = timing.at("melodyGain").get<double>();
    for (const json& e : timing.at("ends"))
        m.ends.push_back(arrayOf<10>(e));
    for (const auto& [kind, shares] : timing.at("endShares").items())
        m.endShares[kind] = shares.get<std::vector<double>>();
    const json& w = timing.at("wander");
    m.wander = {w.at("walk").get<double>(), w.at("white").get<double>(), w.at("keep").get<double>(),
                w.at("run").get<double>(), w.at("start").get<double>(), w.at("nStart").get<double>(),
                w.at("end").get<double>(), w.at("nEnd").get<double>()};
    const json& examples = timing.at("examples");
    m.exampleSentences = examples.at("sentences").get<std::vector<int>>();
    m.examplePitch = matrixOf(examples.at("pitch"));
    m.exampleSignature = matrixOf(examples.at("signature"));
    const json& dips = timing.at("dips");
    m.dipScale = dips.at("scale").get<double>();
    for (const auto& [p, d] : dips.at("real").items())
        m.dips[p] = {d.at("contexts").get<std::vector<int>>(), matrixOf(d.at("values"))};

    for (const auto& [p, rows] : all.at("releases").items())
        for (const auto& [key, r] : rows.items())
            m.releases[p][key] = {r.at(0).get<double>(), r.at(1).get<double>(), r.at(2).get<double>()};

    m.dictionary = std::string_view(reinterpret_cast<const char*>(kWords), kWords_size);
    return m;
}

}  // namespace

const Model& model()
{
    static const Model loaded = load();
    return loaded;
}

}  // namespace downspout::sam::gecko
