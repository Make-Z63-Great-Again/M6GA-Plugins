/* Photo LUT as a portable Fenestra module: a .cube LUT on finished JPEGs, and N-Log development of photos.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Both hooks belong to the Port ("camera.photo.finish", "camera.photo.log", see port_photo_finish.h); there is no
 * firmware address here. LUTs for ordinary photos are in A:\FENESTRA\LUTS, LUTs that expect N-Log in LUTS\NLOG. */
#include "fxphoto.h"
#include "fxdir.h"
#include "lut.h"

#define CFG "PHOTOLUT.CFG"
#define FILES 48u
#define WINDOW (32u * 6048u * 2u)             /* 32 rows of the camera's largest picture */
enum { ROW_LUT, ROW_STRENGTH, ROW_LOG };
static const char *const folder[2] = {"A:\\FENESTRA\\LUTS", "A:\\FENESTRA\\LUTS\\NLOG"};
static const uint32_t percent[4] = {100u, 75u, 50u, 25u};

static char names[2][FILES][FXD_NAME_MAX];       /* [0] ordinary photos, [1] N-Log */
static uint32_t count[2], chosen[2];             /* chosen: 0 none, else name + 1 */
static LutTable table __attribute__((aligned(16)));
/* the file's nodes; picture rows use the end of the same memory, which only files above 59 steps reach */
static uint16_t nodes[LUT_NODES(LUT_SIZE_MAX) * 3u] __attribute__((aligned(16)));
#define ROWS_AT ((uint8_t *)nodes + ((sizeof nodes - WINDOW) & ~(size_t)15u))
static LutFile file;
/* what the table holds: 0 nothing (being rebuilt), 1 for ordinary photos, 2 for N-Log ones */
static uint32_t ready;
static struct { uint32_t kind, name, strength, seen; } held;
static uint32_t read_error;
static FxResult log_answer;

static uint32_t logged(void) { return fxp_set[ROW_LOG] ? 1u : 0u; }

static uint32_t work(const FxPhotoPicture *p, uint32_t note[2])
{
    const uint32_t is = p->flags & FX_PHOTO_LOG ? 2u : 1u;
    note[0] = ready; note[1] = is;
    if (ready != is) return 0;                   /* HLG, or a photo from just before the switch */
    for (FxpBand b = {0}; fxp_next(&b);) lut_rows(&table, b.y, b.c, b.stride, b.stride, p->width, b.rows, fxp_swap);
    return 1;
}

/* ---- the files ---- */
static int is_cube(const char *s)
{
    uint32_t n = 0;
    while (s[n]) ++n;
    if (n < 6u || s[0] == '.' || s[0] == '_') return 0;       /* also the shadow files some computers leave */
    static const char end[] = ".cube";
    for (uint32_t i = 0; i < 5u; ++i) if ((s[n - 5u + i] | 0x20) != (end[i] | 0x20)) return 0;
    return 1;
}
static int before(const char *a, const char *b)
{
    for (;; ++a, ++b) {
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a, y = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;
        if (x != y || !x) return (uint8_t)x < (uint8_t)y;
    }
}
static void list(uint32_t k)
{
    fxd_keep = is_cube;                                       /* other files do not use up the places */
    int32_t n = fxd_list(folder[k], FXD_FILES, names[k], 0, FILES);
    fxd_keep = 0;
    uint32_t m = 0;
    for (int32_t i = 0; i < n; ++i) {
        char t[FXD_NAME_MAX];
        for (uint32_t j = 0; j < FXD_NAME_MAX; ++j) t[j] = names[k][i][j];
        uint32_t at = m++;                                    /* in order of the alphabet */
        for (; at && before(t, names[k][at - 1u]); --at)
            for (uint32_t j = 0; j < FXD_NAME_MAX; ++j) names[k][at][j] = names[k][at - 1u][j];
        for (uint32_t j = 0; j < FXD_NAME_MAX; ++j) names[k][at][j] = t[j];
    }
    count[k] = m;
}

static void read_lut(uint32_t k, uint32_t name)               /* read_error says how it went */
{
    static uint8_t b[4096];
    char path[160], *o = fxh_put(path, folder[k]);
    o = fxh_put(o, "\\"); (void)fxh_put(o, names[k][name]);
    lut_begin(&file, nodes, LUT_NODES(LUT_SIZE_MAX));
    int fd = fxh_open(path, HOST_READ), n;
    if (fd < 0) { read_error = 100u; return; }
    while ((n = fxh_read(fd, b, sizeof b)) > 0 && !lut_feed(&file, b, (uint32_t)n))
        if (fxh_stopping()) { n = -1; break; }
    (void)fxh_close(fd);
    read_error = n < 0 ? 100u : lut_end(&file);
}
/* the nodes of the held file are still there */
static int nodes_held(void) { return (uint8_t *)(nodes + LUT_NODES(file.n) * 3u) <= ROWS_AT || held.seen == fxp_seen(); }

/* 1 when the table holds what the rows ask for */
static int current(void)
{
    return ready && held.kind == logged() + 1u && held.name == fxp_set[ROW_LUT] && held.strength == fxp_set[ROW_STRENGTH];
}

static uint32_t logging;                                      /* the Port has N-Log on for us */
static int apply(void)
{
    const uint32_t k = logged(), name = fxp_set[ROW_LUT], strength = fxp_set[ROW_STRENGTH];
    if (k || logging) {
        log_answer = fxp_log(k);
        logging = k && log_answer == FX_OK;
    } else log_answer = FX_OK;
    if (name && current()) return 1;
    fxp_pause();                                              /* photos pass untouched until the table is made */
    ready = 0u;
    read_error = 0;
    if (!name) return 1;
    if (held.kind != k + 1u || held.name != name || !nodes_held()) read_lut(k, name - 1u);
    held.kind = 0;
    if (read_error) return 1;
    for (uint32_t cb = 0; cb < LUT_GRID; ++cb) {
        if (fxh_stopping()) return 1;
        lut_bake(&table, &file, percent[strength], cb);
        if ((cb & 3u) == 3u) fxh_sleep(1u); else fxh_breathe();
    }
    held.kind = k + 1u; held.name = name; held.strength = strength; held.seen = fxp_seen();
    ready = k + 1u;
    return 1;
}

/* ---- the page ---- */
static uint32_t choices(uint32_t row) { return row == ROW_LUT ? count[logged()] + 1u : row == ROW_STRENGTH ? 4u : 2u; }
static const char *label(uint32_t row)
{
    return row == ROW_LUT ? (logged() ? "N-Log LUT: " : "照片 LUT: ") : row == ROW_STRENGTH ? "强度: " : "N-Log 拍摄: ";
}
static const char *choice(uint32_t row, uint32_t v)
{
    static const char *const strength[4] = {"100%", "75%", "50%", "25%"};
    static char t[FXD_NAME_MAX];
    if (row == ROW_STRENGTH) return strength[v & 3u];
    if (row == ROW_LOG) return v ? "开启" : "关闭";
    if (!count[logged()]) return "没有文件";
    if (!v) return "关闭";
    uint32_t n = 0;
    for (const char *s = names[logged()][v - 1u]; s[n]; ++n) t[n] = s[n];
    t[n - 5u] = 0;                                            /* without ".cube" */
    return t;
}
static int on(void) { return ready != 0u; }
static const char *trouble(void)
{
    if (logged() && log_answer != FX_OK)
        return log_answer == FX_BUSY ? "状态: N-Log 已被占用" : log_answer == FX_CAPABILITY ? "状态: 无 N-Log 服务" : "状态: N-Log 未能开启";
    /* a long file is still being read */
    if (fxp_set[ROW_LUT] && !read_error && !current()) return "状态: 读取中, 稍后再看";
    if (read_error == 100u) return "状态: LUT 读取失败";
    if (read_error) return "状态: 此 LUT 文件不可用";
    if (logged() && !fxp_set[ROW_LUT]) return "状态: N-Log, 无 LUT";
    return 0;
}
static void pressed(uint32_t row)
{
    if (row == ROW_LOG) fxp_set[ROW_LUT] = chosen[logged()];   /* each kind of photo keeps its own LUT */
    else if (row == ROW_LUT) chosen[logged()] = fxp_set[ROW_LUT];
    read_error = 0;
}

/* ---- settings: "S<strength>L<log>[C]", then the two file names ---- */
static void load(void)
{
    char b[256] = {0};
    int n = fxh_load(CFG, b, sizeof b - 1u);
    list(0); list(1);
    if (n < 4 || b[0] != 'S' || b[2] != 'L') return;
    if (b[1] >= '0' && b[1] <= '3') fxp_set[ROW_STRENGTH] = (uint32_t)(b[1] - '0');
    fxp_set[ROW_LOG] = b[3] == '1';
    fxp_swap = b[4] == 'C';
    const char *s = b;
    for (uint32_t k = 0; k < 2u; ++k) {
        while (*s && *s != '\n') ++s;
        if (*s) ++s;
        for (uint32_t i = 0; i < count[k]; ++i) {
            uint32_t j = 0;
            while (names[k][i][j] && names[k][i][j] == s[j]) ++j;
            if (!names[k][i][j] && (s[j] == '\r' || s[j] == '\n' || !s[j])) chosen[k] = i + 1u;
        }
    }
    fxp_set[ROW_LUT] = chosen[logged()];
}
static void save(void)
{
    char b[256], *o = fxh_put(b, "S");
    o = fxh_num(o, fxp_set[ROW_STRENGTH]); o = fxh_put(o, "L"); o = fxh_num(o, logged());
    o = fxh_put(o, fxp_swap ? "C\r\n" : "\r\n");
    for (uint32_t k = 0; k < 2u; ++k) { if (chosen[k]) o = fxh_put(o, names[k][chosen[k] - 1u]); o = fxh_put(o, "\r\n"); }
    (void)fxh_save(CFG, b, (uint32_t)(o - b));
}

static void body(void)
{
    static const FxpModule m = {
        .version = "photo-lut 0.2.3", .rows = 3u, .order = FX_PHOTO_ORDER_LUT, .window = ROWS_AT,
        .window_bytes = WINDOW, .band = 4u, .count = choices, .label = label, .choice = choice, .on = on, .apply = apply, .work = work,
        .trouble = trouble, .load = load, .save = save, .pressed = pressed};
    fxp_main(&m);
    if (logging) (void)fxp_log(0u);
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "photolut", .body = body, .rows = 4u, .status_rows = 1u << 3, .place = FXH_PLACE_PHOTO,
                                .title = "照片 LUT", .title_en = "Photo LUT"};
    return fxh_entry(base, &c);
}
