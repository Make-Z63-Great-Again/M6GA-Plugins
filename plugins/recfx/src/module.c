/* Recorded sound tools (录音处理) as a portable Fenestra module (recfx.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Channel choice, low cut and gain with a limiter for the sound of movies, plus optional self-noise notch filtering
 * when the Port provides "camera.audio.capture_filter". The samples are changed by the Port
 * (include/port_record_sound.h and include/port_audio_capture_filter.h say why); this module owns the choices,
 * coefficients, menu, settings and log.
 *
 * Rows:   "声道: ..."   "低切: ..."   "增益: ..."   "底噪陷波: ..."   "状态: ..."
 * Saved in A:\FENESTRA\RECFX.CFG (four digits; legacy three-digit files default notch filter to 0).
 * A:\FENESTRA\RECFX.LOG describes the last recordings and optional capture-filter state.
 */
#include "fxhost.h"
#include "fenestra_z63_menu3.h"
#include "port_record_sound.h"
#include "port_audio_capture_filter.h"

#define TAKES 8u
#define ITEMS 4u
static const uint32_t limit[ITEMS] = {5u, 4u, 4u, 2u};
static const uint32_t cut_hz[4] = {0u, 80u, 120u, 200u}, gain_db[4] = {0u, 6u, 12u, 18u};
static uint32_t set[ITEMS];
static uint64_t port;
static uint64_t filter_port;
static RecordStatus now;
static AudioFilterStatus filter_now;
static uint32_t failed;                      /* the Port's last refusal on camera.audio.record, 0 none */
static uint32_t status_failed;               /* a failed poll must not disable the next poll */
static uint32_t filter_failed;               /* the Port's last refusal on camera.audio.capture_filter, 0 none */

static int ask_on(uint64_t binding, uint32_t op, const void *data, uint32_t bytes,
                  void *out, uint32_t room, uint32_t *err_out)
{
    const FxServiceReply *r = 0;
    const FxResult e = fxh_call(binding, op, data, bytes, &r);
    if (e != FX_OK) { if (err_out) *err_out = (uint32_t)e; return 0; }
    if (room && (!r || r->bytes < room)) { if (err_out) *err_out = FX_INTEGRITY; return 0; }
    for (uint32_t i = 0; i < room; ++i) ((uint8_t *)out)[i] = r->data[i];
    if (err_out) *err_out = 0u;
    return 1;
}

static int ask(uint32_t op, const void *data, uint32_t bytes, void *out, uint32_t room)
{
    return ask_on(port, op, data, bytes, out, room, op == RECORD_TAKE ? 0 : &failed);
}

static int retryable(uint32_t error)
{
    return error == FX_INTERRUPTED || error == FX_BUSY || error == FX_STALE;
}

static int rebind(uint64_t *binding, const char *name, uint32_t version, uint32_t *error)
{
    /* OPEN returns the cached lease until Core acknowledges CLOSE. */
    if (*binding) {
        const FxResult r = fxh_close_service(*binding);
        if (r != FX_OK && r != FX_STALE) return 0;
    }
    *error = (uint32_t)fxh_open_service(name, version, binding);
    return *error == FX_OK;
}

static void apply(void)
{
    status_failed = 0u;
    const RecordSet q = {set[0], cut_hz[set[1]], gain_db[set[2]], 0u};
    for (uint32_t tries = 0u; tries < 2u; ++tries) {
        if ((!port || failed == FX_STALE) && !rebind(&port, RECORD_NAME, RECORD_VERSION, &failed)) return;
        if (ask(RECORD_SET, &q, (uint32_t)sizeof q, &now, (uint32_t)sizeof now)) return;
        if (failed == FX_STALE) continue;
        if (retryable(failed)) return;
        const uint32_t why = failed;
        (void)ask(RECORD_STATUS, 0, 0u, &now, (uint32_t)sizeof now);        /* for the reason */
        failed = why;
        return;
    }
}

static int filter_status(void)
{
    if (!filter_port) return 0;
    return ask_on(filter_port, AUDIO_FILTER_STATUS, 0, 0u, &filter_now, (uint32_t)sizeof filter_now, &filter_failed);
}

static void fill_filter_set(AudioFilterSet *out, uint32_t revision)
{
    uint8_t *p = (uint8_t *)out;
    for (uint32_t i = 0; i < (uint32_t)sizeof(*out); ++i) p[i] = 0u;
    out->revision = revision;
    out->active = 1u;
    out->stages = RECFX_NOISE_FILTER_STAGES;
    for (uint32_t s = 0u; s < RECFX_NOISE_FILTER_STAGES; ++s)
        for (uint32_t c = 0u; c < RECFX_NOISE_FILTER_COEFFICIENTS; ++c)
            out->coefficients[s][c] = k_recfx_noise_filter_cascade[s][c];
}

static void apply_filter(void)
{
    if (!filter_port && !rebind(&filter_port, AUDIO_FILTER_NAME, AUDIO_FILTER_VERSION, &filter_failed)) {
        if (filter_failed == FX_CAPABILITY) filter_failed = 0u;
        return;
    }
    for (uint32_t tries = 0u; tries < 2u; ++tries) {
        if (!filter_status()) {
            /* A stale SET can mean a revision race. Only STATUS confirms a lost lease. */
            if (filter_failed == FX_STALE && rebind(&filter_port, AUDIO_FILTER_NAME, AUDIO_FILTER_VERSION, &filter_failed)) continue;
            return;
        }
        if (!set[3]) {
            if (!filter_now.active) { filter_failed = 0u; return; }
            if (ask_on(filter_port, AUDIO_FILTER_CLEAR, 0, 0u, 0, 0u, &filter_failed))
                (void)filter_status();
            return;
        }
        if (!recfx_noise_filter_needs_set(filter_now.writable, filter_now.active)) {
            filter_failed = 0u;
            return;
        }
        AudioFilterSet req;
        fill_filter_set(&req, filter_now.revision);
        if (ask_on(filter_port, AUDIO_FILTER_SET, &req, (uint32_t)sizeof req, 0, 0u, &filter_failed)) {
            (void)filter_status();
            return;
        }
        if (filter_failed != FX_STALE) return;
    }
}

static void load(void)
{
    char b[8] = {0};
    const int n = fxh_load("RECFX.CFG", b, sizeof b);
    for (int i = 0; i < (int)ITEMS && i < n; ++i)
        if (b[i] >= '0' && (uint32_t)(b[i] - '0') < limit[i]) set[i] = (uint32_t)(b[i] - '0');
}
static int save(void)
{
    const char b[6] = {
        (char)('0' + set[0]), (char)('0' + set[1]), (char)('0' + set[2]), (char)('0' + set[3]), '\r', '\n'
    };
    return fxh_save("RECFX.CFG", b, sizeof b);
}

static void show(void)
{
    static const char *const channel[5] = {"不变", "仅左声道", "仅右声道", "左右混合", "左右交换"};
    static const char *const cut[4] = {"关闭", "80 Hz", "120 Hz", "200 Hz"};
    static const char *const gain[4] = {"关闭", "+6 dB, 带限幅", "+12 dB, 带限幅", "+18 dB, 带限幅"};
    fxh_rows2(0, "声道: ", channel[set[0]]);
    fxh_rows2(1, "低切: ", cut[set[1]]);
    fxh_rows2(2, "增益: ", gain[set[2]]);
    if (!filter_port)
        fxh_rows2(3, "底噪陷波: ", "需新版 Port");
    else if (filter_failed)
        fxh_rows2(3, "底噪陷波: ", set[3] ? "下发失败" : "关闭失败");
    else if (!set[3])
        fxh_rows2(3, "底噪陷波: ", "关闭");
    else if (!filter_now.writable || !filter_now.active)
        fxh_rows2(3, "底噪陷波: ", "未就绪");
    else
        fxh_rows2(3, "底噪陷波: ", "开启");

    char t[96], *o = t;
    if (!port) fxh_row(4, "状态: 需要新版 Port");
    else if (status_failed) fxh_row(4, "状态: 读取失败");
    else if (failed || now.reason != RECORD_READY) fxh_row(4, now.reason == RECORD_TAKEN ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (filter_failed) fxh_row(4, "状态: 底噪陷波失败");
    else if (!set[0] && !set[1] && !set[2]) {
        if (!set[3]) fxh_row(4, "状态: 关闭, 录音不变");
        else if (!filter_port) fxh_row(4, "状态: 底噪需新版 Port");
        else if (filter_now.active && filter_now.writable) fxh_row(4, "状态: 底噪陷波已开启");
        else fxh_row(4, "状态: 底噪陷波未就绪");
    } else if (now.refused) fxh_row(4, now.takes ? "状态: 部分录音未处理" : "状态: 此格式不处理");
    else if (now.recording) fxh_row(4, "状态: 正在处理录音");
    else if (!now.takes) fxh_row(4, "状态: 等待录像");
    else {
        o = fxh_put(o, "状态: 已处理 "); o = fxh_num(o, now.takes); (void)fxh_put(o, " 段录音");
        fxh_row(4, t);
    }
}

static void write_log(void)
{
    static char b[4096];
    char *o = fxh_put(b, "RECFX 0.3.0\r\nsettings ");
    for (uint32_t i = 0; i < ITEMS; ++i) { o = fxh_num(o, set[i]); o = fxh_put(o, " "); }
    o = fxh_put(o, "port "); o = fxh_num(o, port != 0u);
    o = fxh_put(o, " failed "); o = fxh_num(o, failed);
    o = fxh_put(o, " reason "); o = fxh_num(o, now.reason);
    o = fxh_put(o, " refused "); o = fxh_num(o, now.refused);
    o = fxh_put(o, " filter_port "); o = fxh_num(o, filter_port != 0u);
    o = fxh_put(o, " filter_active "); o = fxh_num(o, filter_now.active);
    o = fxh_put(o, " filter_writable "); o = fxh_num(o, filter_now.writable);
    o = fxh_put(o, " filter_failed "); o = fxh_num(o, filter_failed);
    o = fxh_put(o, " filter_blocks "); o = fxh_num(o, filter_now.blocks);
    o = fxh_put(o, " filter_filtered "); o = fxh_num(o, filter_now.filtered);
    o = fxh_put(o, " filter_refused "); o = fxh_num(o, filter_now.refused);
    o = fxh_put(o, "\r\n");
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

static uint64_t m3_port;
static uint32_t m3_h[2]; /* 0: audio input 2:0x016D, 1: audio sensitivity 2:0x016E */

static void m3_zero(void *p, uint32_t n) { for (uint32_t i = 0u; i < n; ++i) ((uint8_t *)p)[i] = 0u; }
static void m3_cstr(char *dst, uint32_t cap, const char *src) {
    uint32_t i = 0u; while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; } dst[i] = 0;
}
static void m3_u16(uint16_t *dst, uint32_t cap, const uint16_t *src) {
    uint32_t i = 0u; while (i + 1u < cap && src && src[i]) { dst[i] = src[i]; ++i; } dst[i] = 0u;
}
static void apply_off(void)
{
    if (port) {
        const RecordSet q = {0u, 0u, 0u, 0u};
        (void)ask(RECORD_SET, &q, (uint32_t)sizeof q, &now, (uint32_t)sizeof now);
    }
    if (filter_port) {
        (void)ask_on(filter_port, AUDIO_FILTER_CLEAR, 0, 0u, 0, 0u, &filter_failed);
        (void)filter_status();
    }
}

static void m3_open_rows(void) {
    if (!m3_port && fxh_open_service("z63.menu", 1u, &m3_port) != FX_OK) { m3_port = 0u; return; }
    static const uint32_t k_pages[2] = {0x016Du, 0x016Eu};
    static const char *const k_ids[2] = {"recfx.in", "recfx.sens"};
    const FxServiceReply *r = 0;
    for (uint32_t i = 0u; i < 2u; ++i) {
        if (m3_h[i]) continue;
        FxZ63Menu3Insert ins;
        m3_zero(&ins, (uint32_t)sizeof ins);
        ins.size = (uint32_t)sizeof ins;
        ins.version = FX_Z63_MENU3_VERSION;
        ins.group = 2u;
        ins.page_id = k_pages[i];
        ins.position = FX_Z63_M3_POS_APPEND;
        ins.control = 5u; /* SUBPAGE -> recfx OWN_PAGE */
        ins.order = 50;
        m3_cstr(ins.id, FX_Z63_MENU3_ID_BYTES, k_ids[i]);
        m3_u16(ins.title_zh, FX_Z63_MENU3_TITLE_UTF16, u"录音处理");
        m3_u16(ins.title_en, FX_Z63_MENU3_TITLE_UTF16, u"Recorded sound");
        m3_u16(ins.help_zh, FX_Z63_MENU3_HELP_UTF16, u"调整录音通道、降噪滤波与增益。");
        m3_u16(ins.help_en, FX_Z63_MENU3_HELP_UTF16, u"Audio channel, filter & gain.");
        if (fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW),
                     &ins, (uint32_t)sizeof ins, &r) == FX_OK && r) {
            m3_h[i] = (uint32_t)r->value[0];
        }
    }
}
static void m3_close_rows(void) {
    for (uint32_t i = 0u; i < 2u; ++i) {
        if (m3_port && m3_h[i]) {
            uint32_t h = m3_h[i];
            (void)fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), &h, 4u, 0);
            m3_h[i] = 0u;
        }
    }
    m3_port = 0u;
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    load();
    int was_on = fxh_gate_enabled();
    if (was_on) {
        apply();
        apply_filter();
    }
    write_log();
    show();
    (void)fxh_rows_show();
    if (was_on) m3_open_rows();
    uint32_t presses[ITEMS], logged = now.takes;
    for (uint32_t i = 0; i < ITEMS; ++i) presses[i] = fxh_presses(i);
    while (!fxh_stopping()) {
        int now_on = fxh_gate_enabled();
        if (now_on != was_on) {
            was_on = now_on;
            if (!now_on) {
                m3_close_rows();
                apply_off();
            } else {
                apply();
                apply_filter();
                m3_open_rows();
            }
            show();
        }
        const uint32_t rec_on = was_on && (set[0] || set[1] || set[2]);
        const uint32_t filt_on = was_on && ((filter_port && (set[3] || filter_failed || filter_now.active)) || retryable(filter_failed));
        const uint32_t on = rec_on || filt_on;
        fxh_sleep(on ? 500u : 200u);
        uint32_t rec_changed = 0u, filt_changed = 0u;
        for (uint32_t i = 0; i < ITEMS; ++i) {
            const uint32_t p = fxh_presses(i), n = p - presses[i];
            if (!n) continue;
            presses[i] = p;
            set[i] = (set[i] + n) % limit[i];
            if (i < 3u) rec_changed = 1u;
            else filt_changed = 1u;
        }
        if (rec_changed || filt_changed) {
            if (was_on && rec_changed) apply();
            if (was_on && filt_changed) apply_filter();
            show();
            if (was_on ? (port && !failed && save() != 0 && !filter_failed) : (save() != 0))
                fxh_row(4, "状态: 设置未保存");
            continue;
        }
        if (!was_on) continue;
        uint32_t dirty = 0u;
        if (retryable(failed)) {
            const uint32_t previous_error = failed;
            apply();
            dirty = previous_error != failed;
        } else if (port && rec_on && !failed) {
            const uint32_t was = now.recording, r = now.refused, n = now.takes;
            const uint32_t previous_error = status_failed, reason = now.reason;
            if (!ask_on(port, RECORD_STATUS, 0, 0u, &now, (uint32_t)sizeof now, &status_failed)) {
                dirty = previous_error != status_failed;
                if (status_failed == FX_STALE) {
                    failed = FX_STALE;
                    apply();
                }
            } else {
                if (previous_error || now.reason != reason || now.recording != was || now.refused != r || now.takes != n) dirty = 1u;
                if (!now.recording && now.takes != logged) { logged = now.takes; write_log(); }  /* after a recording */
            }
        }
        if (filt_on) {
            const uint32_t was_a = filter_now.active, was_w = filter_now.writable, was_f = filter_failed;
            apply_filter();
            if (filter_now.active != was_a || filter_now.writable != was_w || filter_failed != was_f)
                dirty = 1u;
        }
        if (dirty) show();
    }
    m3_close_rows();
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const char *const k_help_zh[] = {
        "选择录音的左右声道映射方式。",
        "开启低切滤波减少风噪与低频轰鸣。",
        "调节录音的输入音量增益大小。",
        "开启固定频率陷波降低机身底噪。",
        "显示录音处理服务当前状态。"
    };
    static const char *const k_help_en[] = {
        "Select audio channel mode.",
        "Reduce wind & low rumble.",
        "Adjust recording gain level.",
        "Notch out camera noise floor.",
        "Recording FX status."
    };
    static const FxhConfig c = {.id = "recfx", .body = body, .rows = 5u, .status_rows = 1u << 4, .place = 0u,
                                .title = "录音处理", .title_en = "Recorded sound",
        .help_zh = "调整录音通道、降噪滤波与增益。", .help_en = "Audio channel, filter & gain.",
        .gate_place = FXH_PLACE_VIDEO,
        .row_help_zh = k_help_zh, .row_help_en = k_help_en,
        .no_menu2_page = 1u,
    };
    return fxh_entry(base, &c);
}
