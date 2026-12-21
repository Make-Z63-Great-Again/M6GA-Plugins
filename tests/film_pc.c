/* PC run of the film core. film_pc IN.nv16 W H LOOK GRAIN HAZE SEED OUT.nv16
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "film.h"
int main(int c, char **v)
{
    if (c != 9) return 2;
    uint32_t w = atoi(v[2]), h = atoi(v[3]);
    size_t n = (size_t)w * h;
    uint8_t *p = malloc(n * 2);
    FILE *f = fopen(v[1], "rb");
    if (!p || !f || fread(p, 1, n * 2, f) != n * 2) return 3;
    fclose(f);
    FilmTables *t = malloc(sizeof *t); FilmWork *k = malloc(sizeof *k);
    FilmAir air;
    film_tables(t, atoi(v[4]), atoi(v[5]), atoi(v[6]));
    film_work_init(k);
    FilmImage im = {p, p + n, w, w, w, h, 0};
    clock_t s = clock();
    int hz = film_haze_measure(&im, t, k, &air);
    film_rows(&im, t, k, hz ? &air : 0, atoi(v[7]), 0, h);
    printf("%.0f ms, haze %d air %d %d %d\n", (clock() - s) * 1000.0 / CLOCKS_PER_SEC, hz, hz ? air.y : 0, hz ? air.cb : 0, hz ? air.cr : 0);
    f = fopen(v[8], "wb"); fwrite(p, 1, n * 2, f); fclose(f);
    return 0;
}
