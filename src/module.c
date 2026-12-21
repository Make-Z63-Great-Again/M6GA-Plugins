/* Film Look (影像风格) as a Fenestra native module (filmlook.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Colour look, film grain and haze removal on the finished picture, on the CPU, just before the camera
 * compresses it to JPEG. The raw file is not touched. The five hook sites are the last steps of the
 * camera's photo pipeline; each has one BL to the function that fills in the picture's descriptor.
 *
 * Rows on its own page (Fenestra > 外部模块 > 影像风格; the menu font lacks 胶 颗 粒 雾):
 *   "风格: ..."  look      "噪点: ..."  grain      "通透: ..."  haze removal      "状态: ..."
 * Saved in A:\FENESTRA\FILMLOOK.CFG (three digits, then C when the chroma order is Cr Cb).
 * Everything is off at first, and the firmware is not changed until something is switched on.
 * A:\FENESTRA\FILMLOOK.LOG lists the last pictures seen, for checking on the camera.
 */
#include <stdatomic.h>
#include "fxhost.h"
#include "film.h"
#include "cave_blob.h"

#define CAVE        0x41782000UL
#define CAVE_MAGIC  (CAVE + 0x10)
#define CAVE_GATE   (CAVE + 0x18)
#define MAGIC_WORD  0x3146365aU          /* "Z6F1" */
#define GATE_MARK   0x31306d6c69663636UL
#define DESCRIBE    0x41057aecUL

static const uint32_t sites[5] = {0x40e8b7d4u, 0x40e8d73cu, 0x40e8dc18u, 0x40e8e92cu, 0x40e95770u};
#define SITES 5u

/* the picture's descriptor as the firmware fills it in */
typedef struct {
    uint32_t type, format;               /* format 0: 8 bit 4:2:2, luma and chroma planes; 3: packed 12 bit */
    uint16_t y_stride, c_stride, w, h;
    uint16_t in_w, in_h, in_x, in_y;     /* the part inside black borders */
    uint64_t y, c;
} Desc;
_Static_assert(sizeof(Desc) == 0x28, "descriptor");

enum { SHOT_DONE = 1, SHOT_FORMAT, SHOT_SIZE, SHOT_MEMORY, SHOT_BUSY };
typedef struct {
    Desc d;
    uint32_t site, result, ms, haze, cb, cr, luma, seq;
} Shot;
#define SHOTS 16u

static struct { _Atomic uint64_t mark, handler; } gate __attribute__((aligned(16)));
static _Atomic uint32_t active, lock, seen, done, last_ms;
static FilmTables *tables[2];
static FilmTables *_Atomic live;         /* 0: everything off */
static FilmWork *work;
static uint32_t swap_order;
static Shot shots[SHOTS];

static uint32_t rd32(uint64_t a) { return *(volatile const uint32_t *)(uintptr_t)a; }
static uint32_t bl_to(uint64_t from, uint64_t to) { return 0x94000000u | (uint32_t)(((to - from) >> 2) & 0x3ffffffu); }
static uint64_t ticks(void) { uint64_t c; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(c)); return c; }
static uint64_t rate(void) { uint64_t f; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f)); return f ? f : 24000000u; }

/* the hardware wrote these rows, or is about to read them: write back and drop every cached line */
static void flush(const uint8_t *p, uint64_t n)
{
    uintptr_t a = (uintptr_t)p & ~(uintptr_t)63u, e = (uintptr_t)p + n;
    for (; a < e; a += 64u) __asm__ volatile("dc civac, %0" : : "r"(a) : "memory");
}
static void barrier(void) { __asm__ volatile("dsb sy" : : : "memory"); }

/* picture memory: the two cached windows of the camera's memory map */
static int memory_ok(uint64_t p, uint64_t n)
{
    return p && n < 0x10000000u && ((p >= 0x840000000UL && p + n <= 0x900000000UL) || (p >= 0xa19800000UL && p + n <= 0xa40000000UL));
}

static uint32_t process(const Desc *d, Shot *s)
{
    if (d->type != 1u || d->format != 0u) return SHOT_FORMAT;
    if (d->w < 640u || d->h < 400u || d->w > 8256u || d->h > 8256u || d->y_stride < d->w || d->c_stride < d->w) return SHOT_SIZE;
    uint32_t x = 0, y = 0, w = d->w, h = d->h;
    if (d->in_w && d->in_h) {
        if (d->in_x + d->in_w > w || d->in_y + d->in_h > h) return SHOT_SIZE;
        x = d->in_x & ~1u; y = d->in_y; w = d->in_w; h = d->in_h;
    }
    w &= ~1u;
    if (w < 640u || h < 400u) return SHOT_SIZE;
    if (!memory_ok(d->y, (uint64_t)d->y_stride * d->h) || !memory_ok(d->c, (uint64_t)d->c_stride * d->h)) return SHOT_MEMORY;
    /* one picture at a time: the haze map is shared */
    uint32_t free = 0;
    for (uint32_t i = 0; !atomic_compare_exchange_strong(&lock, &free, 1u); ++i, free = 0) {
        if (i >= 1500u) return SHOT_BUSY;
        fxh_sleep(2u);
    }
    uint32_t result = SHOT_DONE;
    const FilmTables *t = atomic_load(&live);
    if (t) {
        uint64_t t0 = ticks();
        FilmImage im = {(uint8_t *)(uintptr_t)d->y + (uint64_t)y * d->y_stride + x,
                        (uint8_t *)(uintptr_t)d->c + (uint64_t)y * d->c_stride + x, d->y_stride, d->c_stride, w, h, swap_order};
        for (uint32_t r = 0; r < h; ++r) {
            flush(im.y + (uint64_t)r * im.y_stride, w);
            flush(im.c + (uint64_t)r * im.c_stride, w);
        }
        barrier();
        uint64_t sum[3] = {0}, n = 0;                        /* mean colour before: shows the chroma order */
        for (uint32_t r = 0; r < h; r += 64u)
            for (uint32_t i = 0; i + 1u < w; i += 64u, ++n) {
                sum[0] += im.y[(uint64_t)r * im.y_stride + i];
                sum[1] += im.c[(uint64_t)r * im.c_stride + i];
                sum[2] += im.c[(uint64_t)r * im.c_stride + i + 1u];
            }
        s->luma = (uint32_t)(sum[0] * 10u / n); s->cb = (uint32_t)(sum[1] * 10u / n); s->cr = (uint32_t)(sum[2] * 10u / n);
        FilmAir air;
        s->haze = (uint32_t)film_haze_measure(&im, t, work, &air);
        uint32_t seed = (uint32_t)t0 | 1u;
#ifdef FILM_SELFTEST
        seed = 9u;
#endif
        for (uint32_t r = 0; r < h; r += 32u) {
            uint32_t k = h - r < 32u ? h - r : 32u;
            film_rows(&im, t, work, s->haze ? &air : 0, seed, r, k);
            for (uint32_t i = r; i < r + k; ++i) {
                flush(im.y + (uint64_t)i * im.y_stride, w);
                flush(im.c + (uint64_t)i * im.c_stride, w);
            }
            if ((r & 127u) == 96u) fxh_sleep(1u);            /* let the other tasks of this core run */
        }
        barrier();
        s->ms = (uint32_t)((ticks() - t0) * 1000u / rate());
        atomic_store(&last_ms, s->ms);
        atomic_fetch_add(&done, 1u);
    } else result = 0;
    atomic_store(&lock, 0u);
    return result;
}

/* called by the cave on the camera's own photo task */
static void on_picture(const Desc *d, uint64_t site)
{
    atomic_fetch_add(&active, 1u);
    if (!fxh_stopping() && atomic_load(&live) && d) {
        uint32_t i = atomic_fetch_add(&seen, 1u);
        Shot *s = &shots[i % SHOTS];
        *s = (Shot){.d = *d, .site = (uint32_t)site - 4u, .seq = i + 1u};
        Desc copy = *d;
        s->result = process(&copy, s);
    }
    atomic_fetch_sub(&active, 1u);
}

/* never-written memory, one 64-byte line: all zero (QEMU) or the camera's power-on DRAM (0xFF with a
   few cleared bits) */
static int line_unwritten(uint64_t at)
{
    uint32_t cleared = 0, nonzero = 0;
    for (uint32_t i = 0; i < 64; ++i) {
        uint8_t v = *(volatile const uint8_t *)(uintptr_t)(at + i);
        if (v) nonzero = 1;
        for (uint8_t m = (uint8_t)~v; m; m &= (uint8_t)(m - 1)) ++cleared;
    }
    return !nonzero || cleared <= 96;
}

static int64_t patch_bytes(uint64_t at, const uint8_t *p, uint32_t n)
{
    while (n) {
        uint32_t room = 64u - (uint32_t)(at & 63u), k = n < room ? n : room, w[16];
        for (uint32_t i = 0; i < k / 4u; ++i)
            w[i] = (uint32_t)p[4 * i] | (uint32_t)p[4 * i + 1] << 8 | (uint32_t)p[4 * i + 2] << 16 | (uint32_t)p[4 * i + 3] << 24;
        int64_t r = fxh_patch(at, w, k / 4u, 0);
        if (r) return r;
        at += k; p += k; n -= k;
    }
    return 0;
}

/* 0 installed, else why not: -2000 a site or the page holds something else, -1000 the page did not take */
static int64_t install(void)
{
    int fresh = 1;
    int64_t r;
    for (uint32_t i = 0; i < 0x40u + CAVE_BLOB_LEN; i += 64) if (!line_unwritten(CAVE + i)) fresh = 0;
    if (!fresh && rd32(CAVE_MAGIC) != MAGIC_WORD) return -2000;
    for (uint32_t i = 0; i < SITES; ++i) {
        uint32_t now = rd32(sites[i]), stock = bl_to(sites[i], DESCRIBE), ours = bl_to(sites[i], CAVE_FILM_HOOK);
        if (now != stock && now != ours) return -2000;
        if (now == ours && (r = fxh_patch(sites[i], &stock, 1u, &ours)) != 0) return r;
    }
    uint8_t head[64] = {0};
    uint64_t g = (uint64_t)(uintptr_t)&gate;
    for (uint32_t i = 0; i < 4; ++i) head[0x10 + i] = (uint8_t)(MAGIC_WORD >> (8 * i));
    for (uint32_t i = 0; i < 8; ++i) head[0x18 + i] = (uint8_t)(g >> (8 * i));
    if ((r = patch_bytes(CAVE, head, sizeof head)) != 0) return r;
    if ((r = patch_bytes(CAVE_BLOB_AT, cave_blob, CAVE_BLOB_LEN)) != 0) return r;
    for (uint32_t i = 0; i < CAVE_BLOB_LEN; ++i)
        if (*(volatile const uint8_t *)(uintptr_t)(CAVE_BLOB_AT + i) != cave_blob[i]) return -1000;
    atomic_store(&gate.handler, (uint64_t)(uintptr_t)on_picture);
    atomic_store(&gate.mark, GATE_MARK);
    for (uint32_t i = 0; i < SITES; ++i) {
        uint32_t stock = bl_to(sites[i], DESCRIBE), ours = bl_to(sites[i], CAVE_FILM_HOOK);
        if ((r = fxh_patch(sites[i], &ours, 1u, &stock)) != 0) { (void)fxh_patch_release(); return r; }
    }
    return 0;
}

static uint32_t set[3];                  /* look, grain, haze */
static const uint32_t limit[3] = {FILM_LOOKS, FILM_GRAINS, FILM_HAZES};

static void load(void)
{
    char b[8] = {0};
    int n = fxh_load("FILMLOOK.CFG", b, sizeof b);
    for (int i = 0; i < 3 && i < n; ++i)
        if (b[i] >= '0' && (uint32_t)(b[i] - '0') < limit[i]) set[i] = (uint32_t)(b[i] - '0');
    swap_order = n > 3 && b[3] == 'C';
}
static void save(void)
{
    char b[8]; uint32_t n = 0;
    for (; n < 3; ++n) b[n] = (char)('0' + set[n]);
    if (swap_order) b[n++] = 'C';
    b[n++] = '\r'; b[n++] = '\n';
    (void)fxh_save("FILMLOOK.CFG", b, n);
}

/* new settings: built beside the ones in use, then swapped in; 0 when no memory */
static int apply(void)
{
    if (!set[0] && !set[1] && !set[2]) { atomic_store(&live, 0); return 1; }
    if (!work) {
        FilmWork *w = fxh_alloc(sizeof *w);
        if (!w) return 0;
        film_work_init(w);
        work = w;
    }
    FilmTables *now = atomic_load(&live);
    uint32_t k = now == tables[0] ? 1u : 0u;
    if (!tables[k] && !(tables[k] = fxh_alloc(sizeof(FilmTables)))) return 0;
    while (atomic_load(&active) && !fxh_stopping()) fxh_sleep(10u);    /* a picture may still read the spare set */
    film_tables(tables[k], set[0], set[1], set[2]);
    atomic_store(&live, tables[k]);
    return 1;
}

static void show(int memory, int64_t inst)
{
    static const char *const look[FILM_LOOKS] = {"关闭", "沉稳", "鲜艳", "柔和", "负片", "电影", "琥珀", "黑白"};
    static const char *const grain[FILM_GRAINS] = {"关闭", "弱, 细", "中, 细", "强, 细", "弱, 粗", "中, 粗", "强, 粗"};
    static const char *const haze[FILM_HAZES] = {"关闭", "弱", "中", "强"};
    fxh_rows2(0, "风格: ", look[set[0]]);
    fxh_rows2(1, "噪点: ", grain[set[1]]);
    fxh_rows2(2, "通透: ", haze[set[2]]);
    uint32_t n = atomic_load(&done), ms = atomic_load(&last_ms);
    char t[96], *o = t;
    if (inst) fxh_row(3, inst == -2000 ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (!memory) fxh_row(3, "状态: 内存不足");
    else if (!atomic_load(&live)) fxh_row(3, "状态: 关闭, 照片不变");
    else if (!n) fxh_row(3, atomic_load(&seen) ? "状态: 此格式不处理" : "状态: 等待拍摄");
    else {
        o = fxh_put(o, "状态: 已处理 "); o = fxh_num(o, n); o = fxh_put(o, " 张, 每张 ");
        o = fxh_num(o, ms / 1000u); o = fxh_put(o, "."); o = fxh_num(o, ms / 100u % 10u); (void)fxh_put(o, " 秒");
        fxh_row(3, t);
    }
}

static void write_log(int64_t inst)
{
    static char b[8192];
    char *o = fxh_put(b, "FILMLOOK 0.1.0\r\nsettings ");
    for (uint32_t i = 0; i < 3; ++i) { o = fxh_num(o, set[i]); o = fxh_put(o, " "); }
    o = fxh_put(o, "install "); o = fxh_hex(o, (uint64_t)inst, 16);
    o = fxh_put(o, " seen "); o = fxh_num(o, atomic_load(&seen));
    o = fxh_put(o, " done "); o = fxh_num(o, atomic_load(&done)); o = fxh_put(o, "\r\n");
    uint32_t end = atomic_load(&seen), first = end > SHOTS ? end - SHOTS : 0;
    for (uint32_t i = first; i < end; ++i) {
        const Shot *s = &shots[i % SHOTS];
        const Desc *d = &s->d;
        const struct { const char *name; uint64_t v; uint32_t hex; } f[] = {
            {"#", s->seq, 0}, {" site ", s->site, 8}, {" result ", s->result, 0}, {" ms ", s->ms, 0}, {" type ", d->type, 0},
            {" format ", d->format, 0}, {" stride ", d->y_stride, 0}, {"/", d->c_stride, 0}, {" size ", d->w, 0}, {"x", d->h, 0},
            {" in ", d->in_w, 0}, {"x", d->in_h, 0}, {"+", d->in_x, 0}, {"+", d->in_y, 0}, {" y ", d->y, 10}, {" c ", d->c, 10},
            {" mean10 ", s->luma, 0}, {" ", s->cb, 0}, {" ", s->cr, 0}, {" haze ", s->haze, 0}};
        for (uint32_t k = 0; k < sizeof f / sizeof *f; ++k) {
            o = fxh_put(o, f[k].name);
            o = f[k].hex ? fxh_hex(o, f[k].v, f[k].hex) : fxh_num(o, f[k].v);
        }
        o = fxh_put(o, "\r\n");
    }
    (void)fxh_save("FILMLOOK.LOG", b, (uint32_t)(o - b));
}

#ifdef FILM_SELFTEST
#include "../tests/selftest.h"
#endif

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    load();
    int installed = 0, memory = apply();
    int64_t inst = 0;
    if (atomic_load(&live)) { inst = install(); installed = !inst; }
#ifdef FILM_SELFTEST
    selftest(inst);
#endif
    write_log(inst);
    show(memory, inst);
    (void)fxh_rows_show();
    uint32_t presses[3], shown = 0, logged = 0, quiet = 0;
    for (uint32_t i = 0; i < 3; ++i) presses[i] = fxh_presses(i);
    while (!fxh_stopping()) {
        fxh_sleep(100u);
        uint32_t changed = 0;
        for (uint32_t i = 0; i < 3; ++i) {
            uint32_t p = fxh_presses(i), n = p - presses[i];
            if (!n) continue;
            presses[i] = p;
            set[i] = (set[i] + n) % limit[i];
            changed = 1;
        }
        if (changed) {
            show(memory, inst);                              /* the new choice at once, then the work */
            memory = apply();
            if (atomic_load(&live) && !installed) { inst = install(); installed = !inst; }
            save();
            show(memory, inst);
        }
        uint32_t s = atomic_load(&seen);
        if (s != shown || atomic_load(&active)) { quiet = 0; if (s != shown) show(memory, inst); shown = s; }
        else if (quiet < 30u && ++quiet == 30u) {            /* three seconds after the last picture */
            show(memory, inst);
            if (s != logged) { write_log(inst); logged = s; }
        }
    }
    /* sites first, then wait for pictures already inside */
    if (installed) (void)fxh_patch_release();
    atomic_store(&gate.mark, 0u);
    for (uint32_t i = 0; i < 400u && atomic_load(&active); ++i) fxh_sleep(10u);
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    FxhConfig c = {.id = "filmlook", .body = body, .rows = 4u, .title = "影像风格"};
    return fxh_start(api, exports, &c);
}
