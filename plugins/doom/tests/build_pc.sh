#!/bin/bash
# The engine and picture code as a PC program (clang). usage: build_pc.sh OUT.exe [extra compiler options]
set -e; cd "$(dirname "$0")/.."; O=$1; shift; T=$(mktemp -d)
for f in src/engine/*.c src/cam_*.c src/video.c tests/pc_state.c; do clang -O2 -g -funsigned-char -ffreestanding -DDOOM_PC -std=c11 "$@" -Iinclude -Iinclude/libc -Isrc/engine -c $f -o "$T/$(basename $f .c).o"; done
clang -O2 -g -D_CRT_SECURE_NO_WARNINGS "$@" -Iinclude tests/pc_main.c "$T"/*.o -o "$O"
