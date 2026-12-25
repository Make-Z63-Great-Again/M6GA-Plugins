/* Framing Grid Unlock (参考线解锁) as a portable Fenestra module (grid_unlock.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Uses camera.display.grid v1 (session-only RAM override, zero NVM/Flash writes).
 * Rows:
 *   0  "拍照参考线: ..."   OK cycles: 机身默认 / 3x3 / 4x4 / 2.35:1 / 1.85:1 / 5:4 / 4:3 / 1:1 / 16:9 / 90%
 *   1  "视频参考线: ..."   OK cycles the same 10 choices independently
 *   2  "状态: ..."
 * Choice is saved in GRID.CFG (two characters: '_' = off, '0'..'8' = grid, followed by CRLF).
 */
#include "fxhost.h"
#include "port_grid.h"

static uint64_t port;
static GridStatus now = {GRID_OFF, GRID_OFF, GRID_FAILED, 0u};

static const char *const grid_names[GRID_COUNT + 1u] = {
    "机身默认", "3x3", "4x4", "2.35:1", "1.85:1", "5:4", "4:3", "1:1", "16:9", "90%"
};

static uint32_t idx_to_sel(uint32_t idx) { return idx == 0u ? GRID_OFF : (idx - 1u); }

static int ask(uint32_t op, const void *data, uint32_t bytes)
{
    const FxServiceReply *r;
    const FxResult e = fxh_call(port, op, data, bytes, &r);
    if (e != FX_OK || !r || r->bytes < sizeof now) return 0;
    for (uint32_t i = 0u; i < sizeof now; ++i) ((uint8_t *)&now)[i] = r->data[i];
    return 1;
}

static int apply(uint32_t p_idx, uint32_t v_idx)
{
    const GridSet q = {idx_to_sel(p_idx), idx_to_sel(v_idx)};
    if (ask(GRID_SET, &q, (uint32_t)sizeof q) && now.photo == q.photo && now.video == q.video)
        return 1;
    (void)ask(GRID_STATUS, 0, 0u);
    return 0;
}

static void load_cfg(uint32_t *p_idx, uint32_t *v_idx)
{
    char b[8];
    *p_idx = 0u;
    *v_idx = 0u;
    const int n = fxh_load("GRID.CFG", b, sizeof b);
    if (n >= 1 && b[0] >= '0' && b[0] <= '8') *p_idx = (uint32_t)(b[0] - '0') + 1u;
    if (n >= 2 && b[1] >= '0' && b[1] <= '8') *v_idx = (uint32_t)(b[1] - '0') + 1u;
}

static void save_cfg(uint32_t p_idx, uint32_t v_idx)
{
    const char c[4] = {
        p_idx ? (char)('0' + (p_idx - 1u)) : '_',
        v_idx ? (char)('0' + (v_idx - 1u)) : '_',
        '\r', '\n'
    };
    (void)fxh_save("GRID.CFG", c, 4u);
}

static void show(uint32_t p_idx, uint32_t v_idx, int ok)
{
    fxh_rows2(0, "拍照参考线: ", grid_names[p_idx % (GRID_COUNT + 1u)]);
    fxh_rows2(1, "视频参考线: ", grid_names[v_idx % (GRID_COUNT + 1u)]);
    if (!port) fxh_row(2, "状态: 需要新版 Port");
    else if (!ok) fxh_row(2, now.reason == GRID_TAKEN ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (!p_idx && !v_idx) fxh_row(2, "状态: 使用机身默认");
    else fxh_row(2, "状态: 已生效 (仅内存)");
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    uint32_t p_idx = 0u, v_idx = 0u;
    load_cfg(&p_idx, &v_idx);
    (void)fxh_open_service(GRID_NAME, GRID_VERSION, &port);
    int ok = port && apply(p_idx, v_idx);
    fxh_log_num("port ", port != 0u);
    fxh_log_num("reason ", now.reason);
    fxh_log_num("photo ", now.photo);
    fxh_log_num("video ", now.video);
    fxh_log_save();
    show(p_idx, v_idx, ok);
    (void)fxh_rows_show();
    uint32_t seen0 = fxh_presses(0), seen1 = fxh_presses(1);
    while (!fxh_stopping()) {
        fxh_sleep(200u);
        const uint32_t p0 = fxh_presses(0), p1 = fxh_presses(1);
        if (p0 == seen0 && p1 == seen1) continue;
        p_idx = (p_idx + (p0 - seen0)) % (GRID_COUNT + 1u);
        v_idx = (v_idx + (p1 - seen1)) % (GRID_COUNT + 1u);
        seen0 = p0;
        seen1 = p1;
        ok = port && apply(p_idx, v_idx);
        show(p_idx, v_idx, ok);
        fxh_sleep(0u);
        save_cfg(p_idx, v_idx);
    }
    if (port) {
        const GridSet off = {GRID_OFF, GRID_OFF};
        (void)ask(GRID_SET, &off, (uint32_t)sizeof off);
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "grid_unlock", .body = body, .rows = 3u, .status_rows = 1u << 2,
                                .place = FXH_PLACE_ASSIST, .title = "参考线解锁", .title_en = "Framing grid"};
    return fxh_entry(base, &c);
}
