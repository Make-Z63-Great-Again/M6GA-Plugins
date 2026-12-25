/* Language Switch (语言切换) as a portable Fenestra module (lang_switch.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Uses camera.system.language v1 (RAM-only, zero SNOR/Flash writes).
 * Rows:
 *   0  "语言: ..."   OK cycles: 关闭 / 仅解锁 36 种语言 / 简体中文 / 繁體中文 / English / 日本語
 *   1  "状态: ..."   current status
 * Choice is saved in A:\FENESTRA\LANG.CFG (1 digit) and restored at every power-on.
 */
#include "fxhost.h"
#include "port_language.h"

static uint64_t port;
static LanguageStatus now = {LANG_PRESET_OFF, 0u, LANG_FAILED, 0u, 0u, 0u};

static const uint8_t presets[6] = {
    LANG_PRESET_OFF,
    LANG_PRESET_UNLOCK_ONLY,
    LANG_PRESET_ZHCN,
    LANG_PRESET_ZHTW,
    LANG_PRESET_EN,
    LANG_PRESET_JA,
};

static uint32_t preset_to_idx(uint32_t p)
{
    for (uint32_t i = 0u; i < 6u; ++i)
        if (presets[i] == p) return i;
    return 0u;
}

static int ask(uint32_t op, const void *data, uint32_t bytes)
{
    const FxServiceReply *r;
    const FxResult e = fxh_call(port, op, data, bytes, &r);
    if (e != FX_OK || r->bytes < sizeof now) return 0;
    for (uint32_t i = 0u; i < sizeof now; ++i) ((uint8_t *)&now)[i] = r->data[i];
    return 1;
}

static int apply(uint32_t idx)
{
    const uint32_t p = presets[idx % 6u];
    const LanguageSet q = {p, 0u};
    return ask(LANG_SET, &q, (uint32_t)sizeof q) && now.preset == p;
}

static uint32_t saved_idx(void)
{
    char b[8];
    const int n = fxh_load("LANG.CFG", b, sizeof b);
    return n > 0 && b[0] >= '0' && b[0] <= '5' ? (uint32_t)(b[0] - '0') : 0u;
}

static void show(uint32_t idx, int ok)
{
    static const char *const names[6] = {
        "语言: 关闭 (机身默认)",
        "语言: 仅解锁 36 种语言",
        "语言: 简体中文 (zh-CN)",
        "语言: 繁體中文 (zh-TW)",
        "语言: English",
        "语言: 日本語",
    };
    fxh_row(0, names[idx % 6u]);
    if (!port) fxh_row(1, "状态: 需要新版 Port");
    else if (!ok) fxh_row(1, now.reason == LANG_TAKEN ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (idx == 0u) fxh_row(1, "状态: 使用机身默认");
    else fxh_row(1, "状态: 已生效 (仅内存)");
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    uint32_t idx = saved_idx();
    (void)fxh_open_service(LANGUAGE_NAME, LANGUAGE_VERSION, &port);
    int ok = port && apply(idx);
    fxh_log_num("port ", port != 0u);
    fxh_log_num("reason ", now.reason);
    fxh_log_num("preset ", now.preset);
    fxh_log_num("unlocked ", now.unlocked);
    fxh_log_save();
    show(idx, ok);
    (void)fxh_rows_show();
    uint32_t seen = fxh_presses(0);
    while (!fxh_stopping()) {
        fxh_sleep(200u);
        const uint32_t p = fxh_presses(0);
        if (p == seen) continue;
        idx = (idx + (p - seen)) % 6u;
        seen = p;
        ok = port && apply(idx);
        show(idx, ok);
        fxh_sleep(0u);
        const char c[3] = {(char)('0' + idx), '\r', '\n'};
        (void)fxh_save("LANG.CFG", c, 3);
    }
    if (port) {
        (void)preset_to_idx(now.preset);
        (void)ask(LANG_RESTORE, 0, 0u);
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "lang_switch", .body = body, .rows = 2u, .status_rows = 1u << 1,
                                .place = FXH_PLACE_SYSTEM, .title = "语言切换", .title_en = "Language"};
    return fxh_entry(base, &c);
}
