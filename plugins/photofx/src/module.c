/* Lens effects (镜头特效) as a portable Fenestra module (photofx.wlm).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Miniature, mist and one-colour effects on the finished picture, on the CPU, just before the camera compresses it
 * to JPEG. The raw file is not touched. The hook belongs to the Port ("camera.photo.finish", see port_photo_finish.h),
 * which hands the picture to this module after a colour conversion (LUT) and before the film look; there is no firmware address here.
 *
 * Rows on its own page (镜头特效; the menu font lacks 靠):
 *   "微缩: ..."  miniature      "柔光: ..."  mist      "留色: ..."  one colour      "状态: ..."
 * Saved in A:\FENESTRA\PHOTOFX.CFG (three digits, then C when the chroma order is Cr Cb).
 * Everything is off at first, and nothing is asked of the Port until something is switched on.
 * A:\FENESTRA\PHOTOFX.LOG lists the last pictures seen, for checking on the camera.
 */
#include "fxphoto.h"
#include "photofx.h"

static uint32_t live;                     /* the settings in use: mini | mist << 4 | keep << 8; 0: everything off */
static PfxWork memory __attribute__((aligned(16)));
/* Rows of the camera's largest picture (6048 wide): three blocks of 16 that go round (two of them ahead of the output),
 * and 16 for the blurs, which look up to 400 rows ahead. */
static uint8_t window[48u * 6048u * 2u], ahead[16u * 6048u * 2u];

static void fetch(uint32_t first, uint32_t rows, uint32_t every, uint8_t *y, uint8_t *c)
{
    (void)fxp_read(first, rows, every, y, c, memory.im.w);    /* after a failure nothing is written either */
}

static uint32_t work(const FxPhotoPicture *p, uint32_t note[2])
{
    /* which side of the stored picture is the scene's top */
    static const uint8_t side[4] = {PFX_TOP, PFX_RIGHT, PFX_LEFT, PFX_BOTTOM};
    const uint32_t t = live, w = p->width, h = p->height;
    if (!t || w < 640u || h < 400u || w > PFX_MAX || h > PFX_MAX) return 0;
    uint32_t block = (uint32_t)sizeof window / (6u * w);
    if (block > 16u) block = 16u;
    const uint32_t ring = 3u * block, spare = (uint32_t)sizeof ahead / (2u * w);
    uint8_t *const c = window + (uint64_t)ring * w;
    PfxImage im = {.y = window, .c = c, .y_stride = w, .c_stride = w, .w = w, .h = h, .swap = fxp_swap, .ring = ring,
                   .end = ring, .fetch = fetch, .ahead_y = ahead, .ahead_c = ahead + (uint64_t)spare * w, .ahead_rows = spare};
    const PfxSet want = {t & 15u, t >> 4 & 15u, t >> 8 & 15u};
    note[0] = want.mini && p->posture <= 3u ? side[p->posture] : (uint32_t)PFX_TOP;
    if (!pfx_begin(&memory, &im, &want, note[0]) || !fxp_read(0, ring, 1u, window, c, w)) return 0;
    for (uint32_t r = 0; r < h; r += block) {
        const uint64_t at = (uint64_t)(r % ring) * w;
        const uint32_t n = h - r < block ? h - r : block, next = r + ring;
        for (uint32_t i = 0; i < n; i += 4u) {                /* one run of the module may not take long */
            if (i) fxh_breathe();
            pfx_rows(&memory, n - i < 4u ? n - i : 4u);
        }
        if (!fxp_write(r, n, window + at, c + at, w)) break;
        if (next < h) {                                       /* the next block takes the place of the finished one */
            const uint32_t m = h - next < block ? h - next : block;
            if (!fxp_read(next, m, 1u, window + at, c + at, w)) break;
            pfx_have(&memory, next + m);
        }
    }
    return 1;
}

static int apply(void)
{
    while (pfx_keep(&memory, fxp_set[2], 16u)) {
        fxh_breathe();
        if (fxh_stopping()) return 1;
    }
    live = fxp_set[0] | fxp_set[1] << 4 | fxp_set[2] << 8;
    return 1;
}
static int on(void) { return live != 0u; }

static uint32_t count(uint32_t row) { return row == 0u ? PFX_MINIS : row == 1u ? PFX_MISTS : PFX_KEEPS; }
static const char *label(uint32_t row) { return row == 0u ? "微缩: " : row == 1u ? "柔光: " : "留色: "; }
static const char *choice(uint32_t row, uint32_t v)
{
    static const char *const mini[PFX_MINIS] = {"关闭", "中间清晰", "上方清晰", "下方清晰"};
    static const char *const mist[PFX_MISTS] = {"关闭", "弱", "中", "强"};
    static const char *const keep[PFX_KEEPS] = {"关闭", "红", "黄", "绿", "蓝"};
    return row == 0u ? mini[v] : row == 1u ? mist[v] : keep[v];
}

static void body(void)
{
    static const FxpModule m = {.version = "lens-effects 0.3.2", .cfg = "PHOTOFX.CFG", .rows = 3u,
                                .order = FX_PHOTO_ORDER_LENS, .window = window,
                                .window_bytes = sizeof window, .count = count, .label = label, .choice = choice,
                                .on = on, .apply = apply, .work = work};
    fxp_main(&m);
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "photofx", .body = body, .rows = 4u, .status_rows = 1u << 3, .place = FXH_PLACE_PHOTO,
                                .title = "镜头特效", .title_en = "Lens effects"};
    return fxh_entry(base, &c);
}
