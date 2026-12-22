/* Lens effects (镜头特效) as a Fenestra native module (photofx.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Miniature, mist and one-colour effects on the finished picture, on the CPU, just before the camera compresses it
 * to JPEG. The raw file is not touched. The hook belongs to the Port ("z63.photo.finish"), which calls this module
 * after a colour conversion (LUT) and before the film look; there is no firmware address here.
 *
 * Rows on its own page (Fenestra > 外部模块 > 镜头特效; the menu font lacks 靠):
 *   "微缩: ..."  miniature      "柔光: ..."  mist      "留色: ..."  one colour      "状态: ..."
 * Saved in A:\FENESTRA\PHOTOFX.CFG (three digits, then C when the chroma order is Cr Cb).
 * Everything is off at first, and the firmware is not changed until something is switched on.
 * A:\FENESTRA\PHOTOFX.LOG lists the last pictures seen, for checking on the camera.
 */
#include <stdatomic.h>
#include "fxphoto.h"
#include "photofx.h"

static _Atomic uint32_t live;             /* the settings in use: mini | mist << 4 | keep << 8; 0: everything off */
static PfxWork *memory;

static uint32_t work(const FxZ63Photo *p, uint32_t note[2])
{
    /* which side of the stored picture is the scene's top */
    static const uint8_t side[4] = {PFX_TOP, PFX_RIGHT, PFX_LEFT, PFX_BOTTOM};
    const uint32_t t = atomic_load(&live);
    if (!t || p->width < 640u || p->height < 400u || p->width > PFX_MAX || p->height > PFX_MAX) return 0;
    PfxImage im = {p->y, p->c, p->y_stride, p->c_stride, p->width, p->height, fxp_swap};
    const PfxSet want = {t & 15u, t >> 4 & 15u, t >> 8 & 15u};
    note[0] = want.mini && p->posture <= 3u ? side[p->posture] : (uint32_t)PFX_TOP;
    if (!pfx_begin(memory, &im, &want, note[0])) return 0;
    for (uint32_t r = 0; r < p->height; r += 32u) {
        pfx_rows(memory, p->height - r < 32u ? p->height - r : 32u);
        fxp_breathe(r);
    }
    return 1;
}

/* new settings, used from the next picture on; 0 when no memory */
static int apply(void)
{
    const uint32_t v = fxp_set[0] | fxp_set[1] << 4 | fxp_set[2] << 8;
    if (v && !memory) {
        PfxWork *w = fxh_alloc(sizeof *w);
        if (!w) return 0;
        w->keep_made = 0;
        memory = w;
    }
    atomic_store(&live, v);
    return 1;
}
static int on(void) { return atomic_load(&live) != 0u; }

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
    static const FxpModule m = {.version = "lens-effects 0.2.0", .cfg = "PHOTOFX.CFG", .rows = 3u,
                                .order = FX_Z63_PHOTO_ORDER_LENS, .count = count, .label = label, .choice = choice,
                                .on = on, .apply = apply, .work = work};
    fxp_main(&m);
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    FxhConfig c = {.id = "photofx", .body = body, .rows = 4u, .title = "镜头特效",
                   .extra_names = {FXP_EXTRA_NAMES}, .extra_out = {FXP_EXTRA_OUT}};
    return fxh_start(api, exports, &c);
}
