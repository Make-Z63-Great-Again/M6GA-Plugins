/* Checks the .cube reader and the fast LUT on the PC against the exact path, and prints the checksums the emulator
 * run must give. SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lut.h"
#include "pattern.h"
#include "madelut.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); ++bad; } } while (0)
static int bad;
static uint16_t nodes[65 * 65 * 65 * 3];
static LutTable t;
static LutFile f;
static char text[12000000];

/* a strong but smooth look: S curve, mixed channels, more colour */
static void look(double r, double g, double b, double o[3])
{
    double in[3] = {r, g, b}, m = 0.25 * r + 0.65 * g + 0.10 * b;
    for (int i = 0; i < 3; ++i) { double v = m + 1.35 * (in[i] - m); v = v < 0 ? 0 : v > 1 ? 1 : v; o[i] = 0.04 * i * (1 - v) + v * v * (3 - 2 * v) * 0.96; }
}
static size_t write_cube(int n, int kind)
{
    size_t k = (size_t)sprintf(text, "# made here\r\nTITLE \"a b\"\r\nLUT_3D_SIZE %d\r\nDOMAIN_MIN 0 0 0\r\nDOMAIN_MAX 1.0 1.0 1.0\r\n\r\n", n);
    for (int b = 0; b < n; ++b) for (int g = 0; g < n; ++g) for (int r = 0; r < n; ++r) {
        double q = n - 1, o[3] = {r / q, g / q, b / q};
        if (kind) look(r / q, g / q, b / q, o);
        k += (size_t)sprintf(text + k, r & 1 ? "%.6f %.6f %.6f\r\n" : "%.7e\t%.7e %.7e \n", o[0], o[1], o[2]);
    }
    return k;
}
static uint32_t parse(const char *s, size_t n, uint32_t room)
{
    lut_begin(&f, nodes, room);
    for (size_t at = 0, step = 1; at < n; at += step, step = step * 7 % 251 + 1)
        lut_feed(&f, (const uint8_t *)s + at, (uint32_t)(n - at < step ? n - at : step));
    return lut_end(&f);
}
static uint32_t parse_text(const char *s) { return parse(s, strlen(s), 8); }
static void bake(uint32_t p) { for (uint32_t i = 0; i < LUT_GRID; ++i) lut_bake(&t, &f, p, i); }

int main(void)
{
    const char *cube2 = "LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1";
    CHECK(parse_text(cube2) == LUT_OK && f.have == 8);
    CHECK(parse(cube2, strlen(cube2), 7) == LUT_BIG && f.n == 2);
    CHECK(parse(cube2, strlen(cube2) - 6, 8) == LUT_TEXT);
    CHECK(parse_text("LUT_1D_SIZE 2\n0 0 0\n1 1 1\n") == LUT_KIND && parse_text("") == LUT_KIND && parse_text("0 0 0\n") == LUT_KIND);
    CHECK(parse_text("LUT_3D_SIZE 66\n") == LUT_KIND && parse_text("LUT_3D_SIZE 2.5\n") == LUT_KIND && parse_text("LUT_3D_SIZE 1\n") == LUT_KIND);
    CHECK(parse_text("LUT_3D_SIZE 2\n0 0\n") == LUT_TEXT && parse_text("LUT_3D_SIZE 2\n0 0 0x\n") == LUT_TEXT && parse_text("LUT_3D_SIZE 2\n0 0 0 0\n") == LUT_TEXT);
    CHECK(parse_text("{\\rtf1}\n") == LUT_TEXT && parse("a\0b\n", 4, 8) == LUT_TEXT);
    CHECK(parse_text("LUT_3D_SIZE 2\nDOMAIN_MAX 0 0 0\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1") == LUT_TEXT);
    CHECK(parse_text("\xef\xbb\xbfLUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n1 1 1\n") == LUT_TEXT);

    static const int sizes[6] = {2, 17, 32, 33, 64, 65};
    for (int k = 0; k < 6; ++k) {                                       /* the unchanged picture stays as it is */
        CHECK(parse(text, write_cube(sizes[k], 0), 65 * 65 * 65) == LUT_OK);
        bake(100);
        uint32_t off = 0;
        for (uint32_t cb = 0; cb < 256; cb += 5) for (uint32_t cr = 0; cr < 256; cr += 3) {
            uint8_t y[256], c[256], y0[256];
            for (int i = 0; i < 256; ++i) y0[i] = y[i] = (uint8_t)i, c[i] = (uint8_t)(i & 1 ? cr : cb);
            lut_rows(&t, y, c, 256, 256, 256, 1, 0);
            for (int i = 0; i < 256; i += 2) {
                double r = i + 1.402 * (cr - 128.0), g = i - .344136 * (cb - 128.0) - .714136 * (cr - 128.0), b = i + 1.772 * (cb - 128.0);
                if (r < 0 || g < 0 || b < 0 || r > 254 || g > 254 || b > 254) continue;
                off += y[i] != y0[i] || c[i] != cb || c[i + 1] != cr;
            }
        }
        CHECK(!off);
    }
    for (int k = 1; k < 6; ++k) for (int p = 50; p <= 100; p += 50) {   /* against the exact way through RGB */
        CHECK(parse(text, write_cube(sizes[k], 1), 65 * 65 * 65) == LUT_OK);
        bake((uint32_t)p);
        double sum = 0, worst = 0; uint32_t n = 0;
        for (uint32_t cb = 1; cb < 256; cb += 3) for (uint32_t cr = 2; cr < 256; cr += 3) {
            uint8_t y[256], c[256];
            for (int i = 0; i < 256; ++i) y[i] = (uint8_t)(i & ~1), c[i] = (uint8_t)(i & 1 ? cr : cb);
            lut_rows(&t, y, c, 256, 256, 256, 1, 0);
            for (int i = 0; i < 256; i += 2) {
                float in[3] = {(float)((i + 1.402 * (cr - 128.0)) / 255), (float)((i - .344136 * (cb - 128.0) - .714136 * (cr - 128.0)) / 255),
                               (float)((i + 1.772 * (cb - 128.0)) / 255)}, o[3];
                if (in[0] < 0 || in[1] < 0 || in[2] < 0 || in[0] > 1 || in[1] > 1 || in[2] > 1) continue;
                lut_color(&f, in, o);
                for (int j = 0; j < 3; ++j) o[j] = in[j] + (o[j] - in[j]) * (float)p / 100;
                double Y = 255 * (.299 * o[0] + .587 * o[1] + .114 * o[2]), B = 128 + (255 * o[2] - Y) / 1.772, R = 128 + (255 * o[0] - Y) / 1.402;
                double e = fmax(fabs(Y - y[i]), fmax(fabs(B - c[i]), fabs(R - c[i + 1])));
                sum += e; ++n; if (e > worst) worst = e;
            }
        }
        printf("size %d, %d%%: error mean %.2f, worst %.2f of 255\n", sizes[k], p, sum / n, worst);
        CHECK(sum / n < 0.8 && worst < 4.5);
    }
    /* nothing outside the picture changes; swapped chroma only swaps the result */
    {
        uint32_t st = 700; uint8_t *a = malloc(700 * 900), *b = malloc(700 * 900);
        memset(a, 0xA5, 700 * 900);
        pattern(a + 8 * st + 8, a + 450 * st + 8, st, 640, 400);
        memcpy(b, a, 700 * 900);
        for (uint32_t r = 450; r < 850; ++r) for (uint32_t x = 8; x < 648; x += 2) { uint8_t v = b[r * st + x]; b[r * st + x] = b[r * st + x + 1]; b[r * st + x + 1] = v; }
        lut_rows(&t, a + 8 * st + 8, a + 450 * st + 8, st, st, 640, 400, 0);
        lut_rows(&t, b + 8 * st + 8, b + 450 * st + 8, st, st, 640, 400, 1);
        for (uint32_t r = 0; r < 900; ++r) for (uint32_t x = 0; x < st; ++x) {
            int col = x >= 8 && x < 648, luma = col && r >= 8 && r < 408, chroma = col && r >= 450 && r < 850;
            if (!luma && !chroma && (a[r * st + x] != 0xA5 || b[r * st + x] != 0xA5)) { CHECK(!"wrote outside"); r = 900; break; }
            if (a[r * st + x] != b[r * st + (chroma ? x ^ 1 : x)]) { CHECK(!"swap differs"); r = 900; break; }
        }
        free(a); free(b);
    }
    /* the made-up LUT and picture of the emulator check */
    {
        char *s = text; uint8_t *y = malloc(1504 * 2000), *c = y + 1504 * 1000;
        s = made_lut(s, 9);
        CHECK(parse(text, (size_t)(s - text), 33 * 33 * 33) == LUT_OK);
        for (uint32_t p = 25; p <= 100; p += 75) {
            bake(p); pattern(y, c, 1504, 1504, 1000);
            lut_rows(&t, y + 2 * 1504 + 2, c + 2 * 1504 + 2, 1504, 1504, 1500, 996, 0);
            printf("made %u%% y %016llx c %016llx\n", p, (unsigned long long)checksum(y, 1504, 1504, 1000), (unsigned long long)checksum(c, 1504, 1504, 1000));
        }
        FILE *o = fopen("MADE9.cube", "wb"); if (o) { fwrite(text, 1, (size_t)(s - text), o); fclose(o); }
        free(y);
    }
    printf(bad ? "%d checks failed\n" : "all checks passed\n", bad);
    return bad != 0;
}
