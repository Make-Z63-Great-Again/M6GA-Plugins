/* Interface themes and Chinese UI font loader, a portable Fenestra module (theme.wlm).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Lists A:\FENESTRA\THEMES\*.Z6T, checks the chosen file and hands its icons, colours, fonts, layout and menu picture
 * to the Port's "camera.ui.theme" service (include/port_ui_theme.h). Also manages A:\FENESTRA\FONTS\ZH_CN.HIF via
 * "camera.assets.font" (include/port_assets_font.h) so both font sources share a clear priority:
 *   - Theme (.Z6T) font slots override ZH_CN.HIF for any slot declared in the .Z6T file.
 *   - Toggling ZH_CN.HIF while a theme with fonts is active reverts the theme, updates ZH_CN.HIF, and re-applies the theme.
 *
 * Saved choice (camera.card.config path 2 or THEME.CFG):
 *   v[0..2] = {CFG_MAGIC, theme_key, ~theme_key}         (legacy 12-byte format)
 *   v[3..5] = {ZH_CFG_MAGIC, zh_on, ~zh_on}              (optional extended 24-byte format)
 *
 * Page:  0  "风格: <name>"       OK picks the next theme (after the last: Nikon 默认); applied once presses stop
 *        1  "中文字体: 开启/关闭" OK toggles FONTS/ZH_CN.HIF
 *        2  "重新读取"           OK rescans THEMES/ and refreshes font status
 *        3  "状态: ..."          theme status
 *        4  "字体: ..."          ZH_CN.HIF status
 */
#include "theme.h"
#include "fxdir.h"

#define THEMES_MAX 32u
#define FILE_NAME_MAX 48u
#define CFG_MAGIC 0x4654365au            /* 'Z6TF' */
#define ZH_CFG_MAGIC 0x3146485au         /* 'ZHF1' */

#define ROW_THEME 0u
#define ROW_ZH_FONT 1u
#define ROW_READ 2u
#define ROW_STATUS 3u
#define ROW_FONT_STATUS 4u

static struct { char path[HOST_PATH_MAX], name[41]; uint32_t key; } themes[THEMES_MAX];
static uint32_t count;
static PortThemeInfo camera;
static ThemeFile file;
static ZhFontInfo font_info;

static uint32_t applied_key;             /* a rescan can reorder or remove files */
static uint32_t applied_has_fonts;       /* 1 if active theme declared a FONT section */
static uint32_t applied_overrides_zh;    /* 1 if active theme replaced slot THEME_ZH_FONT_SLOT */

static uint32_t zh_has_pref;             /* 1 if config explicitly stored ZH_CN.HIF preference */
static uint32_t zh_pref;                 /* preserve the preference if the font fails to load */
static uint32_t zh_on;                   /* current effective toggle state */
static uint32_t zh_published_by_us;      /* 1 if we called zh_font_apply() and published a block */
static const char *zh_note;              /* latest human-readable font status */

/* ---- the list ---- */
static int keep(const char *n)                                /* *.Z6T, no longer than the native version took */
{
    uint32_t k = 0;
    while (n[k]) ++k;
    if (k < 5u || k >= FILE_NAME_MAX) return 0;
    n += k - 4u;
    return n[0] == '.' && (n[1] | 32) == 'z' && n[2] == '6' && (n[3] | 32) == 't';
}
/* the theme's name, plain ASCII, or the file's name without .Z6T when it has none */
static void name_of(char *o, const ThemeHeader *h, const char *file_name)
{
    uint32_t n = 0, end = 40u;
    const char *s = h->name;
    if (!s[0] || s[0] == ' ') { s = file_name; for (end = 0; file_name[end]; ++end) { } end -= 4u; if (end > 40u) end = 40u; }
    for (; n < end && s[n]; ++n) o[n] = s[n] >= 0x20 && s[n] < 0x7f ? s[n] : '?';
    o[n] = 0;
}
static void log_code(const char *text, int32_t q) { fxh_log(text); if (q < 0) fxh_log("-"); fxh_log_num("", (uint32_t)(q < 0 ? -q : q)); }

static int folder_name(const char *s)
{
    uint32_t i = 0;
    for (; s[i]; ++i) {
        const int c = s[i];
        if (i >= 24u || !((c >= '0' && c <= '9') || ((c | 32) >= 'a' && (c | 32) <= 'z') || c == '-' || c == '_')) return 0;
    }
    return i != 0u;
}

static void scan(const PortThemeInfo *c, uint32_t kind)
{
    static char names[16][FXD_NAME_MAX];
    const int folders = kind == FXD_FOLDERS;
    fxd_keep = folders ? folder_name : keep;
    for (uint32_t skip = 0; count < THEMES_MAX && !fxh_stopping(); skip += 16u) {
        const int32_t n = fxd_list_from("A:\\FENESTRA\\THEMES", kind, skip, names, 0, 16u);
        for (int32_t i = 0; i < n && count < THEMES_MAX; ++i) {
            ThemeHeader h;
            char *o = fxh_put(fxh_put(themes[count].path, "THEMES/"), names[i]);
            if (folders) (void)fxh_put(o, "/THEME.Z6T");
            const int32_t q = theme_header(themes[count].path, &h, c);
            if (q) { fxh_log("skipped "); fxh_log(names[i]); log_code(": ", q); continue; }
            const uint32_t key = theme_id(&h);
            uint32_t j = 0;
            while (j < count && themes[j].key != key) ++j;
            if (j < count) continue;
            if (folders && (!h.name[0] || h.name[0] == ' ')) (void)fxh_put(themes[count].name, names[i]);
            else name_of(themes[count].name, &h, names[i]);
            themes[count++].key = key;
        }
        if (n < 16) break;
    }
    fxd_keep = 0;
}

static void list(void)
{
    const PortThemeInfo *c = theme_query(&camera) ? 0 : &camera;
    fxh_log_clear();
    fxh_log("theme 0.5.0\r\n");
    if (!c) fxh_log("no camera.ui.theme service\r\n");
    count = 0;
    scan(c, FXD_FOLDERS);
    scan(c, FXD_FILES);
    fxh_log_num("themes found ", count);
}
/* the theme shown now, `count` for the camera's own look or one that is not in the list */
static uint32_t shown(void)
{
    if (theme_query(&camera) || camera.look != PORT_THEME_LOOK_THEME) return count;
    for (uint32_t i = 0; i < count; ++i) if (themes[i].key == camera.key) return i;
    return count;
}

/* ---- saved choice: {magic, key, ~key[, zh_magic, zh_on, ~zh_on]} ----
 * Kept in the module's own settings record where the Port has one ("camera.card.config", path 2), else in the file
 * THEME.CFG, which needs a card service that writes. An older 12-byte THEME.CFG is still read cleanly. */
#define CONFIG_OWN 2u
#define CONFIG_BYTES 248u
enum { CONFIG_READ, CONFIG_WRITE };
typedef struct { uint32_t path, bytes, step, rc, v[CONFIG_BYTES / 4u]; } Config;
static uint64_t config_service;
static int config_ready(void) { return config_service || fxh_open_service("camera.card.config", 1u, &config_service) == FX_OK; }
static uint32_t key_of(const uint32_t v[3]) { return v[0] == CFG_MAGIC && v[2] == ~v[1] ? v[1] : 0u; }

static void cfg_load(uint32_t *theme_key, uint32_t *has_zh, uint32_t *zh_val)
{
    static Config q;
    const FxServiceReply *r;
    *theme_key = 0u;
    *has_zh = 0u;
    *zh_val = 0u;
    q = (Config){.path = CONFIG_OWN};
    /* an answer, also "key 0", counts; only no record at all leads to the file */
    if (config_ready() && fxh_call(config_service, CONFIG_READ, &q, (uint32_t)sizeof q, &r) == FX_OK && r->bytes == sizeof q) {
        const Config *a = (const Config *)(const void *)r->data;
        if (a->bytes == CONFIG_BYTES || a->bytes == 12u || a->bytes == 24u) {
            *theme_key = key_of(a->v);
            if (a->bytes >= 24u && a->v[3] == ZH_CFG_MAGIC && a->v[5] == ~a->v[4]) {
                *has_zh = 1u;
                *zh_val = a->v[4] ? 1u : 0u;
            }
            return;
        }
    }
    uint32_t v[6] = {0, 0, 0, 0, 0, 0};
    const int n = fxh_load("THEME.CFG", v, (uint32_t)sizeof v);
    if (n >= (int)(3u * sizeof(uint32_t))) *theme_key = key_of(v);
    if (n >= (int)(6u * sizeof(uint32_t)) && v[3] == ZH_CFG_MAGIC && v[5] == ~v[4]) {
        *has_zh = 1u;
        *zh_val = v[4] ? 1u : 0u;
    }
}
static int cfg_save(uint32_t key, uint32_t has_zh, uint32_t zh_val)
{
    static Config q;
    const uint32_t norm_zh = zh_val ? 1u : 0u;
    if (!config_ready()) {
        const uint32_t v[6] = {CFG_MAGIC, key, ~key, has_zh ? ZH_CFG_MAGIC : 0u, norm_zh, has_zh ? ~norm_zh : 0u};
        const uint32_t bytes = has_zh ? (uint32_t)sizeof v : (uint32_t)(3u * sizeof(uint32_t));
        return fxh_save("THEME.CFG", v, bytes) == 0;
    }
    FxResult e = FX_BUSY;
    q = (Config){.path = CONFIG_OWN, .bytes = CONFIG_BYTES,
                 .v = {CFG_MAGIC, key, ~key, has_zh ? ZH_CFG_MAGIC : 0u, norm_zh, has_zh ? ~norm_zh : 0u}};
    for (uint32_t t = 0; e == FX_BUSY && t < 20u && !fxh_stopping(); ++t) {      /* busy: a movie is being recorded */
        if (t) fxh_sleep(100u);
        e = fxh_call(config_service, CONFIG_WRITE, &q, (uint32_t)sizeof q, 0);
    }
    return e == FX_OK;
}

/* ---- texts: at most 12 characters, only common ones (the menu font lacks rare characters) ---- */
static const char *failed(int32_t q)
{
    switch (q) {
    case TH_NO_SERVICE: return "需要新版 Port";
    case TH_FIRMWARE: return "失败, 固件不符";
    case TH_CODE: case TH_OTHER: return "失败, 有其他工具";
    case TH_TABLES: return "失败, 图标表不符";
    case TH_ROOM: return "失败, 内存被占用";
    case TH_MEMORY: return "失败, 内存不足";
    case TH_OPEN: case TH_READ: return "失败, 读不到文件";
    case TH_NOT_THEME: return "失败, 不是风格文件";
    case TH_OTHER_FIRMWARE: return "失败, 固件不符";
    case TH_ICON_SIZE: case TH_ICON_TYPE: case TH_ICON_KIND: return "失败, 图标不符";
    case TH_SCREEN: return "失败, 布局不符";
    case TH_PICTURE_OLD: return "失败, 要重新打包";
    case TH_REFUSED: return "失败, 见 LOG";
    default: return "失败, 文件损坏";
    }
}
static const char *left_out(uint32_t left)
{
    if (left & PORT_THEME_LEFT_FONTS_FULL) return "已应用, 字体要重启";
    if (left & PORT_THEME_LEFT_FONT_BAD) return "已应用, 字体未读入";
    if (left & PORT_THEME_LEFT_COLOURS) return "已应用, 配色未改";
    if (left & PORT_THEME_LEFT_LAYOUT_FULL) return "已应用, 布局要重启";
    if (left & PORT_THEME_LEFT_LAYOUT_OTHER) return "已应用, 布局未全改";
    if (left & PORT_THEME_LEFT_BACKGROUND) return "已应用, 背景未改";
    if (left & THEME_LEFT_ICONS) return "已应用, 图标未改";
    return 0;
}
static const char *font_failed(int32_t q)
{
    switch (q) {
    case ZHF_ERR_NO_SERVICE: return "需要新版 Port";
    case ZHF_ERR_OPEN: return "未找到 ZH_CN.HIF";
    case ZHF_ERR_SIZE: case ZHF_ERR_FORMAT: return "文件损坏";
    case ZHF_ERR_READ: return "读取失败";
    case ZHF_ERR_ALLOC: return "内存不足";
    case ZHF_ERR_CACHE_FULL: return "缓存已满";
    case ZHF_ERR_OTHER: return "外部已占用";
    default: return "操作失败";
    }
}
static const char *font_status_text(void)
{
    if (zh_note) return zh_note;
    if (!font_info.available) return "需要新版 Port";
    if (applied_overrides_zh) return "主题优先";
    if (zh_on) return "已加载";
    if (font_info.handle == UINT32_MAX) return "外部已占用";
    return "未启用";
}
static void show_font(void)
{
    fxh_rows2(ROW_ZH_FONT, "中文字体: ", zh_on ? "开启" : "关闭");
    fxh_rows2(ROW_FONT_STATUS, "字体: ", font_status_text());
}
static void show(uint32_t sel, const char *status)
{
    fxh_rows2(ROW_THEME, "风格: ", sel < count ? themes[sel].name : "Nikon 默认");
    fxh_rows2(ROW_STATUS, "状态: ", status);
    show_font();
}

static uint32_t file_overrides_zh(const ThemeFile *t)
{
    for (uint32_t k = 0; k < t->fonts.count; ++k)
        if (t->font[k].slot == THEME_ZH_FONT_SLOT) return 1u;
    return 0u;
}

static void refresh_font_status(void)
{
    const int32_t q = zh_font_query(&font_info);
    if (q != ZHF_OK) {
        font_info.available = 0u;
        zh_note = (q == ZHF_ERR_NO_SERVICE) ? "需要新版 Port" : "状态读取失败";
        return;
    }
    zh_note = 0;
    if (!applied_overrides_zh && font_info.handle != UINT32_MAX)
        zh_on = (font_info.active && font_info.handle) ? 1u : 0u;
}

/* ---- applying ZH_CN.HIF ---- */
static int32_t apply_zh_font(uint32_t want)
{
    fxh_log(want ? "zh_font enable\r\n" : "zh_font disable\r\n");
    zh_note = want ? "加载中..." : "还原中...";
    show_font();
    fxh_sleep(1u);
    if (fxh_stopping()) return ZHF_ERR_INVALID;

    int32_t q = want ? zh_font_apply(ZH_FONT_REL_PATH) : zh_font_restore();
    if (q == ZHF_OK || q == ZHF_ALREADY_ACTIVE || q == ZHF_REUSED_CACHE) {
        zh_on = want ? 1u : 0u;
        if (want && q != ZHF_ALREADY_ACTIVE) zh_published_by_us = 1u;
        if (!want) zh_published_by_us = 0u;
        zh_note = 0;
        log_code("zh_font result ", q);
        (void)zh_font_query(&font_info);
    } else {
        if (want) zh_on = 0u;
        zh_note = font_failed(q);
        log_code("zh_font failed ", q);
    }
    return q;
}

/* ---- applying theme ---- */
static int32_t apply(uint32_t i)
{
    static uint32_t changes;
    uint32_t left = 0;
    uint32_t new_has_fonts = 0u, new_overrides_zh = 0u;
    if (++changes % 8u == 0u) { fxh_log_clear(); fxh_log("theme 0.5.0 (log restarted)\r\n"); }     /* it must not fill up */
    show(i, "应用中...");
    fxh_sleep(1u); fxh_sleep(1u);                             /* so that rows are on their way */
    if (fxh_stopping()) return TH_STOPPED;
    fxh_log(i < count ? themes[i].path : "the camera's own look"); fxh_log("\r\n");
    int32_t q = theme_query(&camera);
    if (!q && i == count) q = theme_revert();
    else if (!q && !(q = theme_check(&file, themes[i].path, &camera))) {
        fxh_log_num("icons ", file.h.count); fxh_log_num("colours ", file.colours.count); fxh_log_num("fonts ", file.fonts.count);
        fxh_log_num("screens ", file.layout.count); fxh_log_num("menu picture ", file.pixels.bytes != 0u);
        new_has_fonts = file.fonts.count != 0u;
        new_overrides_zh = file_overrides_zh(&file);
        if (new_overrides_zh && zh_on) fxh_log("note: theme fonts override ZH_CN.HIF slot\r\n");
        q = theme_send(&file, themes[i].path, themes[i].name, &camera, &left);
    }
    if (!q) {
        applied_key = i < count ? themes[i].key : 0u;
        applied_has_fonts = new_has_fonts && !(left & (PORT_THEME_LEFT_FONTS_FULL | PORT_THEME_LEFT_FONT_BAD));
        applied_overrides_zh = new_overrides_zh && !(left & (PORT_THEME_LEFT_FONTS_FULL | PORT_THEME_LEFT_FONT_BAD));
        if (i == count && !fxh_stopping()) refresh_font_status();
    }
    if (q == TH_STOPPED || fxh_stopping()) return TH_STOPPED;
    log_code("result ", q);
    if (left) fxh_log_num("left out ", left);
    const int saved = !q && cfg_save(applied_key, zh_has_pref, zh_pref);
    const char *note = q ? failed(q) : left_out(left);
    show(i, note ? note : saved ? "已应用" : "已应用, 未保存");
    fxh_log_save();
    return q;
}

static uint32_t find(uint32_t key);

/* Toggle ZH_CN.HIF cleanly around an active .Z6T theme that owns font slots. */
static void toggle_zh_font(uint32_t sel, uint32_t want)
{
    const uint32_t had_theme_fonts = applied_has_fonts;
    const uint32_t theme_to_reapply = find(applied_key);

    if (had_theme_fonts) {
        fxh_log("re-sequencing theme around zh_font change\r\n");
        const int32_t rq = theme_to_reapply == count ? TH_OPEN : theme_revert();
        if (rq) {
            zh_note = "请先切回默认";
            log_code("theme revert before font failed ", rq);
            show_font();
            fxh_log_save();
            return;
        }
        applied_key = 0u;
        applied_has_fonts = 0u;
        applied_overrides_zh = 0u;
    }

    int32_t fq = apply_zh_font(want);
    if (fxh_stopping()) return;
    const int changed = fq == ZHF_OK || fq == ZHF_ALREADY_ACTIVE || fq == ZHF_REUSED_CACHE;
    if (changed) {
        zh_has_pref = 1u;
        zh_pref = zh_on;
    }

    if (had_theme_fonts) {
        (void)apply(theme_to_reapply);
        return;  /* apply already reports and saves the result if successful */
    }
    if (changed && !cfg_save(applied_key, 1u, zh_pref)) zh_note = "已应用, 未保存";
    show(sel, camera.abi ? (applied_key ? "已应用" : "可按 OK 切换") : failed(TH_NO_SERVICE));
    fxh_log_save();
}

/* the row of the theme with this key, `count` when it is gone */
static uint32_t find(uint32_t key)
{
    for (uint32_t i = 0; i < count; ++i) if (themes[i].key == key) return i;
    return count;
}

static void body(void)
{
    uint32_t sel = 0, saved_theme = 0;
    applied_key = 0u;
    applied_has_fonts = 0u;
    applied_overrides_zh = 0u;
    zh_has_pref = 0u;
    zh_on = 0u;
    zh_published_by_us = 0u;
    zh_note = "准备中...";

    fxh_row(ROW_READ, "重新读取");
    show(0, "准备中...");
    if (!fxh_wait_ui(120000u)) return;

    list();
    sel = shown();
    cfg_load(&saved_theme, &zh_has_pref, &zh_pref);

    /* Reconcile ZH_CN.HIF before applying a .Z6T theme so ui_theme snapshots the right font_home. */
    refresh_font_status();
    if (zh_has_pref && font_info.available) {
        if (zh_pref && !(font_info.active && font_info.handle)) {
            (void)apply_zh_font(1u);
        } else if (!zh_pref && font_info.active && font_info.handle && font_info.handle != UINT32_MAX) {
            (void)apply_zh_font(0u);
        }
    }

    show(sel, camera.abi ? "可按 OK 切换" : failed(TH_NO_SERVICE));
    (void)fxh_rows_show();

    for (uint32_t i = 0; saved_theme && i < count; ++i) {
        if (themes[i].key != saved_theme) continue;
        sel = i;
        /* the camera's own tables may still be settling after power-on: such a refusal is tried again for a while */
        for (uint32_t k = 0; k < 20u && !fxh_stopping(); ++k) {
            if (apply(i) != TH_OTHER) break;
            fxh_sleep(500u);
        }
        break;
    }
    fxh_log_save();

    uint32_t seen0 = fxh_presses(ROW_THEME), seen1 = fxh_presses(ROW_ZH_FONT), seen2 = fxh_presses(ROW_READ);
    uint32_t quiet = 0, pending = 0;
    while (!fxh_stopping()) {
        fxh_sleep(100u);
        if (fxh_stopping()) break;
        const uint32_t p0 = fxh_presses(ROW_THEME), p1 = fxh_presses(ROW_ZH_FONT), p2 = fxh_presses(ROW_READ);
        if (p2 != seen2) {
            char t[40];
            const uint32_t own = sel >= count, key = own ? 0u : themes[sel].key;
            seen2 = p2;
            list();
            refresh_font_status();
            /* a choice still waiting is kept and applied now; without one, or when its file is gone, show what is on */
            const uint32_t kept = own ? count : find(key);
            if (pending && (own || kept < count)) { sel = kept; quiet = 12u; }
            else { pending = 0; sel = shown(); }
            (void)fxh_num(fxh_put(t, "已读取 风格数 "), count);
            show(sel, camera.abi ? t : failed(TH_NO_SERVICE));
        }
        if (p1 != seen1) {
            const uint32_t delta = p1 - seen1;
            seen1 = p1;
            if ((delta & 1u) != 0u) toggle_zh_font(sel, !zh_on);
        }
        if (p0 != seen0) {
            sel = (sel + (p0 - seen0)) % (count + 1u);
            seen0 = p0; pending = 1; quiet = 0;
            show(sel, "稍后自动应用");
            continue;
        }
        if (pending && ++quiet >= 12u) {                      /* about 1.2 s without a press */
            pending = 0;
            const uint32_t now = shown();
            if (now == sel && camera.abi && camera.look == (sel < count ? PORT_THEME_LOOK_THEME : PORT_THEME_LOOK_STOCK)) show(sel, "已应用");
            else (void)apply(sel);
        }
    }

    theme_text_reset();
    if (zh_published_by_us) {
        /* A theme-owned font table hides the HIF handle until REVERT. */
        if (!applied_has_fonts || !theme_revert()) (void)zh_font_restore();
        zh_published_by_us = 0u;
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const char *const k_help_zh[] = {
        "循环选择卡内界面配色风格文件。",
        "独立开关卡内自定义中文字体。",
        "重新扫描卡内风格与字体文件。",
        "显示当前界面配色风格应用状态。",
        "显示当前中文字体加载状态。"
    };
    static const char *const k_help_en[] = {
        "Cycle card UI theme styles.",
        "Toggle card Chinese font.",
        "Rescan card themes & fonts.",
        "UI theme apply status.",
        "Chinese font load status."
    };
    static const char *const k_row_titles[] = { 0, 0, 0, "风格状态", "字体状态" };
    static const FxhConfig config = {
        .id = "theme", .body = body, .rows = 5u,
        .status_rows = (1u << ROW_STATUS) | (1u << ROW_FONT_STATUS),
        .place = FXH_PLACE_NATIVE_SETUP,
        .title = "显示风格", .title_en = "Display style",
        .help_zh = "切换菜单配色风格与中文字体。", .help_en = "Switch UI theme & CN font.",
        .gate_place = FXH_PLACE_SYSTEM,
        .row_help_zh = k_help_zh, .row_help_en = k_help_en,
        .row_titles = k_row_titles,
    };
    return fxh_entry(base, &config);
}
