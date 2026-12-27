/* photo_look (照片风格): 3-in-1 portable Fenestra module combining 3D LUT (.cube), lens effects (miniature/mist/keep),
 * and film look (tone/grain/haze removal) in a single camera.photo.finish read/write pass.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Fixed pipeline order (reads picture rows once, writes back once):
 *   1) 3D LUT (.cube) -> 2) Lens effects (miniature / mist / keep colour) -> 3) Film look (haze / tone / grain)
 *
 * Optional "camera.photo.log" is NOT required: on Ports that do not provide it (e.g. Z6III C2.01 per port_photo_finish.h),
 * N-Log capture is gracefully skipped and normal SDR photo processing continues unaffected.
 *
 * Menu page under FXH_PLACE_NATIVE_PHOTO_TONE ("照片风格", 6 rows max):
 *   0: LUT: <关闭 | filename>
 *   1: 强度: <100% | 75% | 50% | 25%>
 *   2: 镜头特效: <关闭 | 微缩/柔光/留色预设>
 *   3: 影像风格: <关闭 | 沉稳 | 鲜艳 | 柔和 | 负片 | 电影 | 琥珀 | 黑白>
 *   4: 噪点/通透: <关闭 | 通透/噪点预设>
 *   5: 状态: <...>
 *
 * Settings saved to A:\FENESTRA\PHOTOLOOK.CFG; log written to A:\FENESTRA\PHOTOLOOK.LOG.
 */
#include "fxphoto.h"
#include "fxdir.h"
#include "lut.h"
#include "photofx.h"
#include "film.h"

#define PL_CFG "PHOTOLOOK.CFG"
#define PL_FILES 48u
#define PL_ROW_BLOCK 16u
#define PL_MAX_W 6048u
#define PL_WINDOW_BYTES (48u * PL_MAX_W * 2u)    /* 3 x 16 rows ring buffer (Y + C) */
#define PL_AHEAD_BYTES  (16u * PL_MAX_W * 2u)    /* blur look-ahead buffer (Y + C) */
#define PL_GRAIN_ROWS 16u
#define PL_LUT_CHUNK 4096u
#define PL_LUT_ROOM ((PL_WINDOW_BYTES - PL_LUT_CHUNK) / (3u * sizeof(uint16_t)))

enum {
    ROW_LUT = 0u,
    ROW_STRENGTH,
    ROW_FX,
    ROW_LOOK,
    ROW_GRAIN_HAZE,
    ROW_COUNT
};

/* Stage flags recorded in Shot.note[0] */
enum {
    STAGE_LUT  = 1u,
    STAGE_FX   = 2u,
    STAGE_FILM = 4u,
    STAGE_HAZE = 8u
};

/* Presets for ROW_FX (mini, mist, keep) */
typedef struct { uint8_t mini, mist, keep; const char *label; } FxPreset;
static const FxPreset k_fx_presets[] = {
    {0u, 0u, 0u, "关闭"},
    {1u, 0u, 0u, "微缩-中"},
    {2u, 0u, 0u, "微缩-上"},
    {3u, 0u, 0u, "微缩-下"},
    {0u, 1u, 0u, "柔光-弱"},
    {0u, 2u, 0u, "柔光-中"},
    {0u, 3u, 0u, "柔光-强"},
    {0u, 0u, 1u, "留色-红"},
    {0u, 0u, 2u, "留色-黄"},
    {0u, 0u, 3u, "留色-绿"},
    {0u, 0u, 4u, "留色-蓝"},
    {1u, 2u, 0u, "微缩+柔光"},
};
#define FX_PRESET_COUNT ((uint32_t)(sizeof k_fx_presets / sizeof *k_fx_presets))

/* Presets for ROW_GRAIN_HAZE (grain, haze) */
typedef struct { uint8_t grain, haze; const char *label; } GhPreset;
static const GhPreset k_gh_presets[] = {
    {0u, 0u, "关闭"},
    {0u, 1u, "通透-弱"},
    {0u, 2u, "通透-中"},
    {0u, 3u, "通透-强"},
    {1u, 0u, "噪点-弱细"},
    {2u, 0u, "噪点-中细"},
    {3u, 0u, "噪点-强细"},
    {4u, 0u, "噪点-弱粗"},
    {5u, 0u, "噪点-中粗"},
    {6u, 0u, "噪点-强粗"},
    {1u, 1u, "弱细+通透弱"},
    {2u, 2u, "中细+通透中"},
    {6u, 3u, "强粗+通透强"},
};
#define GH_PRESET_COUNT ((uint32_t)(sizeof k_gh_presets / sizeof *k_gh_presets))

static const char *const k_lut_folder[2] = {"A:\\FENESTRA\\LUTS", "A:\\FENESTRA\\LUTS\\NLOG"};
static const uint32_t k_lut_percent[4] = {100u, 75u, 50u, 25u};

/* Only the row window is disposable between pictures. Keep-colour and grain survive LUT changes. */
typedef struct {
    union {
        uint8_t window[PL_WINDOW_BYTES];
        struct {
            uint8_t buf[PL_LUT_CHUNK];
            uint16_t nodes[PL_LUT_ROOM * 3u];
        } load;
        FilmGrain grain;
    };
    PfxWork pfx;
    FilmWork film;
} PlScratch;

static PlScratch g_scratch __attribute__((aligned(16)));
#define PL_WINDOW (g_scratch.window)
#define PL_PFX (g_scratch.pfx)
#define PL_FILM (g_scratch.film)
#define PL_AHEAD (PL_PFX.ahead)
_Static_assert(sizeof PL_AHEAD >= PL_AHEAD_BYTES, "retain the full look-ahead capacity");
_Static_assert(PL_LUT_ROOM >= 2u * LUT_SIZE_MAX * LUT_SIZE_MAX + PL_LUT_CHUNK,
               "two blue planes plus at most one node per input byte");

/* ---- Stage 1: 3D LUT ---- */
static char g_lut_names[2][PL_FILES][FXD_NAME_MAX];
static uint32_t g_lut_count[2];
static uint32_t g_lut_chosen[2];                 /* 0: none, else index + 1 */
static LutTable g_lut_table __attribute__((aligned(16)));
static LutFile g_lut_file;
static uint32_t g_lut_ready;                     /* 0: off/unbuilt, 1: SDR, 2: N-Log */
static struct { uint32_t kind, name, strength; } g_lut_held;
static uint32_t g_lut_error;
static uint32_t g_nlog_want;                     /* optional L1 flag from PHOTOLOOK.CFG */
static uint32_t g_nlog_active;                   /* 1 only when Port supports & enabled camera.photo.log */
static FxResult g_nlog_answer = FX_OK;

/* ---- Stage 2: Lens FX ---- */
static uint32_t g_pfx_live;                      /* mini | (mist << 4) | (keep << 8) */

/* ---- Stage 3: Film Look ---- */
static FilmTables g_film_tables __attribute__((aligned(16)));
static uint32_t g_film_live;                     /* 1 when look || grain || haze */
static uint32_t g_grain_made;

/* ---- exact parameter state (supports custom CFG combos beyond presets) ---- */
typedef struct {
    uint32_t strength;                           /* 0..3 -> 100/75/50/25% */
    uint32_t nlog;                               /* 0..1 */
    uint32_t mini;                               /* 0..3 */
    uint32_t mist;                               /* 0..3 */
    uint32_t keep;                               /* 0..4 */
    uint32_t look;                               /* 0..7 */
    uint32_t grain;                              /* 0..6 */
    uint32_t haze;                               /* 0..3 */
    uint32_t swap;                               /* 0: Cb Cr, 1: Cr Cb */
    uint32_t fx_custom;                          /* 1 when (mini,mist,keep) is not in k_fx_presets */
    uint32_t gh_custom;                          /* 1 when (grain,haze) is not in k_gh_presets */
} PlCfg;

static PlCfg g_cfg;
static int g_save_failed;

/* ---- helpers ---- */
static uint32_t lut_kind(void) { return g_nlog_active ? 1u : 0u; }

static int find_fx_preset(uint32_t mini, uint32_t mist, uint32_t keep, uint32_t *out)
{
    for (uint32_t i = 0; i < FX_PRESET_COUNT; ++i) {
        if (k_fx_presets[i].mini == mini && k_fx_presets[i].mist == mist && k_fx_presets[i].keep == keep) {
            *out = i;
            return 1;
        }
    }
    return 0;
}

static int find_gh_preset(uint32_t grain, uint32_t haze, uint32_t *out)
{
    for (uint32_t i = 0; i < GH_PRESET_COUNT; ++i) {
        if (k_gh_presets[i].grain == grain && k_gh_presets[i].haze == haze) {
            *out = i;
            return 1;
        }
    }
    return 0;
}

static int is_cube(const char *s)
{
    uint32_t n = 0;
    while (s[n]) ++n;
    if (n < 6u || s[0] == '.' || s[0] == '_') return 0;
    static const char end[] = ".cube";
    for (uint32_t i = 0; i < 5u; ++i)
        if ((s[n - 5u + i] | 0x20) != (end[i] | 0x20)) return 0;
    return 1;
}

static int name_before(const char *a, const char *b)
{
    for (;; ++a, ++b) {
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a;
        char y = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;
        if (x != y || !x) return (uint8_t)x < (uint8_t)y;
    }
}

static void list_luts(uint32_t k)
{
    fxd_keep = is_cube;
    int32_t n = fxd_list(k_lut_folder[k], FXD_FILES, g_lut_names[k], 0, PL_FILES);
    fxd_keep = 0;
    uint32_t m = 0;
    for (int32_t i = 0; i < n; ++i) {
        char t[FXD_NAME_MAX];
        for (uint32_t j = 0; j < FXD_NAME_MAX; ++j) t[j] = g_lut_names[k][i][j];
        uint32_t at = m++;
        for (; at && name_before(t, g_lut_names[k][at - 1u]); --at)
            for (uint32_t j = 0; j < FXD_NAME_MAX; ++j) g_lut_names[k][at][j] = g_lut_names[k][at - 1u][j];
        for (uint32_t j = 0; j < FXD_NAME_MAX; ++j) g_lut_names[k][at][j] = t[j];
    }
    g_lut_count[k] = m;
}

static uint32_t find_lut_index(uint32_t k, const char *line)
{
    for (uint32_t i = 0; i < g_lut_count[k]; ++i) {
        uint32_t j = 0;
        while (g_lut_names[k][i][j] && g_lut_names[k][i][j] == line[j]) ++j;
        if (!g_lut_names[k][i][j] && (line[j] == '\r' || line[j] == '\n' || !line[j]))
            return i + 1u;
    }
    return 0u;
}

static int bake_lut(const LutFile *f, uint32_t strength, uint32_t *baked)
{
    for (uint32_t cb = 0; cb < LUT_GRID; ++cb) {
        if (fxh_stopping()) return 0;
        *baked += lut_bake(&g_lut_table, f, k_lut_percent[strength], cb);
        if ((cb & 3u) == 3u) fxh_sleep(1u);
        else fxh_breathe();
    }
    return !fxh_stopping();
}

static void copy_domain(LutFile *to, const LutFile *from)
{
    for (int i = 0; i < 3; ++i) { to->lo[i] = from->lo[i]; to->hi[i] = from->hi[i]; }
}

static void read_lut_file(uint32_t k, uint32_t idx, uint32_t strength)
{
    LutFile *f = &g_lut_file;
    LutFile slice;
    lut_begin(&slice, g_scratch.load.nodes, PL_LUT_ROOM);
    char path[160], *o = fxh_put(path, k_lut_folder[k]);
    o = fxh_put(o, "\\");
    (void)fxh_put(o, g_lut_names[k][idx]);
    int fd = fxh_open(path, HOST_READ);
    if (fd < 0) { g_lut_error = 100u; return; }
    for (int retry = 0; retry <= 1; ++retry) {
        uint32_t baked = 0u;
        lut_begin(f, slice.rgb, slice.room);
        int n;
        while ((n = fxh_read(fd, g_scratch.load.buf, PL_LUT_CHUNK)) > 0 && !lut_feed(f, g_scratch.load.buf, (uint32_t)n)) {
            if (fxh_stopping()) { n = -1; break; }
            if (LUT_NODES(f->n) <= f->first + f->room || f->have - f->first + PL_LUT_CHUNK <= f->room) continue;
            if (!f->first && !retry) copy_domain(&slice, f);
            slice.n = f->n; slice.first = f->first; slice.have = f->have;
            if (!bake_lut(&slice, strength, &baked)) { n = -1; break; }
            /* Tetrahedral interpolation needs two adjacent blue planes. Retain the last complete one. */
            const uint32_t plane = f->n * f->n, next = (f->have / plane - 1u) * plane;
            for (uint32_t i = 0; i < (f->have - next) * 3u; ++i)
                f->rgb[i] = f->rgb[(next - f->first) * 3u + i];
            f->first = next;
        }
        g_lut_error = n < 0 ? 100u : lut_end(f);
        if (g_lut_error) break;
        /* Nonstandard files can override the domain after RGB data. Use their final range on one replay. */
        int changed = 0;
        if (f->first) for (int i = 0; i < 3; ++i)
            if (slice.lo[i] != f->lo[i] || slice.hi[i] != f->hi[i]) changed = 1;
        if (!changed) {
            if (!bake_lut(f, strength, &baked)) g_lut_error = 100u;
            else if (baked != LUT_NODES(LUT_GRID)) g_lut_error = LUT_TEXT;
            break;
        }
        if (retry || fxh_stopping() || fxh_seek(fd, 0) != 0) { g_lut_error = 100u; break; }
        copy_domain(&slice, f);
    }
    (void)fxh_close(fd);
    f->rgb = 0;
}

static int lut_current(void)
{
    return g_lut_ready &&
           g_lut_held.kind == lut_kind() + 1u &&
           g_lut_held.name == fxp_set[ROW_LUT] &&
           g_lut_held.strength == fxp_set[ROW_STRENGTH];
}

/* ---- config codec: "P1S<0-3>L<0-1>M<0-3>T<0-3>K<0-4>F<0-7>G<0-6>H<0-3>[C]\r\n<sdr>\r\n<nlog>\r\n" ---- */
static void pl_cfg_defaults(PlCfg *c)
{
    c->strength = 0u;
    c->nlog = 0u;
    c->mini = 0u;
    c->mist = 0u;
    c->keep = 0u;
    c->look = 0u;
    c->grain = 0u;
    c->haze = 0u;
    c->swap = 0u;
    c->fx_custom = 0u;
    c->gh_custom = 0u;
}

static int parse_tag_digit(const char *s, char tag, uint32_t max_val, uint32_t *out)
{
    if (s[0] != tag || s[1] < '0' || s[1] > '9') return 0;
    uint32_t v = (uint32_t)(s[1] - '0');
    if (v > max_val) return 0;
    *out = v;
    return 1;
}

/* Accept the complete three-line record before publishing any settings. */
static int pl_cfg_decode(const char *buf, int len, PlCfg *out, const char **line2, const char **line3)
{
    PlCfg tmp;
    pl_cfg_defaults(&tmp);
    if (line2) *line2 = 0;
    if (line3) *line3 = 0;
    if (!buf || len < 18 || buf[0] != 'P' || buf[1] != '1') return 0;
    if (!parse_tag_digit(buf + 2,  'S', 3u, &tmp.strength)) return 0;
    if (!parse_tag_digit(buf + 4,  'L', 1u, &tmp.nlog)) return 0;
    if (!parse_tag_digit(buf + 6,  'M', PFX_MINIS - 1u, &tmp.mini)) return 0;
    if (!parse_tag_digit(buf + 8,  'T', PFX_MISTS - 1u, &tmp.mist)) return 0;
    if (!parse_tag_digit(buf + 10, 'K', PFX_KEEPS - 1u, &tmp.keep)) return 0;
    if (!parse_tag_digit(buf + 12, 'F', FILM_LOOKS - 1u, &tmp.look)) return 0;
    if (!parse_tag_digit(buf + 14, 'G', FILM_GRAINS - 1u, &tmp.grain)) return 0;
    if (!parse_tag_digit(buf + 16, 'H', FILM_HAZES - 1u, &tmp.haze)) return 0;
    int pos = 18;
    if (pos < len && buf[pos] == 'C') { tmp.swap = 1u; ++pos; }
    const char *names[2];
    for (int line = 0; line < 3; ++line) {
        if (line) {
            const int start = pos;
            names[line - 1] = buf + start;
            while (pos < len && buf[pos] != '\r' && buf[pos] != '\n') {
                if (!buf[pos] || pos - start >= (int)FXD_NAME_MAX - 1) return 0;
                ++pos;
            }
        }
        if (pos < len && buf[pos] == '\r') ++pos;
        if (pos == len || buf[pos++] != '\n') return 0;
    }
    if (pos != len) return 0;
    uint32_t idx = 0;
    tmp.fx_custom = !find_fx_preset(tmp.mini, tmp.mist, tmp.keep, &idx);
    tmp.gh_custom = !find_gh_preset(tmp.grain, tmp.haze, &idx);
    *out = tmp;
    if (line2) *line2 = names[0];
    if (line3) *line3 = names[1];
    return 1;
}

static uint32_t pl_cfg_encode(char *buf, const PlCfg *c, const char *sdr_lut, const char *nlog_lut)
{
    char *o = fxh_put(buf, "P1S");
    o = fxh_num(o, c->strength & 3u);
    o = fxh_put(o, "L"); o = fxh_num(o, c->nlog ? 1u : 0u);
    o = fxh_put(o, "M"); o = fxh_num(o, c->mini);
    o = fxh_put(o, "T"); o = fxh_num(o, c->mist);
    o = fxh_put(o, "K"); o = fxh_num(o, c->keep);
    o = fxh_put(o, "F"); o = fxh_num(o, c->look);
    o = fxh_put(o, "G"); o = fxh_num(o, c->grain);
    o = fxh_put(o, "H"); o = fxh_num(o, c->haze);
    o = fxh_put(o, c->swap ? "C\r\n" : "\r\n");
    if (sdr_lut && sdr_lut[0]) o = fxh_put(o, sdr_lut);
    o = fxh_put(o, "\r\n");
    if (nlog_lut && nlog_lut[0]) o = fxh_put(o, nlog_lut);
    o = fxh_put(o, "\r\n");
    return (uint32_t)(o - buf);
}

static void sync_cfg_to_rows(void)
{
    uint32_t idx = 0u;
    fxp_set[ROW_LUT] = g_lut_chosen[lut_kind()];
    fxp_set[ROW_STRENGTH] = g_cfg.strength & 3u;
    if (find_fx_preset(g_cfg.mini, g_cfg.mist, g_cfg.keep, &idx)) {
        fxp_set[ROW_FX] = idx;
        g_cfg.fx_custom = 0u;
    } else {
        fxp_set[ROW_FX] = 0u;
        g_cfg.fx_custom = 1u;
    }
    fxp_set[ROW_LOOK] = g_cfg.look < FILM_LOOKS ? g_cfg.look : 0u;
    if (find_gh_preset(g_cfg.grain, g_cfg.haze, &idx)) {
        fxp_set[ROW_GRAIN_HAZE] = idx;
        g_cfg.gh_custom = 0u;
    } else {
        fxp_set[ROW_GRAIN_HAZE] = 0u;
        g_cfg.gh_custom = 1u;
    }
    fxp_swap = g_cfg.swap ? 1u : 0u;
}

static void load_cfg(void)
{
    char buf[256] = {0};
    pl_cfg_defaults(&g_cfg);
    g_lut_chosen[0] = g_lut_chosen[1] = 0u;
    g_nlog_want = 0u;
    list_luts(0u);
    list_luts(1u);
    int n = fxh_load(PL_CFG, buf, sizeof buf - 1u);
    const char *line2 = 0, *line3 = 0;
    if (n > 0 && pl_cfg_decode(buf, n, &g_cfg, &line2, &line3)) {
        g_nlog_want = g_cfg.nlog;
        if (line2) g_lut_chosen[0] = find_lut_index(0u, line2);
        if (line3) g_lut_chosen[1] = find_lut_index(1u, line3);
    } else {
        pl_cfg_defaults(&g_cfg);
    }
    sync_cfg_to_rows();
}

static void save_cfg(void)
{
    char buf[256];
    g_cfg.swap = fxp_swap ? 1u : 0u;
    const char *sdr = g_lut_chosen[0] ? g_lut_names[0][g_lut_chosen[0] - 1u] : 0;
    const char *nlog = g_lut_chosen[1] ? g_lut_names[1][g_lut_chosen[1] - 1u] : 0;
    uint32_t len = pl_cfg_encode(buf, &g_cfg, sdr, nlog);
    g_save_failed = fxh_save(PL_CFG, buf, len) != 0;
}

/* ---- single-read / single-write 3-stage pipeline ---- */
static uint32_t g_work_lut_on;                   /* set during work() for fetch_ahead() */

static void fetch_ahead(uint32_t first, uint32_t rows, uint32_t every, uint8_t *y, uint8_t *c)
{
    const uint32_t w = PL_PFX.im.w;
    if (!fxp_read(first, rows, every, y, c, w)) return;
    if (g_work_lut_on)
        lut_rows(&g_lut_table, y, c, w, w, w, rows, fxp_swap);
}

static int measure_haze(const FilmImage *im, int lut_on, FilmAir *air)
{
    if (!film_haze_begin(im, &g_film_tables, &PL_FILM)) return 0;
    const uint32_t w = im->w, lines = (im->h + 7u) / 8u;
    uint32_t room = (uint32_t)sizeof(PL_WINDOW) / (2u * w);
    if (room > FX_PHOTO_ROWS_MAX) room = FX_PHOTO_ROWS_MAX;
    if (!room) return 0;
    uint8_t *const c = PL_WINDOW + (uint64_t)room * w;
    for (uint32_t at = 0; at < lines; at += room) {
        const uint32_t n = lines - at < room ? lines - at : room;
        if (!fxp_read(at * 8u, n, 8u, PL_WINDOW, c, w)) return 0;
        if (lut_on)
            lut_rows(&g_lut_table, PL_WINDOW, c, w, w, w, n, fxp_swap);
        for (uint32_t i = 0; i < n; ++i)
            film_haze_row(im, &PL_FILM, (at + i) * 8u, PL_WINDOW + (uint64_t)i * w, c + (uint64_t)i * w);
    }
    return film_haze_end(im, &g_film_tables, &PL_FILM, air);
}

static uint32_t work(const FxPhotoPicture *p, uint32_t note[2])
{
    static const uint8_t side[4] = {PFX_TOP, PFX_RIGHT, PFX_LEFT, PFX_BOTTOM};
    const uint32_t w = p->width, h = p->height;
    const uint32_t is_kind = (p->flags & FX_PHOTO_LOG) ? 2u : 1u;
    const int lut_on = (g_lut_ready == is_kind) ? 1 : 0;
    const int fx_on = g_pfx_live && w >= PFX_MIN && h >= PFX_MIN && w <= PFX_MAX && h <= PFX_MAX;
    const int film_on = g_film_live && w >= 16u && h >= 16u && w <= PFX_MAX && h <= PFX_MAX;
    if (!lut_on && !fx_on && !film_on) {
        note[0] = 0u; note[1] = p->flags;
        return 0u;
    }

    uint32_t stages = 0u;
    if (lut_on) stages |= STAGE_LUT;
    if (fx_on) stages |= STAGE_FX;
    if (film_on) stages |= STAGE_FILM;

    FilmImage fim = {.w = w, .h = h, .swap = fxp_swap};
    FilmAir air = {0};
    int haze = 0;
    if (film_on && g_film_tables.haze) {
        haze = measure_haze(&fim, lut_on, &air);
        if (haze) stages |= STAGE_HAZE;
    }

#ifdef FXP_TEST_SEED
    const uint32_t seed = FXP_TEST_SEED;
#else
    const uint32_t seed = (fxh_ms() * 0x9e3779b1u + p->sequence * 2u) | 1u;
#endif

    if (fx_on) {
        /* Ring buffer path: reads each row once, applies 1) LUT -> 2) Lens FX -> 3) Film, writes back once. */
        uint32_t block = (uint32_t)sizeof(PL_WINDOW) / (6u * w);
        if (block > PL_ROW_BLOCK) block = PL_ROW_BLOCK;
        if (!block) return 0u;
        const uint32_t ring = 3u * block;
        const uint32_t spare = PL_AHEAD_BYTES / (2u * w);
        uint8_t *const c = PL_WINDOW + (uint64_t)ring * w;
        const PfxSet want = {g_pfx_live & 15u, (g_pfx_live >> 4) & 15u, (g_pfx_live >> 8) & 15u};
        const uint32_t top = (want.mini && p->posture <= 3u) ? side[p->posture] : (uint32_t)PFX_TOP;
        PfxImage pim = {
            .y = PL_WINDOW, .c = c, .y_stride = w, .c_stride = w, .w = w, .h = h, .swap = fxp_swap,
            .ring = ring, .end = ring, .fetch = fetch_ahead,
            .ahead_y = PL_AHEAD, .ahead_c = PL_AHEAD + (uint64_t)spare * w, .ahead_rows = spare
        };
        g_work_lut_on = (uint32_t)lut_on;
        note[0] = stages;
        note[1] = want.mini ? top : p->flags;
        if (!pfx_begin(&PL_PFX, &pim, &want, top) || !fxp_read(0u, ring < h ? ring : h, 1u, PL_WINDOW, c, w)) {
            g_work_lut_on = 0u;
            return 0u;
        }
        /* Stage 1 on initial ring buffer rows */
        if (lut_on) {
            const uint32_t init_rows = ring < h ? ring : h;
            for (uint32_t i = 0; i < init_rows; i += 4u) {
                if (i) fxh_breathe();
                lut_rows(&g_lut_table, PL_WINDOW + (uint64_t)i * w, c + (uint64_t)i * w,
                         w, w, w, init_rows - i < 4u ? init_rows - i : 4u, fxp_swap);
            }
        }
        for (uint32_t r = 0; r < h; r += block) {
            const uint64_t at = (uint64_t)(r % ring) * w;
            const uint32_t n = h - r < block ? h - r : block;
            const uint32_t next = r + ring;
            /* Stage 2: Lens FX in chunks of 4 rows */
            for (uint32_t i = 0; i < n; i += 4u) {
                if (i) fxh_breathe();
                pfx_rows(&PL_PFX, n - i < 4u ? n - i : 4u);
            }
            /* Stage 3: Film look / grain / haze in place on the exact same rows */
            if (film_on) {
                fim.y = PL_WINDOW + at;
                fim.c = c + at;
                fim.y_stride = fim.c_stride = w;
                fim.top = r;
                for (uint32_t i = 0; i < n; i += 4u) {
                    fxh_breathe();
                    film_rows(&fim, &g_film_tables, &PL_FILM, haze ? &air : 0, seed,
                              r + i, n - i < 4u ? n - i : 4u);
                }
            }
            /* Single write back for this block */
            if (!fxp_write(r, n, PL_WINDOW + at, c + at, w)) break;
            if (next < h) {
                const uint32_t m = h - next < block ? h - next : block;
                if (!fxp_read(next, m, 1u, PL_WINDOW + at, c + at, w)) break;
                if (lut_on) {
                    for (uint32_t i = 0; i < m; i += 4u) {
                        if (i) fxh_breathe();
                        lut_rows(&g_lut_table, PL_WINDOW + at + (uint64_t)i * w, c + at + (uint64_t)i * w,
                                 w, w, w, m - i < 4u ? m - i : 4u, fxp_swap);
                    }
                }
                pfx_have(&PL_PFX, next + m);
            }
        }
        g_work_lut_on = 0u;
    } else {
        /* Band path (no Lens FX look-ahead needed): read once -> 1) LUT -> 3) Film -> write once */
        note[0] = stages;
        note[1] = p->flags;
        for (FxpBand b = {0}; fxp_next(&b);) {
            if (lut_on) {
                lut_rows(&g_lut_table, b.y, b.c, b.stride, b.stride, w, b.rows, fxp_swap);
                if (film_on) fxh_breathe();
            }
            if (film_on) {
                fim.y = b.y;
                fim.c = b.c;
                fim.y_stride = fim.c_stride = b.stride;
                fim.top = b.first;
                film_rows(&fim, &g_film_tables, &PL_FILM, haze ? &air : 0, seed, b.first, b.rows);
            }
        }
    }
    return 1u;
}

/* ---- apply & lifecycle ---- */
static int apply(void)
{
    /* Optional N-Log probe: gracefully falls back to SDR if camera.photo.log is absent */
    if (g_nlog_want || g_nlog_active) {
        g_nlog_answer = fxp_log(g_nlog_want);
        g_nlog_active = (g_nlog_want && g_nlog_answer == FX_OK) ? 1u : 0u;
    } else {
        g_nlog_answer = FX_OK;
        g_nlog_active = 0u;
    }

    const uint32_t k = lut_kind();
    const uint32_t lut_idx = g_lut_chosen[k];
    const uint32_t strength = g_cfg.strength & 3u;
    fxp_set[ROW_LUT] = lut_idx;
    fxp_set[ROW_STRENGTH] = strength;

    const uint32_t new_pfx = g_cfg.mini | (g_cfg.mist << 4) | (g_cfg.keep << 8);
    const uint32_t new_film = (g_cfg.look || g_cfg.grain || g_cfg.haze) ? 1u : 0u;
    const int need_lut_rebuild = lut_idx && !lut_current();
    const int need_grain = g_cfg.grain && (!g_grain_made || (g_grain_made > 3u) != (g_cfg.grain > 3u));

    if (need_lut_rebuild || (g_cfg.keep && PL_PFX.keep_made != g_cfg.keep) || need_grain)
        fxp_pause();

    /* Stage 1: LUT */
    if (!lut_idx) {
        g_lut_ready = 0u;
        g_lut_error = 0u;
    } else if (need_lut_rebuild) {
        g_lut_ready = 0u;
        g_lut_error = 0u;
        g_lut_held.kind = g_lut_held.name = g_lut_held.strength = 0u;
        g_lut_file.rgb = 0;
        read_lut_file(k, lut_idx - 1u, strength);
        if (fxh_stopping()) return 1;
        if (!g_lut_error) {
            g_lut_held.kind = k + 1u;
            g_lut_held.name = lut_idx;
            g_lut_held.strength = strength;
            g_lut_ready = k + 1u;
        }
    }

    /* Stage 2: Lens FX keep-colour lookup table */
    if (g_cfg.keep) {
        while (pfx_keep(&PL_PFX, g_cfg.keep, 16u)) {
            fxh_breathe();
            if (fxh_stopping()) return 1;
        }
    }
    g_pfx_live = new_pfx;

    /* Stage 3: Film look tables & grain tile */
    if (new_film) {
        if (need_grain) {
            g_grain_made = 0u;
            film_grain_begin(&g_scratch.grain, g_cfg.grain);
            while (film_grain_rows(&PL_FILM, &g_scratch.grain, PL_GRAIN_ROWS)) {
                fxh_sleep(0u);
                if (fxh_stopping()) { g_film_live = 0u; return 1; }
            }
            g_grain_made = g_cfg.grain;
        }
        film_tables(&g_film_tables, g_cfg.look, g_cfg.grain, g_cfg.haze);
    }
    g_film_live = new_film;
    return 1;
}

static int is_on(void)
{
    return (g_lut_ready != 0u) || (g_pfx_live != 0u) || (g_film_live != 0u);
}

static const char *trouble(void)
{
    if (g_save_failed) return "状态: 设置未保存";
    if (g_nlog_want && !g_nlog_active && g_nlog_answer != FX_CAPABILITY)
        return g_nlog_answer == FX_BUSY ? "状态: N-Log 已被占用" : "状态: N-Log 未能开启";
    if (g_lut_chosen[lut_kind()] && !g_lut_error && !lut_current())
        return "状态: 读取中, 稍后再看";
    if (g_lut_error == 100u) return "状态: LUT 读取失败";
    if (g_lut_error) return "状态: 此 LUT 文件不可用";
    return 0;
}

/* ---- menu callbacks ---- */
static uint32_t row_count(uint32_t row)
{
    switch (row) {
    case ROW_LUT:        return g_lut_count[lut_kind()] + 1u;
    case ROW_STRENGTH:   return 4u;
    case ROW_FX:         return FX_PRESET_COUNT;
    case ROW_LOOK:       return FILM_LOOKS;
    case ROW_GRAIN_HAZE: return GH_PRESET_COUNT;
    default:             return 0u;
    }
}

static const char *row_label(uint32_t row)
{
    switch (row) {
    case ROW_LUT:        return g_nlog_active ? "N-Log LUT: " : "LUT: ";
    case ROW_STRENGTH:   return "强度: ";
    case ROW_FX:         return "镜头特效: ";
    case ROW_LOOK:       return "影像风格: ";
    case ROW_GRAIN_HAZE: return "噪点/通透: ";
    default:             return "";
    }
}

static const char *custom_fx_label(void)
{
    if (g_cfg.mini && g_cfg.mist && g_cfg.keep) return "微缩+柔光+留色";
    if (g_cfg.mini && g_cfg.keep) return "微缩+留色";
    if (g_cfg.mist && g_cfg.keep) return "柔光+留色";
    if (g_cfg.mini && g_cfg.mist) return "微缩+柔光";
    return "关闭";
}

static const char *row_choice(uint32_t row, uint32_t v)
{
    static const char *const k_strength[4] = {"100%", "75%", "50%", "25%"};
    static const char *const k_looks[FILM_LOOKS] = {"关闭", "沉稳", "鲜艳", "柔和", "负片", "电影", "琥珀", "黑白"};
    static char lut_title[FXD_NAME_MAX];
    switch (row) {
    case ROW_LUT: {
        const uint32_t k = lut_kind();
        if (!g_lut_count[k]) return "没有文件";
        if (!v || v > g_lut_count[k]) return "关闭";
        uint32_t n = 0u;
        for (const char *s = g_lut_names[k][v - 1u]; s[n] && n + 1u < sizeof lut_title; ++n) lut_title[n] = s[n];
        lut_title[n >= 5u ? n - 5u : 0u] = 0;
        return lut_title;
    }
    case ROW_STRENGTH:
        return k_strength[v & 3u];
    case ROW_FX:
        if (g_cfg.fx_custom) return custom_fx_label();
        return k_fx_presets[v < FX_PRESET_COUNT ? v : 0u].label;
    case ROW_LOOK:
        return k_looks[v < FILM_LOOKS ? v : 0u];
    case ROW_GRAIN_HAZE:
        if (g_cfg.gh_custom) return "噪点+通透";
        return k_gh_presets[v < GH_PRESET_COUNT ? v : 0u].label;
    default:
        return "";
    }
}

static void on_pressed(uint32_t row)
{
    switch (row) {
    case ROW_LUT:
        g_lut_chosen[lut_kind()] = fxp_set[ROW_LUT];
        g_lut_error = 0u;
        break;
    case ROW_STRENGTH:
        g_cfg.strength = fxp_set[ROW_STRENGTH] & 3u;
        break;
    case ROW_FX: {
        const FxPreset *p = &k_fx_presets[fxp_set[ROW_FX] < FX_PRESET_COUNT ? fxp_set[ROW_FX] : 0u];
        g_cfg.mini = p->mini;
        g_cfg.mist = p->mist;
        g_cfg.keep = p->keep;
        g_cfg.fx_custom = 0u;
        break;
    }
    case ROW_LOOK:
        g_cfg.look = fxp_set[ROW_LOOK] < FILM_LOOKS ? fxp_set[ROW_LOOK] : 0u;
        break;
    case ROW_GRAIN_HAZE: {
        const GhPreset *p = &k_gh_presets[fxp_set[ROW_GRAIN_HAZE] < GH_PRESET_COUNT ? fxp_set[ROW_GRAIN_HAZE] : 0u];
        g_cfg.grain = p->grain;
        g_cfg.haze = p->haze;
        g_cfg.gh_custom = 0u;
        break;
    }
    default:
        break;
    }
}

static void body(void)
{
    static const FxpModule m = {
        .version = "photo-look 0.1.1",
        .cfg = PL_CFG,
        .rows = ROW_COUNT,
        .order = FX_PHOTO_ORDER_LUT,
        .window = PL_WINDOW,
        .window_bytes = sizeof(PL_WINDOW),
        .band = 4u,
        .count = row_count,
        .label = row_label,
        .choice = row_choice,
        .on = is_on,
        .apply = apply,
        .work = work,
        .trouble = trouble,
        .load = load_cfg,
        .save = save_cfg,
        .pressed = on_pressed,
    };
    fxp_main(&m);
    if (g_nlog_active) (void)fxp_log(0u);
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const char *const k_help_zh[] = {
        "选择照片套用的 3D LUT 风格。",
        "调节当前照片风格的效果强弱。",
        "选择柔焦或镜头光效处理。",
        "选择直出照片的预设影像风格。",
        "调节噪点或通透度效果。",
        "显示照片风格与处理当前状态。"
    };
    static const char *const k_help_en[] = {
        "Pick 3D LUT photo look.",
        "Adjust look intensity.",
        "Choose lens soft-focus FX.",
        "Select photo film style.",
        "Adjust grain or haze look.",
        "Photo look engine status."
    };
    static const FxhConfig c = {
        .id = "photo_look",
        .body = body,
        .rows = ROW_COUNT + 1u,
        .status_rows = 1u << ROW_COUNT,
        .place = 0u,
        .title = "照片风格",
        .title_en = "Photo look",
        .help_zh = "套用预设色调、3D LUT 与柔焦。", .help_en = "Apply color looks & 3D LUT.",
        .gate_place = FXH_PLACE_PHOTO,
        .row_help_zh = k_help_zh, .row_help_en = k_help_en,
        .no_menu2_page = 1u,
    };
    return fxh_entry(base, &c);
}
