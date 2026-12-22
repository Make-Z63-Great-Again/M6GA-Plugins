# what run_tests.sh runs for this plugin; settings: LUT size _ strength, N-Log, C = Cr Cb
OLD=22e7c33; CORE=lut; CFG=PHOTOLUT.CFG
NAMES="lut_begin lut_feed lut_end lut_color lut_bake lut_rows"
SETS="33_00 09_10 17_20C 64_30 65_00 33_01 65_11C"
prepare() {
    mkdir -p "$1/LUTS/NLOG"
    if [ ! -f "$W/M65.cube" ]; then (cd "$W" && python - <<'PY'
import math
for n in (9, 17, 33, 64, 65):
    with open('M%02d.cube' % n, 'w', newline='') as f:
        f.write('TITLE "made"\r\nLUT_3D_SIZE %d\r\n' % n)
        q = n - 1.0
        for b in range(n):
            for g in range(n):
                for r in range(n):
                    m = (r + 2 * g + b) / 4 / q
                    f.write('%.6f %.6f %.6f\r\n' % tuple(m + 1.3 * (v / q - m) + 0.05 * math.sin(7 * v / q + i) for i, v in enumerate((r, g, b))))
PY
    ); fi
    cp "$W"/M*.cube "$1/LUTS/"; cp "$W"/M*.cube "$1/LUTS/NLOG/"; echo x > "$1/LUTS/README.TXT"
    local z=${2%%_*} v=${2#*_}
    if [ "$z" = no ]; then printf 'S0L%s\r\n\r\n\r\n' "${v:1:1}"
    else printf 'S%sL%s%s\r\nM%s.cube\r\nM%s.cube\r\n' "${v:0:1}" "${v:1:1}" "${v:2}" $z $z; fi > "$1/$CFG"
}
more() {
    run off no_00 ok full v2 20; ! grep -q "^registered" "$W/off.txt"
    run nolog 33_01 nolog full v2 30; grep -q "无 N-Log 服务" "$W/nolog.txt"
    run log_only no_01 ok full v2 20; ! grep -q "^registered" "$W/log_only.txt"; grep -q "^N-Log 1" "$W/log_only.txt"
    # a file of 65 steps shares its memory with the picture: a new strength after a picture reads it again
    run strength 65_00 ok full v2 60 press 1 at 200 press 1 at 900
    grep "^expected" "$W/strength.txt"; [ $(grep -c "^expected" "$W/strength.txt") -ge 2 ]
    run press 33_00 none full v2 20 press 0 at 5000 press 1 at 6000
    [ "$(head -2 "$W/card/FENESTRA/$CFG" | tr -d '\r\n')" = S1L0M64.cube ]
}
