#!/bin/bash
# Build the module for a Windows PC against the small test Core (tests/mock_core.c). MinGW gcc.
# usage: bash tests/build_mock.sh <Fenestra source folder> <output .exe>
# Extra C files of a plugin's own test: MOCK_EXTRA="tests/x.c ..."
set -e
FEN=$(cd "${1:?give the Fenestra source folder}" && pwd); EXE=${2:?give the output file}
cd "$(dirname "$0")/.."
SRC=$(python -c "import json;j=json.load(open('plugin.json',encoding='utf8'));print(*[x for x in [j['entry']]+j['sources'] if x.endswith('.c')])" | tr -d '\r')
INC=$(python -c "import json;j=json.load(open('plugin.json',encoding='utf8'));print(*['-I'+x for x in j['includes']])" | tr -d '\r')
gcc -O2 -Wall -Wextra -DFX_PORTABLE=1 "-I$FEN/include" $INC -Itests -Wl,--wrap=fenestra_module_entry tests/mock_time.c tests/mock_core.c $MOCK_EXTRA $SRC -o "$EXE"
