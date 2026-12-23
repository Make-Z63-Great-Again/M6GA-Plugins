#!/bin/bash
# All PC tests. usage: bash tests/run_tests.sh <Fenestra source folder> <empty folder for the results>
# Every picture the module works on in bands is compared with the last native version's code, which worked on the whole
# picture in place; that code is taken from this repository's own history. MinGW gcc and python on PATH.
set -e
FEN=$(cd "${1:?give the Fenestra source folder}" && pwd); W=$(mkdir -p "${2:?give a folder}" && cd "$2" && pwd)
cd "$(dirname "$0")/.."
. tests/plan.sh                     # OLD, CORE, NAMES, CFG, SETS, PRESSES, prepare()
mkdir -p "$W/old"
for x in c h; do git show "$OLD:src/core/$CORE.$x" > "$W/old/$CORE.$x"; done
REN=""; for n in $NAMES; do REN="$REN -D$n=old_$n"; done
gcc -O2 -w $REN "-I$W/old" -c "$W/old/$CORE.c" -o "$W/old.o"
gcc -O2 -Wall -Wextra $REN "-I$W/old" -Itests -c tests/mock_expect.c -o "$W/expect.o"
gcc -O2 -w -Isrc/core -Itests tests/check_pc.c "src/core/$CORE.c" -o "$W/new_check.exe" -lm
git show "$OLD:tests/check_pc.c" > "$W/check_old.c"
gcc -O2 -w "-I$W/old" -Itests "$W/check_old.c" "$W/old/$CORE.c" -o "$W/old_check.exe" -lm
(cd "$W"; ./new_check.exe > new_check.txt; ./old_check.exe > old_check.txt)
cmp "$W/new_check.txt" "$W/old_check.txt"; tail -1 "$W/new_check.txt"
MOCK_EXTRA="tests/mock_photo.c $W/expect.o $W/old.o -DFXP_TEST_SEED=9u" bash tests/build_mock.sh "$FEN" "$W/mock.exe"
run() {                             # <name> <settings> <mode> <card> <menu> <seconds> [mock arguments]
    local name=$1 set=$2 mode=$3 card=$4 menu=$5 s=$6; shift 6
    rm -rf "$W/card"; mkdir -p "$W/card/FENESTRA"; prepare "$W/card/FENESTRA" "$set"
    if MOCK_SET=$set MOCK_PHOTO=$mode MOCK_CARD="$W/card/FENESTRA" "$W/mock.exe" "$W/card" $card $menu $s "$@" > "$W/$name.txt" 2>&1; then
        echo "ok   $name: $(grep '^photos' "$W/$name.txt"); $(grep '^longest' "$W/$name.txt")"
    else echo "FAIL $name"; tail -15 "$W/$name.txt"; exit 1; fi
}
export SLICE_LIMIT_US=${SLICE_LIMIT_US:-3000}    # PC time; the camera needs many times as long and stops a module after 100 ms
export MOCK_ALL=1
for s in $SETS; do run "set_$s" $s ok full v2 90; done
unset MOCK_ALL
S=${SETS%% *}
run missing $S none full v2 20; grep -q "需要新版 Port" "$W/missing.txt"
run readonly $S ok port v2 60
MOCK_MENU_LATE=5 run busy_menu $S ok full v2 60
run standard_menu $S ok full std 60; run small_files $S ok small v2 60
run late $S late full v2 60; grep -q "dropped 1" "$W/late.txt"
run slow $S slow full v2 60; grep -q "dropped 1" "$W/slow.txt"
run stop $S stop full v2 8; grep -q " cut, " "$W/stop.txt"
more
echo "all tests passed"
