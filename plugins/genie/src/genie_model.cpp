#include "genie_model.hpp"

#include "genie_dsp.hpp"
#include "genie_random.hpp"

#include "json.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>

namespace genie {

namespace {

constexpr char kMagic[4] = {'G', 'N', 'M', 'D'};
constexpr std::uint32_t kFormatVersion = 1;
constexpr std::size_t kAlign = 16;

std::uint32_t readU32(const std::uint8_t* p)
{
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8
         | static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
}

float bitsToFloat(std::uint32_t bits)
{
    float f;
    std::memcpy(&f, &bits, sizeof f);
    return f;
}

struct TensorEntry {
    std::string dtype;
    std::vector<std::size_t> shape;
    std::size_t offset = 0;
    std::size_t bytes = 0;
};

bool fail(std::string* error, const std::string& msg)
{
    if (error)
        *error = msg;
    return false;
}

} // namespace

float halfToFloat(std::uint16_t h)
{
    const std::uint32_t sign = static_cast<std::uint32_t>(h & 0x8000u) << 16;
    const std::uint32_t exp = (h >> 10) & 0x1fu;
    const std::uint32_t mant = h & 0x3ffu;
    if (exp == 0) {
        const float v = std::ldexp(static_cast<float>(mant), -24);   // zero or subnormal
        return sign ? -v : v;
    }
    if (exp == 31)
        return bitsToFloat(sign | 0x7f800000u | (mant << 13));     // inf / NaN
    return bitsToFloat(sign | ((exp + 112u) << 23) | (mant << 13));
}

DecoderState::DecoderState(const Model& model)
{
    const auto& i = model.info();
    h_ = Eigen::VectorXf::Zero(static_cast<Eigen::Index>(i.gruUnits));
    x_.resize(static_cast<Eigen::Index>(2 * i.fcUnits));
    xi_.resize(static_cast<Eigen::Index>(3 * i.gruUnits));
    hi_.resize(static_cast<Eigen::Index>(3 * i.gruUnits));
    cat_.resize(static_cast<Eigen::Index>(2 * i.fcUnits + i.gruUnits));
    fc_.resize(static_cast<Eigen::Index>(i.fcUnits));
    out_.resize(static_cast<Eigen::Index>(1 + i.harmonics + i.noiseBands));
}

void DecoderState::reset() { h_.setZero(); }

std::shared_ptr<const Model> Model::loadFile(const std::string& path, std::string* error)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        fail(error, "cannot open " + path);
        return nullptr;
    }
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return loadBytes(bytes, error);
}

bool Model::readInfoFile(const std::string& path, ModelInfo& info, std::string* error)
{
    std::ifstream in(path, std::ios::binary);
    std::uint8_t head[12];
    if (!in || !in.read(reinterpret_cast<char*>(head), 12))
        return fail(error, "cannot read " + path);
    if (std::memcmp(head, kMagic, 4) != 0 || readU32(head + 4) != kFormatVersion)
        return fail(error, path + " is not a Genie model of a supported version");
    const std::uint32_t headerLen = readU32(head + 8);
    if (headerLen > (1u << 24))
        return fail(error, path + ": header too large");
    std::string text(headerLen, '\0');
    if (!in.read(text.data(), headerLen))
        return fail(error, path + ": truncated header");
    const auto header = nlohmann::json::parse(text, nullptr, false);
    if (header.is_discarded() || !header.is_object() || header.value("arch", std::string()) != "ddsp_vst_rnnfc_v1")
        return fail(error, path + ": unsupported model header");
    ModelInfo i;
    i.arch = header.value("arch", std::string());
    i.name = header.value("name", std::string());
    i.weightDtype = header.value("weight_dtype", std::string());
    i.licence = header.value("licence", std::string());
    if (header.contains("source") && header["source"].is_object())
        i.sourceFileSha256 = header["source"].value("file_sha256", std::string());
    info = i;
    return true;
}

std::shared_ptr<const Model> Model::loadBytes(const std::vector<std::uint8_t>& bytes, std::string* error)
{
    if (bytes.size() < 12 || std::memcmp(bytes.data(), kMagic, 4) != 0) {
        fail(error, "not a Genie model (bad magic)");
        return nullptr;
    }
    const std::uint32_t version = readU32(bytes.data() + 4);
    const std::uint32_t headerLen = readU32(bytes.data() + 8);
    if (version != kFormatVersion) {
        fail(error, "unsupported model format version " + std::to_string(version));
        return nullptr;
    }
    if (12u + static_cast<std::size_t>(headerLen) > bytes.size()) {
        fail(error, "truncated model header");
        return nullptr;
    }

    auto model = std::shared_ptr<Model>(new Model());
    ModelInfo& info = model->info_;
    std::map<std::string, TensorEntry> table;
    try {
        const auto header = nlohmann::json::parse(bytes.begin() + 12, bytes.begin() + 12 + headerLen);
        info.arch = header.at("arch").get<std::string>();
        if (info.arch != "ddsp_vst_rnnfc_v1") {
            fail(error, "unsupported model architecture " + info.arch);
            return nullptr;
        }
        info.name = header.value("name", std::string());
        info.weightDtype = header.value("weight_dtype", std::string());
        info.licence = header.value("licence", std::string());
        if (header.contains("source"))
            info.sourceFileSha256 = header["source"].value("file_sha256", std::string());
        info.sampleRate = header.at("sample_rate").get<double>();
        info.frameRate = header.at("frame_rate").get<double>();
        info.harmonics = header.at("n_harmonics").get<std::size_t>();
        info.noiseBands = header.at("n_noise_bands").get<std::size_t>();
        info.gruUnits = header.at("gru_units").get<std::size_t>();
        info.fcUnits = header.at("fc_units").get<std::size_t>();
        info.layerNormEpsilon = header.at("layernorm_epsilon").get<float>();
        info.leakyAlpha = header.at("leaky_relu_alpha").get<float>();
        info.noiseBias = header.at("noise_bias").get<float>();
        const auto& es = header.at("exp_sigmoid");
        info.expSigmoidMax = es.at("max_value").get<float>();
        info.expSigmoidExponent = es.at("exponent").get<float>();
        info.expSigmoidThreshold = es.at("threshold").get<float>();
        if (header.at("gru_gate_order").get<std::string>() != "zrh" || !header.at("gru_reset_after").get<bool>()) {
            fail(error, "unsupported GRU layout");
            return nullptr;
        }
        for (const auto& t : header.at("tensors")) {
            TensorEntry e;
            e.dtype = t.at("dtype").get<std::string>();
            e.shape = t.at("shape").get<std::vector<std::size_t>>();
            e.offset = t.at("offset").get<std::size_t>();
            e.bytes = t.at("bytes").get<std::size_t>();
            table[t.at("name").get<std::string>()] = e;
        }
    } catch (const std::exception& ex) {
        fail(error, std::string("bad model header: ") + ex.what());
        return nullptr;
    }
    if (info.harmonics == 0 || info.harmonics > kMaxHarmonics || info.noiseBands < 2
        || info.noiseBands > kMaxNoiseBands || info.gruUnits == 0 || info.fcUnits == 0
        || !(info.sampleRate > 0.0) || !(info.frameRate > 0.0)) {
        fail(error, "model sizes out of range");
        return nullptr;
    }

    std::size_t base = 12 + headerLen;
    base += (kAlign - base % kAlign) % kAlign;

    // Decode one tensor, checking its shape, into dst (float32, row-major as stored).
    auto load = [&](const std::string& name, std::vector<std::size_t> shape, float* dst) -> bool {
        const auto it = table.find(name);
        if (it == table.end())
            return fail(error, "missing tensor " + name);
        const TensorEntry& e = it->second;
        if (e.shape != shape)
            return fail(error, "tensor " + name + " has the wrong shape");
        std::size_t count = 1;
        for (std::size_t d : shape)
            count *= d;
        const std::size_t width = e.dtype == "f16" ? 2 : e.dtype == "f32" ? 4 : 0;
        if (width == 0)
            return fail(error, "tensor " + name + " has unknown dtype " + e.dtype);
        if (e.bytes != count * width || base + e.offset + e.bytes > bytes.size())
            return fail(error, "tensor " + name + " is truncated");
        const std::uint8_t* p = bytes.data() + base + e.offset;
        for (std::size_t i = 0; i < count; ++i) {
            if (width == 2)
                dst[i] = halfToFloat(static_cast<std::uint16_t>(p[2 * i] | (p[2 * i + 1] << 8)));
            else
                dst[i] = bitsToFloat(readU32(p + 4 * i));
            if (!std::isfinite(dst[i]))
                return fail(error, "tensor " + name + " has non-finite values");
        }
        return true;
    };
    auto matrix = [&](const std::string& name, std::size_t rows, std::size_t cols, Matrix& m) {
        m.resize(static_cast<Eigen::Index>(rows), static_cast<Eigen::Index>(cols));
        return load(name, {rows, cols}, m.data());
    };
    auto vector = [&](const std::string& name, std::size_t n, Eigen::VectorXf& v) {
        v.resize(static_cast<Eigen::Index>(n));
        return load(name, {n}, v.data());
    };
    auto fcLayer = [&](const std::string& p, const std::string& ln, std::size_t in, Fc& layer) {
        return matrix(p + ".kernel", info.fcUnits, in, layer.kernel) && vector(p + ".bias", info.fcUnits, layer.bias)
            && vector(ln + ".gamma", info.fcUnits, layer.gamma) && vector(ln + ".beta", info.fcUnits, layer.beta);
    };

    const std::size_t g3 = 3 * info.gruUnits;
    const std::size_t nOut = 1 + info.harmonics + info.noiseBands;
    const bool ok = fcLayer("pw_fc", "pw_ln", 1, model->pw_) && fcLayer("f0_fc", "f0_ln", 1, model->f0_)
        && matrix("gru.kernel", g3, 2 * info.fcUnits, model->gruKernel_)
        && vector("gru.bias", g3, model->gruBias_)
        && matrix("gru.recurrent_kernel", g3, info.gruUnits, model->gruRecurrent_)
        && vector("gru.recurrent_bias", g3, model->gruRecurrentBias_)
        && fcLayer("out_fc", "out_ln", 2 * info.fcUnits + info.gruUnits, model->out_)
        && matrix("dense_out.kernel", nOut, info.fcUnits, model->dense_)
        && vector("dense_out.bias", nOut, model->denseBias_);
    if (!ok)
        return nullptr;
    return model;
}

void Model::fc(const Fc& layer, const Eigen::Ref<const Eigen::VectorXf>& in, Eigen::Ref<Eigen::VectorXf> out) const
{
    out.noalias() = layer.kernel * in;
    out += layer.bias;
    const float mean = out.mean();
    const float var = (out.array() - mean).square().mean();
    const float inv = 1.0f / std::sqrt(var + info_.layerNormEpsilon);
    out = ((out.array() - mean) * inv * layer.gamma.array() + layer.beta.array()).matrix();
    const float a = info_.leakyAlpha;
    out = out.unaryExpr([a](float v) { return v >= 0.0f ? v : a * v; });
}

void Model::step(DecoderState& s, float f0Scaled, float pwScaled, DecoderFrame& frame) const
{
    const auto fcN = static_cast<Eigen::Index>(info_.fcUnits);
    const auto gN = static_cast<Eigen::Index>(info_.gruUnits);

    Eigen::Matrix<float, 1, 1> scalar;
    scalar(0) = pwScaled;
    fc(pw_, scalar, s.x_.segment(0, fcN));
    scalar(0) = f0Scaled;
    fc(f0_, scalar, s.x_.segment(fcN, fcN));

    s.xi_.noalias() = gruKernel_ * s.x_;
    s.xi_ += gruBias_;
    s.hi_.noalias() = gruRecurrent_ * s.h_;
    s.hi_ += gruRecurrentBias_;
    for (Eigen::Index i = 0; i < gN; ++i) {
        const float z = 1.0f / (1.0f + std::exp(-(s.xi_[i] + s.hi_[i])));
        const float r = 1.0f / (1.0f + std::exp(-(s.xi_[gN + i] + s.hi_[gN + i])));
        const float hh = std::tanh(s.xi_[2 * gN + i] + r * s.hi_[2 * gN + i]);
        s.h_[i] = z * s.h_[i] + (1.0f - z) * hh;
    }

    s.cat_.segment(0, 2 * fcN) = s.x_;
    s.cat_.segment(2 * fcN, gN) = s.h_;
    fc(out_, s.cat_, s.fc_);
    s.out_.noalias() = dense_ * s.fc_;
    s.out_ += denseBias_;

    const float m = info_.expSigmoidMax, e = info_.expSigmoidExponent, t = info_.expSigmoidThreshold;
    frame.amplitude = expSigmoid(s.out_[0], m, e, t);
    for (std::size_t k = 0; k < info_.harmonics; ++k)
        frame.harmonics[k] = expSigmoid(s.out_[static_cast<Eigen::Index>(1 + k)], m, e, t);
    for (std::size_t k = 0; k < info_.noiseBands; ++k)
        frame.noise[k] = expSigmoid(s.out_[static_cast<Eigen::Index>(1 + info_.harmonics + k)] + info_.noiseBias, m, e, t);
}

const Model::Matrix* Model::layerKernel(const std::string& layer) const
{
    if (layer == "dense_out") return &dense_;
    if (layer == "out_fc") return &out_.kernel;
    if (layer == "pw_fc") return &pw_.kernel;
    if (layer == "f0_fc") return &f0_.kernel;
    if (layer == "gru") return &gruKernel_;
    return nullptr;
}

std::shared_ptr<const Model> Model::withPerturbations(const std::vector<Perturbation>& list) const
{
    auto copy = std::make_shared<Model>(*this);
    for (const Perturbation& p : list) {
        Matrix* w = const_cast<Matrix*>(copy->layerKernel(p.layer));
        if (!w || !(p.sigma > 0.0f))
            continue;
        const int rank = std::clamp(p.rank, 1, 4);
        // Mix the layer name into the seed so one seed gives unrelated changes per layer.
        std::uint64_t mixed = p.seed;
        for (unsigned char c : p.layer)
            mixed = (mixed ^ c) * 0x100000001b3ull;
        Rng rng(mixed);
        auto normal = [&rng] {
            double s = 0.0;
            for (int i = 0; i < 12; ++i)
                s += rng.uniform();
            return s - 6.0;
        };
        const auto rows = w->rows(), cols = w->cols();
        double sq = 0.0;
        for (Eigen::Index i = 0; i < rows; ++i)
            for (Eigen::Index j = 0; j < cols; ++j)
                sq += static_cast<double>((*w)(i, j)) * (*w)(i, j);
        const double rms = std::sqrt(sq / static_cast<double>(rows * cols));
        const double scale = static_cast<double>(p.sigma) * rms / std::sqrt(static_cast<double>(rank));
        std::vector<double> u(static_cast<std::size_t>(rows)), v(static_cast<std::size_t>(cols));
        Eigen::MatrixXd delta = Eigen::MatrixXd::Zero(rows, cols);
        for (int r = 0; r < rank; ++r) {
            // Unit-RMS vectors: a rank-1 change then has exactly sigma * rms(W) spread, even for
            // the 256x1 input layers where v is a single number.
            auto draw = [&normal](std::vector<double>& x) {
                double ss = 0.0;
                for (auto& e : x) { e = normal(); ss += e * e; }
                const double inv = 1.0 / std::sqrt(std::max(ss / static_cast<double>(x.size()), 1e-300));
                for (auto& e : x) e *= inv;
            };
            draw(u);
            draw(v);
            for (Eigen::Index i = 0; i < rows; ++i)
                for (Eigen::Index j = 0; j < cols; ++j)
                    delta(i, j) += u[static_cast<std::size_t>(i)] * v[static_cast<std::size_t>(j)];
        }
        for (Eigen::Index i = 0; i < rows; ++i)
            for (Eigen::Index j = 0; j < cols; ++j)
                (*w)(i, j) = static_cast<float>(static_cast<double>((*w)(i, j)) + scale * delta(i, j));
    }
    return copy;
}

std::uint64_t Model::weightHash() const
{
    std::uint64_t h = 0xcbf29ce484222325ull;
    auto add = [&h](const float* data, Eigen::Index n) {
        for (Eigen::Index i = 0; i < n; ++i) {
            std::uint32_t bits;
            std::memcpy(&bits, data + i, sizeof bits);
            for (int b = 0; b < 4; ++b) {
                h ^= (bits >> (8 * b)) & 0xFF;
                h *= 0x100000001b3ull;
            }
        }
    };
    for (const Fc* fc : {&pw_, &f0_, &out_}) {
        add(fc->kernel.data(), fc->kernel.size());
        add(fc->bias.data(), fc->bias.size());
        add(fc->gamma.data(), fc->gamma.size());
        add(fc->beta.data(), fc->beta.size());
    }
    for (const Matrix* m : {&gruKernel_, &gruRecurrent_, &dense_})
        add(m->data(), m->size());
    for (const Eigen::VectorXf* v : {&gruBias_, &gruRecurrentBias_, &denseBias_})
        add(v->data(), v->size());
    return h;
}

} // namespace genie
