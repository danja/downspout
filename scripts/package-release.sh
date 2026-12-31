#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

build_type="${CMAKE_BUILD_TYPE:-Release}"
build_dir="${DOWNSPOUT_BUILD_DIR:-$repo_root/build/release}"
dist_dir="${DOWNSPOUT_DIST_DIR:-$repo_root/dist}"
staging_dir="${DOWNSPOUT_STAGING_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/downspout-stage.XXXXXX")}"
package_dir="${DOWNSPOUT_PACKAGE_DIR:-$(mktemp -d "${TMPDIR:-/tmp}/downspout-package.XXXXXX")}"
run_tests="${DOWNSPOUT_RUN_TESTS:-1}"
strip_binaries="${DOWNSPOUT_STRIP:-1}"

version="${DOWNSPOUT_VERSION:-}"
if [[ -z "$version" ]]; then
  version="$(sed -nE 's/^[[:space:]]*project\(downspout[[:space:]]+VERSION[[:space:]]+([^[:space:]\)]+).*/\1/p' "$repo_root/CMakeLists.txt" | head -n 1)"
fi

if [[ -z "$version" ]]; then
  echo "Unable to determine release version. Set DOWNSPOUT_VERSION." >&2
  exit 1
fi

platform="${DOWNSPOUT_RELEASE_PLATFORM:-}"
if [[ -z "$platform" ]]; then
  case "$(uname -s):$(uname -m)" in
    Linux:x86_64|Linux:amd64) platform="linux-x86_64" ;;
    Linux:aarch64|Linux:arm64) platform="linux-arm64" ;;
    Darwin:x86_64) platform="macos-x86_64" ;;
    Darwin:arm64) platform="macos-arm64" ;;
    *)
      platform="$(uname -s | tr '[:upper:]' '[:lower:]')-$(uname -m)"
      ;;
  esac
fi

sidecar_build="ON"
case "$platform" in
  macos-*|windows-*)
    sidecar_build="OFF"
    ;;
esac

fail_if_non_empty_dir() {
  local dir="$1"

  if [[ -d "$dir" ]] && find "$dir" -mindepth 1 -print -quit | grep -q .; then
    echo "Refusing to use non-empty directory: $dir" >&2
    echo "Set DOWNSPOUT_STAGING_DIR or DOWNSPOUT_PACKAGE_DIR to an empty path." >&2
    exit 1
  fi
}

fail_if_non_empty_dir "$staging_dir"
fail_if_non_empty_dir "$package_dir"

cmake_args=(
  -S "$repo_root"
  -B "$build_dir"
  -DCMAKE_BUILD_TYPE="$build_type"
  -DDOWNSPOUT_BUILD_CAMPIONE=ON
  -DDOWNSPOUT_BUILD_FONTANA=ON
  -DDOWNSPOUT_BUILD_BASSGEN=ON
  -DDOWNSPOUT_BUILD_PMIX=ON
  -DDOWNSPOUT_BUILD_EMIX=ON
  -DDOWNSPOUT_BUILD_MMIX=ON
  -DDOWNSPOUT_BUILD_TMIX=ON
  -DDOWNSPOUT_BUILD_MIXGEN=ON
  -DDOWNSPOUT_BUILD_LOOPDELAY=ON
  -DDOWNSPOUT_BUILD_LIGHTVERB=ON
  -DDOWNSPOUT_BUILD_MELGEN=ON
  -DDOWNSPOUT_BUILD_RIFT=ON
  -DDOWNSPOUT_BUILD_ORCHID=ON
  -DDOWNSPOUT_BUILD_AMBO=ON
  -DDOWNSPOUT_BUILD_CADENCE=ON
  -DDOWNSPOUT_BUILD_ARPGEN=ON
  -DDOWNSPOUT_BUILD_COUNTERPOINTER=ON
  -DDOWNSPOUT_BUILD_SIDECAR="$sidecar_build"
  -DDOWNSPOUT_BUILD_AI_COORDINATOR=OFF
  -DDOWNSPOUT_BUILD_DRUMGEN=ON
  -DDOWNSPOUT_BUILD_DRUMKIT=ON
  -DDOWNSPOUT_BUILD_SYRINX=ON
  -DDOWNSPOUT_BUILD_GREMLIN=ON
  -DDOWNSPOUT_BUILD_GREMLIN_DRIVER=ON
  -DDOWNSPOUT_BUILD_GROUND=ON
  -DDOWNSPOUT_BUILD_FLOOZY=ON
  -DDOWNSPOUT_BUILD_BASILICO=ON
  -DDOWNSPOUT_BUILD_CANTICLE=ON
  -DDOWNSPOUT_BUILD_MOKA=ON
  -DDOWNSPOUT_BUILD_LUMA=ON
  -DDOWNSPOUT_BUILD_PAUNCHLAD=ON
  -DDOWNSPOUT_BUILD_LIFEFORM=ON
  -DDOWNSPOUT_BUILD_PLANK=ON
  -DDOWNSPOUT_BUILD_PRATT=ON
  -DDOWNSPOUT_BUILD_RETUNE=ON
  -DDOWNSPOUT_BUILD_SPROUT=ON
  -DDOWNSPOUT_BUILD_MARKOV=ON
  -DDOWNSPOUT_BUILD_XOXOLO=ON
  -DDOWNSPOUT_BUILD_TUNEY_VST=ON
  -DDOWNSPOUT_BUILD_HARMONIC_ATLAS=ON
  -DDOWNSPOUT_BUILD_CONDUCTOR=ON
  -DDOWNSPOUT_BUILD_DRIFT=ON
  -DDOWNSPOUT_BUILD_MNEMOSYNE=ON
  -DDOWNSPOUT_BUILD_POLYMETER=ON
  -DDOWNSPOUT_BUILD_ORACLE=ON
  -DDOWNSPOUT_BUILD_MOSAIC=ON
  -DDOWNSPOUT_BUILD_RESONANCE_GARDEN=ON
  -DDOWNSPOUT_BUILD_ORBIT=ON
  -DDOWNSPOUT_BUILD_GUARDIAN=ON
  -DDOWNSPOUT_BUILD_CHIPPER=ON
  -DDOWNSPOUT_BUILD_SKREAM=ON
  -DDOWNSPOUT_BUILD_WORMS=ON
  -DDOWNSPOUT_BUILD_MAGNETO=ON
  -DDOWNSPOUT_BUILD_THUMPER=ON
  -DDOWNSPOUT_BUILD_SNATCH=ON
  -DDOWNSPOUT_BUILD_TOPS=ON
  -DDOWNSPOUT_BUILD_CLATTER=ON
  -DDOWNSPOUT_BUILD_GASPIPE=ON
  -DDOWNSPOUT_BUILD_NODAL=ON
  -DDOWNSPOUT_BUILD_SPENSE=ON
  -DDOWNSPOUT_BUILD_HEAVYVERB=ON
  -DDOWNSPOUT_BUILD_BEARDS=ON
  -DDOWNSPOUT_BUILD_TRAJECTORY=ON
  -DDOWNSPOUT_BUILD_FATHOM=ON
  -DDOWNSPOUT_BUILD_QUNE=ON
  -DDOWNSPOUT_BUILD_PRISM=ON
  -DDOWNSPOUT_BUILD_MOUTH=ON
  -DDOWNSPOUT_BUILD_GRIST=ON
  -DDOWNSPOUT_BUILD_GHOST=ON
  -DDOWNSPOUT_BUILD_SPLIFF=ON
  -DDOWNSPOUT_BUILD_HELTERSKELTER=ON
  -DDOWNSPOUT_BUILD_PRIMEFOLD=ON
  -DDOWNSPOUT_BUILD_QUEFRENCY=ON
  -DDOWNSPOUT_BUILD_BOX=ON
  -DDOWNSPOUT_BUILD_ENERGISE=ON
  -DDOWNSPOUT_BUILD_GENIE=ON
  -DDOWNSPOUT_BUILD_DAPPLE=ON
  -DDOWNSPOUT_BUILD_PADDY=ON
  "-DCMAKE_INSTALL_PREFIX=$staging_dir"
)

if [[ -n "${DPF_ROOT:-}" ]]; then
  cmake_args+=("-DDPF_ROOT=$DPF_ROOT")
fi

if [[ -n "${DOWNSPOUT_CMAKE_TOOLCHAIN_FILE:-}" ]]; then
  cmake_args+=("-DCMAKE_TOOLCHAIN_FILE=$DOWNSPOUT_CMAKE_TOOLCHAIN_FILE")
fi

if [[ -n "${DOWNSPOUT_CMAKE_OSX_ARCHITECTURES:-}" ]]; then
  cmake_args+=("-DCMAKE_OSX_ARCHITECTURES=$DOWNSPOUT_CMAKE_OSX_ARCHITECTURES")
fi

if [[ -n "${DOWNSPOUT_CMAKE_OSX_DEPLOYMENT_TARGET:-}" ]]; then
  cmake_args+=("-DCMAKE_OSX_DEPLOYMENT_TARGET=$DOWNSPOUT_CMAKE_OSX_DEPLOYMENT_TARGET")
fi

echo "Configuring downspout $version ($build_type)"
cmake "${cmake_args[@]}"

build_command=(cmake --build "$build_dir" --config "$build_type")
if [[ -n "${DOWNSPOUT_BUILD_JOBS:-}" ]]; then
  build_command+=(--parallel "$DOWNSPOUT_BUILD_JOBS")
else
  # `--parallel` with no count makes the Makefiles generator run bare
  # `make -j` (unlimited jobs), which OOM-kills cc1plus on memory-limited
  # CI runners. Match install.sh and cap the default to the core count.
  build_command+=(--parallel "$(nproc)")
fi

echo "Building downspout"
"${build_command[@]}"

if [[ "$run_tests" != "0" ]]; then
  echo "Running tests"
  ctest --test-dir "$build_dir" --build-config "$build_type" --output-on-failure
fi

echo "Installing release payload to $staging_dir"
cmake --install "$build_dir" --config "$build_type" --prefix "$staging_dir"
# cmake install(DIRECTORY) does not preserve execute bits; set them so the
# .so files in the release zip are loadable by hosts on Linux.
if [[ "$platform" == linux-* ]]; then
  find "$staging_dir" -name "*.so" -exec chmod +x {} \;
fi

required_bundles=(bassops.vst3 bubbles.vst3 damiano.vst3 flues_synth_driver.vst3 gater.vst3 midiscribe.vst3 campione.vst3 fontana.vst3 bassgen.vst3 p_mix.vst3 e_mix.vst3 m_mix.vst3 t_mix.vst3 mixgen.vst3 loopdelay.vst3 lightverb.vst3 melgen.vst3 rift.vst3 orchid.vst3 ambo.vst3 drumgen.vst3 drumkit.vst3 syrinx.vst3 cadence.vst3 arpgen.vst3 counterpointer.vst3 gremlin.vst3 gremlin_driver.vst3 ground.vst3 floozy.vst3 basilico.vst3 canticle.vst3 moka.vst3 luma.vst3 paunchlad.vst3 lifeform.vst3 plank.vst3 pratt.vst3 retune.vst3 sprout.vst3 markov.vst3 melevolve.vst3 xoxolo.vst3 tuney_vst.vst3 harmonic_atlas.vst3 conductor.vst3 drift.vst3 mnemosyne.vst3 polymeter.vst3 polyscribe.vst3 splay.vst3 gate.vst3 tilt.vst3 oracle.vst3 mosaic.vst3 resonance_garden.vst3 orbit.vst3 guardian.vst3 chipper.vst3 skream.vst3 worms.vst3 magneto.vst3 keyframe.vst3 primefold.vst3 quefrency.vst3 ghost.vst3 spliff.vst3 helterskelter.vst3 treatment.vst3 voxmod.vst3 sinevox.vst3 beards.vst3 trajectory.vst3 fathom.vst3 qune.vst3 prism.vst3 mouth.vst3 sieve.vst3 zmorph.vst3 scope.vst3 grist.vst3 sam.vst3 ladder.vst3 glue.vst3 octet.vst3 trio.vst3 infra.vst3 spindown.vst3 wheelhouse.vst3 whirligig.vst3 chorale.vst3 silken.vst3 fresco.vst3 strata.vst3 quartet.vst3 monochord.vst3 nam.vst3 thumper.vst3 snatch.vst3 tops.vst3 clatter.vst3 gaspipe.vst3 nodal.vst3 spense.vst3 heavyverb.vst3 interleaver.vst3 bore.vst3 box.vst3 padseq.vst3 energise.vst3 genie.vst3 dapple.vst3 paddy.vst3)
if [[ "$sidecar_build" == "ON" ]]; then
  required_bundles=(bassops.vst3 bubbles.vst3 damiano.vst3 flues_synth_driver.vst3 gater.vst3 midiscribe.vst3 campione.vst3 fontana.vst3 bassgen.vst3 p_mix.vst3 e_mix.vst3 m_mix.vst3 t_mix.vst3 mixgen.vst3 loopdelay.vst3 lightverb.vst3 melgen.vst3 rift.vst3 orchid.vst3 ambo.vst3 drumgen.vst3 drumkit.vst3 syrinx.vst3 cadence.vst3 arpgen.vst3 counterpointer.vst3 sidecar.vst3 gremlin.vst3 gremlin_driver.vst3 ground.vst3 floozy.vst3 basilico.vst3 canticle.vst3 moka.vst3 luma.vst3 paunchlad.vst3 lifeform.vst3 plank.vst3 pratt.vst3 retune.vst3 sprout.vst3 markov.vst3 melevolve.vst3 xoxolo.vst3 tuney_vst.vst3 harmonic_atlas.vst3 conductor.vst3 drift.vst3 mnemosyne.vst3 polymeter.vst3 polyscribe.vst3 splay.vst3 gate.vst3 tilt.vst3 oracle.vst3 mosaic.vst3 resonance_garden.vst3 orbit.vst3 guardian.vst3 chipper.vst3 skream.vst3 worms.vst3 magneto.vst3 keyframe.vst3 primefold.vst3 quefrency.vst3 ghost.vst3 spliff.vst3 helterskelter.vst3 treatment.vst3 voxmod.vst3 sinevox.vst3 beards.vst3 trajectory.vst3 fathom.vst3 qune.vst3 prism.vst3 mouth.vst3 sieve.vst3 zmorph.vst3 scope.vst3 grist.vst3 sam.vst3 ladder.vst3 glue.vst3 octet.vst3 trio.vst3 infra.vst3 spindown.vst3 wheelhouse.vst3 whirligig.vst3 chorale.vst3 silken.vst3 fresco.vst3 strata.vst3 quartet.vst3 monochord.vst3 nam.vst3 thumper.vst3 snatch.vst3 tops.vst3 clatter.vst3 gaspipe.vst3 nodal.vst3 spense.vst3 heavyverb.vst3 interleaver.vst3 bore.vst3 box.vst3 padseq.vst3 energise.vst3 genie.vst3 dapple.vst3 paddy.vst3)
fi
for bundle in "${required_bundles[@]}"; do
  if [[ ! -d "$staging_dir/$bundle" ]]; then
    echo "Missing expected VST3 bundle: $staging_dir/$bundle" >&2
    exit 1
  fi
done

if [[ "$strip_binaries" != "0" && "$platform" == linux-* ]]; then
  strip_tool="${STRIP:-strip}"
  if command -v "$strip_tool" >/dev/null 2>&1; then
    echo "Stripping Linux shared objects"
    while IFS= read -r -d '' shared_object; do
      "$strip_tool" --strip-unneeded "$shared_object"
    done < <(find "$staging_dir" -type f -name '*.so' -print0)
  else
    echo "Skipping strip; '$strip_tool' was not found" >&2
  fi
fi

cmake -E make_directory "$dist_dir"
cmake -E copy_directory "$staging_dir" "$package_dir"
cmake -E copy "$repo_root/LICENSE" "$package_dir/LICENSE"
cmake -E copy "$repo_root/docs/release-README.md" "$package_dir/README.md"

artifact_base="downspout-$version-$platform-vst3.zip"
artifact_path="$dist_dir/$artifact_base"

echo "Creating $artifact_path"
(
  cd "$package_dir"
  cmake -E tar cf "$artifact_path" --format=zip "${required_bundles[@]}" LICENSE README.md
)

if command -v sha256sum >/dev/null 2>&1; then
  (
    cd "$dist_dir"
    sha256sum "$artifact_base" > "$artifact_base.sha256"
  )
elif command -v shasum >/dev/null 2>&1; then
  (
    cd "$dist_dir"
    shasum -a 256 "$artifact_base" > "$artifact_base.sha256"
  )
fi

if [[ -n "${GITHUB_OUTPUT:-}" ]]; then
  echo "artifact=$artifact_path" >> "$GITHUB_OUTPUT"
  if [[ -f "$artifact_path.sha256" ]]; then
    echo "checksum=$artifact_path.sha256" >> "$GITHUB_OUTPUT"
  fi
fi

echo "Release artifact:"
echo "$artifact_path"
if [[ -f "$artifact_path.sha256" ]]; then
  echo "$artifact_path.sha256"
fi
