/* Framing Grid Unlock (参考线解锁) as a portable Fenestra module (grid_unlock.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Uses camera.display.grid v1 (GRID_SET_UNLOCK): unlocks all 9 grids directly in Nikon's native
 * d16 (photo) and g17 (video) menus, with zero NVM/Flash writes.
 * Rows:
 *   0  "参考线解锁: 开启" / "参考线解锁: 关闭"   OK toggles ON/OFF
 *   1  "状态: ..."
 * Config GRID.CFG format: "<0|1> <p> <v>\r\n" where <p>/<v> is '_' (default) or '0'..'8'.
 */
#include "fxhost.h"
#include "port_grid.h"

static uint64_t port;
static GridStatus now = {GRID_OFF, GRID_OFF, GRID_FAILED, 0u};
static int unsupported_port;

static int ask(uint32_t op, const void *data, uint32_t bytes, FxResult *err_out)
{
    const FxServiceReply *r = 0;
    const FxResult e = fxh_call(port, op, data, bytes, &r);
    if (err_out) *err_out = e;
    if (e != FX_OK || !r || r->bytes < sizeof now) return 0;
    for (uint32_t i = 0u; i < sizeof now; ++i) ((uint8_t *)&now)[i] = r->data[i];
    return 1;
}

static int apply_unlock(int enable, uint32_t photo, uint32_t video)
{
    const GridUnlock q = {
        .enable = enable ? 1u : 0u,
        .photo = enable && photo < GRID_COUNT ? photo : GRID_OFF,
        .video = enable && video < GRID_COUNT ? video : GRID_OFF,
        .reserved = 0u
    };
    FxResult e = FX_OK;
    if (ask(GRID_SET_UNLOCK, &q, (uint32_t)sizeof q, &e)) {
        unsupported_port = 0;
        return now.reason == GRID_READY && now.unlocked == q.enable &&
               (!enable || (now.photo < GRID_COUNT && now.video < GRID_COUNT));
    }
    if (e == FX_ARGUMENT) {
        unsupported_port = 1;
        return 0;
    }
    (void)ask(GRID_STATUS, 0, 0u, 0);
    return 0;
}

static void load_cfg(int *enabled_out, uint32_t *photo_out, uint32_t *video_out)
{
    *enabled_out = 0;
    *photo_out = GRID_OFF;
    *video_out = GRID_OFF;

    char b[16];
    const int n = fxh_load("GRID.CFG", b, (uint32_t)sizeof b);
    if (n >= 5 && (b[0] == '0' || b[0] == '1') && b[1] == ' ' && b[3] == ' ') {
        *enabled_out = (b[0] == '1') ? 1 : 0;
        if (b[2] >= '0' && b[2] <= '8') *photo_out = (uint32_t)(b[2] - '0');
        if (b[4] >= '0' && b[4] <= '8') *video_out = (uint32_t)(b[4] - '0');
        return;
    }
    /* Legacy 2-char format "<p><v>\r\n": treat non-default selection as enabled. */
    if (n >= 2 &&
        (b[0] == '_' || (b[0] >= '0' && b[0] <= '8')) &&
        (b[1] == '_' || (b[1] >= '0' && b[1] <= '8'))) {
        if (b[0] >= '0' && b[0] <= '8') *photo_out = (uint32_t)(b[0] - '0');
        if (b[1] >= '0' && b[1] <= '8') *video_out = (uint32_t)(b[1] - '0');
        *enabled_out = (*photo_out < GRID_COUNT || *video_out < GRID_COUNT) ? 1 : 0;
    }
}

static void save_cfg(int enabled, uint32_t photo, uint32_t video)
{
    const char c[7] = {
        enabled ? '1' : '0',
        ' ',
        photo < GRID_COUNT ? (char)('0' + photo) : '_',
        ' ',
        video < GRID_COUNT ? (char)('0' + video) : '_',
        '\r',
        '\n'
    };
    if (!fxh_stopping() && fxh_save("GRID.CFG", c, (uint32_t)sizeof c) != 0)
        fxh_row(1, "状态: 已生效, 未保存");
}

static void show(int enabled, int ok)
{
    fxh_toggle(enabled);
    if (!port || (!ok && unsupported_port)) fxh_row(1, "状态: 需要新版 Port");
    else if (!ok) fxh_row(1, now.reason == GRID_TAKEN ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (!enabled) fxh_row(1, "状态: 已关闭 (机身默认)");
    else fxh_row(1, "状态: d16/g17 已解锁");
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    int enabled = 0;
    uint32_t saved_photo = GRID_OFF, saved_video = GRID_OFF;
    unsupported_port = 0;
    load_cfg(&enabled, &saved_photo, &saved_video);
    (void)fxh_open_service(GRID_NAME, GRID_VERSION, &port);
    int ok = port && apply_unlock(enabled, saved_photo, saved_video);
    if (ok && enabled) {
        saved_photo = now.photo;
        saved_video = now.video;
    }
    fxh_log_num("port ", port != 0u);
    fxh_log_num("reason ", now.reason);
    fxh_log_num("unlocked ", now.unlocked);
    fxh_log_num("photo ", now.photo);
    fxh_log_num("video ", now.video);
    fxh_log_save();
    show(enabled, ok);
    (void)fxh_rows_show();

    uint32_t seen = fxh_presses(0);
    uint32_t poll_ticks = 0u;
    while (!fxh_stopping()) {
        fxh_sleep(200u);
        if (fxh_stopping()) break;
        const uint32_t p = fxh_presses(0);
        const int toggle = ((p - seen) & 1u) != 0u;
        seen = p;
        /* Disable clears both selectors. Capture a final stock change before that. */
        if (ok && enabled && (toggle || ++poll_ticks >= 5u)) {
            poll_ticks = 0u;
            if (ask(GRID_STATUS, 0, 0u, 0) &&
                now.reason == GRID_READY &&
                now.unlocked == 1u &&
                now.photo < GRID_COUNT &&
                now.video < GRID_COUNT &&
                (now.photo != saved_photo || now.video != saved_video)) {
                saved_photo = now.photo;
                saved_video = now.video;
                if (!toggle) save_cfg(enabled, saved_photo, saved_video);
            }
        }
        if (!toggle) continue;
        enabled = !enabled;
        ok = port && apply_unlock(enabled, saved_photo, saved_video);
        if (ok && enabled) {
            saved_photo = now.photo;
            saved_video = now.video;
        }
        show(enabled, ok);
        fxh_sleep(0u);
        if (ok) save_cfg(enabled, saved_photo, saved_video);
        poll_ticks = 0u;
    }
    if (port && !unsupported_port)
        (void)apply_unlock(0, GRID_OFF, GRID_OFF);
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "grid_unlock", .body = body, .rows = 2u, .status_rows = 1u << 1,
                                .place = FXH_PLACE_ASSIST, .title = "参考线解锁", .title_en = "Framing grid",
                                .help_zh = "解锁更多取景网格线，方便对齐水平与比例。", .help_en = "Extra framing grid styles."};
    return fxh_entry(base, &c);
}
