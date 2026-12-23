/* Interface themes for the camera, a portable Fenestra module (theme.wlm).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Lists A:\FENESTRA\THEMES\*.Z6T, checks the chosen file and hands its icons, colours, fonts, layout and menu picture
 * to the Port's "camera.ui.theme" service (include/port_ui_theme.h), which changes the camera's interface and puts
 * the original back. The choice is kept on the card and applied again at power-on; without a choice nothing is
 * changed. Log of the latest change: A:\FENESTRA\THEME.LOG.
 *
 * Page:  0  "风格: <name>"  OK picks the next theme (after the last: the camera's own look); applied once the presses stop
 *        1  "重新读取"      OK reads the folder again
 *        2  status
 */
#include "theme.h"
#include "fxdir.h"

#define THEMES_MAX 16u
#define FILE_NAME_MAX 48u
#define CFG_MAGIC 0x4654365au            /* 'Z6TF' */
#define ROW_THEME 0u
#define ROW_READ 1u
#define ROW_STATUS 2u

static struct { char path[HOST_PATH_MAX], name[41]; uint32_t key; } themes[THEMES_MAX];
static uint32_t count;
static PortThemeInfo camera;
static ThemeFile file;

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

static void list(void)
{
    static char names[THEMES_MAX][FXD_NAME_MAX];
    const PortThemeInfo *c = theme_query(&camera) ? 0 : &camera;
    fxh_log_clear();
    fxh_log("theme 0.3.1\r\n");
    if (!c) fxh_log("no camera.ui.theme service\r\n");
    fxd_keep = keep;
    const int32_t n = fxd_list("A:\\FENESTRA\\THEMES", FXD_FILES, names, 0, THEMES_MAX);
    count = 0;
    for (int32_t i = 0; i < n; ++i) {
        ThemeHeader h;
        char *o = fxh_put(themes[count].path, "THEMES/");
        (void)fxh_put(o, names[i]);
        const int32_t q = theme_header(themes[count].path, &h, c);
        if (q) { fxh_log("skipped "); fxh_log(names[i]); log_code(": ", q); continue; }
        name_of(themes[count].name, &h, names[i]);
        themes[count++].key = theme_id(&h);
    }
    fxh_log_num("themes found ", count);
}
/* the theme shown now, `count` for the camera's own look or one that is not in the list */
static uint32_t shown(void)
{
    if (theme_query(&camera) || camera.look != PORT_THEME_LOOK_THEME) return count;
    for (uint32_t i = 0; i < count; ++i) if (themes[i].key == camera.key) return i;
    return count;
}

/* ---- saved choice: {magic, key, ~key} ----
 * Kept in the module's own settings record where the Port has one ("camera.card.config", path 2), else in the file
 * THEME.CFG, which needs a card service that writes. An older THEME.CFG is still read. */
#define CONFIG_OWN 2u
#define CONFIG_BYTES 248u
enum { CONFIG_READ, CONFIG_WRITE };
typedef struct { uint32_t path, bytes, step, rc, v[CONFIG_BYTES / 4u]; } Config;
static uint64_t config_service;
static int config_ready(void) { return config_service || fxh_open_service("camera.card.config", 1u, &config_service) == FX_OK; }
static uint32_t key_of(const uint32_t v[3]) { return v[0] == CFG_MAGIC && v[2] == ~v[1] ? v[1] : 0u; }

static uint32_t cfg_load(void)
{
    static Config q;
    const FxServiceReply *r;
    q = (Config){.path = CONFIG_OWN};
    /* an answer, also "key 0", counts; only no record at all leads to the file */
    if (config_ready() && fxh_call(config_service, CONFIG_READ, &q, (uint32_t)sizeof q, &r) == FX_OK && r->bytes == sizeof q) {
        const Config *a = (const Config *)(const void *)r->data;
        if (a->bytes == CONFIG_BYTES) return key_of(a->v);
    }
    uint32_t v[3] = {0, 0, 0};
    return fxh_load("THEME.CFG", v, (uint32_t)sizeof v) == (int)sizeof v ? key_of(v) : 0u;
}
static int cfg_save(uint32_t key)
{
    static Config q;
    if (!config_ready()) {
        const uint32_t v[3] = {CFG_MAGIC, key, ~key};
        return fxh_save("THEME.CFG", v, (uint32_t)sizeof v) == 0;
    }
    FxResult e = FX_BUSY;
    q = (Config){.path = CONFIG_OWN, .bytes = CONFIG_BYTES, .v = {CFG_MAGIC, key, ~key}};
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
static void show(uint32_t sel, const char *status)
{
    fxh_rows2(ROW_THEME, "风格: ", sel < count ? themes[sel].name : "Nikon 默认");
    fxh_rows2(ROW_STATUS, "状态: ", status);
}

/* ---- applying ---- */
static int32_t apply(uint32_t i)
{
    static uint32_t changes;
    uint32_t left = 0;
    if (++changes % 8u == 0u) { fxh_log_clear(); fxh_log("theme 0.3.1 (log restarted)\r\n"); }     /* it must not fill up */
    show(i, "应用中...");
    fxh_sleep(1u); fxh_sleep(1u);                             /* so that both rows are on their way */
    fxh_log(i < count ? themes[i].path : "the camera's own look"); fxh_log("\r\n");
    int32_t q = theme_query(&camera);
    if (!q && i == count) q = theme_revert();
    else if (!q && !(q = theme_check(&file, themes[i].path, &camera))) {
        fxh_log_num("icons ", file.h.count); fxh_log_num("colours ", file.colours.count); fxh_log_num("fonts ", file.fonts.count);
        fxh_log_num("screens ", file.layout.count); fxh_log_num("menu picture ", file.pixels.bytes != 0u);
        q = theme_send(&file, themes[i].path, themes[i].name, &camera, &left);
    }
    if (q == TH_STOPPED || fxh_stopping()) return TH_STOPPED;
    log_code("result ", q);
    if (left) fxh_log_num("left out ", left);
    const int saved = !q && cfg_save(i < count ? themes[i].key : 0u);
    const char *note = q ? failed(q) : left_out(left);
    show(i, note ? note : saved ? "已应用" : "已应用, 未保存");
    fxh_log_save();
    return q;
}

/* the row of the theme with this key, `count` when it is gone */
static uint32_t find(uint32_t key)
{
    for (uint32_t i = 0; i < count; ++i) if (themes[i].key == key) return i;
    return count;
}

static void body(void)
{
    uint32_t sel = 0;
    show(0, "准备中...");
    fxh_row(ROW_READ, "重新读取");
    (void)fxh_wait_ui(120000u);
    list();
    sel = shown();
    const uint32_t saved = cfg_load();
    show(sel, camera.abi ? "可按 OK 切换" : failed(TH_NO_SERVICE));
    (void)fxh_rows_show();
    for (uint32_t i = 0; saved && i < count; ++i) {
        if (themes[i].key != saved) continue;
        sel = i;
        /* the camera's own tables may still be settling after power-on: such a refusal is tried again for a while */
        for (uint32_t k = 0; k < 20u && !fxh_stopping(); ++k) {
            if (apply(i) != TH_OTHER) break;
            fxh_sleep(500u);
        }
        break;
    }
    uint32_t seen0 = fxh_presses(ROW_THEME), seen1 = fxh_presses(ROW_READ), quiet = 0, pending = 0;
    while (!fxh_stopping()) {
        fxh_sleep(100u);
        const uint32_t p0 = fxh_presses(ROW_THEME), p1 = fxh_presses(ROW_READ);
        if (p1 != seen1) {
            char t[40];
            const uint32_t own = sel >= count, key = own ? 0u : themes[sel].key;
            seen1 = p1;
            list();
            /* a choice still waiting is kept and applied now; without one, or when its file is gone, show what is on */
            const uint32_t kept = own ? count : find(key);
            if (pending && (own || kept < count)) { sel = kept; quiet = 12u; }
            else { pending = 0; sel = shown(); }
            (void)fxh_num(fxh_put(t, "已读取 风格数 "), count);
            show(sel, camera.abi ? t : failed(TH_NO_SERVICE));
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
            if (now == sel && camera.abi && camera.look != PORT_THEME_LOOK_OTHER) show(sel, "已应用");
            else (void)apply(sel);
        }
    }
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig config = {
        .id = "theme", .body = body, .rows = 3u, .status_rows = 1u << ROW_STATUS, .place = FXH_PLACE_SYSTEM,
        .title = "显示风格", .title_en = "Display style",
    };
    return fxh_entry(base, &config);
}
