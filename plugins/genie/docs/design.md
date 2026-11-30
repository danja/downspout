# Genie design notes

Status: design, with phase 0 (model verification) done. No plugin code or build wiring yet.

## Purpose

Genie is a breeder for sounds that have a neural network at their core. The user picks a target
(**Instrument** or **Effect**), auditions five starting points, chooses one, and Genie generates
four variants of it. Choosing again breeds from the new choice, and the loop repeats until the
user saves the result as a preset.

The network and synthesis come from DDSP (`~/github/ddsp`, magenta/ddsp, Apache-2.0). The
starting points are DDSP-VST's pretrained instrument models (see *Phase 0 findings*).

## What DDSP provides

A DDSP-VST model is a small decoder that turns two control signals into synthesiser controls at
50 frames/s. Fixed DSP then renders the audio. The shipped models match
`training/gin/models/vst/vst.gin`: 16 kHz, 50 Hz frames (hop 320), 60 harmonics, 65 noise bands.

```
f0_scaled ─► Fc(256) ─┐
pw_scaled ─► Fc(256) ─┼─► GRU(512, state in/out) ─┐
                      └───────────────────────────┴─► concat(pw, f0, gru) ─► Fc(256) ─► Dense(126)
Dense(126) = amps (1) | harmonic_distribution (60) | noise_magnitudes (65)
Harmonic(amps, dist, f0) + FilteredNoise(noise) ─► [Genie reverb / effect stage] ─► out
```

`Fc` = Dense → LayerNorm (ε 1e-3) → leaky ReLU (α 0.2). The concatenations put power before f0.

| DDSP source | Genie port | Notes |
| --- | --- | --- |
| `preprocessing.scale_f0_hz` / `scale_db` | `genie::features` | `hz_to_midi(f0)/127`; `db/80 + 1`. |
| `spectral_ops.compute_power` | `genie::features` | RMS power in dB, 1024-sample frames at 16 kHz. Effect mode only; also done inside the shipped pitch model. |
| `nn.FcStack` (1 layer per stack) | `genie::nn::Fc` | As above. |
| `nn.StatelessRnn('gru')` | `genie::nn::Gru` | Keras GRU, `reset_after=True`, gate order z, r, h, separate input and recurrent biases. One step per frame, state per voice. |
| `decoders.RnnFcDecoder` | `genie::nn::Decoder` | Exactly the graph above. |
| `core.exp_sigmoid` | `genie::dsp` | `2·sigmoid(x)^ln(10) + 1e-7` on amps and harmonics; noise gets `x − 5` first (`initial_bias`). |
| `core.normalize_harmonics`, `remove_above_nyquist` | `genie::dsp::HarmonicBank` | Partials at or above Nyquist are zeroed, then the distribution is normalised (sum 0 → divide by 1e-7). The model hard-codes 8000 Hz; Genie uses the host Nyquist. |
| `core.harmonic_synthesis` (`angular_cumsum`) | `genie::dsp::HarmonicBank` | Per-harmonic phase accumulators in double; controls linearly interpolated between frames. |
| `synths.FilteredNoise` / `core.frequency_filter` | `genie::dsp::NoiseFilter` | 65 linear bands 0–8 kHz (a 128-point FFT at 16 kHz). Per-frame zero-phase IR, windowed, applied with overlap-add. Bands are mapped by Hz. |
| `effects.FilteredNoiseReverb`, `ModDelay`, `FIRFilter` | `genie::dsp` effect stage | The shipped models contain **no** reverb, so these are Genie's own, driven by genes. |

The shipped graph also bakes in the postprocessing (the `f0_scaled` → Hz conversion, the
`exp_sigmoid` calls, the 8 kHz cut and normalisation). The converter keeps only the weights. Genie
applies that maths itself, at the host rate. This is also where the adapter genes act (below).

Because the decoder outputs controls at frame rate, the synthesiser runs natively at the host
sample rate, and instrument mode needs no audio resampling. **Bandwidth:** the models were trained
at 16 kHz, so harmonics and noise above 8 kHz were never learned. At a 48 kHz host the network still
gives up to 60 partials, but Genie decides what happens above 8 kHz: an "air" adapter gene
extrapolates the harmonic and noise tilt, and its default value reproduces DDSP-VST's sound.

**Cost.** One decoder step is about 1.87 M multiply-adds (GRU 1.57 M, output stack 0.26 M,
final Dense 0.03 M), counted from the weight shapes. At 50 frames/s that is about 94 M MAC/s per
voice, plus up to 60 partials of synthesis. Eight voices should fit on one core with Eigen
(already vendored for NAM); this is still to be measured. Blended genomes double the decoder cost.

## Runtime and model format

Genie does not link TFLite. `plugins/genie/scripts/genie_convert_model.py` (phase 2) reads a
DDSP-VST `.tflite` offline and writes a `.gmodel` file:

- `GNMD` magic, a format version, and a JSON header: architecture, layer list with shapes,
  training sample rate (16000), frame rate (50), harmonic and noise band counts (60, 65),
  display name, and source and licence strings.
- Little-endian weights in header order, each 16-byte aligned: about 1.87 M values. Each tensor
  records its own dtype (`f16` or `f32`). Weight matrices are stored as float16 (3.76 MB per
  model); biases and LayerNorm parameters stay float32.
- The header's `source.file_sha256` (the original `.tflite`) is the model's identity in presets;
  the `.gmodel`'s own SHA-256 is recorded in `models/MANIFEST` and in the golden vectors.

**Precision is a storage detail.** The C++ loader widens every tensor to float32 when it loads,
so the runtime, presets, filenames (`violin.gmodel`) and tests never depend on the stored dtype.
Switching to float32 means rerunning `genie_build_models.sh` with `GENIE_MODEL_DTYPE=f32`, which
rewrites the models, `MANIFEST` and golden vectors. Two things follow from this:
- Presets identify a model by name plus `source.file_sha256` (the hash of the original
  `.tflite`), not by the `.gmodel`'s own hash, which changes with precision. A switch therefore
  leaves every preset valid.
- C++ tests read the dtype from the file and must not assume float16.

**Weights are found by position in the graph, not by tensor name.** Melodica and Sitar were
exported with short names (`gamma`, `beta`); the other nine use full layer paths. The operator
sequence is identical in all eleven, so the converter walks the operators (the first FC is the power
stack, the second the f0 stack, and so on) and asserts every shape.

The converter also writes golden vectors: a fixed f0/power sequence run through the original
`.tflite` by an interpreter. The C++ decoder must match them to within 1e-4, the gate for phase 2.
Neither TensorFlow nor TFLite is installed here, so the golden step needs `ai-edge-litert`
installed locally with `pip --target` (no system install). Shipping the plugin does not depend
on it.

**Pitch (effect mode).** DDSP-VST's `models/pitch-detection/extract_features_micro.tflite`
(670 KB, Apache-2.0 repo) is a CREPE-style network: 6 conv layers + max-pool, a 360-bin
classifier and DDSP's power computation fused in. It takes 1024 samples at 16 kHz and outputs four
scalars (f0, confidence and power; the order is still to be confirmed). Genie ports it with the same
runtime (Conv2D, MaxPool, folded batch-norm). YIN becomes a fallback only if the port stalls.

## User flow

1. **Target.** Choose Instrument or Effect. Switching target starts a new population, so it is
   confirmed in the panel.
2. **Starters.** Five slots show starting genomes, one base model each. The default five are
   Violin, Flute, Trumpet, Saxophone and Vowels (one bowed, one breathy, one brass, one reed and
   one voice-like). **More** cycles the other six (Bassoon, Clarinet, Trombone, Tuba, Melodica,
   Sitar) into the slots. Each slot has **Preview** and **Choose**.
3. **Breed.** Choose moves the slot to the *parent* position and fills four *variant* slots.
   Each slot keeps Preview and Choose. **Regenerate** gives four fresh variants of the same
   parent; **Back** returns to the previous generation; a **Distance** knob sets how far the
   variants stray.
4. **Play and save.** The parent is the live sound: MIDI (Instrument) or audio input (Effect)
   plays it. **Save** writes a `.genie` preset; **Load** restores one into the parent slot.

**Preview.** Instrument mode renders a fixed probe phrase (a few notes across the model's
range, at two dynamics). Effect mode renders a short clip of captured input, or a built-in clip
until something has been captured. Renders run on a worker thread, are cached per genome, and
play through the output. A preview never touches the live voices.

## Genome and variation

A genome is a small description, never a copy of the weights:

```
Genome {
  base:          model id (name + sha256)
  blend:         optional second model id + amount 0..1
  conditioning:  f0 shift (st), f0 vibrato depth/rate, power offset (dB), power curve (gamma)
  adapter:       harmonic tilt (dB/oct), odd/even balance, formant warp, inharmonicity B,
                 harmonic count limit, air (above 8 kHz), noise gain, noise tilt, amp gamma
  perturbations: list of { layer, seed, rank, sigma }
  effect:        reverb mix/decay/tone, mod-delay depth/rate/mix, tone
}
```

The variation operators are layered from always safe to adventurous. **Distance** scales every
mutation step and enables the deeper layers progressively.

| Layer | Operator | Why it is feasible |
| --- | --- | --- |
| L1 adapter | Gaussian mutation of adapter genes applied to the decoder outputs before synthesis | Pure DSP on known-good controls: never unstable, always audible. Inharmonicity uses `k·f0·sqrt(1 + B·k²)` (DDSP's `Sinusoidal` path). |
| L2 conditioning | Mutate what the network *hears*: feed f0 shifted by ±12 st while the synth plays the true pitch, offset or bend the power curve | The classic DDSP timbre trick ("a violin playing an octave higher, louder"). It stays on the network's learned manifold, so it sounds natural. |
| L3 blend | Crossover = run two parents' decoders and blend their outputs (log-amps, geometric mean of harmonic distributions, noise) | All eleven models share one architecture, but they were trained separately, so interpolating weights fails (permutation symmetry). Blending outputs is stable. Costs 2× decoder. |
| L4 weights | Seeded low-rank perturbation `W += σ·‖W‖_F·u·vᵀ/√(mn)` on the output stack and final Dense first; the GRU only at high Distance | Stored as `(layer, seed, rank, σ)`, so presets stay tiny and regenerate exactly. Gives genuinely new timbres, with the highest risk of noise or silence (hence screening). |
| L5 latent (future) | Train a multi-instrument DDSP autoencoder with a 16-d `z` (`gin/models/ae.gin`) on NSynth; variants sample a neighbourhood of `z`, crossover slerps | The most principled generative route, but it needs training. Not on the critical path. |

**Selecting four.** For each request, generate about 32 candidates from the parent, render a
2-second probe for each off the audio thread, and compute a small descriptor (spectral centroid,
odd/even ratio, noisiness, harmonic-envelope MFCCs, attack time). Reject candidates that are
silent, clip, are non-finite, or sit within a minimum distance of the parent. Then pick four by
farthest-point sampling among those near the Distance target, so the four differ from the parent
*and* from each other. Choices are recorded, which later allows biasing mutation toward genes the
user keeps selecting.

**Determinism.** Mutation and perturbation use an in-repo PRNG (splitmix64/xoshiro) with its own
Box–Muller, not `std::normal_distribution`, whose output differs between standard libraries.
A preset must sound the same on Linux, macOS and Windows; a test pins the perturbed-weight hash.

## Persistence

**`.genie` preset (JSON, nlohmann).** Self-describing, diffable, and small:

```json
{
  "format": "downspout.genie", "version": 1,
  "name": "Glass Violin", "mode": "instrument",
  "base":  { "model": "violin", "source_sha256": "…" },
  "blend": { "model": "flute",  "source_sha256": "…", "amount": 0.25 },
  "conditioning": { "f0_shift_st": 7.0, "power_offset_db": -6.0, "power_gamma": 1.2 },
  "adapter": { "tilt_db_oct": -1.5, "odd_even": 0.3, "formant_warp": 1.1, "inharmonicity": 0.0004,
               "air": 0.2, "noise_gain_db": 3.0, "noise_tilt_db_oct": 0.0 },
  "perturbations": [ { "layer": "out_stack.0", "seed": 9182736455, "rank": 1, "sigma": 0.04 } ],
  "effect": { "reverb_mix": 0.3, "moddelay_mix": 0.0 },
  "performance": { "attack_ms": 20, "release_ms": 180, "glide_ms": 0, "voices": 6 },
  "lineage": [ "…sha of ancestor genomes, newest last…" ]
}
```

A preset references models by name and source hash, which is the same whatever the stored
precision. If the model is missing or its source hash differs, Genie
loads nothing, says why in the panel and keeps the current sound. Unknown keys are ignored, and
a newer `version` refuses to load.

**Plugin state.** `WANT_STATE` + `WANT_FULL_STATE`. State keys hold the parent genome, the four
current variants, the lineage stack (for Back), the target mode and the preset directory, so a
reopened project resumes mid-breeding. Performance controls (output, attack, release, tune, glide,
dry/wet, reverb mix) are ordinary automatable parameters. Preview, Choose, Regenerate and Back are
integer request counters, because DPF's VST3 bridge drops trigger writes. Slot status (rendering,
ready, rejected) comes back through output parameters.

**Files.** Presets default to `~/.config/downspout/genie/presets/` (the platform equivalent
elsewhere). Models are looked up in the installed bundle's `Resources/models/` and then in a user
models directory, so new instruments can be added without a rebuild.

## Threading

- Audio thread: voices step the decoder once per 50 Hz frame and run the synthesis.
  It never allocates and never loads anything.
- Worker thread: candidate generation, screening renders, previews and model loading.
  Results are published with an atomic pointer swap, and superseded objects are parked until
  the audio thread releases them (the NAM pattern).
- `activate()` and sample-rate changes clear voice and GRU state only. They keep the genomes.

## Phase 0 findings (2026-11-30)

- **Source.** `https://storage.googleapis.com/ddsp-vst/releases/DDSP-VST-Models.zip`, 76,669,561
  bytes, SHA-256 `bbb0f4a61be86d8b52460b21210016945899d78f031b99a844a3771e9a2a5308`. It contains
  eleven `.tflite` models (Bassoon, Clarinet, Flute, Melodica, Saxophone, Sitar, Trombone, Trumpet,
  Tuba, Violin, Vowels; ~7.5 MB each, dated April–May 2022), a `LICENSE`, and macOS `__MACOSX`
  debris, which is ignored.
- **Licence.** The zip's own `LICENSE` is Apache-2.0, "Copyright 2022 Google LLC." Redistribution
  is allowed if the licence and notice are kept, so the models may ship in the bundle.
- **Pitch model.** `extract_features_micro.tflite` from the ddsp-vst repo, 671,569 bytes, SHA-256
  `98ade06772f9ca6ac64789fd843f14aeddf709084bbc76f060761b141837d0a2`.
- **Architecture.** Verified by reading the graphs (see *What DDSP provides*). All eleven share
  one operator sequence and identical weight shapes; only Melodica and Sitar's tensor names differ.
  The models take one frame per call with explicit GRU state, so they are already built for
  streaming.
- **Tooling** (`plugins/genie/scripts/`; `pip install --target <dir> tflite numpy ai-edge-litert`,
  then run with `PYTHONPATH=<dir>`):
  - `inspect_tflite.py` dumps a model's inputs/outputs, operators and constants.
  - `genie_convert_model.py` writes a `.gmodel` (`--dtype f16|f32`), checking every baked-in
    constant and weight shape.
  - `genie_reference.py` is the float64 NumPy decoder: `compare` against TFLite, and `golden`
    vectors for the C++ tests.

## Plan

0. ~~Verify the source.~~ Done; see above. The user chose float16 storage (option 2),
   conditional on accuracy. **Measured (2026-11-30)** with `genie_reference.py compare`
   (30 s phrase: notes MIDI 36–96, rests, vibrato, power random walk):
   - The float64 NumPy reference with **float32** weights matches the TFLite interpreter within
     2e-6 (Violin, Sitar). This validates the positional mapping and the maths above.
   - **float16** matrices (3.76 MB per model, 41 MB for all eleven) give a worst absolute error of
     5.8e-5 to 2.3e-3 per model, so they **fail the 1e-4 criterion**. As levels, the worst
     audible partial (above −60 dBFS) is within 0.03–0.17 dB and noise bands within 0.04–0.14 dB.
     Over a 2-minute run (Sitar) the error does not drift (mean ~9e-5 in each 30 s quarter). The
     worst audible partial error is 0.25 dB. The largest absolute error came during silence
     (a −89 dBFS partial).
   - **Accepted (2026-11-30): float16 for now, with float32 kept easy to switch back to.** The test
     contract is in two parts. (a) Implementation correctness: the C++ decoder matches the NumPy
     reference run on the *same* `.gmodel` within 1e-4 (`tests/data/{violin,sitar}.golden.json`,
     120 frames each, tagged with the model's SHA-256). (b) Storage fidelity:
     `genie_reference.py check --max-db 0.3` against the original `.tflite`, run by
     `genie_build_models.sh`. All eleven pass (0.04–0.17 dB), and the check was confirmed to fail
     at a 0.01 dB limit.
   - Committed: `plugins/genie/models/` (11 × 3.76 MB, `LICENSE`, `MANIFEST`, `README.md` with
     provenance and the Apache-2.0 modification notice). Next is phase 1.
1. **DSP core**: harmonic bank, noise filter, scaling, effect stage. Tests against golden output
   produced by the local `ddsp` Python (a repo script, not `/tmp`).
2. **Decoder runtime + converter**: `.gmodel` reader, Fc/GRU/Dense, positional weight mapping,
   and the golden-vector match (1e-4) for all eleven models.
3. **Instrument engine**: MIDI → f0 (tune, glide, vibrato) and power (ADSR in dB, velocity),
   polyphonic voices each with their own GRU state. Tests: stopped transport, note
   stealing, block-size invariance, every performance parameter audible.
4. **Genome, operators, screening, presets**: determinism across runs, preset round-trip,
   every gene audibly changes the render, screening rejects silence/clipping/non-finite output,
   and four variants are mutually distinct.
5. **DPF wrapper + Magneto-style UI**: target switch, five slot cards (name, harmonic-
   fingerprint plot, Preview/Choose), More, Distance, Regenerate, Back, Save/Load, performance
   strip. Then the full new-plugin checklist and screenshot review.
6. **Effect mode**: 16 kHz decimator, port of the micro pitch model, reported latency (≥ one
   1024-sample frame at 16 kHz, i.e. 64 ms, plus the decimator), dry/wet.
7. **Future**: L5 latent model training script; user-preference-biased mutation.

## Assumptions and risks

- **Monophonic models.** DDSP is trained on monophonic solo recordings. Instrument mode gets
  polyphony from one decoder per voice. Effect mode is useful only on monophonic pitched
  input; drums and chords will track badly, and the docs must say so.
- **8 kHz training bandwidth.** Everything above 8 kHz is Genie's invention (the air gene).
  Check that the default sounds like DDSP-VST, not dull and not hissy.
- **Effect latency.** The 1024-sample analysis window at 16 kHz means at least 64 ms. That is
  acceptable for a timbre-transfer effect but must be reported to the host.
- **Starter set.** "Standard instruments" is limited to these eleven. Others (piano, guitar)
  need training (the L5 path).
- **Weight perturbation** can produce noise. Screening and the Distance gating of L4 are the
  mitigation; if listening shows L4 is rarely chosen, drop it rather than tune it forever.
