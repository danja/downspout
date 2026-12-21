#include "genie_breeder.hpp"
#include "genie_session.hpp"

#include "genie_dsp.hpp"
#include "genie_fft.hpp"

#include <algorithm>
#include <cmath>
#include <complex>

namespace genie {

namespace {

struct ProbeNote {
    double on, off;
    int note, velocity;
};

constexpr ProbeNote kProbe[] = {
    {0.00, 0.45, 55, 100},
    {0.50, 0.95, 64, 50},
    {1.00, 1.45, 72, 120},
    {1.50, kProbeNotesEnd, 60, 85},
};

double dbPower(double p) { return 10.0 * std::log10(std::max(p, 1e-20)); }

} // namespace

ProbeAudio renderProbe(const ResolvedSound& sound, double sampleRate)
{
    Instrument inst;
    EffectStage fx;
    inst.prepare(sampleRate);
    fx.prepare(sampleRate);
    applySound(sound, inst, fx);

    struct Timed {
        std::size_t at;
        MidiEvent e;
    };
    std::vector<Timed> events;
    for (const ProbeNote& n : kProbe) {
        MidiEvent on, off;
        on.data[0] = 0x90;
        on.data[1] = static_cast<std::uint8_t>(n.note);
        on.data[2] = static_cast<std::uint8_t>(n.velocity);
        off.data[0] = 0x80;
        off.data[1] = static_cast<std::uint8_t>(n.note);
        events.push_back({static_cast<std::size_t>(std::lround(n.on * sampleRate)), on});
        events.push_back({static_cast<std::size_t>(std::lround(n.off * sampleRate)), off});
    }
    std::stable_sort(events.begin(), events.end(), [](const Timed& a, const Timed& b) { return a.at < b.at; });

    ProbeAudio out;
    out.sampleRate = sampleRate;
    const auto total = static_cast<std::size_t>(std::lround(kProbeSeconds * sampleRate));
    out.left.assign(total, 0.0f);
    out.right.assign(total, 0.0f);
    std::vector<float> mono(512);
    std::vector<MidiEvent> block;
    std::size_t e = 0;
    for (std::size_t pos = 0; pos < total; pos += mono.size()) {
        const std::size_t n = std::min(mono.size(), total - pos);
        block.clear();
        while (e < events.size() && events[e].at < pos + n) {
            MidiEvent m = events[e].e;
            m.offset = static_cast<std::uint32_t>(events[e].at - pos);
            block.push_back(m);
            ++e;
        }
        inst.process(mono.data(), n, block.data(), block.size());
        fx.process(mono.data(), out.left.data() + pos, out.right.data() + pos, n);
    }
    return out;
}

Descriptor describe(const ProbeAudio& audio)
{
    Descriptor d;
    const std::size_t total = std::min(audio.left.size(), audio.right.size());
    const double sr = audio.sampleRate;
    const auto notesEnd = std::min(total, static_cast<std::size_t>(kProbeNotesEnd * sr));

    double during = 0.0, after = 0.0, ll = 0.0, rr = 0.0, lr = 0.0;
    std::vector<double> mono(total);
    for (std::size_t i = 0; i < total; ++i) {
        const double l = audio.left[i], r = audio.right[i];
        if (!std::isfinite(l) || !std::isfinite(r)) {
            d.finite = false;
            return d;
        }
        d.peak = std::max({d.peak, std::fabs(l), std::fabs(r)});
        mono[i] = 0.5 * (l + r);
        const double p = 0.5 * (l * l + r * r);
        (i < notesEnd ? during : after) += p;
        ll += l * l;
        rr += r * r;
        lr += l * r;
    }
    d.levelDb = dbPower(during / static_cast<double>(std::max<std::size_t>(notesEnd, 1)));
    d.tailDb = dbPower(after) - dbPower(during);
    d.width = ll > 0.0 && rr > 0.0 ? 1.0 - std::fabs(lr / std::sqrt(ll * rr)) : 0.0;

    // Attack of the first note: 10 ms envelope; time to reach 70 % of its peak.
    const auto win = std::max<std::size_t>(1, static_cast<std::size_t>(0.01 * sr));
    const auto firstEnd = std::min(total, static_cast<std::size_t>(kProbe[0].off * sr));
    std::vector<double> env;
    for (std::size_t s = 0; s + win <= firstEnd; s += win) {
        double p = 0.0;
        for (std::size_t i = s; i < s + win; ++i) p += mono[i] * mono[i];
        env.push_back(std::sqrt(p / static_cast<double>(win)));
    }
    const double envPeak = env.empty() ? 0.0 : *std::max_element(env.begin(), env.end());
    for (std::size_t k = 0; k < env.size(); ++k) {
        if (envPeak > 0.0 && env[k] >= 0.7 * envPeak) {
            d.attackS = static_cast<double>(k * win) / sr;
            break;
        }
    }

    // Spectral features over the notes: 1024-point Hann frames, hop 512, frames within 50 dB
    // of the loudest, energy-weighted.
    constexpr std::size_t N = 1024;
    Fft fft;
    fft.prepare(N);
    std::vector<std::complex<double>> buf(N);
    std::vector<double> window(N);
    for (std::size_t i = 0; i < N; ++i) window[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(i) / N);
    const double binHz = sr / static_cast<double>(N);
    const double hiHz = std::min(12000.0, 0.5 * sr);
    std::array<double, Descriptor::kBands + 1> edges{};
    for (int b = 0; b <= Descriptor::kBands; ++b)
        edges[static_cast<std::size_t>(b)] = 100.0 * std::pow(hiHz / 100.0, static_cast<double>(b) / Descriptor::kBands);

    struct Frame {
        double energy, centroid, flatness;
        std::array<double, Descriptor::kBands> bands;
    };
    std::vector<Frame> frames;
    for (std::size_t s = 0; s + N <= notesEnd; s += N / 2) {
        for (std::size_t i = 0; i < N; ++i) buf[i] = {mono[s + i] * window[i], 0.0};
        fft.forward(buf.data());
        Frame f{};
        double num = 0.0, logSum = 0.0, peakBin = 0.0;
        int count = 0;
        for (std::size_t k = 1; k < N / 2; ++k)
            peakBin = std::max(peakBin, std::norm(buf[k]));
        // Flatness floors each bin 60 dB below the frame's peak bin: otherwise the deep valleys
        // between harmonics send every pitched sound's geometric mean to ~0, hiding the noise.
        const double floorP = std::max(peakBin * 1e-6, 1e-30);
        for (std::size_t k = 1; k < N / 2; ++k) {
            const double hz = static_cast<double>(k) * binHz;
            if (hz < edges[0] || hz >= hiHz)
                continue;
            const double p = std::norm(buf[k]);
            f.energy += p;
            num += p * hz;
            logSum += std::log(std::max(p, floorP));
            ++count;
            const auto b = static_cast<std::size_t>(std::clamp(
                std::floor(Descriptor::kBands * std::log(hz / 100.0) / std::log(hiHz / 100.0)), 0.0, Descriptor::kBands - 1.0));
            f.bands[b] += p;
        }
        if (count == 0 || f.energy <= 0.0)
            continue;
        f.centroid = num / f.energy;
        double floored = 0.0;
        for (std::size_t k = 1; k < N / 2; ++k) {
            const double hz = static_cast<double>(k) * binHz;
            if (hz >= edges[0] && hz < hiHz)
                floored += std::max(std::norm(buf[k]), floorP);
        }
        f.flatness = std::exp(logSum / count) / (floored / count);
        frames.push_back(f);
    }
    double maxEnergy = 0.0;
    for (const Frame& f : frames) maxEnergy = std::max(maxEnergy, f.energy);
    double weight = 0.0;
    d.flatnessDb = 0.0;
    for (const Frame& f : frames) {
        if (f.energy < maxEnergy * 1e-5)
            continue;
        weight += f.energy;
        d.centroidOct += f.energy * std::log2(f.centroid / 1000.0);
        d.flatnessDb += f.energy * dbPower(f.flatness);
        for (int b = 0; b < Descriptor::kBands; ++b)
            d.bandsDb[static_cast<std::size_t>(b)] += f.energy * dbPower(f.bands[static_cast<std::size_t>(b)] / f.energy);
    }
    if (weight > 0.0) {
        d.centroidOct /= weight;
        d.flatnessDb /= weight;
        for (double& b : d.bandsDb) b /= weight;
    } else {
        d.flatnessDb = -60.0;
        d.bandsDb.fill(-200.0);
    }
    return d;
}

double descriptorDistance(const Descriptor& a, const Descriptor& b)
{
    auto sq = [](double x) { return x * x; };
    double s = sq((a.levelDb - b.levelDb) / 6.0) + sq((a.centroidOct - b.centroidOct) / 0.5)
             + sq((a.flatnessDb - b.flatnessDb) / 3.0) + sq((a.attackS - b.attackS) / 0.05)
             + sq((std::max(a.tailDb, -60.0) - std::max(b.tailDb, -60.0)) / 10.0) + sq((a.width - b.width) / 0.2);
    // The band shape counts as one feature in total: mean squared difference over 6 dB.
    double bands = 0.0;
    for (int k = 0; k < Descriptor::kBands; ++k) {
        const auto i = static_cast<std::size_t>(k);
        bands += sq((std::max(a.bandsDb[i], -80.0) - std::max(b.bandsDb[i], -80.0)) / 6.0);
    }
    s += bands / Descriptor::kBands;
    return std::sqrt(s);
}

namespace {

float reflect(double v, float lo, float hi)
{
    for (int i = 0; i < 4 && (v < lo || v > hi); ++i)
        v = v < lo ? 2.0 * lo - v : 2.0 * hi - v;
    return std::clamp(static_cast<float>(v), lo, hi);
}

bool mutateGene(Genome& g, const GeneSpec& s, double sigma, Rng& rng)
{
    const float before = g.*s.member;
    float v = reflect(static_cast<double>(before) + rng.gaussian() * sigma * s.step, s.min, s.max);
    if (s.integer)
        v = std::round(v);
    g.*s.member = v;
    return v != before;
}

} // namespace

Genome mutate(const Genome& parent, float distance, Rng& rng, const std::vector<ModelRef>& catalog)
{
    const double d = std::clamp(static_cast<double>(distance), 0.0, 1.0);
    const double sigma = 0.3 + 1.7 * d;
    Genome g = parent;

    std::vector<const GeneSpec*> engineGenes;
    bool changed = false;
    for (const GeneSpec& s : geneSpecs()) {
        const bool effect = s.layer == GeneLayer::Effect;
        if (!effect)
            engineGenes.push_back(&s);
        const double p = effect ? 0.15 + 0.2 * d : 0.25 + 0.35 * d;
        if (rng.uniform() < p) {
            const bool c = mutateGene(g, s, sigma, rng);
            changed = changed || (c && !effect);
        }
    }
    for (int tries = 0; !changed && tries < 8; ++tries)
        changed = mutateGene(g, *engineGenes[rng.below(engineGenes.size())], sigma, rng);

    // L3 blend.
    std::vector<ModelRef> others;
    for (const ModelRef& r : catalog)
        if (r.model != g.base.model)
            others.push_back(r);
    if (g.blend.empty()) {
        if (!others.empty() && rng.uniform() < 0.1 + 0.3 * d) {
            g.blend = others[rng.below(others.size())];
            g.blendAmount = static_cast<float>(rng.uniform(0.15, 0.3 + 0.4 * d));
        }
    } else {
        g.blendAmount = reflect(g.blendAmount + rng.gaussian() * 0.15 * sigma, 0.0f, 1.0f);
        if (!others.empty() && rng.uniform() < 0.1 * d)
            g.blend = others[rng.below(others.size())];
        if (g.blendAmount < 0.05f) {
            g.blend = {};
            g.blendAmount = 0.0f;
        }
    }

    // L4 perturbations.
    if (!g.perturbations.empty() && rng.uniform() < 0.2 * d)
        g.perturbations.erase(g.perturbations.begin() + static_cast<std::ptrdiff_t>(rng.below(g.perturbations.size())));
    if (d > 0.3 && rng.uniform() < 0.8 * (d - 0.3)) {
        const auto& layers = perturbableLayers();   // "gru" last
        const std::size_t choices = d > 0.7 ? layers.size() : layers.size() - 1;
        Perturbation p;
        p.layer = layers[rng.below(choices)];
        p.seed = rng.next();
        p.rank = 1 + static_cast<int>(rng.below(2));
        p.sigma = static_cast<float>(rng.uniform(0.02, 0.02 + 0.1 * d));
        if (g.perturbations.size() >= kMaxPerturbations)
            g.perturbations.pop_back();
        g.perturbations.push_back(p);
    }

    g.lineage.push_back(genomeId(parent));
    clampGenome(g);
    return g;
}

static Genome recombine(const Genome& a, const Genome& b, float distance, Rng& rng,
                  bool mutation)
{
    const double d = std::clamp(static_cast<double>(distance), 0.0, 1.0);

    // Randomly assign which genome is the base and which is the blend.
    const bool aFirst = rng.uniform() < 0.5;
    Genome g = aFirst ? a : b;
    const Genome& secondary = aFirst ? b : a;

    // Set up blend (unless both parents share the same base model).
    if (g.base != secondary.base) {
        g.blend = secondary.base;
        g.blendAmount = static_cast<float>(rng.uniform(0.25, 0.75));
    }

    // Per-gene uniform crossover: each gene is a Uniform(0,1)-weighted average of a and b.
    for (const GeneSpec& s : geneSpecs()) {
        const float t = static_cast<float>(rng.uniform());
        float v = t * (a.*s.member) + (1.0f - t) * (b.*s.member);
        if (s.integer)
            v = std::round(v);
        g.*s.member = v;
    }

    g.lineage = {genomeId(a), genomeId(b)};
    if (!mutation) {
        clampGenome(g);
        return g;
    }

    // Light per-gene mutation for variety among candidates.
    const double sigma = 0.3 + 0.7 * d;
    for (const GeneSpec& s : geneSpecs()) {
        const double p = s.layer == GeneLayer::Effect ? 0.1 + 0.1 * d : 0.15 + 0.2 * d;
        if (rng.uniform() < p)
            mutateGene(g, s, sigma, rng);
    }

    // L4 perturbations: start fresh, add one at higher distance.
    g.perturbations.clear();
    if (d > 0.3 && rng.uniform() < 0.4 * (d - 0.3)) {
        const auto& layers = perturbableLayers();
        const std::size_t choices = d > 0.7 ? layers.size() : layers.size() - 1;
        Perturbation p;
        p.layer = layers[rng.below(choices)];
        p.seed = rng.next();
        p.rank = 1 + static_cast<int>(rng.below(2));
        p.sigma = static_cast<float>(rng.uniform(0.02, 0.02 + 0.1 * d));
        g.perturbations.push_back(p);
    }

    clampGenome(g);
    return g;
}

Genome crossbreed(const Genome& a, const Genome& b, float distance, Rng& rng,
                  const std::vector<ModelRef>&)
{
    return recombine(a, b, distance, rng, true);
}

Genome BreedRequest::child(Rng& rng) const
{
    // Draw without replacement. Give a favourite as much weight as
    // a whole population of neutral candidates.
    auto draw = [&](const Member* exclude) {
        std::vector<const Member*> tickets;
        for (const Member& m : pool)
            if (&m != exclude && m.vote >= 0)
                tickets.insert(tickets.end(), m.vote ? pool.size() : 1, &m);
        return tickets[rng.below(tickets.size())];
    };
    const Member* a = draw(nullptr);
    const Member* b = draw(a);
    const bool mutation = rng.uniform() < 0.15;
    Genome g = recombine(a->sound, b->sound, distance, rng, mutation);
    g.name = g.base.model + " #" + genomeId(g).substr(0, 6);
    return g;
}

std::vector<Genome> BreedResult::variants() const
{
    std::vector<Genome> out;
    for (std::size_t i : chosen)
        out.push_back(candidates[i].genome);
    return out;
}

namespace {

std::string familyName(const std::string& name)
{
    const auto hash = name.rfind(" #");
    return hash == std::string::npos ? name : name.substr(0, hash);
}

bool cancelled(const BreedOptions& o) { return o.cancel && o.cancel->load(std::memory_order_relaxed); }

} // namespace

BreedResult breed(const Genome& parent, ModelLibrary& library, const BreedOptions& options)
{
    BreedResult result;
    ResolvedSound parentSound;
    if (!resolve(parent, library, parentSound, &result.error))
        return result;
    result.parent = describe(renderProbe(parentSound, options.probeRate));
    if (!result.parent.finite) {
        result.error = "the parent sound produces non-finite output";
        return result;
    }

    std::vector<ModelRef> catalog;
    for (const LibraryEntry& e : library.entries())
        catalog.push_back(e.ref);

    const float d = std::clamp(options.distance, 0.0f, 1.0f);
    const int pick = std::max(1, options.pick);
    const int perRound = std::max(pick, options.candidates);
    std::vector<std::size_t> passed;
    std::uint64_t seedState = options.seed;
    const std::uint64_t seedBase = splitmix64(seedState);
    for (int i = 0; i < 2 * perRound && !(i >= perRound && static_cast<int>(passed.size()) >= pick); ++i) {
        if (cancelled(options)) {
            result.error = "cancelled";
            return result;
        }
        // Each candidate has its own stream, so candidate i does not depend on the others. The
        // seed is hashed before the index is added: with seed + i, seed s + 1 (Regenerate) repeated
        // 31 of seed s's 32 candidates.
        std::uint64_t st = seedBase + static_cast<std::uint64_t>(i);
        Rng rng(splitmix64(st));
        Candidate c;
        if (options.secondParent)
            c.genome = crossbreed(parent, *options.secondParent, d, rng, catalog);
        else
            c.genome = mutate(parent, d, rng, catalog);
        c.genome.name = familyName(parent.name) + " #" + genomeId(c.genome).substr(0, 4);
        ResolvedSound sound;
        std::string err;
        if (!resolve(c.genome, library, sound, &err)) {
            c.rejected = err;
        } else {
            c.descriptor = describe(renderProbe(sound, options.probeRate));
            if (!c.descriptor.finite)
                c.rejected = "non-finite output";
            else if (c.descriptor.peak > 1.0)
                c.rejected = "clips";
            else if (c.descriptor.levelDb < -60.0)
                c.rejected = "silent";
            else {
                c.distance = descriptorDistance(result.parent, c.descriptor);
                if (c.distance < kMinParentDistance)
                    c.rejected = "too close to the parent";
            }
        }
        if (c.rejected.empty())
            passed.push_back(result.candidates.size());
        result.candidates.push_back(std::move(c));
        if (options.progress)
            options.progress->store(static_cast<int>(result.candidates.size()), std::memory_order_relaxed);
    }

    result.target = 0.75 + 3.25 * d;
    std::vector<std::size_t> preferred;
    for (std::size_t i : passed) {
        const double x = result.candidates[i].distance;
        if (x >= 0.5 * result.target && x <= 2.0 * result.target)
            preferred.push_back(i);
    }
    const std::vector<std::size_t>& pool = static_cast<int>(preferred.size()) >= pick ? preferred : passed;
    if (!pool.empty()) {
        std::size_t first = pool.front();
        for (std::size_t i : pool)
            if (std::fabs(result.candidates[i].distance - result.target)
                < std::fabs(result.candidates[first].distance - result.target))
                first = i;
        result.chosen.push_back(first);
        while (static_cast<int>(result.chosen.size()) < pick && result.chosen.size() < pool.size()) {
            std::size_t best = pool.front();
            double bestScore = -1.0;
            for (std::size_t i : pool) {
                if (std::find(result.chosen.begin(), result.chosen.end(), i) != result.chosen.end())
                    continue;
                double nearest = 1e300;
                for (std::size_t j : result.chosen)
                    nearest = std::min(nearest, descriptorDistance(result.candidates[i].descriptor, result.candidates[j].descriptor));
                if (nearest > bestScore) {
                    bestScore = nearest;
                    best = i;
                }
            }
            result.chosen.push_back(best);
        }
    }
    result.ok = true;
    return result;
}

} // namespace genie
