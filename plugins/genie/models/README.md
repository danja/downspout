# Genie models

Eleven DDSP-VST instrument decoders converted to Genie's `.gmodel` format:
bassoon, clarinet, flute, melodica, saxophone, sitar, trombone, trumpet, tuba, violin, vowels.

## Provenance and licence

- Source: `https://storage.googleapis.com/ddsp-vst/releases/DDSP-VST-Models.zip`
  (SHA-256 `bbb0f4a61be86d8b52460b21210016945899d78f031b99a844a3771e9a2a5308`), the archive
  that magenta/ddsp-vst's `scripts/download-models.sh` fetches.
- Licence: Apache-2.0, "Copyright 2022 Google LLC". `LICENSE` is the archive's own file, unmodified.
- Modification notice (Apache-2.0 §4b): these files are **derived** from the original `.tflite`
  models. Only the decoder weights were extracted, the weight matrices were re-encoded as
  IEEE float16, and the graph's fixed postprocessing is re-implemented in Genie's code.
  Each file's JSON header records its source `.tflite` SHA-256 and the archive SHA-256.
- Distributions that include these files must include `LICENSE` with them.

## Precision

The weight matrices are stored as **float16** (biases and LayerNorm parameters stay float32),
which halves the size to 3.76 MB per model. Each tensor's dtype is recorded in the file header,
and Genie widens everything to float32 at load. Code and filenames therefore do not depend on
the stored precision.

Fidelity against the original `.tflite` (`genie_reference.py check`, 30 s test phrase):
0.04–0.17 dB worst level error on audible partials and noise bands, against a 0.3 dB limit.
The absolute output error (up to 2.3e-3) exceeds 1e-4, which is why the limit is stated in dB.
See `../docs/design.md`.

## Rebuilding / switching to float32

```sh
pip install --target ~/genie-pylib tflite numpy ai-edge-litert
GENIE_PYLIB=~/genie-pylib GENIE_MODEL_DTYPE=f32 plugins/genie/scripts/genie_build_models.sh
```

This rewrites every `.gmodel`, `MANIFEST`, and the C++ golden vectors in `../tests/data/`
(which record the SHA-256 of the model they were generated from, so stale vectors fail).
float32 doubles the size to 7.5 MB per model (83 MB in total). The build is reproducible:
the same archive and dtype give byte-identical files.
