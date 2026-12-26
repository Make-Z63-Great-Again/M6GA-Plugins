/* Language Switch (语言切换) as a portable Fenestra module (lang_switch.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Uses camera.system.language v1 (RAM-only, zero SNOR/Flash writes).
 * Rows:
 *   0  "语言: ..."   OK cycles: 关闭 / 仅解锁 36 种语言 / 简体中文 / 繁體中文 / English / 日本語
 *   1  "状态: ..."   current status
 * Choice is saved in A:\FENESTRA\LANG.CFG:
 *   - preset mode: "<0..5>\r\n"
 *   - manual stock-menu language: "1 <prop_hex> <locale_dec>\r\n"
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

static FxResult ask(uint32_t op, const void *data, uint32_t bytes)
{
    const FxServiceReply *r = 0;
    const FxResult e = fxh_call(port, op, data, bytes, &r);
    if (e != FX_OK) return e;
    if (!r || r->bytes < sizeof now) return FX_STATE;
    for (uint32_t i = 0u; i < sizeof now; ++i) ((uint8_t *)&now)[i] = r->data[i];
    return FX_OK;
}

static int apply(uint32_t idx)
{
    const uint32_t p = presets[idx % 6u];
    const LanguageSet q = {p, 0u};
    const FxResult e = ask(LANG_SET, &q, (uint32_t)sizeof q);
    if (e == FX_OK && now.preset == p && now.reason == LANG_READY)
        return 1;
    if (ask(LANG_STATUS, 0, 0u) != FX_OK) now.reason = LANG_FAILED;
    return 0;
}

static int apply_custom(uint32_t prop, uint32_t locale, int *fallback_used)
{
    const LanguageCustom q = {prop, locale};
    if (fallback_used) *fallback_used = 0;
    const FxResult e = ask(LANG_SET_CUSTOM, &q, (uint32_t)sizeof q);
    if (e == FX_OK && now.preset == LANG_PRESET_CUSTOM && now.reason == LANG_READY &&
        now.prop == prop && now.locale == locale) return 1;
    if (e == FX_ARGUMENT) {
        if (fallback_used) *fallback_used = 1;
        return apply(1u);
    }
    if (ask(LANG_STATUS, 0, 0u) != FX_OK) now.reason = LANG_FAILED;
    return 0;
}

static int hex_val(char ch)
{
    if (ch >= '0' && ch <= '9') return (int)(ch - '0');
    if (ch >= 'A' && ch <= 'F') return (int)(ch - 'A' + 10);
    if (ch >= 'a' && ch <= 'f') return (int)(ch - 'a' + 10);
    return -1;
}

static void load_cfg(uint32_t *idx_out, int *has_custom_out, uint32_t *prop_out, uint32_t *locale_out)
{
    *idx_out = 0u;
    *has_custom_out = 0;
    *prop_out = 0u;
    *locale_out = 0u;

    char b[24];
    const int n = fxh_load("LANG.CFG", b, (uint32_t)sizeof b);
    if (n <= 0 || b[0] < '0' || b[0] > '5') return;
    const uint32_t idx = (uint32_t)(b[0] - '0');
    *idx_out = idx;
    if (idx != 1u || n < 5) return;

    int pos = 1;
    if (b[pos] != ' ') return;
    while (pos < n && b[pos] == ' ') ++pos;

    uint32_t prop = 0u;
    int hex_digits = 0;
    while (pos < n && hex_digits < 2) {
        const int v = hex_val(b[pos]);
        if (v < 0) break;
        prop = (prop << 4) | (uint32_t)v;
        ++pos;
        ++hex_digits;
    }
    if (hex_digits == 0 || pos >= n || b[pos] != ' ') return;
    while (pos < n && b[pos] == ' ') ++pos;

    uint32_t locale = 0u;
    int dec_digits = 0;
    while (pos < n && dec_digits < 2) {
        if (b[pos] < '0' || b[pos] > '9') break;
        locale = locale * 10u + (uint32_t)(b[pos] - '0');
        ++pos;
        ++dec_digits;
    }
    if (dec_digits == 0 || prop > 0x3fu || locale > 0x3fu) return;
    if (pos < n && b[pos] != '\r' && b[pos] != '\n' && b[pos] != ' ' && b[pos] != '\0') return;

    *has_custom_out = 1;
    *prop_out = prop;
    *locale_out = locale;
}

static int save_cfg(uint32_t idx, int has_custom, uint32_t prop, uint32_t locale)
{
    if (idx == 1u && has_custom && prop <= 0x3fu && locale <= 0x3fu) {
        static const char hex[] = "0123456789ABCDEF";
        char buf[12];
        uint32_t n = 0u;
        buf[n++] = '1';
        buf[n++] = ' ';
        buf[n++] = hex[(prop >> 4) & 0xfu];
        buf[n++] = hex[prop & 0xfu];
        buf[n++] = ' ';
        if (locale >= 10u) buf[n++] = (char)('0' + (locale / 10u));
        buf[n++] = (char)('0' + (locale % 10u));
        buf[n++] = '\r';
        buf[n++] = '\n';
        return fxh_save("LANG.CFG", buf, n);
    }
    const char c[3] = {(char)('0' + (idx % 6u)), '\r', '\n'};
    return fxh_save("LANG.CFG", c, 3u);
}

static void show(uint32_t idx, int ok, int has_custom)
{
    static const char *const names[6] = {
        "语言: 关闭 (机身默认)",
        "语言: 仅解锁 36 种语言",
        "语言: 简体中文 (zh-CN)",
        "语言: 繁體中文 (zh-TW)",
        "语言: English",
        "语言: 日本語",
    };
    if (idx == 1u && has_custom) fxh_row(0, "语言: 手选语言 (已记忆)");
    else fxh_row(0, names[idx % 6u]);

    if (!port) fxh_row(1, "状态: 需要新版 Port");
    else if (!ok) fxh_row(1, now.reason == LANG_TAKEN ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (idx == 0u) fxh_row(1, "状态: 使用机身默认");
    else if (has_custom) fxh_row(1, "状态: 已记忆手选");
    else fxh_row(1, "状态: 已生效 (仅内存)");
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    uint32_t idx = 0u, custom_prop = 0u, custom_locale = 0u;
    int has_custom = 0, fallback_used = 0;
    load_cfg(&idx, &has_custom, &custom_prop, &custom_locale);
    (void)fxh_open_service(LANGUAGE_NAME, LANGUAGE_VERSION, &port);
    int ok = 0;
    if (port) {
        if (idx == 1u && has_custom) {
            ok = apply_custom(custom_prop, custom_locale, &fallback_used);
            if (fallback_used) has_custom = 0;
        } else {
            ok = apply(idx);
        }
    }
    uint32_t tracked_prop = now.prop;
    uint32_t tracked_locale = now.locale;
    fxh_log_num("port ", port != 0u);
    fxh_log_num("reason ", now.reason);
    fxh_log_num("preset ", now.preset);
    fxh_log_num("unlocked ", now.unlocked);
    fxh_log_num("custom ", has_custom ? 1u : 0u);
    fxh_log_save();
    show(idx, ok, has_custom);
    (void)fxh_rows_show();

    uint32_t seen = fxh_presses(0);
    uint32_t poll_ticks = 0u;
    while (!fxh_stopping()) {
        fxh_sleep(200u);
        const uint32_t p = fxh_presses(0);
        if (p != seen) {
            idx = (idx + (p - seen)) % 6u;
            seen = p;
            has_custom = 0;
            ok = port && apply(idx);
            if (ok) {
                tracked_prop = now.prop;
                tracked_locale = now.locale;
            }
            show(idx, ok, 0);
            fxh_sleep(0u);
            if (ok && save_cfg(idx, 0, 0u, 0u) != 0) fxh_row(1, "状态: 已生效, 未保存");
            poll_ticks = 0u;
            continue;
        }
        if (ok && idx != 0u && ++poll_ticks >= 5u) {
            poll_ticks = 0u;
            if (ask(LANG_STATUS, 0, 0u) == FX_OK &&
                now.reason == LANG_READY &&
                now.unlocked == 1u &&
                now.prop <= 0x3fu &&
                now.locale <= 0x3fu &&
                (now.prop != tracked_prop || now.locale != tracked_locale)) {
                tracked_prop = custom_prop = now.prop;
                tracked_locale = custom_locale = now.locale;
                has_custom = 1;
                idx = 1u;
                ok = 1;
                if (save_cfg(idx, 1, custom_prop, custom_locale) == 0) show(idx, 1, 1);
                else {
                    fxh_row(0, "语言: 手选语言");
                    fxh_row(1, "状态: 已生效, 未保存");
                }
                fxh_sleep(0u);
            }
        }
    }
    if (port)
        (void)ask(LANG_RESTORE, 0, 0u);
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "lang_switch", .body = body, .rows = 2u, .status_rows = 1u << 1,
                                .place = FXH_PLACE_SYSTEM, .title = "语言切换", .title_en = "Language"};
    return fxh_entry(base, &c);
}
