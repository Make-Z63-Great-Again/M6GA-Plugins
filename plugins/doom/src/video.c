/* See video.h. SPDX-License-Identifier: GPL-2.0-or-later */
#include "video.h"
void *memcpy(void *, const void *, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);

static uint32_t same[256];              /* one colour twice: Y Y U V */
static uint8_t cu[256], cv[256], cy[256];
static uint8_t shown[320 * 200];
static uint32_t whole = 1;

static uint8_t clip(int32_t v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
void vid_palette(const uint8_t *p)
{
    for (uint32_t i = 0; i < 256u; ++i, p += 3) {
        int32_t r = p[0], g = p[1], b = p[2];               /* BT.601, full range, as the menu's own colours */
        cy[i] = clip((77 * r + 150 * g + 29 * b + 128) >> 8);
        cu[i] = clip((-43 * r - 85 * g + 128 * b + 128 + (128 << 8)) >> 8);
        cv[i] = clip((128 * r - 107 * g - 21 * b + 128 + (128 << 8)) >> 8);
        same[i] = (uint32_t)cy[i] * 0x101u | (uint32_t)cu[i] << 16 | (uint32_t)cv[i] << 24;
    }
    whole = 1;
}
void vid_clear(uint8_t *colour, uint8_t *alpha, void (*flush)(const void *, uint32_t))
{
    uint32_t *c = (uint32_t *)(void *)colour, *a = (uint32_t *)(void *)alpha;
    for (uint32_t i = 0; i < SCR_H * C_STRIDE / 4u; ++i) c[i] = 0x80800000u;
    for (uint32_t i = 0; i < SCR_H * A_STRIDE / 4u; ++i) a[i] = 0xffffffffu;
    flush(colour, SCR_H * C_STRIDE);
    flush(alpha, SCR_H * A_STRIDE);
    whole = 1;
}
uint32_t vid_draw(uint8_t *colour, const uint8_t *src, void (*flush)(const void *, uint32_t))
{
    uint32_t line[480], drawn = 0;
    for (uint32_t y = 0; y < 200u; ++y) {
        const uint8_t *s = src + y * 320u;
        if (!whole && !memcmp(shown + y * 320u, s, 320u)) continue;
        memcpy(shown + y * 320u, s, 320u);
        uint32_t *o = line;
        for (uint32_t x = 0; x < 320u; x += 2, o += 3) {    /* a b -> aa ab bb */
            uint32_t a = s[x], b = s[x + 1];
            o[0] = same[a];
            o[1] = a == b ? same[a] : (uint32_t)cy[a] | (uint32_t)cy[b] << 8 |
                   (((uint32_t)cu[a] + cu[b]) >> 1) << 16 | (((uint32_t)cv[a] + cv[b]) >> 1) << 24;
            o[2] = same[b];
        }
        uint32_t y0 = (y * SCR_H + 199u) / 200u, y1 = ((y + 1u) * SCR_H + 199u) / 200u;
        for (uint32_t r = y0; r < y1 && r < SCR_H; ++r) {
            uint8_t *d = colour + r * C_STRIDE + PIC_X * 2u;
            memcpy(d, line, sizeof line);
            flush(d, sizeof line);
        }
        ++drawn;
    }
    whole = 0;
    return drawn;
}
/* records: count | 0x80000000, value (a run) or count, count values (as they are) */
uint32_t vid_pack(const uint8_t *plane, uint32_t bytes, uint32_t *out, uint32_t cap)
{
    const uint32_t *w = (const uint32_t *)(const void *)plane;
    uint32_t n = bytes / 4u, o = 0;
    for (uint32_t i = 0; i < n;) {
        uint32_t k = 1;
        while (i + k < n && w[i + k] == w[i]) ++k;
        if (k >= 3u || i + k == n) {
            if (o + 2u > cap) return 0;
            out[o++] = k | 0x80000000u; out[o++] = w[i]; i += k;
            continue;
        }
        uint32_t j = i + k;
        while (j < n && !(j + 2u < n && w[j] == w[j + 1] && w[j] == w[j + 2])) ++j;
        k = j - i;
        if (o + 1u + k > cap) return 0;
        out[o++] = k;
        for (; i < j; ++i) out[o++] = w[i];
    }
    return o * 4u;
}
void vid_unpack(uint8_t *plane, uint32_t bytes, const uint32_t *in)
{
    uint32_t *w = (uint32_t *)(void *)plane, n = bytes / 4u;
    for (uint32_t i = 0; i < n;) {
        uint32_t k = *in++;
        if (k & 0x80000000u) { k &= 0x7fffffffu; uint32_t v = *in++; for (; k && i < n; --k) w[i++] = v; }
        else for (; k && i < n; --k) w[i++] = *in++;
    }
}
