# what run_tests.sh runs for this plugin; settings: look, grain, haze, C = Cr Cb
OLD=b5adef9; CORE=film; CFG=FILMLOOK.CFG
NAMES="film_tables film_work_init film_haze_measure film_rows"
SETS="452 730 100 003 003C 261C 543 372"
prepare() { printf '%s\r\n' "$2" > "$1/$CFG"; }
more() {
    run off 000 ok full v2 20; ! grep -q "^registered" "$W/off.txt"
    # one press on the first and one on the third row: saved
    run press 010 none full v2 20 press 0 at 5000 press 2 at 6000
    [ "$(tr -d '\r\n' < "$W/card/FENESTRA/$CFG")" = 111 ]
}
