# release

Release packaging publishes native VST3 bundles for the currently enabled
plugins on Linux, macOS, and Windows.

## Current public artifact

Tagged releases publish one zip and matching `.sha256` file for each release
platform:

```text
downspout-<version>-linux-x86_64-vst3.zip
downspout-<version>-macos-universal-vst3.zip
downspout-<version>-windows-x86_64-vst3.zip
```

Each zip contains:

```text
downspout-<version>-<platform>-vst3.zip
├── bassgen.vst3/
├── fontana.vst3/
├── p_mix.vst3/
├── e_mix.vst3/
├── m_mix.vst3/
├── t_mix.vst3/
├── mixgen.vst3/
├── loopdelay.vst3/
├── lightverb.vst3/
├── melgen.vst3/
├── rift.vst3/
├── orchid.vst3/
├── ambo.vst3/
├── drumgen.vst3/
├── drumkit.vst3/
├── cadence.vst3/
├── arpgen.vst3/
├── counterpointer.vst3/
├── gremlin.vst3/
├── gremlin_driver.vst3/
├── ground.vst3/
├── floozy.vst3/
├── basilico.vst3/
├── canticle.vst3/
├── magneto.vst3/
├── beards.vst3/
├── trajectory.vst3/
├── fathom.vst3/
├── qune.vst3/
├── polyscribe.vst3/
├── splay.vst3/
├── gate.vst3/
├── tilt.vst3/
├── prism.vst3/
├── mouth.vst3/
├── grist.vst3/
├── sam.vst3/
├── ladder.vst3/
├── glue.vst3/
├── octet.vst3/
├── trio.vst3/
├── infra.vst3/
├── spindown.vst3/
├── wheelhouse.vst3/
├── whirligig.vst3/
├── chorale.vst3/
├── silken.vst3/
├── fresco.vst3/
├── strata.vst3/
├── quartet.vst3/
├── monochord.vst3/
├── nam.vst3/
├── bore.vst3/
├── box.vst3/
├── thumper.vst3/
├── snatch.vst3/
├── tops.vst3/
├── clatter.vst3/
├── gaspipe.vst3/
├── nodal.vst3/
├── spense.vst3/
├── heavyverb.vst3/
├── interleaver.vst3/
├── primefold.vst3/
├── quefrency.vst3/
├── keyframe.vst3/
├── moka.vst3/
├── luma.vst3/
├── paunchlad.vst3/
├── lifeform.vst3/
├── plank.vst3/
├── padseq.vst3/
├── energise.vst3/
├── genie.vst3/
├── dapple.vst3/
├── paddy.vst3/
├── pratt.vst3/
├── retune.vst3/
├── sprout.vst3/
├── markov.vst3/
├── melevolve.vst3/
├── xoxolo.vst3/
├── syrinx.vst3/
├── tuney_vst.vst3/
├── harmonic_atlas.vst3/
├── conductor.vst3/
├── drift.vst3/
├── mnemosyne.vst3/
├── polymeter.vst3/
├── oracle.vst3/
├── mosaic.vst3/
├── resonance_garden.vst3/
├── orbit.vst3/
├── guardian.vst3/
├── chipper.vst3/
├── ghost.vst3/
├── spliff.vst3/
├── helterskelter.vst3/
├── treatment.vst3/
├── voxmod.vst3/
├── sinevox.vst3/
├── sieve.vst3/
├── zmorph.vst3/
├── scope.vst3/
├── LICENSE
└── README.md
```

`sidecar.vst3` is currently included only in the Linux package. The macOS and
Windows packages omit it until those builds are proven.

The packaged `README.md` is not the repository root README; it is copied from
[release-README.md](release-README.md) and contains only per-platform install
instructions.

A matching `.sha256` file is published alongside each zip.

## Local release package

To create the same package locally:

```bash
DOWNSPOUT_VERSION=0.1.0 bash scripts/package-release.sh
```

Useful overrides:

- `DOWNSPOUT_BUILD_DIR`
  CMake build directory. Default: `build/release`.
- `DOWNSPOUT_DIST_DIR`
  Directory for zip and checksum output. Default: `dist`.
- `DOWNSPOUT_STAGING_DIR`
  Temporary install root. Must be empty if provided.
- `DOWNSPOUT_PACKAGE_DIR`
  Temporary package root. Must be empty if provided.
- `DOWNSPOUT_RELEASE_PLATFORM`
  Platform string used in the artifact name. Default is detected from
  `uname`.
- `DOWNSPOUT_STRIP`
  Set to `0` to skip Linux shared-object stripping.
- `DOWNSPOUT_RUN_TESTS`
  Set to `0` to skip `ctest`.
- `DOWNSPOUT_BUILD_JOBS`
  Parallel build job count. Default: the machine's core count
  (`nproc`). The build is always capped: an uncapped `cmake --build
  --parallel` runs bare `make -j` (unlimited jobs) with the Makefiles
  generator, which can exhaust memory on small machines.

## GitHub Actions

Two workflows are defined:

- `.github/workflows/ci.yml`
  Builds, tests, installs, packages, and stores the package as a workflow
  artifact for branch pushes, pull requests, and manual runs. Linux is the
  required package build. macOS arm64, macOS x86_64, and Windows x86_64 run as
  experimental package probes so cross-platform issues are visible before those
  artifacts are promoted to public releases.
- `.github/workflows/release.yml`
  Runs for tags matching `v*`, builds Linux x86_64, macOS universal, and Windows
  x86_64 packages, then creates one GitHub Release. All three platforms are
  required: if any build fails or its zip/checksum asset is missing, publishing
  is skipped and the workflow fails.

The release workflow derives the artifact version from the tag by removing the
leading `v`. For example, tag `v0.1.0` produces
`downspout-0.1.0-linux-x86_64-vst3.zip`,
`downspout-0.1.0-macos-universal-vst3.zip`, and
`downspout-0.1.0-windows-x86_64-vst3.zip`, each with a matching `.sha256` file.

## Publishing From Main

If you are releasing from `main`, the usual flow is:

1. Make sure the release-worthy changes are already committed on `main`.
2. Push `main`.
3. Create a new version tag.
4. Push the tag.
5. Watch the `Release` workflow on GitHub Actions.

Example for `v0.1.1`:

```bash
git checkout main
git pull
git push origin main

git tag v0.1.1
git push origin v0.1.1
```

Notes:

- Use a new tag each time. Do not reuse an existing release tag such as
  `v0.1.0`.
- The tag must match `v*` or the release workflow will not run.
- The GitHub Release is created by the workflow, not by `git push` alone.
- If the workflow fails, fix the issue and cut a new tag such as `v0.1.2`.

## Assumptions

- Public release publishing currently uses GitHub-hosted Ubuntu, macOS, and
  Windows runners.
- Linux uses `scripts/package-release.sh`; macOS and Windows use
  `distrho/dpf-cmake-action@v1` for platform setup and
  `scripts/package-built-bundles.sh` for downspout’s zip/checksum format.
- The VST3 bundles are dynamically linked against normal Linux desktop/plugin
  runtime libraries used by the DPF UI path, including X11/OpenGL-related
  libraries.
- macOS and Windows artifacts are built by CI but still need real-host
  validation before treating them as public-quality releases. Their build
  failures do block publication, so a tag cannot silently produce a Linux-only
  release.
- Host validation remains required before treating a tag as a public-quality
  release.
