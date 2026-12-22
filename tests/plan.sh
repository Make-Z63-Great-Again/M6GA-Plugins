# what run_tests.sh runs for this plugin; settings: miniature, mist, one colour, C = Cr Cb
OLD=8594958; CORE=photofx; CFG=PHOTOFX.CFG
NAMES="pfx_begin pfx_rows"
SETS="221 100 200 300 010 030 001 004C 332C 113"
prepare() { printf '%s\r\n' "$2" > "$1/$CFG"; }
more() {
    run off 000 ok full v2 20; ! grep -q "^registered" "$W/off.txt"
    run press 010 none full v2 20 press 0 at 5000 press 2 at 6000
    [ "$(tr -d '\r\n' < "$W/card/FENESTRA/$CFG")" = 111 ]
}
