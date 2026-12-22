/* Photo LUT for the Nikon Z6III C2.01: a .cube LUT on finished JPEGs, and N-Log development of photos.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Both hooks belong to the Port ("z63.photo.finish", "z63.photo.log"); this module holds no firmware address of
 * its own for them. LUTs for ordinary photos are in A:\FENESTRA\LUTS, LUTs that expect N-Log in LUTS\NLOG. */
#include <stdatomic.h>
#include "fxphoto.h"
#include "fxdir.h"
#include "lut.h"

#define CFG "PHOTOLUT.CFG"
#define FILES 48u
enum { ROW_LUT, ROW_STRENGTH, ROW_LOG };
static const char *const folder[2] = {"A:\\FENESTRA\\LUTS", "A:\\FENESTRA\\LUTS\\NLOG"};
static const uint32_t percent[4] = {100u, 75u, 50u, 25u};

static char names[2][FILES][FXD_NAME_MAX];       /* [0] ordinary photos, [1] N-Log */
static uint32_t count[2], chosen[2];             /* chosen: 0 none, else name + 1 */
static LutTable *table;
static uint16_t *nodes; static uint32_t room;
static LutFile file;
/* what the table holds: 0 nothing (being rebuilt), 1 for ordinary photos, 2 for N-Log ones */
static _Atomic uint32_t ready;
static struct { uint32_t kind, name, strength; } held;
static uint32_t read_error;
static int64_t log_answer;

static uint32_t logged(void) { return fxp_set[ROW_LOG] ? 1u : 0u; }

static uint32_t work(const FxZ63Photo *p, uint32_t note[2])
{
    const uint32_t kind = atomic_load(&ready), is = p->flags & FX_Z63_PHOTO_LOG ? 2u : 1u;
    note[0] = kind; note[1] = is;
    if (kind != is) return 0;                    /* HLG, or a photo from just before the switch */
    for (uint32_t r = 0; r < p->height; r += 32u) {
        const uint32_t n = p->height - r < 32u ? p->height - r : 32u;
        lut_rows(table, p->y + (uint64_t)r * p->y_stride, p->c + (uint64_t)r * p->c_stride, p->y_stride, p->c_stride,
                 p->width, n, fxp_swap);
        fxp_breathe(r);
    }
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

/* 0 no memory, 1 done (read_error says how) */
static int read_lut(uint32_t k, uint32_t name)
{
    char path[160], *o = fxh_put(path, folder[k]);
    o = fxh_put(o, "\\"); (void)fxh_put(o, names[k][name]);
    uint32_t want = 33u;
    for (;;) {
        if (room < LUT_NODES(want)) {
            uint16_t *p = fxh_alloc(LUT_NODES(want) * 6u);
            if (!p) return 0;
            nodes = p; room = LUT_NODES(want);
        }
        lut_begin(&file, nodes, room);
        int fd = fxh_open(path, HOST_READ);
        if (fd < 0) { read_error = 100u; return 1; }
        uint8_t b[256];
        int n;
        uint32_t turns = 0;
        while ((n = fxh_read(fd, b, sizeof b)) > 0 && !lut_feed(&file, b, (uint32_t)n)) {
            if (!(++turns & 255u)) fxh_sleep(1u);             /* every 64 KiB */
            if (fxh_stopping()) { n = -1; break; }
        }
        (void)fxh_close(fd);
        read_error = n < 0 ? 100u : lut_end(&file);
        if (read_error != LUT_BIG || want == LUT_SIZE_MAX) return 1;
        want = LUT_SIZE_MAX;
    }
}

/* 1 when the table holds what the rows ask for */
static int current(void)
{
    return atomic_load(&ready) && held.kind == logged() + 1u && held.name == fxp_set[ROW_LUT] && held.strength == fxp_set[ROW_STRENGTH];
}

static int apply(void)
{
    const uint32_t k = logged(), name = fxp_set[ROW_LUT], strength = fxp_set[ROW_STRENGTH];
    log_answer = 0;
    if (fxp_log) log_answer = ((int64_t (*)(uint64_t, uint64_t))fxp_log)(fxh_owner(), k);
    if (name && current()) return 1;
    atomic_store(&ready, 0u);
    fxp_wait();                                               /* a picture may still use the table */
    read_error = 0;
    if (!name) return 1;
    if (!table && !(table = fxh_alloc(sizeof *table))) return 0;
    int memory = held.kind == k + 1u && held.name == name ? 1 : read_lut(k, name - 1u);
    held.kind = 0;
    if (!memory || read_error) return memory;
    for (uint32_t cb = 0; cb < LUT_GRID; ++cb) {
        if (fxh_stopping()) return 1;
        lut_bake(table, &file, percent[strength], cb);
        if ((cb & 3u) == 3u) fxh_sleep(1u);
    }
    held.kind = k + 1u; held.name = name; held.strength = strength;
    atomic_store(&ready, k + 1u);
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
static int on(void) { return atomic_load(&ready) != 0u; }
static const char *trouble(void)
{
    if (logged() && log_answer) return log_answer == FX_BUSY ? "状态: N-Log 已被占用" : "状态: N-Log 未能开启";
    /* the page is drawn once per press; a long file is still being read then */
    if (fxp_set[ROW_LUT] && !read_error && !current()) return "状态: 读取中, 重进本页查看";
    if (read_error == 100u) return "状态: LUT 读取失败";
    if (read_error) return "状态: 此 LUT 文件不可用";
    if (logged() && !fxp_set[ROW_LUT]) return "状态: 照片为 N-Log, 无 LUT";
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

#ifdef FXP_SELFTEST
#include "../tests/selftest.h"
#else
#define selftest 0
#endif
static void body(void)
{
    static const FxpModule m = {
        .version = "photo-lut 0.1.0", .rows = 3u, .order = FX_Z63_PHOTO_ORDER_LUT, .count = choices, .label = label,
        .choice = choice, .on = on, .apply = apply, .work = work, .trouble = trouble, .load = load, .save = save,
        .pressed = pressed, .started = selftest};
    fxp_main(&m);
    if (fxp_log) (void)((int64_t (*)(uint64_t, uint64_t))fxp_log)(fxh_owner(), 0u);
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    FxhConfig c = {.id = "photolut", .body = body, .rows = 4u, .title = "照片 LUT",
                   .extra_names = {FXP_EXTRA_NAMES}, .extra_out = {FXP_EXTRA_OUT}};
    return fxh_start(api, exports, &c);
}
