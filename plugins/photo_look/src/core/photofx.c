/* Miniature, mist and one-colour effects. See photofx.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * Inside, luma and chroma are kept as value * 64 (chroma without its 128), so smooth areas can be written
 * back with a fine ordered pattern instead of steps. */
#include "photofx.h"
#pragma STDC FP_CONTRACT OFF       /* the same tables on every machine */

#define ONE 64
#define WHITE (255 * ONE)

static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float smooth(float v) { v = v < 0 ? 0 : v > 1 ? 1 : v; return v * v * (3.0f - 2.0f * v); }
static float rootf(float v)                 /* no maths library in the module */
{
    if (v < 1e-6f) return 0;
    float r = v > 1.0f ? v : 1.0f;
    for (int i = 0; i < 20; ++i) r = 0.5f * (r + v / r);
    return r;
}

static inline uint32_t place(const PfxImage *im, uint32_t y) { return im->ring ? y % im->ring : y; }

/* ---- blurred copies ---- */
static const uint32_t unit[PFX_LEVELS] = {1, 3, 8, 4, 16};                   /* times the picture's scale */
/* At most 2268 cells at unit scale. Round each level up to eight int16_t values. */
static const uint32_t room[PFX_LEVELS] = {PFX_WIDEST, 760, 288, 568, 144};

/* mean of every cell of cell row r, then a 7 tap smoothing along the row, into the ring */
static void read_cells(PfxWork *k, PfxLevel *l, uint32_t r)
{
    const PfxImage *im = &k->im;
    uint32_t u = l->u, cw = l->cw, bi = im->swap ? 1u : 0u, y0 = r * u, y1 = y0 + u, rows = 0, at = 0, got = 0;
    uint32_t skip = u >= 32u ? 4u : u >= 8u ? 2u : 1u;                       /* big cells: every 2nd or 4th row */
    if (y1 > im->h) y1 = im->h;
    for (uint32_t p = 0; p < 3; ++p) for (uint32_t i = 0; i < cw; ++i) k->sum[p][i] = 0;
    for (uint32_t y = y0; y < y1; y += skip, ++rows) {
        const uint8_t *yr, *cr;
        if (!im->fetch || y < im->end) {
            yr = im->y + (uint64_t)place(im, y) * im->y_stride; cr = im->c + (uint64_t)place(im, y) * im->c_stride;
        } else {
            if (at == got) {
                at = 0; got = (y1 - y + skip - 1u) / skip;
                if (got > im->ahead_rows) got = im->ahead_rows;
                im->fetch(y, got, skip, im->ahead_y, im->ahead_c);
            }
            yr = im->ahead_y + (uint64_t)at * im->w; cr = im->ahead_c + (uint64_t)at * im->w; ++at;
        }
        for (uint32_t i = 0; i < cw; ++i) {
            uint32_t x0 = i * u, x1 = x0 + u;
            if (x1 > im->w) x1 = im->w;
            uint32_t p0 = x0 >> 1, p1 = x1 >> 1, n = x1 - x0;
            if (p1 <= p0) p1 = p0 + 1u;
            int32_t s = 0, b = 0, q = 0, m = (int32_t)(p1 - p0);
            if (l->glow) {
                for (uint32_t x = p0; x < p1; ++x) {
                    int32_t g = (k->shine[yr[2u * x]] + k->shine[yr[2u * x + 1u]] + 1) >> 1;
                    s += g;
                    b += g * (cr[2u * x + bi] - 128);
                    q += g * (cr[2u * x + (bi ^ 1u)] - 128);
                }
                k->sum[0][i] += s * ONE / m; k->sum[1][i] += b / 4 / m; k->sum[2][i] += q / 4 / m;
            } else {
                for (uint32_t x = x0; x < x1; ++x) s += yr[x];
                for (uint32_t x = p0; x < p1; ++x) { b += cr[2u * x + bi]; q += cr[2u * x + (bi ^ 1u)]; }
                k->sum[0][i] += s * ONE / (int32_t)n; k->sum[1][i] += b * ONE / m - 128 * ONE; k->sum[2][i] += q * ONE / m - 128 * ONE;
            }
        }
    }
    for (uint32_t p = 0; p < 3; ++p) {
        int16_t *t = k->mid, *o = l->ring[r & 7u][p];
        for (uint32_t i = 0; i < cw; ++i) t[i] = (int16_t)(k->sum[p][i] / (int32_t)rows);
        for (uint32_t i = 0; i < cw; ++i) {
            if (i >= 3u && i + 3u < cw)
                o[i] = (int16_t)((t[i - 3] + t[i + 3] + 6 * (t[i - 2] + t[i + 2]) + 15 * (t[i - 1] + t[i + 1]) + 20 * t[i] + 32) >> 6);
            else {
                static const int32_t f[7] = {1, 6, 15, 20, 15, 6, 1};
                int32_t s = 32;
                for (int32_t j = -3; j <= 3; ++j) s += f[j + 3] * t[clampi((int32_t)i + j, 0, (int32_t)cw - 1)];
                o[i] = (int16_t)(s >> 6);
            }
        }
    }
}

/* cell row r, smoothed down the columns too */
static const int16_t *const *smooth_row(PfxLevel *l, uint32_t r)
{
    uint32_t s = r & 1u;
    if (l->have[s] != (int32_t)r) {
        for (uint32_t p = 0; p < 3; ++p) {
            const int16_t *t[7];
            for (int32_t j = -3; j <= 3; ++j) t[j + 3] = l->ring[(uint32_t)clampi((int32_t)r + j, 0, (int32_t)l->ch - 1) & 7u][p];
            int16_t *restrict o = l->line[s][p];
            for (uint32_t i = 0; i < l->cw; ++i)
                o[i] = (int16_t)((t[0][i] + t[6][i] + 6 * (t[1][i] + t[5][i]) + 15 * (t[2][i] + t[4][i]) + 20 * t[3][i] + 32) >> 6);
        }
        l->have[s] = (int32_t)r;
    }
    return (const int16_t *const *)l->line[s];
}

/* cell row before output row y and how far (0..2u) y is on the way to the next one */
static uint32_t cell_at(uint32_t u, uint32_t y, uint32_t *part)
{
    int32_t n = (int32_t)(2u * y + 1u) - (int32_t)u;
    if (n < 0) { *part = 0; return 0; }
    *part = (uint32_t)n % (2u * u);
    return (uint32_t)n / (2u * u);
}

static inline uint32_t blur_step(uint16_t v) { return v >> 9; }
static inline int32_t blur_fraction(uint16_t v) { return v & 511; }

/* Output cell r interpolates two seven-tap windows spanning r-3..r+4. A source cell c
 * cannot contribute from centre c+4 onward. Check both weights until that boundary. */
static int cell_used(const PfxWork *k, uint32_t level, uint32_t y)
{
    const PfxLevel *l = &k->level[level];
    if (l->glow || k->across) return 1;
    const uint32_t end = (l->next + 4u) * l->u + l->u / 2u;
    for (; y < end && y < k->im.h; ++y) {
        const uint32_t step = blur_step(k->blur[y]);
        const int32_t f = blur_fraction(k->blur[y]);
        if ((step == level && f) || (step == level + 1u && f < 256)) return 1;
    }
    return 0;
}

/* reads what row y needs; called for every row, so the source is always read before it is overwritten */
static void read_ahead(PfxWork *k, uint32_t level, uint32_t y)
{
    PfxLevel *l = &k->level[level];
    uint32_t part, last = cell_at(l->u, y, &part) + 4u;
    if (last >= l->ch) last = l->ch - 1u;
    while (l->next <= last) {
        if (cell_used(k, level, y)) read_cells(k, l, l->next);
        ++l->next;
    }
}

/* row y of a blurred copy at full size: out[0] w values, out[1] and out[2] w/2 */
static void expand(PfxWork *k, PfxLevel *l, uint32_t y, int16_t (*out)[PFX_MAX])
{
    uint32_t u = l->u, fy, r = cell_at(u, y, &fy), w = k->im.w;
    if (r >= l->ch - 1u) { r = l->ch - 1u; fy = 0; }
    const int16_t *const *a = smooth_row(l, r), *const *b = fy ? smooth_row(l, r + 1u) : a;
    int32_t gy = (int32_t)(fy * 256u / (2u * u));
    for (uint32_t p = 0; p < 3; ++p) {
        int16_t *restrict m = k->mid, *restrict o = out[p];
        const int16_t *ra = a[p], *rb = b[p];
        for (uint32_t i = 0; i < l->cw; ++i) m[i] = (int16_t)((ra[i] * (256 - gy) + rb[i] * gy + 128) >> 8);
        /* along the row: chroma samples are two pixels wide, their centre is between the two */
        uint32_t n = p ? w / 2u : w, x = 0, wide = p ? 2u : 1u, i = 0;
        int32_t scale = 65536 / (int32_t)(2u * u);
        for (; x < n && wide * (2u * x + 1u) <= u; ++x) o[x] = m[0];
        while (x < n) {
            if (i + 1u >= l->cw) { for (; x < n; ++x) o[x] = m[i]; break; }
            uint32_t from = (2u * i + 1u) * u, to = from + 2u * u;           /* centres of cells i and i+1, half pixels */
            int32_t v0 = m[i], d = m[i + 1u] - m[i];
            /* First sample whose centre reaches the next cell, for luma or half-width chroma. */
            uint32_t end = (to + wide - 1u) / (2u * wide);
            if (end > n) end = n;
            for (; x < end; ++x)
                o[x] = (int16_t)(v0 + ((d * (((int32_t)(wide * (2u * x + 1u) - from) * scale) >> 8) + 128) >> 8));
            ++i;
        }
    }
}

/* ---- settings ---- */
int pfx_keep(PfxWork *k, uint32_t keep, uint32_t rows)
{
    if (!keep || keep >= PFX_KEEPS || k->keep_made == keep) return 0;
    if (k->keep_next >= 256u || k->keep_for != keep) { k->keep_made = 0; k->keep_for = keep; k->keep_next = 0; }
    /* middle of the hue range in the Cb Cr plane (cos, sin), cosine of the angle where it ends and where it is
       full: red 104 (skin is near 135 and goes grey), yellow 164, green 214, blue 333 degrees */
    static const float hue[PFX_KEEPS][4] = {{0}, {-0.2419f, 0.9703f, 0.8910f, 0.9613f}, {-0.9613f, 0.2756f, 0.8480f, 0.9511f},
                                            {-0.8290f, -0.5592f, 0.7431f, 0.8829f}, {0.8910f, -0.4540f, 0.7660f, 0.8988f}};
    const float *q = hue[keep];
    for (; rows && k->keep_next < 256u; --rows, ++k->keep_next)
        for (uint32_t r = k->keep_next, b = 0; b < 256; ++b) {
            float x = (float)b - 128.0f, y = (float)r - 128.0f, m = rootf(x * x + y * y), v = 0;
            if (m > 6.0f) v = smooth(((x * q[0] + y * q[1]) / m - q[2]) / (q[3] - q[2])) * smooth((m - 6.0f) / 14.0f);
            k->keep[r * 256u + b] = (uint8_t)(v * 255.0f + 0.5f);
        }
    if (k->keep_next < 256u) return 1;
    k->keep_made = keep;
    return 0;
}

int pfx_begin(PfxWork *k, const PfxImage *im, const PfxSet *set, uint32_t top)
{
    k->im = *im;
    k->set = *set;
    k->row = 0; k->used = 0;
    if (set->mini >= PFX_MINIS || set->mist >= PFX_MISTS || set->keep >= PFX_KEEPS) return 0;
    if (!set->mini && !set->mist && !set->keep) return 0;
    if (im->w < PFX_MIN || im->h < PFX_MIN || im->w > PFX_MAX || im->h > PFX_MAX || (im->w & 1u)) return 0;
    if (set->mini) k->used |= 7u;
    if (set->mist) k->used |= 24u;
    uint32_t big = im->w > im->h ? im->w : im->h, scale = (big + 756u) / 1512u;    /* 4 for a 24 megapixel picture */
    if (!scale) scale = 1u;
    int16_t *at = k->cells;
    for (uint32_t i = 0; i < PFX_LEVELS; ++i) {
        PfxLevel *l = &k->level[i];
        l->u = unit[i] * scale; l->cap = room[i];
        l->cw = (im->w + l->u - 1u) / l->u; l->ch = (im->h + l->u - 1u) / l->u;
        if (l->cw > l->cap) return 0;                                       /* cannot happen: at most 2268 */
        l->next = 0; l->glow = i >= 3u; l->have[0] = l->have[1] = -1;
        for (uint32_t p = 0; p < 3; ++p) {
            for (uint32_t r = 0; r < 8; ++r, at += l->cap) l->ring[r][p] = at;
            for (uint32_t r = 0; r < 2; ++r, at += l->cap) l->line[r][p] = at;
        }
    }
    if (set->mist)
        for (uint32_t i = 0; i < 256; ++i) k->shine[i] = (uint8_t)(smooth(((float)i - 120.0f) / 135.0f) * 255.0f + 0.5f);
    (void)pfx_keep(k, set->keep, 256u);                                     /* nothing left to do when it was made before */
    if (set->mini) {
        static const float middle[PFX_MINIS] = {0, 0.5f, 0.34f, 0.66f};     /* from the scene's top */
        k->across = top == PFX_RIGHT || top == PFX_LEFT;
        uint32_t n = k->across ? im->w : im->h;
        float c = middle[set->mini];
        if (top == PFX_RIGHT || top == PFX_BOTTOM) c = 1.0f - c;
        for (uint32_t i = 0; i < n; ++i) {
            float d = ((float)i + 0.5f) / (float)n - c;
            d = ((d < 0 ? -d : d) - 0.08f) / 0.24f;
            d = d < 0 ? 0 : d > 1 ? 1 : d;
            uint32_t t = (uint32_t)(d * 768.0f + 0.5f), s = t >> 8;         /* 0..3 blur steps, 1/256 */
            if (s > 2u) s = 2u;
            k->blur[i] = (uint16_t)((s << 9) | (t - 256u * s));
        }
    }
    return 1;
}

/* ---- one row ---- */
static void miniature(PfxWork *k, uint32_t y)
{
    uint32_t w = k->im.w, x = 0;
    int blend = k->across != 0u;
    if (k->across) { for (uint32_t i = 0; i < 3; ++i) expand(k, &k->level[i], y, k->e[i]); }
    else if (k->blur[y]) {
        const uint32_t s = blur_step(k->blur[y]);
        const int32_t f = blur_fraction(k->blur[y]);
        if (!f) expand(k, &k->level[s - 1u], y, k->out);
        else if (f == 256) expand(k, &k->level[s], y, k->out);
        else {
            blend = 1;
            if (s) expand(k, &k->level[s - 1u], y, k->e[s - 1u]);
            expand(k, &k->level[s], y, k->e[s]);
        }
    }
    if (blend)
        while (x < w) {                                                     /* runs with the same two copies */
            uint32_t s = blur_step(k->blur[k->across ? x : y]), e = w;
            if (k->across) for (e = x + 1u; e < w && blur_step(k->blur[e]) == s; ++e) {}
            const int16_t *a = s ? k->e[s - 1u][0] : k->out[0], *b = k->e[s][0];
            if (k->across) for (uint32_t i = x; i < e; ++i) k->out[0][i] = (int16_t)(a[i] + (((b[i] - a[i]) * blur_fraction(k->blur[i]) + 128) >> 8));
            else {
                int32_t f = blur_fraction(k->blur[y]);
                for (uint32_t i = x; i < e; ++i) k->out[0][i] = (int16_t)(a[i] + (((b[i] - a[i]) * f + 128) >> 8));
            }
            for (uint32_t p = 1; p < 3; ++p) {
                const int16_t *ca = s ? k->e[s - 1u][p] : k->out[p], *cb = k->e[s][p];
                for (uint32_t i = (x + 1u) / 2u; i < (e + 1u) / 2u; ++i) {
                    int32_t f = blur_fraction(k->blur[k->across ? 2u * i : y]);
                    k->out[p][i] = (int16_t)(ca[i] + (((cb[i] - ca[i]) * f + 128) >> 8));
                }
            }
            x = e;
        }
    /* toy colours: a fifth more, less for colours that are strong already */
    for (uint32_t p = 1; p < 3; ++p)
        for (uint32_t i = 0; i < w / 2u; ++i) {
            int32_t v = k->out[p][i], m = v < 0 ? -v : v;
            k->out[p][i] = (int16_t)(v + ((v * (128 * ONE - (m > 128 * ONE ? 128 * ONE : m)) / 5) >> 13));
        }
}

static void mist(PfxWork *k, uint32_t y)
{
    static const int32_t near[PFX_MISTS] = {0, 62, 100, 142}, far[PFX_MISTS] = {0, 52, 86, 124};     /* 1/256 */
    int32_t a = near[k->set.mist], b = far[k->set.mist];
    uint32_t w = k->im.w;
    int16_t (*g)[PFX_MAX] = k->e[0], (*h)[PFX_MAX] = k->e[1];
    expand(k, &k->level[3], y, g);
    expand(k, &k->level[4], y, h);
    /* light is added like a second exposure: white stays white */
    for (uint32_t p = 1; p < 3; ++p)
        for (uint32_t i = 0; i < w / 2u; ++i) {
            int32_t l = (g[0][2u * i] * a + h[0][2u * i] * b) >> 8, add = ((g[p][i] * a + h[p][i] * b) * 3) >> 9;
            k->out[p][i] = (int16_t)clampi(k->out[p][i] - ((k->out[p][i] * l) >> 14) + add, -128 * ONE, 127 * ONE);
        }
    for (uint32_t i = 0; i < w; ++i) {
        int32_t l = (g[0][i] * a + h[0][i] * b) >> 8;
        k->out[0][i] = (int16_t)(k->out[0][i] + (((WHITE - k->out[0][i]) * l) >> 14));
    }
}

static void keep_colour(PfxWork *k)
{
    uint32_t n = k->im.w / 2u;
    const int16_t *b = k->out[1], *r = k->out[2];
    int16_t *t = k->e[0][0];
    for (uint32_t i = 0; i < n; ++i) {                                      /* judged on a small mean, against noise */
        uint32_t p = i ? i - 1u : 0u, q = i + 1u < n ? i + 1u : i;
        int32_t cb = ((b[p] + 2 * b[i] + b[q] + 2 * ONE) >> 8) + 128, cr = ((r[p] + 2 * r[i] + r[q] + 2 * ONE) >> 8) + 128;
        t[i] = k->keep[(uint32_t)clampi(cr, 0, 255) * 256u + (uint32_t)clampi(cb, 0, 255)];
    }
    for (uint32_t p = 1; p < 3; ++p)
        for (uint32_t i = 0; i < n; ++i) k->out[p][i] = (int16_t)(k->out[p][i] * t[i] / 255);
}

static const uint8_t pattern8[8][8] = {
    {0, 32, 8, 40, 2, 34, 10, 42}, {48, 16, 56, 24, 50, 18, 58, 26}, {12, 44, 4, 36, 14, 46, 6, 38}, {60, 28, 52, 20, 62, 30, 54, 22},
    {3, 35, 11, 43, 1, 33, 9, 41}, {51, 19, 59, 27, 49, 17, 57, 25}, {15, 47, 7, 39, 13, 45, 5, 37}, {63, 31, 55, 23, 61, 29, 53, 21}};

void pfx_rows(PfxWork *k, uint32_t count)
{
    uint32_t w = k->im.w, bi = k->im.swap ? 1u : 0u;
    for (; count && k->row < k->im.h; --count, ++k->row) {
        uint32_t y = k->row;
        uint8_t *yr = k->im.y + (uint64_t)place(&k->im, y) * k->im.y_stride, *cr = k->im.c + (uint64_t)place(&k->im, y) * k->im.c_stride;
        for (uint32_t i = 0; i < PFX_LEVELS; ++i) if (k->used >> i & 1u) read_ahead(k, i, y);
        if (k->used) for (uint32_t x = 0; x < w; ++x) k->out[0][x] = (int16_t)(yr[x] * ONE);
        for (uint32_t i = 0; i < w / 2u; ++i) {
            k->out[1][i] = (int16_t)((cr[2u * i + bi] - 128) * ONE);
            k->out[2][i] = (int16_t)((cr[2u * i + (bi ^ 1u)] - 128) * ONE);
        }
        if (k->set.mini) miniature(k, y);
        if (k->set.mist) mist(k, y);
        if (k->set.keep) keep_colour(k);
        const uint8_t *d = pattern8[y & 7u];
        if (k->used) for (uint32_t x = 0; x < w; ++x) yr[x] = (uint8_t)clampi((k->out[0][x] + d[x & 7u]) >> 6, 0, 255);
        for (uint32_t i = 0; i < w / 2u; ++i) {
            cr[2u * i + bi] = (uint8_t)clampi(((k->out[1][i] + d[i & 7u]) >> 6) + 128, 0, 255);
            cr[2u * i + (bi ^ 1u)] = (uint8_t)clampi(((k->out[2][i] + d[i & 7u]) >> 6) + 128, 0, 255);
        }
    }
}
