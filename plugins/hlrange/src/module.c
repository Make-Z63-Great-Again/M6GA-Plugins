/* Highlight Metering Range (高光测光扩展) as a portable Fenestra module (hlrange.wlm).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The camera's menu shifts its highlight-weighted metering by up to 1 EV. This module adds up to 2 EV more, in steps
 * of 1/3 EV. The metering is the Port's part (include/port_highlight_metering.h); this module has the choice, the
 * menu and the setting. It never changes the camera's own menu value.
 *
 * Rows: the extra amount; 1/3 EV less; 1/3 EV more; back to 0; the sum with
 * the camera's own menu value, as the metering uses it.
 * Saved in A:\FENESTRA\HLRANGE.CFG (a sign and two digits, sixths of an EV) and applied at every power-on. Without the
 * file the amount is 0 and the camera meters as its own menu says.
 */
#include "fxhost.h"
#include "fenestra_z63_menu3.h"
#include "port_highlight_metering.h"

enum { STEP = 2, FURTHEST = 12 };             /* sixths of an EV */
enum { ROW_EXTRA, ROW_LESS, ROW_MORE, ROW_ZERO, ROW_STATE, ROWS };

static uint64_t port;
static HighlightStatus now = {.reason = HIGHLIGHT_FAILED};

static int ask(uint32_t op, const void *data, uint32_t bytes)
{
    const FxServiceReply *r = 0;
    if (fxh_call(port, op, data, bytes, &r) != FX_OK || !r || r->bytes != sizeof now) return 0;
    for (uint32_t i = 0; i < sizeof now; ++i) ((uint8_t *)&now)[i] = r->data[i];
    return 1;
}
static int set(int32_t extra)
{
    const HighlightSet q = {extra, 0u};
    if (ask(HIGHLIGHT_SET, &q, (uint32_t)sizeof q))
        return !now.reserved && now.reason == HIGHLIGHT_READY && now.extra == extra;
    (void)ask(HIGHLIGHT_STATUS, 0, 0u);       /* for the reason */
    return 0;
}

static int32_t load(void)
{
    char b[8];
    const int n = fxh_load("HLRANGE.CFG", b, sizeof b);
    if (n != 3 && !(n == 4 && b[3] == '\n') && !(n == 5 && b[3] == '\r' && b[4] == '\n')) return 0;
    if (b[0] != '+' && b[0] != '-') return 0;
    if (b[1] < '0' || b[1] > '9' || b[2] < '0' || b[2] > '9') return 0;
    const int32_t v = (b[1] - '0') * 10 + (b[2] - '0');
    return v > FURTHEST || v % STEP ? 0 : b[0] == '-' ? -v : v;
}
static int save(int32_t v)
{
    const int32_t m = v < 0 ? -v : v;
    const char b[5] = {v < 0 ? '-' : '+', (char)('0' + m / 10), (char)('0' + m % 10), '\r', '\n'};
    return fxh_save("HLRANGE.CFG", b, sizeof b) == 0;
}

/* "-1 1/3" */
static char *ev(char *o, int32_t sixths)
{
    static const char *const part[6] = {"", "1/6", "1/3", "1/2", "2/3", "5/6"};
    const uint32_t m = (uint32_t)(sixths < 0 ? -sixths : sixths);
    if (sixths) o = fxh_put(o, sixths < 0 ? "-" : "+");
    if (m >= 6u || !m) o = fxh_num(o, m / 6u);
    if (m >= 6u && m % 6u) o = fxh_put(o, " ");
    return fxh_put(o, part[m % 6u]);
}

static void show(int32_t extra, int ok, int saved)
{
    char t[64];                               /* the camera's menu shows twelve characters of a value */
    if (extra) fxh_put(ev(fxh_put(t, "状态: 额外 "), extra), " EV"); else fxh_put(t, "状态: 额外 0 (原厂)");
    fxh_row(ROW_EXTRA, t);
    fxh_row(ROW_LESS, "减少 1/3 EV");
    fxh_row(ROW_MORE, "增加 1/3 EV");
    fxh_row(ROW_ZERO, "恢复为 0");
    if (!port) fxh_row(ROW_STATE, "状态: 需要新版 Port");
    else if (!ok) fxh_row(ROW_STATE, now.reason == HIGHLIGHT_TAKEN ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (!saved) fxh_row(ROW_STATE, "状态: 设置未保存");
    else if (now.photo == HIGHLIGHT_NO && now.video == HIGHLIGHT_NO) fxh_row(ROW_STATE, "状态: 未选择高光测光");
    else if (!now.updates) fxh_row(ROW_STATE, "状态: 等待测光");
    else {
        fxh_put(ev(fxh_put(t, "状态: 合计 "), now.total), " EV");
        fxh_row(ROW_STATE, t);
    }
}

static uint64_t m3_port;
static uint32_t m3_h[2]; /* 0: photo metering 2:0x007D, 1: video metering 2:0x0164 */
static int m3_tried;

static const uint32_t m3_pages[2] = {0x007Du, 0x0164u};

static void m3_sync(int32_t extra) {
    if (fxh_stopping()) return;
    if (!m3_port && !m3_tried) {
        m3_tried = 1;
        if (fxh_open_service("z63.menu", 1u, &m3_port) != FX_OK) m3_port = 0u;
    }
    if (!m3_port) return;
    /* Re-register by token and id. SET_VALUE queues a second slider event for each mirror. */
    static const char ids[2][FX_Z63_MENU3_ID_BYTES] = {"hlrange.ev", "hlrange.ev.vid"};
    FxZ63Menu3Slider sl = {
        .size = sizeof sl, .version = FX_Z63_MENU3_VERSION, .group = 2u,
        .position = FX_Z63_M3_POS_APPEND, .order = 40,
        .min_val = -FURTHEST, .max_val = FURTHEST, .step = STEP, .value = extra,
        .unit = u"1/6EV", .title_zh = u"高光测光扩展", .title_en = u"Highlight EV"
    };
    for (uint32_t i = 0u; i < 2u && !fxh_stopping(); ++i) {
        const FxServiceReply *r = 0;
        sl.page_id = m3_pages[i];
        for (uint32_t j = 0; j < sizeof sl.id; ++j) sl.id[j] = ids[i][j];
        if (fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_VALUE_SLIDER),
                     &sl, (uint32_t)sizeof sl, &r) == FX_OK && r && r->value[0] <= UINT32_MAX)
            m3_h[i] = (uint32_t)r->value[0];
    }
}
static int m3_poll(int32_t *extra_out) {
    if (!m3_port || (!m3_h[0] && !m3_h[1])) return 0;
    const FxServiceReply *r = 0;
    if (fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_POLL_EVENT), 0, 0u, &r) != FX_OK ||
        !r || r->bytes != sizeof(FxZ63Menu3Event)) return 0;
    FxZ63Menu3Event ev;
    for (uint32_t i = 0u; i < sizeof ev; ++i) ((uint8_t *)&ev)[i] = r->data[i];
    if (ev.kind != FX_Z63_M3_EV_SLIDER_CHANGE || !ev.handle || ev.group != 2u || ev.reserved) return 0;
    const uint32_t i = ev.handle == m3_h[0] ? 0u : 1u;
    if (ev.handle != m3_h[i] || ev.page_id != m3_pages[i]) return 0;
    const int32_t v = (int32_t)ev.value;
    if (v < -FURTHEST || v > FURTHEST || v % STEP) return 0;
    *extra_out = v;
    return 1;
}
static void m3_close(void) {
    for (uint32_t i = 0u; i < 2u; ++i) {
        if (m3_port && m3_h[i]) {
            uint32_t h = m3_h[i];
            (void)fxh_call(m3_port, FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER), &h, 4u, 0);
            m3_h[i] = 0u;
        }
    }
    m3_port = 0u; m3_tried = 0;
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    int32_t extra = load();
    (void)fxh_open_service(HIGHLIGHT_NAME, HIGHLIGHT_VERSION, &port);
    int was_on = fxh_gate_enabled();
    int ok = port && set(was_on ? extra : 0);
    int saved = 1;
    if (!ok && was_on) extra = 0;
    fxh_log_num("port ", port != 0u);
    fxh_log_num("reason ", now.reason);
    fxh_log_num("sixths ", (uint64_t)(extra < 0 ? -extra : extra));
    fxh_log_num("negative ", extra < 0);
    fxh_log_save();
    show(extra, ok, saved);
    (void)fxh_rows_show();
    if (was_on) m3_sync(extra);
    uint32_t seen[ROWS], looked = fxh_ms();
    for (uint32_t r = 0; r < ROWS; ++r) seen[r] = fxh_presses(r);
    while (!fxh_stopping()) {
        fxh_sleep(200u);
        if (fxh_stopping()) break;
        int now_on = fxh_gate_enabled();
        if (now_on != was_on) {
            was_on = now_on;
            if (!now_on) {
                ok = port && set(0);
                m3_close();
            } else {
                ok = port && set(extra);
                m3_sync(extra);
            }
            show(extra, ok, saved);
        }
        if (!was_on) {
            for (uint32_t r = ROW_LESS; r <= ROW_ZERO; ++r) seen[r] = fxh_presses(r);
            continue;
        }
        const int32_t was = extra;
        (void)m3_poll(&extra);
        if (fxh_stopping()) break;
        for (uint32_t r = ROW_LESS; r <= ROW_ZERO; ++r)
            for (const uint32_t p = fxh_presses(r); seen[r] != p; ++seen[r]) {
                if (r == ROW_ZERO) extra = 0;
                else if (r == ROW_LESS && extra > -FURTHEST) extra -= STEP;
                else if (r == ROW_MORE && extra < FURTHEST) extra += STEP;
            }
        if (extra != was) {
            ok = port && set(extra);
            if (fxh_stopping()) break;
            if (ok) saved = save(extra);
            else extra = was;
            m3_sync(extra);
            show(extra, ok, saved);
        } else if (ok && fxh_ms() - looked >= 1000u) {
            const HighlightStatus old = now;
            looked = fxh_ms();
            if (ask(HIGHLIGHT_STATUS, 0, 0u) && (old.camera != now.camera || old.total != now.total ||
                old.photo != now.photo || old.video != now.video || !old.updates != !now.updates)) show(extra, ok, saved);
        }
    }
    m3_close();
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const char *const k_help_zh[] = {
        "显示当前高光测光偏移量。",
        "将高光测光偏移减少 1/3 EV。",
        "将高光测光偏移增加 1/3 EV。",
        "将高光测光偏移重置为原厂 0。",
        "显示高光测光服务当前状态。"
    };
    static const char *const k_help_en[] = {
        "Current highlight EV offset.",
        "Lower offset by 1/3 EV.",
        "Raise offset by 1/3 EV.",
        "Reset offset to stock 0.",
        "Highlight metering status."
    };
    static const FxhConfig c = {.id = "hlrange", .body = body, .rows = ROWS, .status_rows = 1u << ROW_EXTRA | 1u << ROW_STATE,
                                .place = 0u, .title = "高光测光扩展", .title_en = "Highlight metering",
        .help_zh = "微调高光重点测光的曝光保护范围。", .help_en = "Tune highlight metering EV.",
        .gate_place = FXH_PLACE_PHOTO,
        .row_help_zh = k_help_zh, .row_help_en = k_help_en,
        .no_menu2_page = 1u,
    };
    return fxh_entry(base, &c);
}
