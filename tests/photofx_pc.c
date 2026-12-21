/* PC run of the effects core. photofx_pc IN.nv16 W H MINI MIST KEEP TOP OUT.nv16
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdio.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "photofx.h"
int main(int c, char **v)
{
    if (c != 9) return 2;
    uint32_t w = atoi(v[2]), h = atoi(v[3]);
    size_t n = (size_t)w * h;
    uint8_t *p = malloc(n * 2);
    FILE *f = fopen(v[1], "rb");
    if (!p || !f || fread(p, 1, n * 2, f) != n * 2) return 3;
    fclose(f);
    PfxWork *k = calloc(1, sizeof *k);
    PfxImage im = {p, p + n, w, w, w, h, 0};
    PfxSet s = {atoi(v[4]), atoi(v[5]), atoi(v[6])};
    clock_t t = clock();
    if (pfx_begin(k, &im, &s, atoi(v[7]))) pfx_rows(k, h);
    printf("%.0f ms, work %zu bytes\n", (clock() - t) * 1000.0 / CLOCKS_PER_SEC, sizeof *k);
    f = fopen(v[8], "wb"); fwrite(p, 1, n * 2, f); fclose(f);
    return 0;
}
