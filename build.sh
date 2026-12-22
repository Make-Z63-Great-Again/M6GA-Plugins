#!/bin/bash
# Build facereg.wlm, the Face Recorder module for the Nikon Z6III C2.01 (Fenestra native module).
# usage: EG=<stock C2.01 EG image> bash build.sh <Fenestra source folder> [output folder]
# plugin.json names the entry, the sources, the include folders and the capabilities. Nothing is written into the
# needs clang and ld.lld (LLVM) and python on PATH.
set -e
FEN=$(cd "${1:?give the Fenestra source folder}" && pwd)
OUT=$(mkdir -p "${2:-out}" && cd "${2:-out}" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
export FENESTRA_C201_IMAGE_SHA256=$(sha256sum "${EG:?set EG to the stock C2.01 EG image}" | cut -c1-64)
mapfile -t ARGS < <(python -I -B "$HERE/tools/plugin_args.py" "$HERE" | tr -d '\r')
[ "${#ARGS[@]}" -gt 1 ] || { echo "plugin.json was not accepted"; exit 1; }
cd "$FEN"
python -B fenestra.py module "${ARGS[@]}" --output-dir "$OUT/facereg" --overwrite > "$OUT/facereg.build.txt" 2>&1 \
    || { tail -30 "$OUT/facereg.build.txt"; exit 1; }
ls -la "$OUT/facereg/facereg.wlm" "$OUT/facereg/facereg.manifest.json"
sha256sum "$OUT/facereg/facereg.wlm"
