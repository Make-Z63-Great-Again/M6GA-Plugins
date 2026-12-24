/* A made-up picture and a checksum, the same on the PC and in the emulator.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef PATTERN_H
#define PATTERN_H
#include <stdint.h>
static void pattern(uint8_t *y, uint8_t *c, uint32_t stride, uint32_t w, uint32_t h)
{
    for (uint32_t r = 0; r < h; ++r)
        for (uint32_t x = 0; x < w; ++x) {
            y[r * stride + x] = (uint8_t)(70u + r * 150u / h + ((x * 7u ^ r * 3u) & 31u));
            c[r * stride + x] = (uint8_t)(x & 1u ? 96u + r * 64u / h : 80u + x * 96u / w);
        }
}
static uint64_t checksum(const uint8_t *p, uint32_t stride, uint32_t w, uint32_t h)
{
    uint64_t a = 0xcbf29ce484222325u;
    for (uint32_t r = 0; r < h; ++r) for (uint32_t x = 0; x < w; ++x) a = (a ^ p[r * stride + x]) * 0x100000001b3u;
    return a;
}
#endif
