/* Recorded sound tools (录音处理) as a Fenestra native module (recfx.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Channel choice, low cut and gain with a limiter for the sound of movies, on the CPU. The camera's recorder copies
 * every portion of sound into the input buffer of its sound processor, which makes AAC from 16 bit samples or packs
 * 32 bit words to 24 bit PCM. The two copies are hooked and the buffer is changed before the processor starts. The
 * level display and the headphones are fed before this step and do not change.
 *
 * Rows on its own page (Fenestra > 外部模块 > 录音处理):
 *   "声道: ..."      "低切: ..."      "增益: ..."      "状态: ..."
 * Saved in A:\FENESTRA\RECFX.CFG (three digits). Everything is off at first, and the firmware is not changed
 * until something is switched on. A:\FENESTRA\RECFX.LOG describes the last recordings, for checking on the camera.
 */
#include <stdatomic.h>
#include "fxhost.h"
#include "recfx.h"
#include "cave_blob.h"

#define CAVE        0x41784000UL
#define CAVE_MAGIC  (CAVE + 0x10)
#define MAGIC_WORD  0x3141365aU          /* "Z6A1" */
#define GATE_MARK   0x3130786663657236UL
#define SITE_STOCK  0xd63f0100U          /* blr x8 */
#define SITE_AAC    0x402bb9d4UL
#define SITE_PCM    0x40ca083cUL
#define AAC_MODE    0xa02e7f238UL        /* u32: 0 one 0x1000 byte portion, 2 x 16 bit, for each AAC frame */
#define PCM_MODE    0xa02fcc108UL        /* u32: 0 32 bit words to 24 bit (recording), 1..3 other ways */
#define COPY_MAIN   0x40d082c8UL         /* the movie recorder's copy function */
#define COPY_SECOND 0x40d2179cUL         /* a second recorder of the firmware with its own sound file */

static const uint32_t sites[2] = {(uint32_t)SITE_AAC, (uint32_t)SITE_PCM};
#define SITES 2u

/* one recording, for the log */
typedef struct {
    uint32_t seq, site, copy, bytes, portions, low24, bare, slow_us;
    uint32_t used;                       /* settings of the last portion */
    int32_t head[8];                     /* the first samples of the first portion with sound */
    uint64_t sum[4];                     /* mean size of every 1st..4th sample: shows the channel layout */
    uint64_t samples;
} Take;
#define TAKES 8u

static struct { _Atomic uint64_t mark, handler; } gate __attribute__((aligned(16)));
static _Atomic uint32_t active, live, takes, refused, last_ms;
static Take take[TAKES];
static struct { RfxState s; uint64_t last; Take *t; uint32_t site; } stream[2];
static _Atomic uint32_t busy[2];

static uint32_t rd32(uint64_t a) { return *(volatile const uint32_t *)(uintptr_t)a; }
static uint32_t bl_to(uint64_t from, uint64_t to) { return 0x94000000u | (uint32_t)(((to - from) >> 2) & 0x3ffffffu); }
static uint64_t ticks(void) { uint64_t c; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(c)); return c; }
static uint64_t rate(void) { uint64_t f; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f)); return f ? f : 24000000u; }

/* the copy is made by the DMA engine and the sound processor reads the memory itself: write back and drop every
   cached line before reading and after writing */
static void flush(uint64_t p, uint64_t n)
{
    uintptr_t a = (uintptr_t)p & ~(uintptr_t)63u, e = (uintptr_t)p + n;
    for (; a < e; a += 64u) __asm__ volatile("dc civac, %0" : : "r"(a) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");
}
static int memory_ok(uint64_t p, uint64_t n)
{
    return n && n <= 0x30000u && !(p & 3u) && ((p >= 0x840000000UL && p + n <= 0x900000000UL) || (p >= 0xa00000000UL && p + n <= 0xa40000000UL));
}

static void look(Take *t, const void *p, uint32_t n, int wide)
{
    uint32_t any = 0;
    for (uint32_t i = 0; i < n; ++i) {
        int32_t v = wide ? ((const int32_t *)p)[i] : ((const int16_t *)p)[i];
        any |= (uint32_t)v;
        if (i < 2048u) t->sum[i & 3u] += (uint32_t)(v < 0 ? -(int64_t)v : v);
    }
    t->samples += (n < 2048u ? n : 2048u) / 4u;
    if (any && !t->head[0] && !t->head[1] && !t->head[2] && !t->head[3])
        for (uint32_t i = 0; i < 8u && i < n; ++i) t->head[i] = wide ? ((const int32_t *)p)[i] : ((const int16_t *)p)[i];
}

#ifdef RFX_SELFTEST
#define TEST_COPY(x) ((x) == (uint64_t)(uintptr_t)test_copy)
static void test_copy(void *to, const void *from, uint32_t n) { for (uint32_t i = 0; i < n; ++i) ((uint8_t *)to)[i] = ((const uint8_t *)from)[i]; }
#else
#define TEST_COPY(x) 0
#endif

/* called by the cave on the recorder's own sound task, once for each portion */
static void on_sound(uint64_t buffer, uint32_t bytes, uint64_t copy, uint64_t back)
{
    atomic_fetch_add(&active, 1u);
    uint32_t v = atomic_load(&live), site = (uint32_t)back - 4u, w = copy == COPY_SECOND ? 1u : 0u, none = 0;
    /* the same sound processor service also plays movies: only the two recorders' copies are taken */
    if (fxh_stopping() || !v || (copy != COPY_MAIN && copy != COPY_SECOND && !TEST_COPY(copy))) goto out;
    int wide = site == (uint32_t)SITE_PCM;
    if (wide ? rd32(PCM_MODE) != 0u || (bytes & 7u) : rd32(AAC_MODE) != 0u || bytes != 0x1000u) { atomic_store(&refused, 1u); goto out; }
    if (!memory_ok(buffer, bytes)) { atomic_store(&refused, 1u); goto out; }
    if (!atomic_compare_exchange_strong(&busy[w], &none, 1u)) goto out;
    uint64_t t0 = ticks(), f = rate();
    if (!stream[w].t || stream[w].site != site || t0 - stream[w].last > f) {       /* a new recording */
        atomic_store(&last_ms, (uint32_t)(t0 * 1000u / f));                               /* before takes: no log now */
        uint32_t i = atomic_fetch_add(&takes, 1u);
        Take *n = &take[i % TAKES];
        *n = (Take){.seq = i + 1u, .site = site, .copy = (uint32_t)copy, .bytes = bytes};
        rfx_reset(&stream[w].s);
        stream[w].t = n; stream[w].site = site;
        atomic_store(&refused, 0u);
    }
    Take *t = stream[w].t;
    RfxSet set = {v & 15u, v >> 4 & 15u, v >> 8 & 15u};
    void *p = (void *)(uintptr_t)buffer;
    flush(buffer, bytes);
    look(t, p, bytes / (wide ? 4u : 2u), wide);
    if (wide) rfx_run32(&stream[w].s, &set, p, bytes / 8u);
    else rfx_run16(&stream[w].s, &set, p, bytes / 4u);
    flush(buffer, bytes);
    ++t->portions; t->used = v; t->low24 = stream[w].s.low24; t->bare = stream[w].s.bare;
    uint64_t t1 = ticks();
    uint32_t us = (uint32_t)((t1 - t0) * 1000000u / f);
    if (us > t->slow_us) t->slow_us = us;
    stream[w].last = t1;
    atomic_store(&last_ms, (uint32_t)(t1 * 1000u / f));
    atomic_store(&busy[w], 0u);
out:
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
    static const uint32_t stock = SITE_STOCK;
    int fresh = 1;
    int64_t r;
    for (uint32_t i = 0; i < 0x40u + CAVE_BLOB_LEN; i += 64) if (!line_unwritten(CAVE + i)) fresh = 0;
    if (!fresh && rd32(CAVE_MAGIC) != MAGIC_WORD) return -2000;
    for (uint32_t i = 0; i < SITES; ++i) {
        uint32_t now = rd32(sites[i]), ours = bl_to(sites[i], CAVE_RECFX_HOOK);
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
    atomic_store(&gate.handler, (uint64_t)(uintptr_t)on_sound);
    atomic_store(&gate.mark, GATE_MARK);
    for (uint32_t i = 0; i < SITES; ++i) {
        uint32_t ours = bl_to(sites[i], CAVE_RECFX_HOOK);
        if ((r = fxh_patch(sites[i], &ours, 1u, &stock)) != 0) { (void)fxh_patch_release(); atomic_store(&gate.mark, 0u); return r; }
    }
    return 0;
}

static uint32_t set[3];                  /* channel, cut, gain */
static const uint32_t limit[3] = {RFX_CHANNELS, RFX_CUTS, RFX_GAINS};

static void load(void)
{
    char b[8] = {0};
    int n = fxh_load("RECFX.CFG", b, sizeof b);
    for (int i = 0; i < 3 && i < n; ++i)
        if (b[i] >= '0' && (uint32_t)(b[i] - '0') < limit[i]) set[i] = (uint32_t)(b[i] - '0');
}
static void save(void)
{
    char b[5] = {(char)('0' + set[0]), (char)('0' + set[1]), (char)('0' + set[2]), '\r', '\n'};
    (void)fxh_save("RECFX.CFG", b, sizeof b);
}
static void apply(void) { atomic_store(&live, set[0] | set[1] << 4 | set[2] << 8); }

static int recording(void)
{
    return atomic_load(&takes) && (uint32_t)(ticks() * 1000u / rate()) - atomic_load(&last_ms) < 2000u;
}

static void show(int64_t inst)
{
    static const char *const channel[RFX_CHANNELS] = {"不变", "仅左声道", "仅右声道", "左右混合", "左右交换"};
    static const char *const cut[RFX_CUTS] = {"关闭", "80 Hz", "120 Hz", "200 Hz"};
    static const char *const gain[RFX_GAINS] = {"关闭", "+6 dB, 带限幅", "+12 dB, 带限幅", "+18 dB, 带限幅"};
    fxh_rows2(0, "声道: ", channel[set[0]]);
    fxh_rows2(1, "低切: ", cut[set[1]]);
    fxh_rows2(2, "增益: ", gain[set[2]]);
    uint32_t n = atomic_load(&takes);
    char t[96], *o = t;
    if (inst) fxh_row(3, inst == -2000 ? "状态: 已被占用, 未安装" : "状态: 安装失败");
    else if (!atomic_load(&live)) fxh_row(3, "状态: 关闭, 录音不变");
    else if (atomic_load(&refused)) fxh_row(3, "状态: 此格式不处理");
    else if (recording()) fxh_row(3, "状态: 正在处理录音");
    else if (!n) fxh_row(3, "状态: 等待录像");
    else {
        o = fxh_put(o, "状态: 已处理 "); o = fxh_num(o, n); (void)fxh_put(o, " 段录音");
        fxh_row(3, t);
    }
}

static void write_log(int64_t inst)
{
    static char b[8192];
    char *o = fxh_put(b, "RECFX 0.1.0\r\nsettings ");
    for (uint32_t i = 0; i < 3; ++i) { o = fxh_num(o, set[i]); o = fxh_put(o, " "); }
    o = fxh_put(o, "install "); o = fxh_hex(o, (uint64_t)inst, 16);
    o = fxh_put(o, " refused "); o = fxh_num(o, atomic_load(&refused));
    o = fxh_put(o, " modes "); o = fxh_num(o, rd32(AAC_MODE)); o = fxh_put(o, " "); o = fxh_num(o, rd32(PCM_MODE));
    o = fxh_put(o, "\r\n");
    uint32_t end = atomic_load(&takes), first = end > TAKES ? end - TAKES : 0;
    for (uint32_t i = first; i < end; ++i) {
        const Take *t = &take[i % TAKES];
        const struct { const char *name; uint64_t v; uint32_t hex; } f[] = {
            {"#", t->seq, 0}, {" site ", t->site, 8}, {" copy ", t->copy, 8}, {" bytes ", t->bytes, 0}, {" portions ", t->portions, 0},
            {" set ", t->used, 3}, {" low24 ", t->low24, 0}, {" bare ", t->bare, 0}, {" slowest_us ", t->slow_us, 0}};
        for (uint32_t k = 0; k < sizeof f / sizeof *f; ++k) {
            o = fxh_put(o, f[k].name);
            o = f[k].hex ? fxh_hex(o, f[k].v, f[k].hex) : fxh_num(o, f[k].v);
        }
        o = fxh_put(o, " mean");
        for (uint32_t k = 0; k < 4; ++k) { o = fxh_put(o, " "); o = fxh_num(o, t->samples ? t->sum[k] / t->samples : 0u); }
        o = fxh_put(o, " head");
        for (uint32_t k = 0; k < 8; ++k) { o = fxh_put(o, " "); o = fxh_hex(o, (uint32_t)t->head[k], 8); }
        o = fxh_put(o, "\r\n");
    }
    (void)fxh_save("RECFX.LOG", b, (uint32_t)(o - b));
}

#ifdef RFX_SELFTEST
#include "../tests/selftest.h"
#endif

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
    load();
    apply();
    int64_t inst = 0;
    int installed = 0;
    if (atomic_load(&live)) { inst = install(); installed = !inst; }
#ifdef RFX_SELFTEST
    selftest(inst);
#endif
    write_log(inst);
    show(inst);
    (void)fxh_rows_show();
    uint32_t presses[3], logged = atomic_load(&takes), was = 0, no = 0;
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
            apply();
            if (atomic_load(&live) && !installed) { inst = install(); installed = !inst; }
            save();
            show(inst);
        }
        uint32_t now = (uint32_t)recording(), r = atomic_load(&refused);
        if (now != was || r != no) { was = now; no = r; show(inst); }
        if (!now && atomic_load(&takes) != logged) { logged = atomic_load(&takes); write_log(inst); }    /* after a recording */
    }
    /* sites first, then wait for a portion already inside */
    if (installed) (void)fxh_patch_release();
    atomic_store(&gate.mark, 0u);
    do fxh_sleep(20u); while (atomic_load(&active));
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    FxhConfig c = {.id = "recfx", .body = body, .rows = 4u, .title = "录音处理"};
    return fxh_start(api, exports, &c);
}
