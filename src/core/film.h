/* Film look, grain and haze removal on the camera's finished picture, before it is compressed.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 * No camera code here: the same file is tested on a PC. No allocation, no library calls. */
#ifndef FILM_H
#define FILM_H
#include <stdint.h>

/* 8 bit full range picture, 4:2:2: one luma plane, one chroma plane with alternating Cb Cr (Cr Cb when swap) */
typedef struct {
    uint8_t *y, *c;
    uint32_t y_stride, c_stride, w, h;       /* w even */
    uint32_t swap;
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
    int8_t tile[2][FILM_TILE * FILM_TILE];    /* fine and coarse grain, standard deviation 32 */
    uint8_t veil[FILM_GRID_H * FILM_GRID_W], tmp[FILM_GRID_H * FILM_GRID_W];
    uint16_t gain[FILM_GRID_H * FILM_GRID_W]; /* 1/256 */
    uint32_t hist[256];
} FilmWork;

typedef struct { int32_t y, cb, cr; } FilmAir;

void film_tables(FilmTables *t, uint32_t look, uint32_t grain, uint32_t haze);
void film_work_init(FilmWork *w);             /* once: makes the grain tiles */
/* measures the haze; returns 0 when there is nothing worth removing */
int film_haze_measure(const FilmImage *im, const FilmTables *t, FilmWork *w, FilmAir *air);
/* rows first..first+count, in place; air is 0 without haze removal; seed: another one for every picture */
void film_rows(const FilmImage *im, const FilmTables *t, const FilmWork *w, const FilmAir *air, uint32_t seed,
               uint32_t first, uint32_t count);
#endif
