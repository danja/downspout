# scripts/

Reusable automation for building, packaging, and composing with Downspout
plugins.  Scripts that produce REAPER projects write their output to
`artifacts/reaper/`.

---

## REAPER composition scripts

### `create-generative-suite-reaper-project.lua`

Builds a broad showcase of the Downspout generative suite: Conductor driving
form, Harmonic Atlas, Polymeter → DrumKit, Mnemosyne motif memory, Drift pad,
and Mosaic texture, all wired through Resonance Garden and Orbit.  Intended as
an orientation project for the full plugin roster.

Run from REAPER → Actions → Load ReaScript.  Output:
`artifacts/reaper/generative-workstation-lab.RPP`

### `mosaic-showcase.lua`

48-bar piece at 90 BPM in D minor that puts **Mosaic** centre-stage as a
grain/collage instrument.  Uses the zero-crossing onset snap introduced in this
build so short attack times (~5 ms) work without clicks.

**Arrangement in four sections:**

| Section | Bars | Content |
|---------|------|---------|
| A | 1–12 | Mosaic sparse grains (2-beat grid) through P-Mix rhythmic gate |
| B | 13–24 | Orchid texture enters: Canticle chords freeze-held and MIDI pitch-shifted |
| C | 25–36 | Full density — DrumGen/DrumKit and BassGen/Basilico join |
| D | 37–48 | Fade: Mosaic returns to sparse grid, low velocities |

Shared Ambo reverb bus receives sends from Mosaic and Orchid.  Guardian
limiter on the master.

**Setup:** load 1–4 WAV files into Mosaic's sample slots before pressing Play.
Set BassGen root = D, scale = Minor; choose Basilico Dub model.

Output: `artifacts/reaper/mosaic-showcase.RPP`

### `reaper-modal-jazz-arrangement.py`

Emits a REAPER-MCP MIDI arrangement recipe as JSON (relative-time note dicts
compatible with `create_midi_clip`).  Produces an original modal-jazz
vocabulary rather than transcribing any existing piece.

Run standalone; pipe output to the REAPER MCP bridge.

### `add-reaper-organ-accompaniment.py`
### `add-reaper-volume-envelopes.py`
### `extend-reaper-fire-trio.py`
### `rephrase-reaper-clarinet.py`
### `revoice-reaper-clarinet.py`

Project-specific editing scripts for the fire-trio and modal-jazz-suite sessions
in `artifacts/reaper/`.  Each script targets a named RPP file and applies a
single focused transformation (reharmonise, add envelopes, swap instrument,
extend length, etc.).

---

## Plugin catalog

### `generate-catalog.sh`

Regenerates `docs/catalog.json` and `docs/catalog.ttl`, the machine-readable description of every plugin that
agents use to place and set plugins in REAPER, then checks every `plugins/*/profile.ttl`. Builds LV2 copies of each
plugin's DSP in `build-catalog/` (only for DPF's metadata export, via `catalog/CMakeLists.txt`) and probes the
built VST3 bundles in `build/bin` through Carla on a private Xvfb (`catalog/probe_vst3.py`). Needs python3 with
rdflib; without Carla or Xvfb the catalog lacks host indices and state defaults. `catalog/check_profiles.py` runs
the profile check alone, without building. See `docs/catalog.md`.

## Build and release scripts

### `package-release.sh`

Packages built VST3 bundles from the CMake install tree into a versioned
release archive.  Called by the CI release workflow; can also be run locally
after `cmake --install`.

### `package-built-bundles.sh`

Lighter-weight variant that packages whatever bundles are present in the local
build directory without requiring a full install step.

### `capture-plugin-screenshots.sh`

Launches each plugin in the DPF standalone runner, captures a screenshot with
`scrot`, and writes it to `docs/pages/assets/plugins/<name>.png`.  Requires a
display (real or virtual).  Called during the new-plugin completion checklist.

### `sam-say.sh`

Command-line client for a running Sam plugin's embedded MCP server (loopback, ports
7230-7239; needs `curl` and `jq`).  `sam-say.sh hello world` speaks a line; `-p` reads
it as SAM phonemes; subcommands `set`, `text`, `status`, `check`, `param`, `params` and
`voice` cover the rest (`--help`).  See `plugins/sam/docs/mcp.md`.

### `create-trance-reaper-project.py`

Writes an original 96-bar, 138 BPM A-minor trance arrangement (DrumKit, Basilico,
Canticle arp and pad, Floozy lead, Guardian on the master) to
`artifacts/reaper/trance-original.RPP`, using the header of `mosaic-showcase.RPP`.
Plugin patches are left at their defaults.

---

## Synthesis prototypes

### `turing-wave-prototype.py`

Offline test of a waveform that evolves by reaction-diffusion: one cycle is a
ring, a Swift-Hohenberg equation evolves it, and an oscillator reads round it.
Needs numpy. The equation is in the script's docstring.

`scripts/turing-wave-prototype.py --output-dir DIR` writes seven presets, a sweep
of each parameter and `report.json`. Add `--name x --harmonic 7 --unrest 2 ...`
to render a single sound.
