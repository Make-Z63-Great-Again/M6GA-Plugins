/* See face_model.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "face_model.h"

enum { W = 40, H = 48, EYE_L = 12, EYE_R = 28, EYE_Y = 16, SPAN = EYE_R - EYE_L,
       AROUND = 6, FIELD = 8, STEP = 4, ACROSS = (W - FIELD) / STEP + 1, DOWN = (H - FIELD) / STEP + 1, WAYS = 8,
       EDGES = ACROSS * DOWN * WAYS, COARSE = 2 };
_Static_assert(EDGES + W / COARSE * (H / COARSE) == FACE_BYTES, "size of a print");

static uint32_t root(uint64_t n)
{
    uint64_t r = 0, bit = UINT64_C(1) << 62;
    while (bit > n) bit >>= 2;
    for (; bit; bit >>= 2) {
        if (n >= r + bit) { n -= r + bit; r = (r >> 1) + bit; } else r >>= 1;
    }
    return (uint32_t)r;
}
static int32_t held(int32_t v, int32_t limit) { return v > limit ? limit : v < -limit ? -limit : v; }

/* the point at (x, y) in 1/65536 pixel; -1: outside */
static int32_t point(const FacePicture *p, int64_t x, int64_t y)
{
    const int32_t ix = (int32_t)(x >> 16), iy = (int32_t)(y >> 16), fx = (int32_t)(x >> 8 & 255), fy = (int32_t)(y >> 8 & 255);
    if (x < 0 || y < 0 || ix + 1 >= p->width || iy + 1 >= p->height) return -1;
    const uint8_t *q = p->luma + iy * p->width + ix;
    return ((q[0] * (256 - fx) + q[1] * fx) * (256 - fy) + (q[p->width] * (256 - fx) + q[p->width + 1] * fx) * fy + 32768) >> 16;
}

/* the oval of a face: the corners show hair, clothes and what is behind */
static int32_t inside(int32_t x, int32_t y)               /* 0..4 */
{
    const int32_t dx = 2 * x - (W - 1), dy = 2 * y - (H - 1), r = dx * dx * 100 / (W * W) + dy * dy * 100 / (H * H);
    return r < 70 ? 4 : r < 95 ? 3 : r < 120 ? 1 : 0;
}

/* Each print finishes normalization before it fills the edge bins. */
static union {
    struct { uint32_t sum[H + 1][W + 1], square[H + 1][W + 1]; };
    uint8_t edge[H][W][WAYS];
} scratch;

/* turned, scaled and evened out */
static uint32_t prepare(const FacePicture *p, int8_t out[H][W])
{
    static uint8_t face[H][W];
    uint32_t (*sum)[W + 1] = scratch.sum, (*square)[W + 1] = scratch.square;
    const int64_t ex = p->right_x - p->left_x, ey = p->right_y - p->left_y;
    if (ex * ex + ey * ey < (int64_t)FACE_EYES_MIN * FACE_EYES_MIN) return FACE_SMALL;
    uint32_t missing = 0;
    int32_t least = 255, most = 0;
    for (int32_t y = 0; y < H; ++y) for (int32_t x = 0; x < W; ++x) {
        int32_t s = 0, n = 0;
        for (int32_t k = 0; k < 4; ++k) {                     /* four points of the pixel, so that shrinking stays calm */
            const int64_t u = 4 * (x - EYE_L) + (k & 1 ? 1 : -1), v = 4 * (y - EYE_Y) + (k & 2 ? 1 : -1);
            /* 1/16 pixel * 4096 = 1/65536 pixel; u and v are quarters of a point */
            const int32_t c = point(p, (int64_t)p->left_x * 4096 + (ex * u - ey * v) * 1024 / SPAN, (int64_t)p->left_y * 4096 + (ey * u + ex * v) * 1024 / SPAN);
            if (c >= 0) { s += c; ++n; }
        }
        if (!n) { ++missing; face[y][x] = x ? face[y][x - 1] : y ? face[y - 1][x] : 128u; }
        else face[y][x] = (uint8_t)((s + n / 2) / n);
        if (n && inside(x, y) == 4) { if (face[y][x] < least) least = face[y][x]; if (face[y][x] > most) most = face[y][x]; }
    }
    if (missing > W * H / 5u) return FACE_CUT;
    if (most - least < 24) return FACE_FLAT;
    /* The previous edge map overwrote the zero borders of both integral images. */
    for (int32_t x = 0; x <= W; ++x) sum[0][x] = square[0][x] = 0;
    for (int32_t y = 0; y < H; ++y) {
        sum[y + 1][0] = square[y + 1][0] = 0;
        uint32_t s = 0, q = 0;
        for (int32_t x = 0; x < W; ++x) {
            s += face[y][x]; q += (uint32_t)face[y][x] * face[y][x];
            sum[y + 1][x + 1] = sum[y][x + 1] + s; square[y + 1][x + 1] = square[y][x + 1] + q;
        }
    }
    for (int32_t y = 0; y < H; ++y) for (int32_t x = 0; x < W; ++x) {
        const int32_t t = y > AROUND ? y - AROUND : 0, b = y + AROUND + 1 < H ? y + AROUND + 1 : H,
                      l = x > AROUND ? x - AROUND : 0, r = x + AROUND + 1 < W ? x + AROUND + 1 : W, n = (b - t) * (r - l);
        const uint32_t s = sum[b][r] - sum[t][r] - sum[b][l] + sum[t][l], q = square[b][r] - square[t][r] - square[b][l] + square[t][l];
        const uint32_t spread = root((uint64_t)q * (uint32_t)n * 256u - (uint64_t)s * s * 256u) / (uint32_t)n;       /* * 16 */
        out[y][x] = (int8_t)held((face[y][x] * n - (int32_t)s) * 16 * 48 / n / (int32_t)(spread + 5u * 16u), 127);
    }
    return FACE_GOOD;
}

uint32_t face_print(const FacePicture *p, FacePrint *out)
{
    static int8_t f[H][W];
    uint8_t (*edge)[W][WAYS] = scratch.edge;
    const uint32_t why = prepare(p, f);
    if (why != FACE_GOOD) return why;
    /* 256 * cosine and sine of eight directions; an edge counts for the two next to it */
    static const int16_t c[WAYS] = {256, 181, 0, -181, -256, -181, 0, 181}, s[WAYS] = {0, 181, 256, 181, 0, -181, -256, -181};
    for (int32_t y = 0; y < H; ++y) for (int32_t x = 0; x < W; ++x) {
        const int32_t gx = f[y][x + 1 < W ? x + 1 : x] - f[y][x ? x - 1 : x], gy = f[y + 1 < H ? y + 1 : y][x] - f[y ? y - 1 : y][x];
        const int32_t size = (int32_t)root((uint64_t)(uint32_t)(gx * gx + gy * gy) * 65536u), floor = size * 7 / 10, w = inside(x, y);
        for (int32_t k = 0; k < WAYS; ++k) {
            const int32_t v = gx * c[k] + gy * s[k] - floor;
            edge[y][x][k] = v > 0 ? (uint8_t)(v * w / 4 / 256 > 255 ? 255 : v * w / 4 / 256) : 0u;
        }
    }
    uint32_t at = 0;
    for (int32_t j = 0; j < DOWN; ++j) for (int32_t i = 0; i < ACROSS; ++i) {
        int32_t bin[WAYS] = {0}, mean = 0;
        uint64_t power = 0;
        for (int32_t y = 0; y < FIELD; ++y) for (int32_t x = 0; x < FIELD; ++x)
            for (int32_t k = 0; k < WAYS; ++k) bin[k] += edge[j * STEP + y][i * STEP + x][k];
        for (int32_t k = 0; k < WAYS; ++k) { power += (uint64_t)((int64_t)bin[k] * bin[k]); mean += bin[k]; }
        const int32_t length = (int32_t)root(power) + 160;    /* a field with next to nothing in it stays small */
        for (int32_t k = 0; k < WAYS; ++k) out->v[at++] = (int8_t)held((bin[k] * WAYS - mean) * 120 / WAYS / length, 127);
    }
    for (int32_t y = 0; y < H; y += COARSE) for (int32_t x = 0; x < W; x += COARSE)
        out->v[at++] = (int8_t)((f[y][x] + f[y][x + 1] + f[y + 1][x] + f[y + 1][x + 1]) * inside(x, y) / 16);
    return FACE_GOOD;
}

/* 1000 * cosine of the angle between two rows */
static int32_t alike(const int8_t *a, const int8_t *b, uint32_t n)
{
    int64_t ab = 0, aa = 0, bb = 0;
    for (uint32_t i = 0; i < n; ++i) { ab += a[i] * b[i]; aa += a[i] * a[i]; bb += b[i] * b[i]; }
    const int64_t size = (int64_t)root((uint64_t)aa) * root((uint64_t)bb);
    return size ? held((int32_t)(ab * 1000 / size), 1000) : 0;
}
int32_t face_score(const FacePrint *a, const FacePrint *b)
{
    return (alike(a->v, b->v, EDGES) * 6 + alike(a->v + EDGES, b->v + EDGES, FACE_BYTES - EDGES) * 4) / 10;
}
