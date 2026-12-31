#!/usr/bin/env bash
set -euo pipefail

repo_root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
bin_dir="${DOWNSPOUT_BIN_DIR:-$repo_root/bin}"
dist_dir="${DOWNSPOUT_DIST_DIR:-$repo_root/dist}"
version="${DOWNSPOUT_VERSION:?DOWNSPOUT_VERSION must be set}"
platform="${DOWNSPOUT_RELEASE_PLATFORM:?DOWNSPOUT_RELEASE_PLATFORM must be set}"
sidecar_build="${DOWNSPOUT_BUILD_SIDECAR:-OFF}"

# Reference set used to report what a complete build should contain.
# Kept in step with scripts/package-release.sh, which gates the Linux build.
required_bundles=(
  bassops.vst3 bubbles.vst3 damiano.vst3 flues_synth_driver.vst3 gater.vst3 midiscribe.vst3 keyframe.vst3 treatment.vst3 voxmod.vst3 sinevox.vst3
  campione.vst3 fontana.vst3 bassgen.vst3 p_mix.vst3 e_mix.vst3 m_mix.vst3 t_mix.vst3
  mixgen.vst3 loopdelay.vst3 lightverb.vst3 melgen.vst3 rift.vst3
  orchid.vst3 ambo.vst3 drumgen.vst3 drumkit.vst3 syrinx.vst3 cadence.vst3
  arpgen.vst3 counterpointer.vst3 gremlin.vst3 gremlin_driver.vst3
  ground.vst3 floozy.vst3 basilico.vst3 canticle.vst3 moka.vst3 luma.vst3
  paunchlad.vst3 lifeform.vst3 plank.vst3 pratt.vst3 retune.vst3 sprout.vst3 markov.vst3 melevolve.vst3 xoxolo.vst3 tuney_vst.vst3
  harmonic_atlas.vst3 conductor.vst3 drift.vst3 mnemosyne.vst3
  polymeter.vst3 polyscribe.vst3 splay.vst3 gate.vst3 tilt.vst3 oracle.vst3 mosaic.vst3 resonance_garden.vst3 orbit.vst3
  guardian.vst3 chipper.vst3 skream.vst3 worms.vst3 magneto.vst3 bore.vst3 box.vst3
  primefold.vst3 quefrency.vst3 ghost.vst3 spliff.vst3 helterskelter.vst3 trajectory.vst3 fathom.vst3 sam.vst3 ladder.vst3 glue.vst3 octet.vst3 trio.vst3 infra.vst3 spindown.vst3 wheelhouse.vst3 whirligig.vst3 chorale.vst3 silken.vst3 fresco.vst3 strata.vst3 quartet.vst3 monochord.vst3 nam.vst3 beards.vst3 grist.vst3 qune.vst3 prism.vst3 mouth.vst3 thumper.vst3 snatch.vst3 tops.vst3 clatter.vst3 gaspipe.vst3 nodal.vst3 spense.vst3 heavyverb.vst3 interleaver.vst3 scope.vst3 sieve.vst3 zmorph.vst3 padseq.vst3 energise.vst3 genie.vst3 dapple.vst3 paddy.vst3
)
if [[ "$sidecar_build" == "ON" ]]; then
  required_bundles=(
  bassops.vst3 bubbles.vst3 damiano.vst3 flues_synth_driver.vst3 gater.vst3 midiscribe.vst3 keyframe.vst3 treatment.vst3 voxmod.vst3 sinevox.vst3
    campione.vst3 fontana.vst3 bassgen.vst3 p_mix.vst3 e_mix.vst3 m_mix.vst3 t_mix.vst3
    mixgen.vst3 loopdelay.vst3 lightverb.vst3 melgen.vst3 rift.vst3
    orchid.vst3 ambo.vst3 drumgen.vst3 drumkit.vst3 syrinx.vst3 cadence.vst3
    arpgen.vst3 counterpointer.vst3 sidecar.vst3 gremlin.vst3
    gremlin_driver.vst3 ground.vst3 floozy.vst3 basilico.vst3 canticle.vst3
    moka.vst3 luma.vst3 paunchlad.vst3 lifeform.vst3 plank.vst3 pratt.vst3 retune.vst3 sprout.vst3 markov.vst3 melevolve.vst3 xoxolo.vst3 tuney_vst.vst3
    harmonic_atlas.vst3 conductor.vst3 drift.vst3 mnemosyne.vst3
    polymeter.vst3 polyscribe.vst3 splay.vst3 gate.vst3 tilt.vst3 oracle.vst3 mosaic.vst3 resonance_garden.vst3 orbit.vst3
    guardian.vst3 chipper.vst3 skream.vst3 worms.vst3 magneto.vst3 bore.vst3 box.vst3
    primefold.vst3 quefrency.vst3 ghost.vst3 spliff.vst3 helterskelter.vst3 trajectory.vst3 fathom.vst3 sam.vst3 ladder.vst3 glue.vst3 octet.vst3 trio.vst3 infra.vst3 spindown.vst3 wheelhouse.vst3 whirligig.vst3 chorale.vst3 silken.vst3 fresco.vst3 strata.vst3 quartet.vst3 monochord.vst3 nam.vst3 beards.vst3 grist.vst3 qune.vst3 prism.vst3 mouth.vst3 thumper.vst3 snatch.vst3 tops.vst3 clatter.vst3 gaspipe.vst3 nodal.vst3 spense.vst3 heavyverb.vst3 interleaver.vst3 scope.vst3 sieve.vst3 zmorph.vst3 padseq.vst3 energise.vst3 genie.vst3 dapple.vst3 paddy.vst3
  )
fi

# Best effort: this script packages the cross-built (macOS/Windows) bundles,
# where a single plugin failing to compile must not discard the rest. Package
# whatever usable bundles landed in bin/, and report the delta against
# required_bundles instead of aborting. Only a build with zero usable bundles
# is treated as fatal.
#
# A bundle directory alone proves nothing: DPF writes the
# <name>.vst3/Contents/{Info.plist,PkgInfo} skeleton at configure time, so a
# build that dies in `make` leaves behind empty shells. Every bundle is
# therefore checked for its platform binary before it may enter the zip.
if [[ ! -d "$bin_dir" ]]; then
  echo "Build output directory not found: $bin_dir" >&2
  exit 1
fi

# True when the bundle directory contains the platform plugin binary:
#   macOS:   <bundle>/Contents/MacOS/<name> (extensionless universal binary)
#   Windows: <bundle>/Contents/<arch>-win/<name>.vst3
#   Linux:   <bundle>/Contents/<arch>-linux/<name>.so
bundle_has_binary() {
  local bundle_dir="$1"

  case "$platform" in
    macos-*)
      [[ -n "$(find "$bundle_dir/Contents/MacOS" -maxdepth 1 -type f -print -quit 2>/dev/null)" ]]
      ;;
    windows-*)
      [[ -n "$(find "$bundle_dir" -type f -name '*.vst3' -print -quit 2>/dev/null)" ]]
      ;;
    linux-*)
      [[ -n "$(find "$bundle_dir" -type f -name '*.so' -print -quit 2>/dev/null)" ]]
      ;;
    *)
      [[ -n "$(find "$bundle_dir" -type f ! -name '*.plist' ! -name 'PkgInfo' -print -quit 2>/dev/null)" ]]
      ;;
  esac
}

found_bundles=()
while IFS= read -r bundle; do
  found_bundles+=("$bundle")
done < <(cd "$bin_dir" && find . -maxdepth 1 -type d -name '*.vst3' | sed 's|^\./||' | sort)

if [[ ${#found_bundles[@]} -eq 0 ]]; then
  echo "No VST3 bundles found in $bin_dir" >&2
  exit 1
fi

usable_bundles=()
empty_bundles=()
for bundle in "${found_bundles[@]}"; do
  if bundle_has_binary "$bin_dir/$bundle"; then
    usable_bundles+=("$bundle")
  else
    empty_bundles+=("$bundle")
  fi
done

if [[ ${#usable_bundles[@]} -eq 0 ]]; then
  echo "No usable VST3 bundles with plugin binaries found in $bin_dir:" >&2
  printf '  %s (empty skeleton, no binary)\n' "${found_bundles[@]}" >&2
  echo "The build most likely failed before linking; refusing to ship empty bundles." >&2
  exit 1
fi

missing_bundles=()
for bundle in "${required_bundles[@]}"; do
  if [[ ! -d "$bin_dir/$bundle" ]] || ! bundle_has_binary "$bin_dir/$bundle"; then
    missing_bundles+=("$bundle")
  fi
done

echo "Packaging ${#usable_bundles[@]} usable bundle(s) for $platform: ${usable_bundles[*]}"
if [[ ${#empty_bundles[@]} -gt 0 ]]; then
  echo "::warning::$platform build produced ${#empty_bundles[@]} bundle(s) without binaries (excluded from package): ${empty_bundles[*]}"
  echo "Skipped empty bundles without binaries: ${empty_bundles[*]}" >&2
fi
if [[ ${#missing_bundles[@]} -gt 0 ]]; then
  echo "::warning::$platform build is missing ${#missing_bundles[@]} expected bundle(s): ${missing_bundles[*]}"
  echo "Missing expected bundles: ${missing_bundles[*]}" >&2
fi
if [[ -n "${GITHUB_STEP_SUMMARY:-}" ]]; then
  {
    echo "### $platform bundles"
    echo
    echo "- packaged: ${#usable_bundles[@]}"
    echo "- empty (skipped): ${#empty_bundles[@]}"
    echo "- missing: ${#missing_bundles[@]}"
    if [[ ${#empty_bundles[@]} -gt 0 ]]; then
      echo "- empty bundles: \`${empty_bundles[*]}\`"
    fi
    if [[ ${#missing_bundles[@]} -gt 0 ]]; then
      echo "- missing bundles: \`${missing_bundles[*]}\`"
    fi
    echo
  } >> "$GITHUB_STEP_SUMMARY"
fi

package_dir="$(mktemp -d "${TMPDIR:-/tmp}/downspout-package.XXXXXX")"
trap 'rm -rf "$package_dir"' EXIT

for bundle in "${usable_bundles[@]}"; do
  cmake -E copy_directory "$bin_dir/$bundle" "$package_dir/$bundle"
done
cmake -E copy "$repo_root/LICENSE" "$package_dir/LICENSE"
cmake -E copy "$repo_root/README.md" "$package_dir/README.md"
cmake -E make_directory "$dist_dir"

artifact_base="downspout-$version-$platform-vst3.zip"
artifact_path="$dist_dir/$artifact_base"
(
  cd "$package_dir"
  cmake -E tar cf "$artifact_path" --format=zip "${usable_bundles[@]}" LICENSE README.md
)

if command -v sha256sum >/dev/null 2>&1; then
  (cd "$dist_dir" && sha256sum "$artifact_base" > "$artifact_base.sha256")
elif command -v shasum >/dev/null 2>&1; then
  (cd "$dist_dir" && shasum -a 256 "$artifact_base" > "$artifact_base.sha256")
fi

echo "Release artifact:"
echo "$artifact_path"
[[ -f "$artifact_path.sha256" ]] && echo "$artifact_path.sha256"
