#!/bin/bash
# Build doom.wlm, DOOM for the Nikon Z6III C2.01 (Fenestra native module).
# usage: EG=<stock C2.01 EG image> bash build.sh <Fenestra source folder> [output folder]
# EG is the C2.01 application image as unpacked from the official firmware (not the whole update package): its
# SHA-256 is the target the loader checks.
# needs clang, ld.lld (LLVM) and python on PATH
set -e
FEN=$(cd "${1:?give the Fenestra source folder}" && pwd)
OUT=$(mkdir -p "${2:-out}" && cd "${2:-out}" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
EG=${EG:?set EG to the stock C2.01 EG image}
export FENESTRA_C201_IMAGE_SHA256=$(sha256sum "$EG" | cut -c1-64)
mapfile -t ARGS < <(python -I -B "$HERE/tools/plugin_args.py" "$HERE" | tr -d '\r')
[ "${#ARGS[@]}" -gt 1 ] || { echo "plugin.json was not accepted"; exit 1; }
cd "$FEN"
python -B fenestra.py module "${ARGS[@]}" --output-dir "$OUT/doom" --overwrite > "$OUT/doom.build.txt" 2>&1 \
    || { tail -30 "$OUT/doom.build.txt"; exit 1; }
ls -la "$OUT/doom/doom.wlm" "$OUT/doom/doom.manifest.json"
sha256sum "$OUT/doom/doom.wlm"
