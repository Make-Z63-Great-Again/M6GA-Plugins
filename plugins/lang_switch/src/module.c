/* Language Switch (语言解锁) as a portable Fenestra module (lang_switch.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Uses camera.system.language v1 (RAM-only, zero SNOR/Flash writes).
 * Per AGENTS.md section 0, the Extensions menu exposes ONLY an ON/OFF toggle and status:
 *   0  "语言解锁: 开启" / "语言解锁: 关闭"   OK toggles ON/OFF
 *   1  "状态: ..."                            current status
 * Actual language selection takes place directly in Nikon's native Setup -> Language menu
 * (all 36 languages unlocked while ON) and is automatically remembered in A:\FENESTRA\LANG.CFG:
 *   - OFF/ON without remembered manual choice: "0\r\n" or "1\r\n"
 *   - manual stock-menu language: "<0|1> <prop_hex> <locale_dec>\r\n"
 *   - legacy preset compatibility: "<2..5>\r\n" (enabled) or "0 <2..5>\r\n" (disabled)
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

static int apply_preset(uint32_t idx)
{
    const uint32_t p = presets[idx % 6u];
    const LanguageSet q = {p, 0u};
    const FxResult e = ask(LANG_SET, &q, (uint32_t)sizeof q);
    if (e == FX_OK && now.preset == p && now.reason == LANG_READY && now.unlocked == 1u && !now.reserved)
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
        now.unlocked == 1u && !now.reserved && now.prop == prop && now.locale == locale) return 1;
    if (e == FX_ARGUMENT) {
        if (fallback_used) *fallback_used = 1;
        return apply_preset(1u);
    }
    if (ask(LANG_STATUS, 0, 0u) != FX_OK) now.reason = LANG_FAILED;
    return 0;
}

static int apply_state(int enabled, int has_custom, uint32_t prop, uint32_t locale,
                       uint32_t legacy_idx, int *fallback_used)
{
    if (fallback_used) *fallback_used = 0;
    if (!enabled)
        return ask(LANG_RESTORE, 0, 0u) == FX_OK && now.reason == LANG_READY &&
               !now.unlocked && now.preset == LANG_PRESET_OFF && !now.reserved;
    if (has_custom)
        return apply_custom(prop, locale, fallback_used);
    if (legacy_idx >= 2u && legacy_idx <= 5u)
        return apply_preset(legacy_idx);
    return apply_preset(1u);
}

static int hex_val(char ch)
{
    if (ch >= '0' && ch <= '9') return (int)(ch - '0');
    if (ch >= 'A' && ch <= 'F') return (int)(ch - 'A' + 10);
    if (ch >= 'a' && ch <= 'f') return (int)(ch - 'a' + 10);
    return -1;
}

static void load_cfg(int *enabled_out, uint32_t *legacy_idx_out,
                     int *has_custom_out, uint32_t *prop_out, uint32_t *locale_out)
{
    *enabled_out = 0;
    *legacy_idx_out = 0u;
    *has_custom_out = 0;
    *prop_out = 0u;
    *locale_out = 0u;

    char b[24];
    const int n = fxh_load("LANG.CFG", b, (uint32_t)sizeof b);
    if (n <= 0 || b[0] < '0' || b[0] > '5') return;

    if (b[0] >= '2' && b[0] <= '5') {
        *enabled_out = 1;
        *legacy_idx_out = (uint32_t)(b[0] - '0');
        return;
    }

    *enabled_out = (b[0] == '1') ? 1 : 0;
    *legacy_idx_out = (uint32_t)(b[0] - '0');
    if (n < 3 || b[1] != ' ') return;

    int pos = 1;
    while (pos < n && b[pos] == ' ') ++pos;
    if (pos >= n) return;

    /* Disabled legacy preset format: "0 <2..5>\r\n". */
    if (!*enabled_out && b[pos] >= '2' && b[pos] <= '5' &&
        (pos + 1 >= n || b[pos + 1] == '\r' || b[pos + 1] == '\n' || b[pos + 1] == ' ' || b[pos + 1] == '\0')) {
        *legacy_idx_out = (uint32_t)(b[pos] - '0');
        return;
    }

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

static int save_cfg(int enabled, uint32_t legacy_idx, int has_custom, uint32_t prop, uint32_t locale)
{
    if (has_custom && prop <= 0x3fu && locale <= 0x3fu) {
        static const char hex[] = "0123456789ABCDEF";
        char buf[12];
        uint32_t n = 0u;
        buf[n++] = enabled ? '1' : '0';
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
    if (legacy_idx >= 2u && legacy_idx <= 5u) {
        if (enabled) {
            const char c[3] = {(char)('0' + legacy_idx), '\r', '\n'};
            return fxh_save("LANG.CFG", c, 3u);
        }
        const char c[5] = {'0', ' ', (char)('0' + legacy_idx), '\r', '\n'};
        return fxh_save("LANG.CFG", c, 5u);
    }
    const char c[3] = {enabled ? '1' : '0', '\r', '\n'};
    return fxh_save("LANG.CFG", c, 3u);
}

static void show(int enabled, int ok, int has_custom)
{
    fxh_toggle(enabled);
    if (!port) fxh_row(1, "状态: 需要新版 Port");
    else if (!ok) fxh_row(1, now.reason == LANG_TAKEN ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (!enabled) fxh_row(1, "状态: 已关闭 (机身默认)");
    else if (has_custom) fxh_row(1, "状态: 36种语言 (已记忆)");
    else fxh_row(1, "状态: 36种语言已解锁");
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    int enabled = 0, has_custom = 0, fallback_used = 0;
    uint32_t legacy_idx = 0u, custom_prop = 0u, custom_locale = 0u;
    load_cfg(&enabled, &legacy_idx, &has_custom, &custom_prop, &custom_locale);
    (void)fxh_open_service(LANGUAGE_NAME, LANGUAGE_VERSION, &port);
    int ok = 0;
    if (port) {
        ok = apply_state(enabled, has_custom, custom_prop, custom_locale, legacy_idx, &fallback_used);
        if (fallback_used) has_custom = 0;
    }
    uint32_t tracked_prop = now.prop;
    uint32_t tracked_locale = now.locale;
    fxh_log_num("port ", port != 0u);
    fxh_log_num("reason ", now.reason);
    fxh_log_num("preset ", now.preset);
    fxh_log_num("unlocked ", now.unlocked);
    fxh_log_num("enabled ", enabled ? 1u : 0u);
    fxh_log_num("custom ", has_custom ? 1u : 0u);
    fxh_log_save();
    show(enabled, ok, has_custom);
    (void)fxh_rows_show();

    uint32_t seen = fxh_presses(0);
    uint32_t poll_ticks = 0u;
    while (!fxh_stopping()) {
        fxh_sleep(200u);
        if (fxh_stopping()) break;
        const uint32_t p = fxh_presses(0);
        const int toggle = ((p - seen) & 1u) != 0u;
        seen = p;
        /* LANG_RESTORE replaces the pair that the stock menu just selected. */
        if (ok && enabled && (toggle || ++poll_ticks >= 5u)) {
            poll_ticks = 0u;
            if (ask(LANG_STATUS, 0, 0u) == FX_OK && !fxh_stopping() &&
                now.reason == LANG_READY && !now.reserved && now.unlocked == 1u &&
                now.prop <= 0x3fu && now.locale <= 0x3fu &&
                (now.prop != tracked_prop || now.locale != tracked_locale)) {
                tracked_prop = custom_prop = now.prop;
                tracked_locale = custom_locale = now.locale;
                has_custom = 1;
                legacy_idx = 1u;
                if (!toggle) {
                    if (save_cfg(enabled, legacy_idx, has_custom, custom_prop, custom_locale) == 0)
                        show(enabled, 1, 1);
                    else fxh_row(1, "状态: 已生效, 未保存");
                    fxh_sleep(0u);
                }
            }
        }
        if (toggle) {
            enabled = !enabled;
            if (port) {
                ok = apply_state(enabled, has_custom, custom_prop, custom_locale, legacy_idx, &fallback_used);
                if (fallback_used) has_custom = 0;
                if (ok) {
                    tracked_prop = now.prop;
                    tracked_locale = now.locale;
                }
            } else {
                ok = 0;
            }
            show(enabled, ok, has_custom);
            fxh_sleep(0u);
            if (ok && !fxh_stopping() && save_cfg(enabled, legacy_idx, has_custom, custom_prop, custom_locale) != 0)
                fxh_row(1, "状态: 已生效, 未保存");
            poll_ticks = 0u;
        }
    }
    if (port)
        (void)ask(LANG_RESTORE, 0, 0u);
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "lang_switch", .body = body, .rows = 2u, .status_rows = 1u << 1,
                                .place = FXH_PLACE_SYSTEM, .title = "语言解锁", .title_en = "Language",
                                .help_zh = "开启后在原厂菜单选择 36 种语言。", .help_en = "Unlock 36 stock languages."};
    return fxh_entry(base, &c);
}
