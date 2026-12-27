/* Handheld Guide as a portable Fenestra module (guide.wlm).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * OM-1 style box and dot while a pixel-shift burst or a long exposure runs, the screen kept on for them, and the
 * stabiliser's centre return held. This module decides, computes the dot, draws it as a list of boxes and keeps the
 * settings and files; the Port's service "camera.stabilizer.guide" (port_stabilizer_guide.h) does everything that
 * touches the firmware or the stabiliser chip.
 *
 * Page Fenestra > 外部模块 > 手持辅助:
 *   0  "开关: 开启/关闭"            OK switches it (and the chip's hold) on or off
 *   1  "稳定像素位移: 开启/关闭"    OK switches the stabiliser inside pixel shift (guide on first)
 *   2  "记录: 按 OK 保存"           OK saves the last burst as A:\FENESTRA\GUIDEn.DAT
 *   3  status / last message
 * The two switches are saved in A:\FENESTRA\GUIDE.CFG and applied about 5 s after every power-on.
 */
#include "fxhost.h"
#include "guide_motion.h"
#include "guide_record.h"

#define BASIC (SG_ENABLE | SG_SCREEN_PIXEL_SHIFT | SG_SCREEN_EXPOSURE | SG_PARAMETERS)
#define HOLD  (SG_HOLD_CENTER | SG_SLOW_DRIFT)

static uint64_t service;
static SgStatus status;
static struct motion motion;
static uint32_t wanted, steady = 1u;     /* wanted: settings last asked for; steady: on with the guide unless switched off */
static char message[64];

static int is_on(void) { return status.state == SG_ON && (status.active & SG_ENABLE); }
static int is_partly(void) { return status.state == SG_STUCK || status.state == SG_CHANGING; }
static int hold_on(void) { return is_on() && (status.active & SG_HOLD_CENTER); }
static int steady_on(void) { return hold_on() && (status.active & SG_STEADY_PIXEL_SHIFT); }
static void say(const char *s) { *fxh_put(message, s) = 0; }

static FxResult get_status(void)
{
    const FxServiceReply *r;
    const FxResult e = fxh_call(service, SG_STATUS, 0, 0u, &r);
    if (e != FX_OK) return e;
    if (r->bytes != sizeof status) return FX_INTEGRITY;
    for (uint32_t i = 0; i < sizeof status; ++i) ((uint8_t *)&status)[i] = r->data[i];
    return FX_OK;
}
/* ask for settings and wait for the Port to be done. 0, or the reason why the Port took nothing. */
static FxResult apply(uint32_t settings)
{
    const SgConfigure q = {.settings = settings};
    FxResult e = FX_BUSY;
    for (uint32_t t = 0; e == FX_BUSY && t < 100u; ++t) {
        if (t) fxh_sleep(100u);
        e = fxh_call(service, SG_CONFIGURE, &q, (uint32_t)sizeof q, 0);
        if (fxh_stopping()) break;
    }
    fxh_log_hex("settings ", settings);
    if (e != FX_OK) { fxh_log_num("  refused ", (uint64_t)e); (void)get_status(); return e; }
    wanted = settings;
    for (uint32_t t = 0; t < 300u; ++t) {
        e = get_status();
        if (e != FX_OK || status.state != SG_CHANGING || fxh_stopping()) break;
        fxh_sleep(100u);
    }
    fxh_log_hex("  active ", status.active); fxh_log_num("  state ", status.state); fxh_log_num("  reason ", status.reason);
    if (status.detail) fxh_log_hex("  detail ", (uint32_t)status.detail);
    return e != FX_OK ? e : status.state == SG_CHANGING ? FX_TIMEOUT : FX_OK;
}
static const char *why(void)
{
    switch (status.reason) {
    case SG_WHY_FIRMWARE: return "固件代码不符";
    case SG_WHY_LEFTOVER: return "请取出电池 5 秒";
    case SG_WHY_IN_USE: return "被其他工具占用";
    case SG_WHY_HOOKS: return "未能开启";
    case SG_WHY_SILENT: return "减震未响应";
    case SG_WHY_UNKNOWN: return "减震参数不符";
    case SG_WHY_WRITE: return "减震设置失败";
    case SG_WHY_RESTORE: return "请取出电池 5 秒";
    default: return "未能开启";
    }
}
static const char *file_error(int32_t e)
{
    return e == GR_FULL ? "记录文件已满" : e == GR_READ_ONLY ? "存储卡只读" : e == GR_READ ? "读取记录失败" : "写卡失败";
}

static int32_t overlay_state;            /* the dot last sent: x | y << 8 | inside << 16; -1 none */
static void overlay(int visible)
{
    static SgOverlay o;
    const int32_t now = visible ? (motion.dot_x & 255) | (motion.dot_y & 255) << 8 | motion_inside(&motion) << 16 : -1;
    if (now == overlay_state) return;
    if (!visible) o.count = 0u;
    else if (!guide_overlay(&o, status.layer_width, status.layer_height, motion.dot_x, motion.dot_y, motion_inside(&motion))) return;
    if (fxh_call(service, SG_OVERLAY, &o, (uint32_t)sizeof o, 0) == FX_OK) overlay_state = now;
}

/* the chip part: the chip's own parameters go to the card first; without that copy they are not changed */
static void hold(void)
{
    if (!(status.active & SG_PARAMETERS)) { say(status.reason ? why() : "减震未设置"); return; }
    const int32_t n = record_parameters(service, &status);
    if (n < 0) { fxh_log_num("parameters not saved ", (uint32_t)-n); say(file_error(n)); return; }
    fxh_log_num("chip block saved as VRPAR", (uint32_t)n);
    if (apply(BASIC | HOLD | (steady ? SG_STEADY_PIXEL_SHIFT : 0u)) != FX_OK || !hold_on()) say(status.reason ? why() : "减震未设置");
}
static void turn_off(void)
{
    const FxResult e = apply(0u);
    if (e != FX_OK || status.state != SG_OFF) say("请取出电池 5 秒");
}
static void toggle(void)
{
    message[0] = 0;
    if (is_on() || is_partly()) { turn_off(); return; }
    if (apply(BASIC) != FX_OK || !is_on()) { say(status.reason ? why() : "未能开启"); return; }
    motion_init(&motion, status.tick_hz);
    overlay_state = -1;
    hold();
}
static void toggle_steady(void)
{
    message[0] = 0;
    if (!hold_on()) {                    /* the chip part failed before: once more */
        steady = 1u;
        if (!(status.active & SG_PARAMETERS)) (void)apply(BASIC);
        hold();
        return;
    }
    steady = !steady_on();
    if (apply(BASIC | HOLD | (steady ? SG_STEADY_PIXEL_SHIFT : 0u)) != FX_OK || steady_on() != (int)steady) say("像素位移未改变");
}

/* one look at the Port's events; 1 while a burst or a long exposure goes on */
static int events(uint32_t wait)
{
    static SgEvents v;
    static uint32_t last;
    const SgNext q = {.wait_ms = wait};
    const FxServiceReply *r;
    if (fxh_call(service, SG_NEXT, &q, (uint32_t)sizeof q, &r) != FX_OK || r->bytes != sizeof v) { fxh_sleep(100u); return 0; }
    for (uint32_t i = 0; i < sizeof v; ++i) ((uint8_t *)&v)[i] = r->data[i];
    for (uint32_t i = 0; i < v.count && i < SG_EVENTS_MAX; ++i) {
        motion_event(&motion, &v.event[i]);
        if (v.event[i].kind == SG_EV_EXPOSURE) last = fxh_ms();
    }
    const int busy = motion.exposures && !motion.end && (fxh_ms() - last < 1500u || motion_long(&motion));
    overlay(busy);
    return busy;
}

static void save_cfg(int on)
{
    if (fxh_stopping()) return;                           /* a switch cut short by the stop is not the user's choice */
    char c[4] = {(char)('0' + on), (char)('0' + (on && steady_on())), '\r', '\n'};
    if (!fxh_can_write()) { if (!message[0]) say("存储卡只读"); return; }
    if (fxh_save("GUIDE.CFG", c, 4) && !message[0]) say("设置未保存");
}
static void show(const char *note)
{
    fxh_row(0, !service ? "开关: 不可用" : is_on() ? "开关: 开启" : is_partly() ? "开关: 部分开启" : "开关: 关闭");
    fxh_row(1, steady_on() ? "稳定像素位移: 开启" : "稳定像素位移: 关闭");
    fxh_row(2, "记录: 按 OK 保存");
    const char *m = note ? note : message;
    if (*m) { fxh_rows2(3, "状态: ", m); return; }
    char line[48], *o = fxh_put(line, "状态: 上次连拍 ");
    o = fxh_num(o, motion.shots); o = fxh_put(o, " 张"); *o = 0;
    fxh_row(3, line);
}
static void save(void)
{
    if (!motion.hz) { say("请先拍摄"); return; }       /* never on since power-on: nothing noted */
    (void)get_status();
    const int32_t n = record_save(service, &status, &motion);
    if (n < 0) { fxh_log_num("save failed ", (uint32_t)-n); say(file_error(n)); }
    else {
        char *o = fxh_put(message, "已存 GUIDE");
        o = fxh_num(o, (uint32_t)n); *o = 0;
        fxh_log_num("saved GUIDE", (uint32_t)n);
    }
}
static void log_end(void)
{
    if (get_status() != FX_OK) return;
    fxh_log_num("draws ", status.draws); fxh_log_num("  refused ", status.draws_refused);
    fxh_log_num("reports ", status.reports); fxh_log_num("exposures ", status.exposures); fxh_log_num("events lost ", status.events_lost);
    fxh_log_num("keeper checks ", status.keeper_checks); fxh_log_num("  found held ", status.keeper_held);
    fxh_log_num("  lost ", status.keeper_lost); fxh_log_num("  put back ", status.keeper_restored); fxh_log_num("  failed ", status.keeper_failed);
}

/* the service, and the Port's word that it can work */
static int find_service(void)
{
    FxResult e = FX_BUSY;
    for (uint32_t t = 0; t < 50u && !fxh_stopping(); ++t) {
        if (!service) e = fxh_open_service(SG_SERVICE, SG_VERSION, &service);
        if (service) e = get_status();
        if (e == FX_OK) return 1;
        if (!service && e != FX_BUSY) break;             /* the name does not exist */
        fxh_sleep(200u);
    }
    fxh_log_num("service not there ", (uint64_t)e);
    service = 0u;
    return 0;
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    motion_init(&motion, 0u);
    const int usable = find_service();
    if (!usable) say("需要新版 Port");
    int was_on = fxh_gate_enabled();
    show(0);
    (void)fxh_rows_show();
    char c[8];
    const int n = usable ? fxh_load("GUIDE.CFG", c, sizeof c) : 0;
    if (was_on && (n == 2 || (n == 4 && c[2] == '\r' && c[3] == '\n')) &&
        c[0] == '1' && (c[1] == '0' || c[1] == '1')) {
        steady = c[1] == '1';
        fxh_sleep(5000u);                                 /* the stabiliser task and chip are up by then */
        if (!fxh_stopping() && fxh_gate_enabled() && !fxh_presses(0)) { toggle(); show(0); fxh_log_save(); }
    }
    uint32_t seen[3], checked = fxh_ms(), menus = checked, shots = motion.shots;
    for (uint32_t i = 0; i < 3u; ++i) seen[i] = 0u;       /* a press during the start counts */
    int busy = 0;
    while (!fxh_stopping()) {
        int now_on = fxh_gate_enabled();
        if (now_on != was_on) {
            was_on = now_on;
            if (!now_on) {
                busy = 0;
                if (usable && (is_on() || is_partly())) turn_off();
                if (usable) save_cfg(0);
            } else if (usable && wanted && !is_on()) {
                (void)apply(wanted);
            }
            show(0);
        }
        busy = was_on && usable && is_on() ? events(busy ? SG_WAIT_MAX : 0u) : 0;
        if (busy && fxh_ms() - menus < 1000u) continue;   /* the dot comes first; the menu is hardly open now */
        fxh_sleep(busy ? 1u : 100u);
        menus = fxh_ms();
        if (!busy && motion.shots != shots && !message[0]) { shots = motion.shots; show(0); }
        for (uint32_t i = 0; i < 3u; ++i) {
            const uint32_t p = fxh_presses(i);
            if (p == seen[i]) continue;
            seen[i] = p;
            if (!usable || !was_on || !fxh_gate_enabled()) continue;
            if (i == 1u && !is_on()) { show("请先开启手持辅助"); continue; }
            if (i < 2u) {
                fxh_row(3, "状态: 正在切换...");
                if (i) toggle_steady(); else toggle();
                save_cfg(is_on() && fxh_gate_enabled());
            } else save();
            show(0);
            fxh_log_save();
        }
        if (was_on && is_on() && !busy && fxh_ms() - checked >= 60000u) {   /* did the chip load its own values again? */
            checked = fxh_ms();
            const SgConfigure q = {.settings = wanted};
            (void)fxh_call(service, SG_CONFIGURE, &q, (uint32_t)sizeof q, 0);
            for (uint32_t t = 0; t < 50u && get_status() == FX_OK && status.state == SG_CHANGING && !fxh_stopping(); ++t) fxh_sleep(100u);
            show(0);
        }
    }
    if (usable) {
        if (is_on()) log_end();
        const SgConfigure off = {0};                      /* the Port does the same when the module is gone */
        (void)fxh_call(service, SG_CONFIGURE, &off, (uint32_t)sizeof off, 0);
        fxh_log("stop\r\n");
        fxh_log_save();
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const char *const k_help_zh[] = {
        "开启或关闭手持稳定偏移提示框。",
        "连拍或长曝期间辅助保持机身稳定。",
        "按 OK 键保存当前手持辅助设置。",
        "显示手持辅助当前状态与连拍数。"
    };
    static const char *const k_help_en[] = {
        "Toggle handheld drift guide.",
        "Assist steady framing shift.",
        "Press OK to save settings.",
        "Handheld guide status."
    };
    static const FxhConfig config = {
        .id = "guide", .body = body, .rows = 4u, .status_rows = 1u << 3, .place = FXH_PLACE_NATIVE_MONITOR_ASSIST,
        .title = "手持辅助", .title_en = "Handheld guide",
        .help_zh = "显示手持抖动与方向提示，助端稳。", .help_en = "Handheld drift guide overlay.",
        .gate_place = FXH_PLACE_ASSIST,
        .row_help_zh = k_help_zh, .row_help_en = k_help_en,
    };
    return fxh_entry(base, &config);
}
