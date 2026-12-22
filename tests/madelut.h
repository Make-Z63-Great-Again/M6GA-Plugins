/* A made-up LUT as .cube text, whole numbers only, the same everywhere.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef MADELUT_H
#define MADELUT_H
#include <stdint.h>
static char *made_lut(char *o, uint32_t n)
{
    static const char head[] = "TITLE \"made\"\nLUT_3D_SIZE ";
    for (const char *s = head; *s; ++s) *o++ = *s;
    if (n > 9u) *o++ = (char)('0' + n / 10u);
    *o++ = (char)('0' + n % 10u); *o++ = '\n';
    for (uint32_t b = 0; b < n; ++b) for (uint32_t g = 0; g < n; ++g) for (uint32_t r = 0; r < n; ++r) {
        const uint32_t q = n - 1u, v[3] = {(r * 700u + g * 200u + b * 100u) / q, g * g * 1000u / (q * q), (b * 800u + r * 100u) / q + 60u};
        for (uint32_t i = 0; i < 3u; ++i) {
            *o++ = (char)('0' + v[i] / 1000u); *o++ = '.';
            *o++ = (char)('0' + v[i] / 100u % 10u); *o++ = (char)('0' + v[i] / 10u % 10u); *o++ = (char)('0' + v[i] % 10u);
            *o++ = i < 2u ? ' ' : '\n';
        }
    }
    return o;
}
#endif
