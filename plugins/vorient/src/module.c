/* Video Orientation Metadata (视频方向数据) as a portable Fenestra module (vorient.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Chooses the display matrix the camera writes into every movie, so players show clips shot with the camera on its
 * side upright. Writing the matrix (with recording-start posture lock and tx/ty translation) is the Port's part
 * (include/port_orientation.h); this module owns the choice, menu, status display, and config persistence.
 *
 * Two rows (the stock zh-CN font lacks 元, @, 厂):
 *   "方向: <mode>"   OK cycles OFF -> AUTO -> CW90 -> CCW90 -> 180 -> OFF; applies to new clips.
 *   "状态: ..."      status, or in automatic mode the live camera posture.
 * Saved in <boot>:\FENESTRA\VORIENT.CFG (one digit 0..4) and applied at every power-on.
 */
#include "fxhost.h"
#include "port_orientation.h"

static uint64_t port;
static OrientationStatus now = {0u, ORIENTATION_FAILED, POSTURE_UNKNOWN, 0u};

static FxResult ask(uint32_t op, const void *data, uint32_t bytes)
{
    const FxServiceReply *r = 0;
    const FxResult e = fxh_call(port, op, data, bytes, &r);
    if (e != FX_OK) return e;
    if (!r || r->bytes < sizeof now) return FX_INTEGRITY;
    for (uint32_t i = 0u; i < sizeof now; ++i) ((uint8_t *)&now)[i] = r->data[i];
    return FX_OK;
}

static int set_mode(uint32_t mode)
{
    const OrientationSet q = {mode, 0u};
    const FxResult e = ask(ORIENTATION_SET, &q, (uint32_t)sizeof q);
    if (e == FX_OK) return now.direction == mode && now.reason == ORIENTATION_READY;
    /* SET may return no payload. STATUS reports placement, not the writer lease. */
    if (e == FX_BUSY) now.reason = ORIENTATION_TAKEN;
    else if (ask(ORIENTATION_STATUS, 0, 0u) != FX_OK) now.reason = ORIENTATION_FAILED;
    return 0;
}

static uint32_t saved_mode(void)
{
    char b[8];
    const int n = fxh_load("VORIENT.CFG", b, sizeof b);
    if (n == FXH_FILE_MISSING) return ORIENTATION_AUTO;
    return n > 0 && b[0] >= '0' && b[0] <= '4' ? (uint32_t)(b[0] - '0') : ORIENTATION_OFF;
}

static void show(uint32_t mode, int ok)
{
    static const char *const name[5] = {
        "方向: 关闭 (横向)",
        "方向: 顺时针 90 度",
        "方向: 逆时针 90 度",
        "方向: 旋转 180 度",
        "方向: 自动按机身方向"
    };
    static const char *const pos[5] = {
        "状态: 横拍, 不旋转",
        "状态: 竖拍, 逆时针 90",
        "状态: 竖拍, 顺时针 90",
        "状态: 旋转 180 度",
        "状态: 检测不可用"
    };
    fxh_row(0u, name[mode <= ORIENTATION_AUTO ? mode : ORIENTATION_OFF]);
    if (!port) fxh_row(1u, "状态: 需要新版 Port");
    else if (!ok) fxh_row(1u, now.reason == ORIENTATION_TAKEN ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (mode != ORIENTATION_AUTO) fxh_row(1u, "状态: 对新视频生效");
    else fxh_row(1u, pos[now.posture < POSTURE_UNKNOWN ? now.posture : POSTURE_UNKNOWN]);
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    uint32_t mode = saved_mode();
    (void)fxh_open_service(ORIENTATION_NAME, ORIENTATION_VERSION, &port);
    int was_on = fxh_gate_enabled();
    int ok = port && set_mode(was_on ? mode : ORIENTATION_OFF);
    fxh_log_num("port ", port != 0u);
    fxh_log_num("reason ", now.reason);
    fxh_log_num("mode ", now.direction);
    fxh_log_num("posture ", now.posture);
    fxh_log_save();
    show(mode, ok);
    (void)fxh_rows_show();

    static const uint8_t next[5] = {
        ORIENTATION_AUTO, ORIENTATION_CCW90, ORIENTATION_180, ORIENTATION_OFF, ORIENTATION_CW90
    }; /* OFF -> AUTO -> CW90 -> CCW90 -> 180 -> OFF */
    uint32_t seen = fxh_presses(0u);
    while (!fxh_stopping()) {
        fxh_sleep(was_on && mode == ORIENTATION_AUTO ? 500u : 200u);
        int now_on = fxh_gate_enabled();
        if (now_on != was_on) {
            was_on = now_on;
            ok = port && set_mode(now_on ? mode : ORIENTATION_OFF);
            show(mode, ok);
        }
        const uint32_t p = fxh_presses(0u);
        if (p == seen) {
            const uint32_t was = now.posture;
            if (was_on && ok && mode == ORIENTATION_AUTO && ask(ORIENTATION_STATUS, 0, 0u) == FX_OK && now.posture != was)
                show(mode, ok);
            continue;
        }
        for (; seen != p; ++seen) mode = next[mode];
        ok = port && (was_on ? set_mode(mode) : 1);
        show(mode, ok);
        fxh_sleep(0u);
        const char c[3] = {(char)('0' + mode), '\r', '\n'};
        if ((!was_on || ok) && fxh_save("VORIENT.CFG", c, 3u) != 0) fxh_row(1u, "状态: 已生效, 未保存");
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const char *const k_help_zh[] = {
        "选择自动或固定视频方向标记。",
        "显示方向标记状态与当前姿态。"
    };
    static const char *const k_help_en[] = {
        "Pick auto or fixed rotation.",
        "Orientation & posture state."
    };
    static const FxhConfig c = {
        .id = "vorient",
        .body = body,
        .rows = 2u,
        .status_rows = 1u << 1,
        .place = FXH_PLACE_NATIVE_VIDEO_EXTRA,
        .title = "视频方向数据",
        .title_en = "Video direction",
        .help_zh = "给竖拍视频写入旋转方向标记。", .help_en = "Tag vertical video rotation.",
        .gate_place = FXH_PLACE_VIDEO,
        .row_help_zh = k_help_zh, .row_help_en = k_help_en,
    };
    return fxh_entry(base, &c);
}
