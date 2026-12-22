/* Film Look (影像风格) as a Fenestra native module (filmlook.wlm), Nikon Z6III C2.01.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Colour look, film grain and haze removal on the finished picture, on the CPU, just before the camera
 * compresses it to JPEG. The raw file is not touched. The hook belongs to the Port ("z63.photo.finish"), which
 * calls this module after the ones that convert colour (LUT) and imitate a lens; there is no firmware address here.
 *
 * Rows on its own page (Fenestra > 外部模块 > 影像风格; the menu font lacks 胶 颗 粒 雾):
 *   "风格: ..."  look      "噪点: ..."  grain      "通透: ..."  haze removal      "状态: ..."
 * Saved in A:\FENESTRA\FILMLOOK.CFG (three digits, then C when the chroma order is Cr Cb).
 * Everything is off at first, and the firmware is not changed until something is switched on.
 * A:\FENESTRA\FILMLOOK.LOG lists the last pictures seen, for checking on the camera.
 */
#include <stdatomic.h>
#include "fxphoto.h"
#include "film.h"

static FilmTables *tables[2];
static FilmTables *_Atomic live;         /* 0: everything off */
static FilmWork *memory;

static uint32_t work(const FxZ63Photo *p, uint32_t note[2])
{
    const FilmTables *t = atomic_load(&live);
    if (!t || p->width < 640u || p->height < 400u || p->width > 8256u || p->height > 8256u) return 0;
    FilmImage im = {p->y, p->c, p->y_stride, p->c_stride, p->width, p->height, fxp_swap};
    FilmAir air;
    const int haze = film_haze_measure(&im, t, memory, &air);
    note[0] = (uint32_t)haze;
#ifdef FXP_SELFTEST
    const uint32_t seed = 9u;
#else
    uint64_t now;
    __asm__ volatile("mrs %0, cntvct_el0" : "=r"(now));
    const uint32_t seed = (uint32_t)now | 1u;                /* other grain in every picture */
#endif
    for (uint32_t r = 0; r < p->height; r += 32u) {
        film_rows(&im, t, memory, haze ? &air : 0, seed, r, p->height - r < 32u ? p->height - r : 32u);
        fxp_breathe(r);
    }
    return 1;
}

/* new settings: built beside the ones in use, then swapped in; 0 when no memory */
static int apply(void)
{
    if (!fxp_set[0] && !fxp_set[1] && !fxp_set[2]) { atomic_store(&live, 0); return 1; }
    if (!memory) {
        FilmWork *w = fxh_alloc(sizeof *w);
        if (!w) return 0;
        film_work_init(w);
        memory = w;
    }
    const uint32_t k = atomic_load(&live) == tables[0] ? 1u : 0u;
    if (!tables[k] && !(tables[k] = fxh_alloc(sizeof(FilmTables)))) return 0;
    fxp_wait();                                              /* a picture may still read the spare set */
    film_tables(tables[k], fxp_set[0], fxp_set[1], fxp_set[2]);
    atomic_store(&live, tables[k]);
    return 1;
}
static int on(void) { return atomic_load(&live) != 0; }

static uint32_t count(uint32_t row) { return row == 0u ? FILM_LOOKS : row == 1u ? FILM_GRAINS : FILM_HAZES; }
static const char *label(uint32_t row) { return row == 0u ? "风格: " : row == 1u ? "噪点: " : "通透: "; }
static const char *choice(uint32_t row, uint32_t v)
{
    static const char *const look[FILM_LOOKS] = {"关闭", "沉稳", "鲜艳", "柔和", "负片", "电影", "琥珀", "黑白"};
    static const char *const grain[FILM_GRAINS] = {"关闭", "弱, 细", "中, 细", "强, 细", "弱, 粗", "中, 粗", "强, 粗"};
    static const char *const haze[FILM_HAZES] = {"关闭", "弱", "中", "强"};
    return row == 0u ? look[v] : row == 1u ? grain[v] : haze[v];
}

static void body(void)
{
    static const FxpModule m = {.version = "film-look 0.2.0", .cfg = "FILMLOOK.CFG", .rows = 3u,
                                .order = FX_Z63_PHOTO_ORDER_FILM, .count = count, .label = label, .choice = choice,
                                .on = on, .apply = apply, .work = work};
    fxp_main(&m);
}

int fenestra_native_entry(const FxNativeBootstrap *api, FxNativeExports *exports)
{
    FxhConfig c = {.id = "filmlook", .body = body, .rows = 4u, .title = "影像风格",
                   .extra_names = {FXP_EXTRA_NAMES}, .extra_out = {FXP_EXTRA_OUT}};
    return fxh_start(api, exports, &c);
}
