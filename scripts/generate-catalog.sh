#!/usr/bin/env bash
# Regenerate docs/catalog.json and docs/catalog.ttl, then check every plugins/*/profile.ttl against them.
#
# Usage: scripts/generate-catalog.sh [--vst3-dir DIR] [--work-dir DIR]
#
#   --vst3-dir  built VST3 bundles to probe (default: build/bin; build the -vst3 targets first)
#   --work-dir  scratch build directory for the LV2 metadata copies (default: build-catalog)
#
# Needs: cmake, python3 with rdflib, Carla (python backend in /usr/share/carla) and Xvfb for the VST3 probe.
# Without Carla or Xvfb the catalog is still written, but without host parameter positions or state defaults.
# See docs/catalog.md.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
VST3_DIR="$ROOT/build/bin"
WORK="$ROOT/build-catalog"
while [ $# -gt 0 ]; do
    case "$1" in
        --vst3-dir) VST3_DIR="$(cd "$2" && pwd)"; shift 2 ;;
        --work-dir) WORK="$2"; shift 2 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done
mkdir -p "$WORK"
WORK="$(cd "$WORK" && pwd)"
JOBS="$(nproc 2>/dev/null || echo 4)"

echo "== LV2 metadata copies (scripts/catalog/CMakeLists.txt)"
cmake -S "$ROOT/scripts/catalog" -B "$WORK" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$WORK" --target catalog_lv2 -j "$JOBS" >"$WORK/build.log" 2>&1 || {
    grep -E "error:|Error [0-9]" "$WORK/build.log" | head -20 >&2
    echo "LV2 metadata build failed; full log: $WORK/build.log" >&2
    exit 1
}

PROBES="$WORK/vst3-probe"
rm -rf "$PROBES"
mkdir -p "$PROBES"
if [ -d /usr/share/carla ] && command -v Xvfb >/dev/null; then
    echo "== VST3 probe through Carla ($VST3_DIR)"
    DISPLAY_NUM=$(( 90 + RANDOM % 9 ))
    Xvfb ":$DISPLAY_NUM" -screen 0 1280x1024x24 -nolisten tcp >/dev/null 2>&1 &
    XVFB_PID=$!
    trap 'kill "$XVFB_PID" 2>/dev/null || true' EXIT
    sleep 1
    failed=0
    for bundle in "$WORK"/bin/*.lv2; do
        name="$(basename "$bundle" .lv2)"
        echo "$name"
    done | DISPLAY=":$DISPLAY_NUM" xargs -P "$JOBS" -I{} sh -c \
        "timeout 90 python3 '$ROOT/scripts/catalog/probe_vst3.py' '$VST3_DIR/{}.vst3' '$PROBES/{}.json' >/dev/null 2>&1 || echo 'probe failed: {}' >&2" \
        || failed=1
    [ "$failed" = 0 ] || echo "some probes failed; those plugins have no host positions in the catalog" >&2
else
    echo "== Carla or Xvfb missing: skipping the VST3 probe" >&2
fi

echo "== Catalog"
python3 "$ROOT/scripts/catalog/generate_catalog.py" "$WORK/bin" "$PROBES" "$ROOT"
echo "== Profiles"
python3 "$ROOT/scripts/catalog/check_profiles.py" "$ROOT"
