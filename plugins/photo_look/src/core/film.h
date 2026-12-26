/* Film look, grain and haze removal on the camera's finished picture, before it is compressed.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 * No camera code here: the same file is tested on a PC. No allocation, no library calls. */
#ifndef FILM_H
#define FILM_H
#include <stdint.h>

/* 8 bit full range picture, 4:2:2: one luma plane, one chroma plane with alternating Cb Cr (Cr Cb when swap) */
typedef struct {
    uint8_t *y, *c;
    uint32_t y_stride, c_stride, w, h;       /* w even */
    uint32_t swap;
    uint32_t top;                            /* picture row that y and c point to: 0, or the first row of a band */
} FilmImage;

enum { FILM_LOOKS = 8, FILM_GRAINS = 7, FILM_HAZES = 4 };     /* 0 is off in each */

#define FILM_N 17u                           /* nodes per axis, 16 apart (the last one stands for 256) */
typedef struct {
    int16_t node[FILM_N][FILM_N][FILM_N][4];  /* [cr][cb][y] -> dy, cb, cr in 1/32, 0 */
    uint8_t tone[256];                        /* luma of a grey */
    uint8_t amp[256];                         /* grain strength by luma, 1/16 steps of the unit grain */
    uint32_t look, grain, haze;
} FilmTables;

#define FILM_TILE 320u                       /* 256 start positions + a 64 pixel block */
#define FILM_GRID_W 100u
#define FILM_GRID_H 100u
typedef struct {
    int8_t tile[FILM_TILE * FILM_TILE];       /* selected grain size, standard deviation 32 */
    uint8_t veil[FILM_GRID_H * FILM_GRID_W];
    /* Haze measurement, smoothing, then per-cell gains run in that order. */
    union {
        struct {
            uint32_t hist[256];
            int32_t light[256][3];
            uint32_t least[FILM_GRID_W], sum[FILM_GRID_W], n[FILM_GRID_W];
        };
        uint8_t tmp[FILM_GRID_H * FILM_GRID_W];
        uint16_t gain[FILM_GRID_H * FILM_GRID_W]; /* 1/256 */
    };
} FilmWork;

typedef struct { int32_t y, cb, cr; } FilmAir;

void film_tables(FilmTables *t, uint32_t look, uint32_t grain, uint32_t haze);
/* Makes the requested grain tile. A module may run only for a limited time before it has to call the Core, so it makes
 * them a few rows at a time: begin, then rows until the answer is 0. film_work_init does it all at once, for tests. */
typedef struct { uint32_t next, coarse; float scale; int32_t kernel[7][7]; int16_t noise[7][FILM_TILE + 6u]; } FilmGrain;
void film_grain_begin(FilmGrain *g, uint32_t grain);
int film_grain_rows(FilmWork *w, FilmGrain *g, uint32_t rows);
void film_work_init(FilmWork *w, uint32_t grain);
/* measures the haze; returns 0 when there is nothing worth removing */
int film_haze_measure(const FilmImage *im, const FilmTables *t, FilmWork *w, FilmAir *air);
/* the same for a picture that is not in memory as a whole: begin (0: nothing to measure), then every 8th row from 0 on,
 * then end; im: only w, h and swap are used */
int film_haze_begin(const FilmImage *im, const FilmTables *t, FilmWork *w);
void film_haze_row(const FilmImage *im, FilmWork *w, uint32_t y, const uint8_t *yr, const uint8_t *cr);
int film_haze_end(const FilmImage *im, const FilmTables *t, FilmWork *w, FilmAir *air);
/* rows first..first+count, in place; air is 0 without haze removal; seed: another one for every picture */
void film_rows(const FilmImage *im, const FilmTables *t, const FilmWork *w, const FilmAir *air, uint32_t seed,
               uint32_t first, uint32_t count);
#endif
