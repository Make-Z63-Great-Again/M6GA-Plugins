/* Checks the sound core on the PC and prints the checksums the emulator run must give.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recfx.h"
#include "tone.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); ++bad; } } while (0)
#define N 48000u
static int bad;
static int16_t a[2 * N], b[2 * N];
static int32_t w[2 * N];
static double level(const int16_t *p, uint32_t c, uint32_t from) { double s = 0; for (uint32_t i = from; i < N; ++i) s += (double)p[2 * i + c] * p[2 * i + c]; return sqrt(s / (N - from)); }
static void sine(double f, double amp) { for (uint32_t i = 0; i < N; ++i) { a[2 * i] = (int16_t)lrint(amp * 32767 * sin(6.283185307179586 * f * i / 48000)); a[2 * i + 1] = (int16_t)(a[2 * i] / 2); } }
static void run(RfxSet s, uint32_t step) { RfxState t = {0}; rfx_reset(&t); memcpy(b, a, sizeof a); for (uint32_t i = 0; i < N; i += step) rfx_run16(&t, &s, b + 2 * i, N - i < step ? N - i : step); }
int main(void)
{
    static const RfxSet want[5] = {{1, 0, 0}, {3, 1, 0}, {0, 3, 2}, {4, 2, 3}, {2, 0, 1}};
    for (int i = 0; i < 5; ++i) {
        RfxState t = {0}; rfx_reset(&t);
        tone16(b, 8192); for (int k = 0; k < 8; ++k) rfx_run16(&t, &want[i], b + 2048 * k, 1024);
        uint64_t x = sum_bytes(b, 32768);
        rfx_reset(&t); tone32(w, 8192); rfx_run32(&t, &want[i], w, 8192);
        printf("set %u%u%u 16 %016llx 32 %016llx\n", want[i].channel, want[i].cut, want[i].gain, (unsigned long long)x, (unsigned long long)sum_bytes(w, 65536));
    }
    /* channels */
    for (uint32_t i = 0; i < 2 * N; ++i) a[i] = (int16_t)(i * 7919u);
    run((RfxSet){0, 0, 0}, 1024); CHECK(!memcmp(a, b, sizeof a));
    run((RfxSet){1, 0, 0}, 1024); for (uint32_t i = 0; i < N; ++i) if (b[2 * i] != a[2 * i] || b[2 * i + 1] != a[2 * i]) { CHECK(!"left"); break; }
    run((RfxSet){2, 0, 0}, 1000); for (uint32_t i = 0; i < N; ++i) if (b[2 * i] != a[2 * i + 1] || b[2 * i + 1] != a[2 * i + 1]) { CHECK(!"right"); break; }
    run((RfxSet){3, 0, 0}, 1024); for (uint32_t i = 0; i < N; ++i) if (abs(2 * b[2 * i] - a[2 * i] - a[2 * i + 1]) > 1 || b[2 * i] != b[2 * i + 1]) { CHECK(!"mix"); break; }
    run((RfxSet){4, 0, 0}, 77); for (uint32_t i = 0; i < N; ++i) if (b[2 * i] != a[2 * i + 1] || b[2 * i + 1] != a[2 * i]) { CHECK(!"swap"); break; }
    /* low cut: -3 dB at its frequency, 24 dB per octave below, nothing taken from the voice */
    static const double hz[4] = {0, 80, 120, 200};
    for (uint32_t c = 1; c < 4; ++c) {
        static const double at[4] = {0.5, 1, 4, 20}, db[4] = {-24.1, -3.01, 0, 0}, tol[4] = {0.5, 0.15, 0.05, 0.05};
        for (int k = 0; k < 4; ++k) {
            sine(hz[c] * at[k], 0.5); run((RfxSet){0, c, 0}, 1024);
            double g = 20 * log10(level(b, 0, N / 2) / level(a, 0, N / 2));
            if (fabs(g - db[k]) > tol[k]) { printf("cut %u at %.0f Hz: %.2f dB\n", c, hz[c] * at[k], g); ++bad; }
        }
        for (uint32_t i = 0; i < 2 * N; ++i) a[i] = 9000;                     /* a constant offset goes away */
        run((RfxSet){0, c, 0}, 1024); CHECK(abs(b[2 * N - 2]) <= 1);
    }
    /* gain: exact while quiet, never over the limit when loud, both sides alike */
    static const double g[4] = {1, 1.99526, 3.98107, 7.94328};
    for (uint32_t k = 1; k < 4; ++k) {
        sine(1000, 0.05); run((RfxSet){0, 0, k}, 1024); CHECK(fabs(level(b, 0, 0) / level(a, 0, 0) / g[k] - 1) < 0.002);
        sine(1000, 1.0); run((RfxSet){0, 0, k}, 1024);
        int m = 0; for (uint32_t i = 200; i < 2 * N; ++i) if (abs(b[i]) > m) m = abs(b[i]);
        CHECK(m <= 31800 && m > 27000); CHECK(fabs(level(b, 0, 4800) / level(b, 1, 4800) - 2) < 0.02);
        /* a steady loud tone is turned down, not cut off: little distortion */
        double re = 0, im = 0, all = 0; for (uint32_t i = 24000; i < N; ++i) { double p = 6.283185307179586 * i / 48; re += b[2 * i] * sin(p); im += b[2 * i] * cos(p); all += (double)b[2 * i] * b[2 * i]; }
        double tone = (re * re + im * im) * 2 / 24000; CHECK((all - tone) / all < 0.0004);
    }
    /* portions of any size give the same sound (without the limiter, whose steps follow the portions) */
    for (uint32_t i = 0; i < 2 * N; ++i) a[i] = (int16_t)((i * 2654435761u) >> 18);
    static int16_t one[2 * N]; run((RfxSet){3, 2, 0}, 1024); memcpy(one, b, sizeof b); run((RfxSet){3, 2, 0}, 333); CHECK(!memcmp(one, b, sizeof b));
    /* the four ways 24 bits can sit in 32: the same sound comes out of each */
    for (uint32_t loud = 0; loud < 2; ++loud) {
        static int32_t ref[2 * N];
        for (int way = 0; way < 4; ++way) {
            RfxState t = {0}; rfx_reset(&t); RfxSet s = {3, 2, loud ? 2 : 0};
            for (uint32_t i = 0; i < 2 * N; ++i) {
                double q = i < 9600 ? 0.0004 : loud ? 0.7 : 0.1;               /* starts below the 8 bit mark */
                int32_t v = (int32_t)lrint(q * 8388607 * sin(6.283185307179586 * (300 + 100 * (i & 1u)) * (i >> 1) / 48000));
                w[i] = way == 0 ? (int32_t)((uint32_t)v << 8) : way == 1 ? v : way == 2 ? (int32_t)((uint32_t)v & 0xffffffu) : (int32_t)((uint32_t)v << 8 | (i * 37u & 0xffu));
            }
            for (uint32_t i = 0; i < N; i += 1024) rfx_run32(&t, &s, w + 2 * i, N - i < 1024 ? N - i : 1024);
            uint32_t off = 0;
            for (uint32_t i = 0; i < 2 * N; ++i) {
                int32_t v = way == 0 || way == 3 ? w[i] >> 8 : (int32_t)((uint32_t)w[i] << 8) >> 8;
                if (way == 2 && (uint32_t)w[i] >> 24) ++off;
                if (way == 1 && v != w[i]) ++off;
                if (!way) ref[i] = v;
                else if (abs(v - ref[i]) > (way == 3 ? 40 : 2) && (way != 3 || i > 9600 + 4096)) ++off;
            }
            if (off) { printf("layout %d loud %u: %u samples differ\n", way, loud, off); ++bad; }
        }
    }
    /* full 32 bit words that start quiet look like 24 bit ones at first: no bang when that is corrected */
    for (uint32_t c = 0; c < 4; ++c)
        for (uint32_t g2 = 0; g2 < 4; ++g2) {
            RfxState t = {0}; rfx_reset(&t); RfxSet s = {3, c, g2};
            double top = 0;
            for (uint32_t i = 0; i < 2 * N; ++i) w[i] = (int32_t)lrint((i < N ? 0.0035 : 0.01) * 2147483647.0 * sin(6.283185307179586 * 150 * (i >> 1) / 48000));
            for (uint32_t i = 0; i < N; i += 1024) rfx_run32(&t, &s, w + 2 * i, N - i < 1024 ? N - i : 1024);
            for (uint32_t i = 0; i < 2 * N; ++i) if (fabs(w[i] / 2147483648.0) > top) top = fabs(w[i] / 2147483648.0);
            if (top > 0.0115 * g[g2]) { printf("cut %u gain %u: peak %.4f\n", c, g2, top); ++bad; }
        }
    printf(bad ? "%d checks failed\n" : "all checks passed\n", bad);
    return bad != 0;
}
