#!/bin/bash
# Build photolut.wlm, the Photo LUT module for the Nikon Z6III C2.01 (Fenestra native module).
# usage: EG=<stock C2.01 EG image> bash build.sh <Fenestra source folder> [output folder]
# plugin.json names the entry, the sources, the include folders and the capabilities. Nothing is written into the
# source tree. The Fenestra source must have the photo service (FxZ63PhotoHandler in include/fenestra_z63_module.h).
# needs clang and ld.lld (LLVM) and python on PATH.
set -e
FEN=$(cd "${1:?give the Fenestra source folder}" && pwd)
OUT=$(mkdir -p "${2:-out}" && cd "${2:-out}" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
grep -q FxZ63PhotoHandler "$FEN/include/fenestra_z63_module.h" || { echo "this Fenestra source has no photo service"; exit 1; }
export FENESTRA_C201_IMAGE_SHA256=$(sha256sum "${EG:?set EG to the stock C2.01 EG image}" | cut -c1-64)
mapfile -t ARGS < <(python -I -B "$HERE/tools/plugin_args.py" "$HERE" | tr -d '\r')
[ "${#ARGS[@]}" -gt 1 ] || { echo "plugin.json was not accepted"; exit 1; }
cd "$FEN"
python -B fenestra.py module "${ARGS[@]}" --output-dir "$OUT/photolut" --overwrite > "$OUT/photolut.build.txt" 2>&1 \
    || { tail -30 "$OUT/photolut.build.txt"; exit 1; }
ls -la "$OUT/photolut/photolut.wlm" "$OUT/photolut/photolut.manifest.json"
sha256sum "$OUT/photolut/photolut.wlm"
