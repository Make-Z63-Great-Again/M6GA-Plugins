#!/bin/bash
# Build filmlook.wlm, the Film Look module for the Nikon Z6III C2.01 (Fenestra native module).
# usage: EG=<stock C2.01 EG image> bash build.sh <Fenestra source folder> [output folder]
# plugin.json names the entry, the sources, the include folders and the capabilities; this script only adds
# the preparation step (the code-cave blob) and the output folder. Nothing is written into the source tree.
# needs clang, ld.lld, llvm-objcopy, llvm-nm, llvm-objdump (LLVM) and python on PATH.
set -e
FEN=$(cd "${1:?give the Fenestra source folder}" && pwd)
OUT=$(mkdir -p "${2:-out}" && cd "${2:-out}" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
export FENESTRA_C201_IMAGE_SHA256=$(sha256sum "${EG:?set EG to the stock C2.01 EG image}" | cut -c1-64)
GEN="$OUT/filmlook.gen"
mkdir -p "$GEN"
# the handler for the code cave: linked at 0x41782040, only .cave allocated, kept as bytes in a header
clang --target=aarch64-none-elf -march=armv8-a -c "$HERE/src/cave/cave.S" -o "$GEN/cave.o"
ld.lld -T "$HERE/src/cave/cave.ld" -e 0 -o "$GEN/cave.elf" "$GEN/cave.o"
ALLOC=$(llvm-objdump -h "$GEN/cave.elf" | awk '$NF ~ /^(TEXT|DATA|BSS)$/ {print $2}' | tr '\n' ' ')
[ "$ALLOC" = ".cave " ] || { echo "cave: allocated sections '$ALLOC', only .cave is copied"; exit 1; }
llvm-objcopy -O binary --only-section=.cave "$GEN/cave.elf" "$GEN/cave.bin"
llvm-nm "$GEN/cave.elf" > "$GEN/cave.nm"
python -I "$HERE/tools/mkblob.py" "$GEN/cave.elf" "$GEN/cave.bin" "$GEN/cave.nm" "$GEN/cave_blob.h"
grep -q "CAVE_BLOB_AT   0x41782040UL" "$GEN/cave_blob.h" || { echo "cave: blob does not start at 0x41782040"; exit 1; }
mapfile -t ARGS < <(python -I -B "$HERE/tools/plugin_args.py" "$HERE" --gen-include "$GEN" | tr -d '\r')
[ "${#ARGS[@]}" -gt 1 ] || { echo "plugin.json was not accepted"; exit 1; }
cd "$FEN"
python -B fenestra.py module "${ARGS[@]}" --output-dir "$OUT/filmlook" --overwrite > "$OUT/filmlook.build.txt" 2>&1 \
    || { tail -30 "$OUT/filmlook.build.txt"; exit 1; }
ls -la "$OUT/filmlook/filmlook.wlm" "$OUT/filmlook/filmlook.manifest.json"
sha256sum "$OUT/filmlook/filmlook.wlm"
