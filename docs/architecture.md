# downspout architecture

## Overview

`downspout` is organized around one repeated pattern:

1. extract or write a host-agnostic C++ core;
2. keep that core testable without DPF or a DAW;
3. wrap it in a thin DPF shell for VST3;
4. keep plugin-specific docs next to the plugin.

That is the main architectural decision in the repository. DPF is the shell,
not the architecture.

## Top-level build graph

The root [CMakeLists.txt](../CMakeLists.txt) does four things:

- defines the project and common compiler settings;
- creates `downspout-project-options`, an interface target for shared include
  paths and C++ feature requirements;
- discovers DPF from either `DPF_ROOT` or `third_party/DPF`;
- conditionally adds each plugin subdirectory with `DOWNSPOUT_BUILD_*` options.

This means incomplete or optional plugins can be turned off without breaking the
rest of the tree.

## Dependencies

Build-time dependencies:

- CMake 3.20+
- C/C++ toolchain with C++20 support
- DPF for wrapper/UI/plugin-format targets
- Linux UI/OpenGL/X11 development packages when building DPF UIs on Linux

Repository dependencies:

- `third_party/DPF/` is the main vendored framework dependency
- no plugin core is supposed to depend on DPF headers directly

Runtime dependency direction is intentionally one-way:

`DAW host -> DPF wrapper/UI -> downspout core`

The portable cores do not know about VST3, DPF widgets, or host objects.

## Per-plugin structure

Each plugin directory generally follows this shape:

- `include/`
  Plugin-local public headers for the portable core
- `src/`
  Core implementation
- `src/dpf/`
  DPF wrapper, metadata, and UI
- `tests/`
  Deterministic core tests, registered with `downspout_add_core_test()` from `cmake/DownspoutTests.cmake` (it applies `-UNDEBUG`, the shared include path and `add_test`)
- `docs/`
  Audit notes, extraction plan, porting notes
- `README.md`
  Human-facing summary of behavior and current status

The common build pattern, visible for example in
[plugins/rift/CMakeLists.txt](../plugins/rift/CMakeLists.txt), is:

- a static core library such as `downspout_rift_core`
- sometimes an interface port target such as `downspout_rift_port`
- an optional DPF plugin target such as `rift-vst3`
- an optional core test executable added under `BUILD_TESTING`

## Code layers

### 1. Portable core

This is where the actual behavior belongs.

Typical contents:

- core types and parameter structs
- transport mapping types
- scheduling / DSP / MIDI generation logic
- state sanitization
- text serialization

Examples:

- [plugins/bassgen/src/bassgen_engine.cpp](../plugins/bassgen/src/bassgen_engine.cpp)
- [plugins/drumgen/src/drumgen_engine.cpp](../plugins/drumgen/src/drumgen_engine.cpp)
- [plugins/rift/src/rift_engine.cpp](../plugins/rift/src/rift_engine.cpp)
- [plugins/ground/src/ground_engine.cpp](../plugins/ground/src/ground_engine.cpp)

### 2. Wrapper layer

The DPF plugin class translates host concepts into core concepts:

- DPF parameters -> core parameter structs
- DPF `TimePosition` -> portable transport snapshots
- audio/MIDI buffers -> core block views
- trigger parameters -> serial counters or edge-trigger actions
- core output status -> UI-visible output parameters

Examples:

- [plugins/p-mix/src/dpf/PMixPlugin.cpp](../plugins/p-mix/src/dpf/PMixPlugin.cpp)
- [plugins/t-mix/src/dpf/TMixPlugin.cpp](../plugins/t-mix/src/dpf/TMixPlugin.cpp)
- [plugins/mixgen/src/dpf/MixgenPlugin.cpp](../plugins/mixgen/src/dpf/MixgenPlugin.cpp)
- [plugins/loopdelay/src/dpf/LoopdelayPlugin.cpp](../plugins/loopdelay/src/dpf/LoopdelayPlugin.cpp)
- [plugins/lightverb/src/dpf/LightverbPlugin.cpp](../plugins/lightverb/src/dpf/LightverbPlugin.cpp)
- [plugins/cadence/src/dpf/CadencePlugin.cpp](../plugins/cadence/src/dpf/CadencePlugin.cpp)

### 3. UI layer

The custom UIs are NanoVG-based DPF panels. They are supposed to make the
plugin legible, not reimplement the engine.

Patterns used repeatedly:

- keep UI state driven by parameters and output-status parameters
- use momentary trigger buttons for one-shot actions
- expose live processor status back to the UI through output parameters when
  host automation values alone are not enough

Examples:

- [plugins/drumgen/src/dpf/DrumgenUI.cpp](../plugins/drumgen/src/dpf/DrumgenUI.cpp)
- [plugins/rift/src/dpf/RiftUI.cpp](../plugins/rift/src/dpf/RiftUI.cpp)
- [plugins/floozy/src/dpf/FloozyUI.cpp](../plugins/floozy/src/dpf/FloozyUI.cpp)

### Producer Control Bus

Mixgen, T-Mix, Loopdelay, and Lightverb interoperate through the versioned
[Producer Control Bus](producer-control-bus.md), an ordinary MIDI CC protocol.
There are no runtime links or shared state between the binaries. Receivers own
their smoothing and safety behavior, can filter by MIDI channel, optionally
require CC 19 ownership, and forward MIDI to the next processor.

### Conductor CC interop

Conductor emits section-aware CCs (Scene CC20, Density CC21, Energy CC22,
Mutation CC23, Reset CC24) on a configurable output channel (default 16).
BassGen and DrumGen each have a **Conductor Ch** parameter (0 = off, 1–16)
that enables CC reception on a matching channel. When active, the CCs drive
density, accent/variation, vary, and new-pattern triggers directly in the
DPF wrapper before `processBlock`, with no changes to the portable cores.
This is a separate protocol from the Producer Control Bus and uses a different
channel by default to avoid conflicts. See [MIDI Mapping](midi-mapping.md).

## State and serialization pattern

For stateful plugins, `downspout` prefers explicit text serialization instead of
burying state inside wrapper-specific storage logic.

Typical split:

- `*_state.*` for validation, normalization, and upgrade/sanitization logic
- `*_serialization.*` for stable textual save/load representation

This keeps state format concerns separate from DSP and separate from DPF.

## Transport pattern

Transport-aware plugins use small portable snapshot structs rather than
directly reading host APIs in core code. The wrapper converts host timing into a
core snapshot once per block, and the engine handles:

- stopped transport
- play/stop transitions
- loop boundaries
- rewind / restart behavior
- tempo and bar-grid calculations

That pattern is especially visible in `bassgen`, `drumgen`, `cadence`, and
`rift`.

Current state:

- transport snapshots now preserve `bar`, `barBeat`, `beatsPerBar`, `beatType`,
  `bpm`, and a normalized portable `Meter`

That is enough for a core to distinguish, for example, between `4/4` and `6/8`
without guessing from `beatsPerBar` alone.

Remaining limitation:

- style logic is still uneven across plugins, so carrying richer meter data
  does not automatically make every generator musically convincing in compound
  meter

See [docs/meter.md](docs/meter.md) for the shared meter model and the
current plugin-by-plugin limitations.

## Testing pattern

Tests target the portable core, not the DPF wrapper.

That keeps them:

- deterministic
- fast
- runnable in CI without a DAW

Current test coverage is mostly behavior-level unit tests under each plugin’s
`tests/` directory. Wrapper behavior is validated primarily through local DAW
testing and release/install smoke runs.

## Install and release path

Local install flow:

- [install.sh](../install.sh) configures, builds,
  optionally runs `ctest`, and installs `.vst3` bundles into `~/.vst3` by
  default

Release flow:

- [scripts/package-release.sh](../scripts/package-release.sh)
  performs a release configure/build/test/install/package cycle
- [.github/workflows/release.yml](../.github/workflows/release.yml)
  runs that script on `v*` tags and publishes the zip to GitHub Releases

The release script currently expects these bundles:

- `bassgen.vst3`
- `p_mix.vst3`
- `e_mix.vst3`
- `m_mix.vst3`
- `t_mix.vst3`
- `mixgen.vst3`
- `loopdelay.vst3`
- `lightverb.vst3`
- `melgen.vst3`
- `rift.vst3`
- `orchid.vst3`
- `ambo.vst3`
- `drumgen.vst3`
- `drumkit.vst3`
- `cadence.vst3`
- `arpgen.vst3`
- `counterpointer.vst3`
- `sidecar.vst3`
- `gremlin.vst3`
- `gremlin_driver.vst3`
- `ground.vst3`
- `floozy.vst3`
- `basilico.vst3`
- `canticle.vst3`
- `magneto.vst3`
- `beards.vst3`
- `trajectory.vst3`
- `fathom.vst3`
- `qune.vst3`
- `polyscribe.vst3`
- `splay.vst3`
- `gate.vst3`
- `tilt.vst3`
- `prism.vst3`
- `mouth.vst3`
- `grist.vst3`
- `sam.vst3`
- `ladder.vst3`
- `glue.vst3`
- `octet.vst3`
- `trio.vst3`
- `infra.vst3`
- `spindown.vst3`
- `wheelhouse.vst3`
- `whirligig.vst3`
- `chorale.vst3`
- `silken.vst3`
- `fresco.vst3`
- `strata.vst3`
- `quartet.vst3`
- `monochord.vst3`
- `nam.vst3`
- `bore.vst3`
- `box.vst3`
- `thumper.vst3`
- `snatch.vst3`
- `tops.vst3`
- `clatter.vst3`
- `gaspipe.vst3`
- `nodal.vst3`
- `spense.vst3`
- `heavyverb.vst3`
- `interleaver.vst3`
- `primefold.vst3`
- `quefrency.vst3`
- `keyframe.vst3`
- `moka.vst3`
- `luma.vst3`
- `paunchlad.vst3`
- `lifeform.vst3`
- `plank.vst3`
- `padseq.vst3`
- `energise.vst3`
- `genie.vst3`
- `dapple.vst3`
- `paddy.vst3`
- `pratt.vst3`
- `retune.vst3`
- `sprout.vst3`
- `markov.vst3`
- `melevolve.vst3`
- `xoxolo.vst3`
- `syrinx.vst3`
- `tuney_vst.vst3`
- `harmonic_atlas.vst3`
- `conductor.vst3`
- `drift.vst3`
- `mnemosyne.vst3`
- `polymeter.vst3`
- `polyscribe.vst3`
- `splay.vst3`
- `gate.vst3`
- `tilt.vst3`
- `oracle.vst3`
- `mosaic.vst3`
- `resonance_garden.vst3`
- `orbit.vst3`
- `guardian.vst3`
- `campione.vst3`
- `fontana.vst3`
- `ghost.vst3`
- `spliff.vst3`
- `helterskelter.vst3`
- `treatment.vst3`
- `voxmod.vst3`
- `sinevox.vst3`
- `sieve.vst3`
- `zmorph.vst3`
- `scope.vst3`

This list should match the bundles installed by `install.sh`; if a plugin is
added to the local install path, release packaging should be updated in the same
change.

## Conventions followed in this repo

- prefer portable C++ cores over framework-coupled logic
- keep DPF wrappers thin
- keep docs close to the plugin they describe
- keep tests focused on deterministic core behavior
- keep plugin options independently switchable in CMake
- avoid broad shared abstractions until at least two plugins clearly need them

The generative-workstation suite shares only plugin-suite-local transport/MIDI
utilities and a parameter-panel UI under `plugins/generative-common`. Domain
logic remains in each plugin core. Existing plugins do not depend on this
suite-local layer.

## Shared DSP headers

`include/downspout/dsp/` holds DSP that two or more plugins carried identically: `svf.hpp` (the trapezoidal state-variable filter, Strata and Quartet) and `dc_blocker.hpp` (Drumkit and Syrinx). Each was moved verbatim and checked bit-for-bit against the old code. Helpers that only look alike (the one-pole low-passes, the biquads) stay per plugin, because unifying them would change the sound.
