/* Film Look (影像风格) as a portable Fenestra module (filmlook.wlm).
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Colour look, film grain and haze removal on the finished picture, on the CPU, just before the camera
 * compresses it to JPEG. The raw file is not touched. The hook belongs to the Port ("camera.photo.finish", see
 * port_photo_finish.h), which hands the picture to this module after the ones that convert colour (LUT) and imitate a
 * lens; there is no firmware address here.
 *
 * Rows on its own page (影像风格; the menu font lacks 胶 颗 粒 雾):
 *   "风格: ..."  look      "噪点: ..."  grain      "通透: ..."  haze removal      "状态: ..."
 * Saved in A:\FENESTRA\FILMLOOK.CFG (three digits, then C when the chroma order is Cr Cb).
 * Everything is off at first, and nothing is asked of the Port until something is switched on.
 * A:\FENESTRA\FILMLOOK.LOG lists the last pictures seen, for checking on the camera.
 */
#include "fxphoto.h"
#include "film.h"

static FilmTables tables __attribute__((aligned(16)));
static FilmWork memory __attribute__((aligned(16)));
#define GRAIN_ROWS 16u                   /* of 640 */
static uint32_t live, made;              /* something is switched on; the grain tiles are made */
static uint8_t window[4u * 6048u * 2u];  /* 4 rows of the camera's largest picture: one band, see fxphoto.h */

/* reads every 8th row; 1 when there is haze to remove */
static int measure(const FilmImage *im, FilmAir *air)
{
    if (!film_haze_begin(im, &tables, &memory)) return 0;
    const uint32_t w = im->w, lines = (im->h + 7u) / 8u, room = (uint32_t)sizeof window / (2u * w);
    uint8_t *const c = window + (uint64_t)room * w;
    for (uint32_t at = 0; at < lines; at += room) {
        const uint32_t n = lines - at < room ? lines - at : room;
        if (!fxp_read(at * 8u, n, 8u, window, c, w)) return 0;
        for (uint32_t i = 0; i < n; ++i) film_haze_row(im, &memory, (at + i) * 8u, window + (uint64_t)i * w, c + (uint64_t)i * w);
    }
    return film_haze_end(im, &tables, &memory, air);
}

static uint32_t work(const FxPhotoPicture *p, uint32_t note[2])
{
    if (!live || p->width < 640u || p->height < 400u || p->width > 8256u || p->height > 8256u) return 0;
    FilmImage im = {.w = p->width, .h = p->height, .swap = fxp_swap};
    FilmAir air;
    const int haze = measure(&im, &air);
    note[0] = (uint32_t)haze;
#ifdef FXP_TEST_SEED
    const uint32_t seed = FXP_TEST_SEED;
#else
    const uint32_t seed = (fxh_ms() * 0x9e3779b1u + p->sequence * 2u) | 1u;       /* other grain in every picture */
#endif
    for (FxpBand b = {0}; fxp_next(&b);) {
        im.y = b.y; im.c = b.c; im.y_stride = im.c_stride = b.stride; im.top = b.first;
        film_rows(&im, &tables, &memory, haze ? &air : 0, seed, b.first, b.rows);
    }
    return 1;
}

static int apply(void)
{
    live = fxp_set[0] || fxp_set[1] || fxp_set[2];
    if (!live) return 1;
    if (!made) {
        /* All at once this took longer than a module may run without calling the Core (100 ms): the Port stopped it. */
        static FilmGrain grain;
        film_grain_begin(&grain);
        while (film_grain_rows(&memory, &grain, GRAIN_ROWS)) {
            fxh_sleep(0u);
            if (fxh_stopping()) { live = 0u; return 1; }
        }
        made = 1u;
    }
    film_tables(&tables, fxp_set[0], fxp_set[1], fxp_set[2]);
    return 1;
}
static int on(void) { return live != 0u; }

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
    static const FxpModule m = {.version = "film-look 0.3.3", .cfg = "FILMLOOK.CFG", .rows = 3u,
                                .order = FX_PHOTO_ORDER_FILM, .window = window,
                                .window_bytes = sizeof window, .band = 4u, .count = count, .label = label, .choice = choice,
                                .on = on, .apply = apply, .work = work};
    fxp_main(&m);
}

int fenestra_module_entry(const FxModuleServices *base)
{
    static const FxhConfig c = {.id = "filmlook", .body = body, .rows = 4u, .status_rows = 1u << 3, .place = FXH_PLACE_PHOTO,
                                .title = "影像风格", .title_en = "Film look"};
    return fxh_entry(base, &c);
}
