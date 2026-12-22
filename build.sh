#!/bin/bash
# Build photofx.wlm, the Lens Effects module, as a portable Fenestra module.
# usage: bash build.sh <Fenestra source folder> [output folder]
# needs clang, ld.lld (LLVM) and python on PATH. No camera firmware is needed: the module holds no firmware address.
set -e
FEN=$(cd "${1:?give the Fenestra source folder}" && pwd)
OUT=$(mkdir -p "${2:-out}" && cd "${2:-out}" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
ID=$(python -I -B "$HERE/tools/plugin_args.py" "$HERE" --field id | tr -d '\r')
mapfile -t ARGS < <(python -I -B "$HERE/tools/plugin_args.py" "$HERE" | tr -d '\r')
[ "${#ARGS[@]}" -gt 1 ] || { echo "plugin.json was not accepted"; exit 1; }
cd "$FEN"
python -B fenestra.py module "${ARGS[@]}" --output-dir "$OUT/$ID" --overwrite > "$OUT/$ID.build.txt" 2>&1 \
    || { tail -30 "$OUT/$ID.build.txt"; exit 1; }
ls -la "$OUT/$ID/$ID.wlm" "$OUT/$ID/$ID.manifest.json"
sha256sum "$OUT/$ID/$ID.wlm"
