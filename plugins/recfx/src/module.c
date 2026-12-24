/* Recorded sound tools (录音处理) as a portable Fenestra module (recfx.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Channel choice, low cut and gain with a limiter for the sound of movies. The samples are changed by the Port
 * (include/port_record_sound.h says why); this module has the choices, the menu, the setting and the log.
 *
 * Rows:   "声道: ..."      "低切: ..."      "增益: ..."      "状态: ..."
 * Saved in A:\FENESTRA\RECFX.CFG (three digits). Everything is off at first.
 * A:\FENESTRA\RECFX.LOG describes the last recordings, for checking on the camera.
 */
#include "fxhost.h"
#include "port_record_sound.h"

#define TAKES 8u
static const uint32_t limit[3] = {5u, 4u, 4u};
static const uint32_t cut_hz[4] = {0u, 80u, 120u, 200u}, gain_db[4] = {0u, 6u, 12u, 18u};
static uint32_t set[3];
static uint64_t port;
static RecordStatus now;
static uint32_t failed;                      /* the Port's last refusal, 0 none */

static int ask(uint32_t op, const void *data, uint32_t bytes, void *out, uint32_t room)
{
    const FxServiceReply *r;
    const FxResult e = fxh_call(port, op, data, bytes, &r);
    if (e != FX_OK) { if (op != RECORD_TAKE) failed = (uint32_t)e; return 0; }
    if (r->bytes < room) { failed = FX_INTEGRITY; return 0; }
    for (uint32_t i = 0; i < room; ++i) ((uint8_t *)out)[i] = r->data[i];
    if (op != RECORD_TAKE) failed = 0u;
    return 1;
}
static void apply(void)
{
    const RecordSet q = {set[0], cut_hz[set[1]], gain_db[set[2]], 0u};
    if (port && !ask(RECORD_SET, &q, (uint32_t)sizeof q, &now, (uint32_t)sizeof now)) {
        const uint32_t why = failed;
        (void)ask(RECORD_STATUS, 0, 0u, &now, (uint32_t)sizeof now);        /* for the reason */
        failed = why;
    }
}

static void load(void)
{
    char b[8] = {0};
    const int n = fxh_load("RECFX.CFG", b, sizeof b);
    for (int i = 0; i < 3 && i < n; ++i)
        if (b[i] >= '0' && (uint32_t)(b[i] - '0') < limit[i]) set[i] = (uint32_t)(b[i] - '0');
}
static void save(void)
{
    const char b[5] = {(char)('0' + set[0]), (char)('0' + set[1]), (char)('0' + set[2]), '\r', '\n'};
    (void)fxh_save("RECFX.CFG", b, sizeof b);
}

static void show(void)
{
    static const char *const channel[5] = {"不变", "仅左声道", "仅右声道", "左右混合", "左右交换"};
    static const char *const cut[4] = {"关闭", "80 Hz", "120 Hz", "200 Hz"};
    static const char *const gain[4] = {"关闭", "+6 dB, 带限幅", "+12 dB, 带限幅", "+18 dB, 带限幅"};
    fxh_rows2(0, "声道: ", channel[set[0]]);
    fxh_rows2(1, "低切: ", cut[set[1]]);
    fxh_rows2(2, "增益: ", gain[set[2]]);
    char t[96], *o = t;
    if (!port) fxh_row(3, "状态: 需要新版 Port");
    else if (failed) fxh_row(3, now.reason == RECORD_TAKEN ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (!set[0] && !set[1] && !set[2]) fxh_row(3, "状态: 关闭, 录音不变");
    else if (now.refused) fxh_row(3, now.takes ? "状态: 部分录音未处理" : "状态: 此格式不处理");
    else if (now.recording) fxh_row(3, "状态: 正在处理录音");
    else if (!now.takes) fxh_row(3, "状态: 等待录像");
    else {
        o = fxh_put(o, "状态: 已处理 "); o = fxh_num(o, now.takes); (void)fxh_put(o, " 段录音");
        fxh_row(3, t);
    }
}

static void write_log(void)
{
    static char b[4096];
    char *o = fxh_put(b, "RECFX 0.2.2\r\nsettings ");
    for (uint32_t i = 0; i < 3u; ++i) { o = fxh_num(o, set[i]); o = fxh_put(o, " "); }
    o = fxh_put(o, "port "); o = fxh_num(o, port != 0u);
    o = fxh_put(o, " failed "); o = fxh_num(o, failed);
    o = fxh_put(o, " reason "); o = fxh_num(o, now.reason);
    o = fxh_put(o, " refused "); o = fxh_num(o, now.refused); o = fxh_put(o, "\r\n");
    for (uint32_t n = now.takes > TAKES ? now.takes - TAKES + 1u : 1u; port && n <= now.takes; ++n) {
        RecordTake t;
        const uint32_t q[2] = {n, 0u};
        if (!ask(RECORD_TAKE, q, (uint32_t)sizeof q, &t, (uint32_t)sizeof t)) continue;
        const struct { const char *name; uint32_t v; } f[] = {
            {"#", t.number}, {" encoder ", t.encoder}, {" recorder ", t.recorder}, {" bytes ", t.portion_bytes},
            {" portions ", t.portions}, {" bits ", t.sample_bits}, {" low24 ", t.low24}, {" bare ", t.bare},
            {" set ", t.set.channels}, {" ", t.set.low_cut_hz}, {" ", t.set.gain_db}, {" slowest_us ", t.slowest_us},
            {" mean ", t.mean[0]}, {" ", t.mean[1]}, {" ", t.mean[2]}, {" ", t.mean[3]}};
        for (uint32_t k = 0; k < sizeof f / sizeof *f; ++k) { o = fxh_put(o, f[k].name); o = fxh_num(o, f[k].v); }
        o = fxh_put(o, " head");
        for (uint32_t k = 0; k < 8u; ++k) { o = fxh_put(o, " "); o = fxh_hex(o, (uint32_t)t.head[k], 8); }
        o = fxh_put(o, "\r\n");
    }
    (void)fxh_save("RECFX.LOG", b, (uint32_t)(o - b));
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    load();
    (void)fxh_open_service(RECORD_NAME, RECORD_VERSION, &port);
    apply();
    write_log();
    show();
    (void)fxh_rows_show();
    uint32_t presses[3], logged = now.takes;
    for (uint32_t i = 0; i < 3u; ++i) presses[i] = fxh_presses(i);
    while (!fxh_stopping()) {
        const uint32_t on = set[0] || set[1] || set[2];
        fxh_sleep(on ? 500u : 200u);
        uint32_t changed = 0;
        for (uint32_t i = 0; i < 3u; ++i) {
            const uint32_t p = fxh_presses(i), n = p - presses[i];
            if (!n) continue;
            presses[i] = p;
            set[i] = (set[i] + n) % limit[i];
            changed = 1;
        }
        if (changed) { apply(); save(); show(); continue; }
        if (!port || !on || failed) continue;
        const uint32_t was = now.recording, r = now.refused, n = now.takes;
        if (!ask(RECORD_STATUS, 0, 0u, &now, (uint32_t)sizeof now)) { show(); continue; }
        if (now.recording != was || now.refused != r || now.takes != n) show();
        if (!now.recording && now.takes != logged) { logged = now.takes; write_log(); }      /* after a recording */
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "recfx", .body = body, .rows = 4u, .status_rows = 1u << 3, .place = FXH_PLACE_VIDEO,
                                .title = "录音处理", .title_en = "Recorded sound"};
    return fxh_entry(base, &c);
}
