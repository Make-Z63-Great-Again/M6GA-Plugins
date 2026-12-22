/* Face recorder (人脸记录), first step of face registration, as a Fenestra native module (facereg.wlm), Z6III C2.01.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The firmware finds faces and gives each subject a number, but it has nothing that tells whose face it is.
 * Before a module can do that, the camera has to show what there is to work with: whether the numbers stay with a
 * person, and what the small image the camera tracks subjects in looks like. This module only reads. It changes no
 * firmware code or data and does not influence the autofocus (before it copies an image it lets the processor write
 * back and drop its cached copy of that memory, which leaves the contents as they are).
 *
 * Rows (Fenestra > 外部模块 > 人脸记录):  "记录: ..."   "保存图片: ..."   "状态: ..."
 * After OK on the first row there are five seconds to leave the menu, then one minute is recorded to
 * A:\FENESTRA\FACEREC.TXT, and with the second row on up to eight small images to FACE0.RAW .. FACE7.RAW.
 *
 * Text lines:  S time-ms frame subjects af-request af-mode af-id af-ready
 *              T subject id role kind blocked class:x,y,w,h/source ...      (x, y: centre, in image pixels)
 *              I number time-ms frame width height address      then D: the entry the image came from, as words */
#include <stdatomic.h>
#include "fxhost.h"
#include "table.h"

#define TABLE_PTR   0xa03d927e0UL        /* -> subject table */
#define RING        0xa03d927e8UL        /* count, index, then 6 entries of 0x1a0 with the frame's image descriptors */
#define AF_REQUEST  0xa03ab8a70UL        /* +0x188 kind, +0x190 mode, +0x198 subject */
#define AF_READY    0xa04b86200UL
#define IMAGE_MAX   (640u * 480u * 3u)
#define TEXT_MAX    (192u * 1024u)
#define ROOM        24576u               /* more than one look at a full table and one image entry can need */
#define SECONDS     60u
#define IMAGES      8u

static uint8_t *image;
static char *text;
static uint32_t images, save_images, state;   /* state: 0 idle, 1 about to start, 2 recording */
static const char *problem;

static uint64_t ticks(void) { uint64_t c; __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(c)); return c; }
static uint64_t rate(void) { uint64_t f; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(f)); return f ? f : 24000000u; }

/* 1 when the whole range is ordinary memory this processor may read: asks the MMU page by page, so a wrong
 * address is noticed instead of stopping the camera */
static int readable(uint64_t at, uint64_t bytes)
{
    uint64_t el;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(el));
    if (el != 4u || !at || !bytes || at + bytes < at || at + bytes > (1ull << 40)) return 0;
    for (uint64_t p = at & ~0xfffull; p < at + bytes; p += 0x1000u) {
        uint64_t par, daif;
        __asm__ volatile("mrs %1, daif; msr daifset, #3; at s1e1r, %2; isb; mrs %0, par_el1; msr daif, %1"
                         : "=&r"(par), "=&r"(daif) : "r"(p) : "memory");
        if ((par & 1u) || !(par >> 60)) return 0;            /* fault, or device memory */
    }
    return 1;
}
/* the newest complete entry of the ring: copy its tracking image, then write it to the card; 1 when saved */
static int take_image(uint32_t ms)
{
    const uint32_t i = (r32(RING + 4u) + 4u) % 6u;           /* index: the entry written next; one before the newest */
    const uint64_t e = RING + ENTRY * i, d = e + 0x128u;
    const int32_t w = rs16(d + 0x36u), h = rs16(d + 0x38u);
    const uint64_t at = r64(d + 0x50u);
    const uint32_t frame = r32(e + 8u);
    put("I "); num(images, " "); num(ms, " "); num(frame, " "); num(w, " "); num(h, " "); hex(at, 16, "\r\nD");
    for (uint32_t k = 0; k < ENTRY; k += 4u) { put(" "); hex(r32(e + 8u + k), 8, ""); }
    put("\r\n");
    if (w < 16 || h < 16 || w > 640 || h > 480) return 0;
    const uint32_t bytes = (uint32_t)w * (uint32_t)h * 3u;
    if (!readable(at, bytes)) { put("I not readable\r\n"); return 0; }
    for (uint64_t a = at & ~63ull; a < at + bytes; a += 64u) __asm__ volatile("dc civac, %0" : : "r"(a) : "memory");
    __asm__ volatile("dsb sy" : : : "memory");
    for (uint32_t k = 0; k < bytes; ++k) image[k] = *(volatile const uint8_t *)(uintptr_t)(at + k);
    if (r32(e + 8u) != frame) put("I overwritten while copying\r\n");
    char name[16], *o = fxh_put(name, "FACE");
    o = fxh_num(o, images); (void)fxh_put(o, ".RAW");
    if (fxh_save(name, image, bytes)) { put("I not saved\r\n"); return 0; }
    return 1;
}

static void show(void)
{
    char t[96], *o = t;
    fxh_rows2(0, "记录: ", state ? "进行中" : "关闭");
    fxh_rows2(1, "保存图片: ", save_images ? "开启" : "关闭");
    if (problem) fxh_row(2, problem);
    else if (state) fxh_row(2, "状态: 请返回拍摄画面");
    else if (!table_samples) fxh_row(2, "状态: 等待开始");
    else {
        o = fxh_put(o, "状态: 已记录, 最多 "); o = fxh_num(o, table_most); o = fxh_put(o, " 个主体, 图片 "); (void)fxh_num(o, images);
        fxh_row(2, t);
    }
}

static void record(void)
{
    problem = 0; images = 0;
    if (!text && !(text = fxh_alloc(TEXT_MAX))) problem = "状态: 内存不足";
    else if (save_images && !image && !(image = fxh_alloc(IMAGE_MAX))) problem = "状态: 内存不足";
    if (problem) return;
    table_begin(text, TEXT_MAX);
    state = 1; show();
    for (uint32_t i = 0; i < 50u && !fxh_stopping(); ++i) fxh_sleep(100u);
    state = 2;
    put("face-register 0.1.0\r\n");
    const uint64_t t0 = ticks(), f = rate();
    uint32_t next_image = 0, waited = 0;
    while (!fxh_stopping()) {
        const uint32_t ms = (uint32_t)((ticks() - t0) * 1000u / f);
        if (ms >= SECONDS * 1000u || table_used + ROOM > TEXT_MAX) break;
        uint64_t table = readable(TABLE_PTR, 8u + 8u + 6u * ENTRY) ? r64(TABLE_PTR) : 0;
        if (!readable(table, TABLE_BYTES) || !readable(AF_REQUEST, 0x1a0u) || !readable(AF_READY, 1u)) ++waited;
        else {
            const uint32_t faces = table_sample(table, RING, AF_REQUEST, AF_READY, ms);
            if (faces && save_images && images < IMAGES && ms >= next_image) { images += (uint32_t)take_image(ms); next_image = ms + 5000u; }
        }
        fxh_sleep(200u);
    }
    if (waited) { put("no table "); num(waited, " times\r\n"); }
    if (!table_samples) problem = "状态: 没有识别数据";
    if (fxh_save("FACEREC.TXT", text, table_used)) problem = "状态: 保存失败";
    state = 0;
}

static void body(void)
{
    if (!fxh_wait_ui(180000u)) return;
#ifdef FACE_SELFTEST
    save_images = 1; record();
#endif
    show();
    (void)fxh_rows_show();
    uint32_t p0 = fxh_presses(0), p1 = fxh_presses(1);
    while (!fxh_stopping()) {
        fxh_sleep(100u);
        const uint32_t a = fxh_presses(0), b = fxh_presses(1);
        if (b != p1) { save_images = (save_images + b - p1) & 1u; p1 = b; show(); }
        if (a != p0) { record(); p0 = fxh_presses(0); show(); }
    }
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    FxhConfig c = {.id = "facereg", .body = body, .rows = 3u, .title = "人脸记录"};
    return fxh_start(api, exports, &c);
}
