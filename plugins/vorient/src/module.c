/* Video Orientation Metadata (视频方向元数据) as a portable Fenestra module (vorient.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Chooses the display matrix the camera writes into every movie, so players show clips shot with the camera on its
 * side upright. Writing the matrix is the Port's part (include/port_orientation.h); this module has the choice, the
 * menu and the setting.
 *
 * Two rows (the menu font has no 元):
 *   "方向: <mode>"   OK picks the next mode (off, automatic, 90 CW, 90 CCW, 180); it applies to clips
 *                    started from then on.
 *   "状态: ..."      why it does not work, or in automatic mode what the camera detects now.
 * Saved in A:\FENESTRA\VORIENT.CFG (one digit 0..4) and applied at every power-on.
 */
#include "fxhost.h"
#include "port_orientation.h"

static uint64_t port;
static OrientationStatus now = {0u, ORIENTATION_FAILED, POSTURE_UNKNOWN, 0u};

static int ask(uint32_t op, const void *data, uint32_t bytes)
{
    const FxServiceReply *r;
    const FxResult e = fxh_call(port, op, data, bytes, &r);
    if (e != FX_OK || r->bytes < sizeof now) return 0;
    for (uint32_t i = 0; i < sizeof now; ++i) ((uint8_t *)&now)[i] = r->data[i];
    return 1;
}
static int set(uint32_t mode)
{
    const OrientationSet q = {mode, 0u};
    return ask(ORIENTATION_SET, &q, (uint32_t)sizeof q) && now.direction == mode;
}

static uint32_t saved_mode(void)
{
    char b[8];
    const int n = fxh_load("VORIENT.CFG", b, sizeof b);
    return n > 0 && b[0] >= '0' && b[0] <= '4' ? (uint32_t)(b[0] - '0') : 0u;
}

static void show(uint32_t mode, int ok)
{
    static const char *const name[5] = {"方向: 关闭 (横向)", "方向: 顺时针 90 度", "方向: 逆时针 90 度", "方向: 旋转 180 度",
                                        "方向: 自动按机身方向"};
    static const char *const pos[5] = {"状态: 横拍, 不旋转", "状态: 竖拍, 逆时针 90", "状态: 竖拍, 顺时针 90", "状态: 旋转 180 度",
                                       "状态: 检测不可用"};
    fxh_row(0, name[mode]);
    if (!port) fxh_row(1, "状态: 需要新版 Port");
    else if (!ok) fxh_row(1, now.reason == ORIENTATION_TAKEN ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (mode != ORIENTATION_AUTO) fxh_row(1, "状态: 对新视频生效");
    else fxh_row(1, pos[now.posture < POSTURE_UNKNOWN ? now.posture : POSTURE_UNKNOWN]);
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    uint32_t mode = saved_mode();
    (void)fxh_open_service(ORIENTATION_NAME, ORIENTATION_VERSION, &port);
    int ok = port && set(mode);
    fxh_log_num("port ", port != 0u);
    fxh_log_num("reason ", now.reason);
    fxh_log_num("mode ", now.direction);
    fxh_log_num("posture ", now.posture);
    fxh_log_save();
    show(mode, ok);
    (void)fxh_rows_show();
    static const uint8_t next[5] = {ORIENTATION_AUTO, 2, 3, 0, 1};      /* off, automatic, 90 CW, 90 CCW, 180 */
    uint32_t seen = fxh_presses(0);
    while (!fxh_stopping()) {
        fxh_sleep(mode == ORIENTATION_AUTO ? 500u : 200u);
        const uint32_t p = fxh_presses(0);
        if (p == seen) {
            const uint32_t was = now.posture;
            if (ok && mode == ORIENTATION_AUTO && ask(ORIENTATION_STATUS, 0, 0u) && now.posture != was) show(mode, ok);
            continue;
        }
        for (; seen != p; ++seen) mode = next[mode];
        ok = port && set(mode);
        show(mode, ok);
        fxh_sleep(0u);
        const char c[3] = {(char)('0' + mode), '\r', '\n'};
        (void)fxh_save("VORIENT.CFG", c, 3);
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "vorient", .body = body, .rows = 2u, .status_rows = 1u << 1, .place = FXH_PLACE_VIDEO,
                                .title = "视频方向数据", .title_en = "Video direction"};
    return fxh_entry(base, &c);
}
