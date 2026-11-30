#pragma once

// Genie's DDSP decoder: .gmodel loading and one streaming step per frame.
//
// Architecture (DDSP training/decoders.RnnFcDecoder as exported by DDSP-VST; see
// docs/design.md for how it was read out of the .tflite graphs):
//   pw  = Fc(pw_scaled)            Fc = Dense -> LayerNorm -> leaky ReLU
//   f0  = Fc(f0_scaled)
//   h'  = GRU(concat(pw, f0), h)   Keras GRU, reset_after, gate order z r h
//   y   = Dense(Fc(concat(pw, f0, h')))  -> 1 + nHarmonics + nNoise logits
// Outputs are exp_sigmoid'd (noise after adding the noise bias). Harmonics are
// NOT normalised here: the cutoff is a synthesis decision (normalizeHarmonics).
//
// A Model is immutable after load and shared by every voice; each voice owns a
// DecoderState. step() does not allocate. Weights may be stored as float16 or
// float32 per tensor; both load to float32, so nothing downstream depends on the
// stored precision.

#include <Eigen/Core>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace genie {

inline constexpr std::size_t kMaxHarmonics = 64;
inline constexpr std::size_t kMaxNoiseBands = 128;

struct ModelInfo {
    std::string name;
    std::string arch;
    std::string weightDtype;       // as stored: "f16" or "f32"
    std::string sourceFileSha256;  // identity of the original .tflite (precision-independent)
    std::string licence;
    double sampleRate = 16000.0;
    double frameRate = 50.0;
    std::size_t harmonics = 60;
    std::size_t noiseBands = 65;
    std::size_t gruUnits = 512;
    std::size_t fcUnits = 256;
    float layerNormEpsilon = 1e-3f;
    float leakyAlpha = 0.2f;
    float noiseBias = -5.0f;
    float expSigmoidMax = 2.0f;
    float expSigmoidExponent = 10.0f;
    float expSigmoidThreshold = 1e-7f;
};

struct DecoderFrame {
    float amplitude = 0.0f;
    std::array<float, kMaxHarmonics> harmonics{};   // exp_sigmoid'd, unnormalised
    std::array<float, kMaxNoiseBands> noise{};      // exp_sigmoid(x + noise bias)
};

// Genome layer L4: a seeded low-rank change to one weight matrix,
//   W += sigma * rms(W) * sum_r u_r v_r^T / sqrt(rank)
// with u, v drawn from Rng(seed mixed with the layer name) as Irwin-Hall sums
// (12 uniforms - 6, plain IEEE additions: no libm transcendental can make a preset
// regenerate differently on another platform), each scaled to unit RMS. A rank-1
// change therefore has RMS exactly sigma * rms(W); higher ranks approximately. Layers: "dense_out", "out_fc",
// "pw_fc", "f0_fc", "gru" (the GRU input kernel; the recurrent kernel is never
// touched, so a perturbation cannot make the recurrence itself unstable).
struct Perturbation {
    std::string layer;
    std::uint64_t seed = 0;
    int rank = 1;               // 1..4
    float sigma = 0.0f;         // 0..0.5
    bool operator==(const Perturbation&) const = default;
};

class Model;

class DecoderState {
public:
    explicit DecoderState(const Model& model);
    void reset();   // zero the GRU state

private:
    friend class Model;
    Eigen::VectorXf h_, x_, xi_, hi_, cat_, fc_, out_;
};

class Model {
public:
    using Matrix = Eigen::Matrix<float, Eigen::Dynamic, Eigen::Dynamic, Eigen::RowMajor>;

    // Returns nullptr and fills error on failure.
    static std::shared_ptr<const Model> loadFile(const std::string& path, std::string* error);
    static std::shared_ptr<const Model> loadBytes(const std::vector<std::uint8_t>& bytes, std::string* error);
    // Header only (name, arch, dtype, source hash, licence; no weights): for listing a library.
    static bool readInfoFile(const std::string& path, ModelInfo& info, std::string* error);

    const ModelInfo& info() const { return info_; }

    // A copy with the perturbations applied in order (allocates ~7.5 MB; worker thread only).
    // Unknown layers are skipped. Deterministic for a given model and list.
    std::shared_ptr<const Model> withPerturbations(const std::vector<Perturbation>& list) const;

    // FNV-1a-64 over every weight's bit pattern (tests; identifies a perturbed model).
    std::uint64_t weightHash() const;
    // Read access for tests: the kernel a perturbation layer name refers to, or nullptr.
    const Matrix* layerKernel(const std::string& layer) const;

    // One decoder frame. Inputs are DDSP-scaled (scaleF0Hz, scaleDb).
    void step(DecoderState& state, float f0Scaled, float pwScaled, DecoderFrame& out) const;

private:
    friend class DecoderState;
    struct Fc {
        Matrix kernel;
        Eigen::VectorXf bias, gamma, beta;
    };
    void fc(const Fc& layer, const Eigen::Ref<const Eigen::VectorXf>& in, Eigen::Ref<Eigen::VectorXf> out) const;

    ModelInfo info_;
    Fc pw_, f0_, out_;
    Matrix gruKernel_, gruRecurrent_, dense_;
    Eigen::VectorXf gruBias_, gruRecurrentBias_, denseBias_;
};

float halfToFloat(std::uint16_t h);

} // namespace genie
