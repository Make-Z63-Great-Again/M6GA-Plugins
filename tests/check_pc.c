/* Checks the film core on the PC and prints the checksums the emulator run must give.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "film.h"
#include "pattern.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); ++bad; } } while (0)
static int bad;
static uint8_t *area;
static FilmTables t; static FilmWork k;
static void run(FilmImage *im, uint32_t a, uint32_t b, uint32_t c, uint32_t seed)
{
    FilmAir air;
    film_tables(&t, a, b, c);
    int hz = film_haze_measure(im, &t, &k, &air);
    for (uint32_t r = 0; r < im->h; r += 32) film_rows(im, &t, &k, hz ? &air : 0, seed, r, im->h - r < 32 ? im->h - r : 32);
}
int main(void)
{
    area = malloc(3200 * 4000);
    film_work_init(&k);
    double sd[2] = {0}, mean[2] = {0};
    for (int i = 0; i < 2; ++i) {
        for (uint32_t j = 0; j < FILM_TILE * FILM_TILE; ++j) { mean[i] += k.tile[i][j]; sd[i] += (double)k.tile[i][j] * k.tile[i][j]; }
        mean[i] /= FILM_TILE * FILM_TILE; sd[i] = sd[i] / (FILM_TILE * FILM_TILE);
        CHECK(mean[i] > -0.6 && mean[i] < 0.6); CHECK(sd[i] > 28 * 28 && sd[i] < 36 * 36);
    }
    static const uint32_t want[4][3] = {{4, 5, 2}, {7, 3, 0}, {1, 0, 0}, {0, 0, 3}};
    for (int i = 0; i < 4; ++i) {
        uint8_t *y = area, *c = area + 1504 * 1000;
        pattern(y, c, 1504, 1504, 1000);
        FilmImage im = {y + 2 * 1504 + 2, c + 2 * 1504 + 2, 1504, 1504, 1500, 996, 0};
        run(&im, want[i][0], want[i][1], want[i][2], 9);
        printf("set %u y %016llx c %016llx\n", want[i][0] * 100 + want[i][1] * 10 + want[i][2],
               (unsigned long long)checksum(y, 1504, 1504, 1000), (unsigned long long)checksum(c, 1504, 1504, 1000));
    }
    /* nothing outside the picture changes; odd sizes and every setting stay inside the buffers */
    static const uint32_t size[6][2] = {{640, 400}, {642, 401}, {1498, 997}, {646, 1333}, {2110, 640}, {3022, 1007}};
    for (int s = 0; s < 6; ++s)
        for (uint32_t a = 0; a < FILM_LOOKS; ++a) {
            uint32_t w = size[s][0], h = size[s][1], st = 3200;
            memset(area, 0xA5, 3200 * 4000);
            uint8_t *y = area + 8 * st + 8, *c = area + 2000 * st + 8;
            pattern(y, c, st, w, h);
            FilmImage im = {y, c, st, st, w, h, a & 1};
            run(&im, a, a % FILM_GRAINS, a % FILM_HAZES, a * 77 + 1);
            for (uint32_t r = 0; r < 4000; ++r) for (uint32_t x = 0; x < st; ++x) {
                int in = x >= 8 && x < 8 + w && ((r >= 8 && r < 8 + h) || (r >= 2000 && r < 2000 + h));
                if (!in && area[r * st + x] != 0xA5) { CHECK(!"wrote outside"); r = 4000; break; }
            }
        }
    /* greys stay in order and black and white stay at the ends; every colour is close to its neighbours */
    for (uint32_t a = 1; a < FILM_LOOKS; ++a) {
        film_tables(&t, a, 0, 0);
        for (int i = 1; i < 256; ++i) CHECK(t.tone[i] >= t.tone[i - 1]);
        CHECK(t.tone[0] <= 12 && t.tone[255] >= 243);
        for (uint32_t cr = 40; cr < 216; cr += 3) for (uint32_t cb = 40; cb < 216; cb += 3) {
            uint8_t y[256], c[256];
            for (int i = 0; i < 256; ++i) y[i] = (uint8_t)i, c[i] = (uint8_t)(i & 1 ? cr : cb);
            for (int i = 0; i < 256; i += 2) y[i + 1] = y[i];
            FilmImage im = {y, c, 256, 256, 256, 1, 0};
            film_rows(&im, &t, &k, 0, 1, 0, 1);
            for (int i = 2; i < 256; i += 2) CHECK(abs(y[i] - y[i - 2]) <= 14 && abs(c[i] - c[i - 2]) <= 14 && abs(c[i + 1] - c[i - 1]) <= 14);
        }
    }
    /* swapping the chroma order only swaps the result */
    {
        uint8_t *y = area, *c = area + 1504 * 1000, *y2 = c + 1504 * 1000, *c2 = y2 + 1504 * 1000;
        pattern(y, c, 1504, 1504, 1000); pattern(y2, c2, 1504, 1504, 1000);
        for (uint32_t i = 0; i < 1504 * 1000; i += 2) { uint8_t v = c2[i]; c2[i] = c2[i + 1]; c2[i + 1] = v; }
        FilmImage a = {y, c, 1504, 1504, 1504, 1000, 0}, b = {y2, c2, 1504, 1504, 1504, 1000, 1};
        run(&a, 6, 2, 3, 5); run(&b, 6, 2, 3, 5);
        CHECK(!memcmp(y, y2, 1504 * 1000));
        uint32_t diff = 0;
        for (uint32_t i = 0; i < 1504 * 1000; i += 2) diff += c[i] != c2[i + 1] || c[i + 1] != c2[i];
        CHECK(!diff);
    }
    printf(bad ? "%d checks failed\n" : "all checks passed\n", bad);
    return bad != 0;
}
