/* Checks the effects core on the PC and prints the checksums the emulator run must give.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "photofx.h"
#include "pattern.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); ++bad; } } while (0)
static int bad;
static uint8_t *area;
static PfxWork *k;
static int run(PfxImage *im, uint32_t a, uint32_t b, uint32_t c, uint32_t top, uint32_t step)
{
    PfxSet s = {a, b, c};
    if (!pfx_begin(k, im, &s, top)) return 0;
    for (uint32_t r = 0; r < im->h; r += step) pfx_rows(k, step);
    return 1;
}
int main(void)
{
    enum { ST = 3200, ROWS = 4600 };
    area = malloc((size_t)ST * ROWS * 2);
    k = malloc(sizeof *k);
    memset(k, 0x5a, sizeof *k); k->keep_made = 0;
    static const uint32_t want[5][4] = {{1, 0, 0, 0}, {2, 2, 0, 1}, {0, 3, 1, 0}, {0, 0, 4, 0}, {3, 1, 2, 3}};
    for (int i = 0; i < 5; ++i) {
        uint8_t *y = area, *c = area + 1504 * 1000;
        pattern(y, c, 1504, 1504, 1000);
        PfxImage im = {y + 2 * 1504 + 2, c + 2 * 1504 + 2, 1504, 1504, 1500, 996, 0};
        CHECK(run(&im, want[i][0], want[i][1], want[i][2], want[i][3], 32));
        printf("set %u%u%u%u y %016llx c %016llx\n", want[i][0], want[i][1], want[i][2], want[i][3],
               (unsigned long long)checksum(y, 1504, 1504, 1000), (unsigned long long)checksum(c, 1504, 1504, 1000));
    }
    /* odd sizes, every setting: nothing outside the picture changes, and the rows may come in any portions */
    static const uint32_t size[9][2] = {{256, 256}, {640, 400}, {642, 401}, {1498, 997}, {646, 1333}, {2268, 257}, {2110, 640}, {3022, 1007}, {1000, 2271}};
    uint8_t *first = malloc((size_t)ST * ROWS * 2);
    for (int s = 0; s < 9; ++s)
        for (uint32_t v = 1; v < 80; v += s < 3 ? 1 : 7) {
            uint32_t w = size[s][0], h = size[s][1], st = ST, a = v & 3u, b = v >> 2 & 3u, q = v / 16u;
            if (!v) continue;
            for (int turn = 0; turn < 2; ++turn) {
                memset(area, 0xA5, (size_t)ST * ROWS * 2);
                uint8_t *y = area + 8 * st + 8, *c = area + 4600 * st + 8;
                pattern(y, c, st, w, h);
                PfxImage im = {y, c, st, st, w, h, v & 1};
                CHECK(run(&im, a, b, q, v % 4u, turn ? 1 : 57));
                for (uint32_t r = 0; r < 2 * ROWS; ++r) for (uint32_t x = 0; x < st; ++x) {
                    int in = x >= 8 && x < 8 + w && ((r >= 8 && r < 8 + h) || (r >= 4600 && r < 4600 + h));
                    if (!in && area[r * st + x] != 0xA5) { CHECK(!"wrote outside"); r = 2 * ROWS; break; }
                }
                if (!turn) memcpy(first, area, (size_t)ST * ROWS * 2);
                else CHECK(!memcmp(first, area, (size_t)ST * ROWS * 2));
            }
        }
    /* flat greys stay flat: the miniature keeps them, the mist never darkens them and leaves white alone */
    for (uint32_t g = 0; g < 256; g += 5) {
        uint32_t w = 900, h = 700;
        for (uint32_t m = 1; m < 8; ++m) {
            memset(area, (int)g, w * h); memset(area + w * h, 128, w * h);
            PfxImage im = {area, area + w * h, w, w, w, h, 0};
            CHECK(run(&im, m & 3u, m >> 2, 1, m & 3u, 64));
            uint8_t lo = 255, hi = 0; int grey = 1;
            for (uint32_t i = 0; i < w * h; ++i) {
                if (area[i] < lo) lo = area[i];
                if (area[i] > hi) hi = area[i];
                if (area[w * h + i] != 128) grey = 0;
            }
            CHECK(grey); CHECK(hi - lo <= 1); CHECK(lo >= g);
            if (!(m >> 2)) CHECK(lo == g && hi == g);
        }
    }
    /* the band: sharp rows are untouched, far ones are blurred, on the side the settings say */
    for (uint32_t top = 0; top < 4; ++top)
        for (uint32_t m = 1; m < 4; ++m) {
            uint32_t w = 1200, h = 1200;
            for (uint32_t i = 0; i < w * h; ++i) area[i] = (uint8_t)(((i % w) ^ (i / w)) & 2u ? 200 : 50), area[w * h + i] = 128;
            PfxImage im = {area, area + w * h, w, w, w, h, 0};
            CHECK(run(&im, m, 0, 0, top, 100));
            uint32_t from_top = m == 1 ? 600 : m == 2 ? 408 : 792, keepat = top == 0 || top == 2 ? from_top : 1200 - from_top;
            for (uint32_t t = 40; t < 1200; t += 40) {
                uint8_t lo = 255, hi = 0;
                for (uint32_t i = 100; i < 1100; ++i) {
                    uint8_t v = top == 1 || top == 2 ? area[i * w + t] : area[t * w + i];
                    if (v < lo) lo = v;
                    if (v > hi) hi = v;
                }
                uint32_t d = t > keepat ? t - keepat : keepat - t;
                if (d < 90) CHECK(lo == 50 && hi == 200);
                if (d > 250) CHECK(hi - lo < 25);
            }
        }
    /* one colour stays: strong red is kept, skin, blue and green go grey; luma is not changed */
    {
        static const struct { uint8_t cb, cr; uint32_t keep; int stays; } q[] = {{100, 230, 1, 1}, {105, 150, 1, 0}, {190, 110, 1, 0},
            {190, 110, 4, 1}, {100, 230, 4, 0}, {60, 85, 3, 1}, {30, 150, 2, 1}, {105, 150, 3, 0}, {30, 150, 4, 0}};
        for (uint32_t i = 0; i < sizeof q / sizeof *q; ++i)
            for (uint32_t swap = 0; swap < 2; ++swap) {
                uint32_t w = 640, h = 400;
                memset(area, 120, w * h);
                for (uint32_t x = 0; x < w * h; ++x) area[w * h + x] = (x & 1u) ^ swap ? q[i].cr : q[i].cb;
                PfxImage im = {area, area + w * h, w, w, w, h, swap};
                CHECK(run(&im, 0, 0, q[i].keep, 0, 32));
                int b = area[w * h + 5000 + swap], r = area[w * h + 5001 - swap];
                if (q[i].stays) CHECK(abs(b - q[i].cb) <= 3 && abs(r - q[i].cr) <= 3);
                else CHECK(abs(b - 128) <= 3 && abs(r - 128) <= 3);
                CHECK(area[5000] == 120);
            }
    }
    printf(bad ? "%d checks failed\n" : "all checks passed\n", bad);
    return bad != 0;
}
