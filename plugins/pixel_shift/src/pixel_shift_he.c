/* Adapted from Aurora Studio's c1_raw_he.rs, nikon_he_bitstream.rs and
 * c1_nikon_he.rs (VCGH decoding and Bayer reconstruction).
 *
 * MIT License
 *
 * Copyright (c) 2026 J-X-C-Z
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */
#include "pixel_shift_he.h"
#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

#define W PXS_HE_CELLS
#define PRECINCTS (PXS_HE_HEIGHT / 4u)
enum { HEADER = 1, PREFIX, BODY, ROW };
enum { YL, CR, YH, CB };
typedef int32_t line[W];

_Static_assert((-1 >> 1) == -1, "lifting requires arithmetic right shift");
_Static_assert(sizeof(pxs_he_workspace) <= 256u * 1024u, "HE stream workspace");

/* SOC, CAP, PIH (length at 42), CDT and WGT for the verified Z6III profile. */
static const uint8_t profile[] = {
    0xff,0x10, 0xff,0x50,0,34, 'C','O','N','T','A','C','T','_','I','N','T','O','P','I','X','_',
    0xef,0xc0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0xff,0x12,0,39, 0,0,0,0, 0,0,0,0, 0x17,0xb0,0x0f,0xc8,
    0,0,0,16,4,4,8,18,0x44,0x10,0x51,0x14,0x50,0x88,0x70,0x83,0xf0,0x15,0x23,0xd1,0x49,0xcd,0x3f,0x7f,7,
    0xff,0x13,0,14, 14,0x11,0x51, 14,0x11,0x51, 14,0x11,0, 14,0x11,0x51,
    0xff,0x14,0,52, 3,2, 3,19, 2,9, 2,22, 1,10, 1,21, 2,5, 1,3, 1,17, 0,1, 0,7, 0,13,
    0,11, 2,6, 1,4, 1,16, 0,0, 0,8, 0,14, 1,20, 0,18, 0,15, 0,23, 0,12, 0,24
};
_Static_assert(sizeof(profile) == PXS_HE_HEADER_BYTES, "VCGH header");

static uint32_t be16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

int pxs_he_header_valid(const uint8_t *p, uint32_t bytes, uint32_t length)
{
    return p && bytes == sizeof(profile) && length > bytes &&
           ((be16(p + 42) << 16) | be16(p + 44)) == length &&
           !memcmp(p, profile, 42) && !memcmp(p + 46, profile + 46, sizeof(profile) - 46u);
}

typedef struct {
    const uint8_t *p;
    uint32_t pos, bits;
} bits;

static uint32_t bit(bits *b)
{
    uint32_t i = b->pos++;
    return (b->p[i / 8u] >> (7u - i % 8u)) & 1u;
}

static int finished(bits *b)
{
    if (b->bits - b->pos >= 8u) return 0;
    while (b->pos < b->bits) if (bit(b)) return 0;
    return 1;
}

/* Scatter the four magnitudes straight into their interleaved wavelet sites.
 * Only the padded tail of a band lies outside W, but its bits still count. */
static int group(bits *data, bits *sign, uint32_t depth, uint32_t gtli,
                 line dst, uint32_t x, uint32_t stride)
{
    static const uint32_t reciprocal[] = {
        0, 0x15555, 0x12492, 0x11111, 0x10842, 0x10410, 0x10204, 0x10101,
        0x10080, 0x10040, 0x10020, 0x10010, 0x10008, 0x10004, 0x10002, 0x10001
    };
    if (depth + gtli > 15u || 4u * depth > data->bits - data->pos) return 0;
    uint32_t mag[4] = {0};
    for (uint32_t i = 0; i < depth; ++i) {
        uint32_t plane = data->p[data->pos / 8u] >> (4u - data->pos % 8u);
        data->pos += 4u;
        for (uint32_t j = 0; j < 4; ++j)
            mag[j] = 2u * mag[j] + ((plane >> (3u - j)) & 1u);
    }
    for (uint32_t j = 0; j < 4; ++j, x += stride) {
        int32_t value = 0;
        if (mag[j]) {
            if (sign->pos == sign->bits) return 0;
            value = (int32_t)(((mag[j] * reciprocal[depth]) >> (16u - gtli)) << 4);
            if (bit(sign)) value = -value;
        }
        if (x < W) dst[x] = value;
    }
    return 1;
}

/* One GCLI history per packet, except that both direct Yh rows share one.
 * A slice resets entropy prediction only, never the vertical filter. */
static int packet(pxs_he_state *w, uint32_t k, const uint8_t *p,
                  uint32_t size, line dst)
{
    static const uint8_t slot[] = {0, 6, 12, 13, 19, 21, 12, 23};
    static const uint16_t groups[] = {24, 24, 48, 95, 190, 379};
    /* Each packet has a 7-byte header and 95 or 96 significance bits. */
    if (size < 19u || (p[0] & 0x80u)) return 0;
    uint32_t nd = (be16(p) << 5) | (p[2] >> 3);
    uint32_t ng = ((p[2] & 7u) << 17) | (be16(p + 3) << 1) | (p[5] >> 7);
    uint32_t ns = be16(p + 5) & 0x7fffu;
    if (nd + ng + ns > size - 19u) return 0;
    bits sig = {p + 7, 0, 96}, gcli = {p + 19, 0, 8u * ng};
    bits data = {gcli.p + ng, 0, 8u * nd}, sign = {data.p + nd, 0, 8u * ns};
    uint32_t history = k == 6 ? 2u : k == 7 ? 6u : k;
    uint8_t *prev = w->gcli[history];
    uint32_t levels = k % 4u == YH ? 0u : k < 4 ? 5u : 1u;
    uint32_t empty = 0;
    for (uint32_t b = 0; b <= levels; ++b) {
        const uint8_t *wt = profile + 99u + 2u * (slot[k] + b);
        uint32_t gain = wt[0] + (uint32_t)(wt[1] < w->rp);
        uint32_t gtli = w->qp > gain ? w->qp - gain : 0u;
        if (gtli > 15u) gtli = 15u;
        uint32_t count = !levels ? 758u : levels == 1 ? 379u : groups[b];
        uint32_t stride = 1u << (levels - b + (b != 0u));
        uint32_t x = b ? stride / 2u : 0u;
        int predict = (k == 6 || w->precinct % 16u) &&
                      (k < 4 || !(w->empty[history] & (1u << b)));
        uint32_t insignificant = 0;
        empty |= 1u << b;
        for (uint32_t i = 0; i < count; ++i, x += 4u * stride) {
            if (i % 8u == 0) {
                if (sig.pos == sig.bits) return 0;
                insignificant = bit(&sig);
                if (!insignificant) empty &= ~(1u << b);
            }
            uint32_t unary = 0;
            while (!insignificant) {
                if (gcli.pos == gcli.bits || unary > 30u) return 0;
                if (!bit(&gcli)) break;
                ++unary;
            }
            uint32_t down = predict && prev[i] > gtli ? prev[i] - gtli : 0u;
            uint32_t depth = unary;
            if (unary <= 2u * down)
                depth = unary & 1u ? down - (unary + 1u) / 2u : down + unary / 2u;
            if (!group(&data, &sign, depth, gtli, dst, x, stride)) return 0;
            prev[i] = (uint8_t)(gtli + depth);
        }
        prev += count;
    }
    if (!finished(&sig) || !finished(&gcli) || !finished(&data) || !finished(&sign)) return 0;
    w->empty[history] = (uint8_t)empty;
    return (int)(19u + nd + ng + ns);
}

/* With at most 15 planes a dequantized coefficient is below 2^19.
 * Five horizontal lifts and one vertical lift stay well inside int32_t. */
static void horizontal(line a, uint32_t step)
{
    for (; step; step /= 2u) {
        for (uint32_t x = 0; x < W; x += 2u * step) {
            uint32_t l = x ? x - step : step;
            uint32_t r = x + step < W ? x + step : l;
            a[x] -= (a[l] + a[r] + 2) >> 2;
        }
        for (uint32_t x = step; x < W; x += 2u * step) {
            uint32_t r = x + step < W ? x + step : x - step;
            a[x] += (a[x - step] + a[r]) >> 1;
        }
    }
}

static int decode_precinct(pxs_he_state *w, const uint8_t *p, uint32_t n)
{
    uint32_t i = w->precinct, cur = (i % 2u) * 2u, prev = cur ^ 2u;
    for (uint32_t k = 0; k < 8; ++k) {
        int32_t *dst = w->cell[cur + k / 4u][k % 4u];
        int used = packet(w, k, p, n, dst);
        if (!used) return 0;
        p += used;
        n -= (uint32_t)used;
        if (k % 4u != YH) horizontal(dst, k < 4 ? 16u : 1u);
    }
    for (uint32_t j = 0; j < n; ++j) if (p[j]) return 0;

    /* The next even row completes the preceding odd row. Mirror at frame
     * edges only. Yh bypasses both lifts and already holds full rows. */
    for (uint32_t c = 0; c < 4; ++c) {
        if (c == YH) continue;
        int32_t *even = w->cell[cur][c], *detail = w->cell[cur + 1u][c];
        int32_t *above = i ? w->cell[prev + 1u][c] : detail;
        for (uint32_t x = 0; x < W; ++x) {
            even[x] = (4 * even[x] - above[x] - detail[x] + 1) >> 2;
            if (i) above[x] += (w->cell[prev][c][x] + even[x]) >> 1;
            if (i + 1u == PRECINCTS) detail[x] += even[x];
        }
    }
    return 1;
}

static uint16_t inverse_curve(int32_t v)
{
    if (v < -32768) v = -32768;
    if (v > 32767) v = 32767;
    int64_t d = v + 32768 - 16255;
    int64_t curve;
    if (d <= 0) curve = 4032 - ((d * d + 32768) >> 16);
    else {
        d = (84429 * d + 32768) >> 16;
        curve = 4032 + ((d * d + 32768) >> 16);
    }
    return (uint16_t)(curve >= 65534 ? 16383 : (curve + 2) >> 2);
}

static int32_t luma(line *above, line *cur, uint32_t x, uint32_t r)
{
    return cur[YL][x] - ((above[YH][x] + above[YH][r] + cur[YH][x] + cur[YH][r]) >> 3);
}

static int32_t green(line *above, line *cur, uint32_t x, uint32_t r, int32_t y)
{
    return y - ((cur[CB][x] + above[CB][x] + cur[CR][x] + cur[CR][r]) >> 3);
}

static int emit_row(pxs_he_state *w, uint16_t *samples)
{
    uint32_t i = w->row / 2u;
    w->phase = ROW;
    line *cur = w->cell[i % 4u];
    if (w->row % 2u) {
        for (uint32_t x = 0; x < W; ++x) {
            uint32_t r = x + 1u < W ? x + 1u : x;
            int32_t blue = ((w->green1[x] + w->green0[x] + w->green1[r] + cur[YL][x]) >> 2) + cur[CB][x];
            samples[2u*x] = inverse_curve(w->green1[x]);
            samples[2u*x + 1u] = inverse_curve(blue);
            w->green0[x] = cur[YL][x];
        }
        return PXS_HE_ROW;
    }
    int bottom = w->row + 2u == PXS_HE_HEIGHT;
    line *below = bottom ? cur : w->cell[(i + 1u) % 4u];
    int32_t left_sum = 0;
    for (uint32_t x = 0; x < W; ++x) {
        uint32_t l = x ? x - 1u : 0u, r = x + 1u < W ? x + 1u : x;
        if (!i) {
            w->y0[x] = luma(cur, cur, x, r);
            w->green0[x] = green(cur, cur, x, r, w->y0[x]);
        }
        int32_t next_y = bottom ? w->y0[x] : luma(cur, below, x, r);
        int32_t sum = w->y0[x] + next_y;
        w->y0[x] = next_y;
        int32_t g0 = w->green0[x];
        int32_t g1 = ((sum + (x ? left_sum : sum)) >> 2) + cur[YH][x]
                   - ((cur[CB][l] + cur[CB][x] + cur[CR][x] + below[CR][x]) >> 3);
        int32_t red = ((g1 + g0 + w->green0[l] + (i ? w->green1[x] : g1)) >> 2) + cur[CR][x];
        samples[2u*x] = inverse_curve(red);
        samples[2u*x + 1u] = inverse_curve(g0);
        left_sum = sum;
        w->green1[x] = g1;
        /* The consumed luma line can now carry the next row's upper green. */
        cur[YL][x] = bottom ? g0 : green(cur, below, x, r, next_y);
    }
    return PXS_HE_ROW;
}

static int request(pxs_he_state *w, uint32_t phase, uint32_t n)
{
    if (!n || n > PXS_HE_MAX_BODY || n > w->end - w->offset) return PXS_HE_INVALID;
    w->phase = phase;
    w->need = n;
    w->used = 0;
    w->bytes = n < PXS_NEF_CHUNK ? n : PXS_NEF_CHUNK;
    return PXS_HE_MORE;
}

static int prefix(pxs_he_state *w)
{
    return request(w, PREFIX, w->precinct % 16u ? 12u : 18u);
}

int pxs_he_begin(pxs_he_state *w, const pxs_nef_frame *frame)
{
    if (!w) return PXS_HE_INVALID;
    w->phase = 0;
    if (!frame || frame->width != PXS_HE_WIDTH || frame->height != PXS_HE_HEIGHT ||
        !frame->strip || frame->length > UINT32_MAX - frame->strip) return PXS_HE_INVALID;
    w->offset = frame->strip;
    w->end = frame->strip + frame->length;
    w->row = w->precinct = 0;
    return request(w, HEADER, sizeof(profile));
}

int pxs_he_start(pxs_he_workspace *w, const pxs_nef_frame *frame)
{
    return w ? pxs_he_begin(&w->state, frame) : PXS_HE_INVALID;
}

int pxs_he_advance(pxs_he_workspace *w)
{
    return w ? pxs_he_next(&w->state, w->samples) : PXS_HE_INVALID;
}

int pxs_he_feed(pxs_he_workspace *stream, const uint8_t *data, uint32_t bytes)
{
    if (!stream) return PXS_HE_INVALID;
    pxs_he_state *w = &stream->state;
    if (!data || w->phase < HEADER || w->phase > BODY || bytes != w->bytes) {
        w->phase = 0;
        return PXS_HE_INVALID;
    }
    memcpy(stream->input + w->used, data, bytes);
    if (w->used + bytes < w->need) {
        w->used += bytes;
        w->offset += bytes;
        uint32_t left = w->need - w->used;
        w->bytes = left < PXS_NEF_CHUNK ? left : PXS_NEF_CHUNK;
        return PXS_HE_MORE;
    }
    return pxs_he_block(w, stream->input, w->need, stream->samples);
}

int pxs_he_block(pxs_he_state *w, const uint8_t *p, uint32_t bytes, uint16_t *samples)
{
    if (!w) return PXS_HE_INVALID;
    uint32_t phase = w->phase;
    w->phase = 0;
    if (!p || !samples || phase < HEADER || phase > BODY ||
        !bytes || bytes != w->need || bytes > PXS_HE_MAX_BODY || w->used >= bytes ||
        bytes - w->used > w->end - w->offset) return PXS_HE_INVALID;
    /* Earlier chunks already advanced the absolute file offset. */
    w->offset += bytes - w->used;
    int last = w->precinct + 1u == PRECINCTS;
    if (phase == HEADER) {
        if (!pxs_he_header_valid(p, bytes, w->end - w->offset + bytes)) return PXS_HE_INVALID;
        return prefix(w);
    }
    if (phase == PREFIX) {
        if (w->precinct % 16u == 0) {
            if (be16(p) != 0xff20 || be16(p + 2) != 4 || be16(p + 4) != w->precinct / 16u)
                return PXS_HE_INVALID;
            p += 6;
        }
        uint32_t n = (be16(p) << 8) | p[2];
        w->qp = p[3];
        w->rp = p[4];
        /* At most 15 planes, WGT gain 3 and one refinement bit. */
        if (w->qp > 19u || w->rp >= 25u || memcmp(p + 5, "\xff\xff\xff\xff\xff\xff\xc0", 7) ||
            (last && n + 2u != w->end - w->offset)) return PXS_HE_INVALID;
        return request(w, BODY, n + (last ? 2u : 0u));
    }
    uint32_t n = w->need - (last ? 2u : 0u);
    if ((last && be16(p + n) != 0xff11) || !decode_precinct(w, p, n)) return PXS_HE_INVALID;
    ++w->precinct;
    return w->precinct == 1 ? prefix(w) : emit_row(w, samples);
}

int pxs_he_next(pxs_he_state *w, uint16_t *samples)
{
    if (!w) return PXS_HE_INVALID;
    uint32_t phase = w->phase;
    w->phase = 0;
    if (phase != ROW || !samples) return PXS_HE_INVALID;
    ++w->row;
    if (w->row == PXS_HE_HEIGHT) return PXS_HE_DONE;
    if (w->precinct == PRECINCTS || w->row % 4u) return emit_row(w, samples);
    return prefix(w);
}
