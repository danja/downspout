#!/usr/bin/env bash
# Rebuild Genie's committed models, manifest and C++ golden vectors from the
# pinned DDSP-VST model archive.
#
# Usage: genie_build_models.sh [DDSP-VST-Models.zip]
#   With no argument the archive is downloaded. Its SHA-256 is always verified.
#
# Environment:
#   GENIE_MODEL_DTYPE  f16 (default) or f32: storage precision of weight matrices.
#                      The runtime widens to float32 at load, so switching precision
#                      is this variable plus a rerun; no code or paths change.
#   GENIE_MAX_DB       storage-fidelity limit in dB on audible components (default 0.3).
#   GENIE_PYLIB        directory added to PYTHONPATH holding tflite, numpy and
#                      (for the fidelity check) ai-edge-litert, e.g. installed with
#                      `pip install --target DIR tflite numpy ai-edge-litert`.
set -euo pipefail

ARCHIVE_URL=https://storage.googleapis.com/ddsp-vst/releases/DDSP-VST-Models.zip
ARCHIVE_SHA256=bbb0f4a61be86d8b52460b21210016945899d78f031b99a844a3771e9a2a5308
MODELS=(Bassoon Clarinet Flute Melodica Saxophone Sitar Trombone Trumpet Tuba Violin Vowels)
GOLDEN_MODELS=(Violin Sitar)   # one of each tensor-naming style

DTYPE=${GENIE_MODEL_DTYPE:-f16}
MAX_DB=${GENIE_MAX_DB:-0.3}
case "$DTYPE" in f16|f32) ;; *) echo "GENIE_MODEL_DTYPE must be f16 or f32" >&2; exit 2 ;; esac

SCRIPTS=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
PLUGIN=$(dirname "$SCRIPTS")
OUT="$PLUGIN/models"
GOLDEN="$PLUGIN/tests/data"
export PYTHONPATH="${GENIE_PYLIB:-}${PYTHONPATH:+:$PYTHONPATH}"
PY=(python3 -s)

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

ZIP=${1:-}
if [[ -z "$ZIP" ]]; then
  ZIP="$WORK/DDSP-VST-Models.zip"
  echo "Downloading $ARCHIVE_URL"
  curl -fsSL -o "$ZIP" "$ARCHIVE_URL"
fi
echo "$ARCHIVE_SHA256  $ZIP" | sha256sum -c --quiet - || { echo "archive SHA-256 mismatch" >&2; exit 1; }

mkdir "$WORK/unzipped"
unzip -q "$ZIP" -x '__MACOSX/*' -d "$WORK/unzipped"
SRC="$WORK/unzipped/DDSP-VST-Models"

mkdir -p "$OUT" "$GOLDEN"
pairs=()
for name in "${MODELS[@]}"; do
  lower=$(tr '[:upper:]' '[:lower:]' <<<"$name")
  "${PY[@]}" "$SCRIPTS/genie_convert_model.py" "$SRC/$name.tflite" "$OUT/$lower.gmodel" \
    --dtype "$DTYPE" --name "$name" --source-sha256 "$ARCHIVE_SHA256"
  pairs+=("$SRC/$name.tflite" "$OUT/$lower.gmodel")
done
cp "$SRC/LICENSE" "$OUT/LICENSE"

(
  cd "$OUT"
  echo "# Genie models: weight dtype $DTYPE, from $ARCHIVE_URL (sha256 $ARCHIVE_SHA256)"
  sha256sum -- *.gmodel
) >"$OUT/MANIFEST"

if "${PY[@]}" -c 'import ai_edge_litert' 2>/dev/null; then
  echo "Storage fidelity check (limit $MAX_DB dB):"
  (cd "$SCRIPTS" && "${PY[@]}" genie_reference.py check --max-db "$MAX_DB" "${pairs[@]}") 2>&1 \
    | grep -v '^INFO\|^WARNING'
  [[ ${PIPESTATUS[0]} -eq 0 ]] || { echo "fidelity check failed" >&2; exit 1; }
else
  echo "WARNING: ai-edge-litert not importable; storage fidelity check skipped" >&2
fi

for name in "${GOLDEN_MODELS[@]}"; do
  lower=$(tr '[:upper:]' '[:lower:]' <<<"$name")
  (cd "$SCRIPTS" && "${PY[@]}" genie_reference.py golden "$OUT/$lower.gmodel" "$GOLDEN/$lower.golden.json")
done
echo "Done: $OUT ($DTYPE)"
