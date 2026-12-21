/* A made-up sound and a checksum, the same on the PC and in the emulator.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef TONE_H
#define TONE_H
#include <stdint.h>
static int32_t tone_at(uint32_t i, uint32_t c)
{
    uint32_t t = i * (c ? 131u : 97u) & 0xffffu;                     /* triangles of about 71 and 96 Hz, with noise */
    int32_t v = t < 32768u ? (int32_t)t - 16384 : 49152 - (int32_t)t;
    uint32_t n = (i * 2u + c) * 2654435761u;
    return v / 2 + (int32_t)(n >> 21) - 1024;
}
static void tone16(int16_t *p, uint32_t frames) { for (uint32_t i = 0; i < 2u * frames; ++i) p[i] = (int16_t)tone_at(i >> 1, i & 1u); }
static void tone32(int32_t *p, uint32_t frames) { for (uint32_t i = 0; i < 2u * frames; ++i) p[i] = (int32_t)((uint32_t)tone_at(i >> 1, i & 1u) << 16); }
static uint64_t sum_bytes(const void *p, uint32_t n)
{
    uint64_t a = 0xcbf29ce484222325u;
    for (uint32_t i = 0; i < n; ++i) a = (a ^ ((const uint8_t *)p)[i]) * 0x100000001b3u;
    return a;
}
#endif
