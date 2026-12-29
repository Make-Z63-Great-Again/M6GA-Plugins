/* See lut.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "lut.h"
#include <float.h>
#pragma STDC FP_CONTRACT OFF

/* ---- text ---- */
static const char *blank(const char *s) { while (*s == ' ' || *s == '\t') ++s; return s; }
static const char *number(const char *s, float *out)          /* 0 when there is none */
{
    s = blank(s);
    int neg = *s == '-', digits = 0, exp = 0;
    if (*s == '-' || *s == '+') ++s;
    uint64_t v = 0;
    for (; *s >= '0' && *s <= '9'; ++s, ++digits) { if (v < 100000000000000000u) v = v * 10u + (uint64_t)(*s - '0'); else ++exp; }
    if (*s == '.')
        for (++s; *s >= '0' && *s <= '9'; ++s, ++digits)
            if (v < 100000000000000000u) { v = v * 10u + (uint64_t)(*s - '0'); --exp; }
    if (!digits) return 0;
    if (*s == 'e' || *s == 'E') {
        const char *p = s + 1;
        int en = *p == '-', e = 0;
        if (*p == '-' || *p == '+') ++p;
        if (*p < '0' || *p > '9') return 0;
        for (; *p >= '0' && *p <= '9'; ++p) if (e < 1000) e = e * 10 + (*p - '0');
        exp += en ? -e : e;
        s = p;
    }
    if (*s && *s != ' ' && *s != '\t') return 0;
    double d = (double)v;
    if (exp > 60) exp = 60;
    if (exp < -60) exp = -60;
    for (; exp > 0; --exp) d *= 10.0;
    for (; exp < 0; ++exp) d /= 10.0;
    if (d > FLT_MAX) return 0;  /* An infinite domain endpoint breaks interpolation. */
    *out = (float)(neg ? -d : d);
    return s;
}
static const char *word(const char *s, const char *w)         /* what follows the keyword, or 0 */
{
    while (*w) if (*s++ != *w++) return 0;
    return *s == ' ' || *s == '\t' || !*s ? s : 0;
}
static int three(const char *s, float v[3])
{
    for (int i = 0; i < 3; ++i) if (!(s = number(s, &v[i]))) return 0;
    return !*blank(s);
}

static uint32_t take_line(LutFile *f)
{
    const char *s = blank(f->line), *a;
    float v[3];
    if (!*s || *s == '#') return LUT_OK;
    if ((*s >= '0' && *s <= '9') || *s == '-' || *s == '+' || *s == '.') {
        if (!f->n) return LUT_KIND;
        if (!three(s, v) || f->have >= LUT_NODES(f->n)) return LUT_TEXT;
        if (f->have - f->first >= f->room) return LUT_BIG;
        for (int i = 0; i < 3; ++i) {
            float x = (v[i] + 0.5f) * 32767.0f + 0.5f;
            f->rgb[(f->have - f->first) * 3u + (uint32_t)i] = (uint16_t)(x < 0.0f ? 0.0f : x > 65535.0f ? 65535.0f : x);
        }
        ++f->have;
        return LUT_OK;
    }
    if ((a = word(s, "LUT_3D_SIZE"))) {
        float n;
        if (f->n || !number(a, &n)) return LUT_TEXT;
        if (n < 2.0f || n > (float)LUT_SIZE_MAX || n != (float)(uint32_t)n) return LUT_KIND;
        f->n = (uint32_t)n;
        return f->room < 2u * f->n * f->n ? LUT_BIG : LUT_OK;
    }
    if (word(s, "LUT_1D_SIZE")) return LUT_KIND;
    if ((a = word(s, "DOMAIN_MIN"))) return three(a, f->lo) ? LUT_OK : LUT_TEXT;
    if ((a = word(s, "DOMAIN_MAX"))) return three(a, f->hi) ? LUT_OK : LUT_TEXT;
    if ((a = word(s, "LUT_3D_INPUT_RANGE"))) {
        if (!(a = number(a, &v[0])) || !number(a, &v[1])) return LUT_TEXT;
        for (int i = 0; i < 3; ++i) { f->lo[i] = v[0]; f->hi[i] = v[1]; }
        return LUT_OK;
    }
    /* TITLE and keywords this reader does not know */
    return (*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') ? LUT_OK : LUT_TEXT;
}

void lut_begin(LutFile *f, uint16_t *rgb, uint32_t room_nodes)
{
    f->rgb = rgb; f->room = room_nodes; f->first = f->n = f->have = f->error = f->len = 0;
    for (int i = 0; i < 3; ++i) { f->lo[i] = 0.0f; f->hi[i] = 1.0f; }
}
uint32_t lut_feed(LutFile *f, const uint8_t *data, uint32_t bytes)
{
    for (uint32_t i = 0; i < bytes && !f->error; ++i) {
        uint8_t c = data[i];
        if (c == '\n' || c == '\r') { f->line[f->len] = 0; f->len = 0; f->error = take_line(f); }
        else if (c == 0xefu || c == 0xbbu || c == 0xbfu) continue;            /* a UTF-8 mark at the start */
        else if (!c) f->error = LUT_TEXT;
        else if (f->len < sizeof f->line - 1u) f->line[f->len++] = (char)c;   /* longer: only a comment or title */
    }
    return f->error;
}
static int valid_domain(const LutFile *f)
{
    for (int i = 0; i < 3; ++i)
        if (!__builtin_isfinite(f->lo[i]) || !__builtin_isfinite(f->hi[i]) || !(f->hi[i] - f->lo[i] > 0.001f)) return 0;
    return 1;
}

uint32_t lut_end(LutFile *f)
{
    if (!f->error && f->len) { f->line[f->len] = 0; f->len = 0; f->error = take_line(f); }
    if (!f->error && !f->n) f->error = LUT_KIND;
    if (!f->error && f->have != LUT_NODES(f->n)) f->error = LUT_TEXT;
    if (!f->error && !valid_domain(f)) f->error = LUT_TEXT;
    return f->error;
}

/* ---- colour ---- */
int lut_color(const LutFile *f, const float in[3], float out[3])
{
    const uint32_t step[3] = {3u, 3u * f->n, 3u * f->n * f->n};
    uint32_t at = 0;
    float q[3];
    for (int i = 2; i >= 0; --i) {
        float t = (in[i] - f->lo[i]) / (f->hi[i] - f->lo[i]) * (float)(f->n - 1u);
        /* what is far outside the table stays at its edge, what is just outside goes on in a straight line */
        const float over = 0.07f * (float)(f->n - 1u);
        t = t < -over ? -over : t > (float)(f->n - 1u) + over ? (float)(f->n - 1u) + over : t;
        int32_t k = t < 0.0f ? 0 : (int32_t)t;
        if (k > (int32_t)f->n - 2) k = (int32_t)f->n - 2;
        q[i] = t - (float)k;
        if (i == 2) {
            const uint32_t plane = f->n * f->n, start = (uint32_t)k * plane;
            if (start < f->first || start + 2u * plane > f->have) return 0;
        }
        at += (uint32_t)k * step[i];
    }
    const uint16_t *p = f->rgb + (at - 3u * f->first);
    /* from the near corner to the far one, along the axes in order of their fraction */
    int a = 0, b = 1, c = 2, t;
    if (q[a] < q[b]) { t = a; a = b; b = t; }
    if (q[b] < q[c]) { t = b; b = c; c = t; }
    if (q[a] < q[b]) { t = a; a = b; b = t; }
    const uint16_t *p1 = p + step[a], *p2 = p1 + step[b], *p3 = p2 + step[c];
    for (int i = 0; i < 3; ++i) {
        float v0 = p[i], v1 = p1[i], v2 = p2[i], v3 = p3[i];
        out[i] = (v0 + q[a] * (v1 - v0) + q[b] * (v2 - v1) + q[c] * (v3 - v2)) / 32767.0f - 0.5f;
    }
    return 1;
}

enum { SY = 3, SR = SY * LUT_GRID, SB = SR * LUT_GRID };
static int16_t q6(float v) { v = v * 64.0f; v = v < -32000.0f ? -32000.0f : v > 32000.0f ? 32000.0f : v; return (int16_t)(v < 0.0f ? v - 0.5f : v + 0.5f); }
uint32_t lut_bake(LutTable *t, const LutFile *f, uint32_t percent, uint32_t cb)
{
    if (!valid_domain(f)) return 0; /* partial windows can arrive before lut_end validates the final domain */
    if (cb == 0u) t->at[LUT_VALUES] = 0;
    uint32_t baked = 0;
    const float mix = (float)percent / 100.0f, b0 = (float)cb * 8.0f - 128.0f;
    for (uint32_t cr = 0; cr < LUT_GRID; ++cr)
        for (uint32_t i = 0; i < LUT_GRID; ++i) {
            const float y0 = (float)i * 8.0f, r0 = (float)cr * 8.0f - 128.0f;
            const float in[3] = {(y0 + 1.402f * r0) / 255.0f, (y0 - 0.344136f * b0 - 0.714136f * r0) / 255.0f,
                                 (y0 + 1.772f * b0) / 255.0f};
            float o[3];
            if (!lut_color(f, in, o)) continue;
            const float y = (0.299f * o[0] + 0.587f * o[1] + 0.114f * o[2]) * 255.0f;
            const float b = (o[2] * 255.0f - y) / 1.772f, r = (o[0] * 255.0f - y) / 1.402f;
            int16_t *e = t->at + cb * SB + cr * SR + i * SY;
            e[0] = q6(y0 + mix * (y - y0));
            e[1] = q6(128.0f + b0 + mix * (b - b0));
            e[2] = q6(128.0f + r0 + mix * (r - r0));
            ++baked;
        }
    return baked;
}

typedef int16_t V16 __attribute__((vector_size(8)));
typedef int32_t V32 __attribute__((vector_size(16)));
static inline V32 wide(const int16_t *p)
{
    /* Six-byte stride. Each halfword is aligned and the fourth lane is ignored. */
    V16 v;
#if defined(__aarch64__) && defined(__ARM_NEON)
    /* With -mstrict-align, memcpy otherwise expands to four scalar loads per node. */
    __asm__("ld1 {%0.4h}, [%1]" : "=w"(v) : "r"(p), "m"(*(const int16_t (*)[4])p));
#else
    __builtin_memcpy(&v, p, sizeof v);
#endif
    return __builtin_convertvector(v, V32);
}
/* Three bits per axis give 512 combinations of tetrahedral offsets and weights, independent of the LUT. */
typedef struct { uint16_t s1, s2; uint8_t a, b, c, d; } Weights;
static Weights weights[8][8][8];

static void init_weights(void)
{
    for (int fb = 0; fb < 8; ++fb)
        for (int fr = 0; fr < 8; ++fr) {
            const int hi = fb >= fr ? fb : fr, lo = fb >= fr ? fr : fb;
            const int chroma = fb >= fr ? SB : SR;
            for (int fy = 0; fy < 8; ++fy) {
                const int f1 = fy >= hi ? fy : hi, f3 = fy <= lo ? fy : lo;
                const int f2 = fy >= hi ? hi : fy <= lo ? lo : fy;
                const int s1 = fy >= hi ? SY : chroma;
                const int s2 = fy >= lo ? SY + chroma : SB + SR;
                weights[fb][fr][fy] = (Weights){(uint16_t)s1, (uint16_t)s2,
                    (uint8_t)(8 - f1), (uint8_t)(f1 - f2), (uint8_t)(f2 - f3), (uint8_t)f3};
            }
        }
}

static inline V32 look(const int16_t *cell, const Weights *line, uint32_t y)
{
    const int16_t *p = cell + (y >> 3) * SY;
    const Weights *w = &line[y & 7u];
    return wide(p) * w->a + wide(p + w->s1) * w->b + wide(p + w->s2) * w->c + wide(p + SY + SB + SR) * w->d;
}

static inline void apply_rows(const LutTable *t, uint8_t *y, uint8_t *c, uint32_t y_stride, uint32_t c_stride,
                              uint32_t width, uint32_t rows, uint32_t swap, uint32_t step)
{
    if (!weights[0][0][0].a) init_weights();
    const uint32_t ib = swap ? 1u : 0u, ir = ib ^ 1u;
    for (uint32_t r = 0; r < rows; ++r, y += y_stride, c += c_stride)
        for (uint32_t x = 0; x + 1u < width; x += step) {
            const uint32_t cb = c[x + ib], cr = c[x + ir];
            const int16_t *cell = t->at + (cb >> 3) * SB + (cr >> 3) * SR;
            const Weights *line = weights[cb & 7u][cr & 7u];
            const V32 a = look(cell, line, y[x]);
            const V32 b = y[x + 1u] == y[x] ? a : look(cell, line, y[x + 1u]);
            /* Double each luma and sum paired chroma for a single rounding and saturation step. */
            V32 q = (__builtin_shufflevector(a, b, 0, 4, 1, 2) +
                     __builtin_shufflevector(a, b, 0, 4, 5, 6) + 512) >> 10;
            q &= q > 0;
            q -= (q - 255) & (q > 255);
            y[x] = (uint8_t)q[0]; y[x + 1u] = (uint8_t)q[1];
            c[x + ib] = (uint8_t)q[2]; c[x + ir] = (uint8_t)q[3];
        }
}

void lut_rows(const LutTable *t, uint8_t *y, uint8_t *c, uint32_t y_stride, uint32_t c_stride, uint32_t width,
              uint32_t rows, uint32_t swap)
{
    apply_rows(t, y, c, y_stride, c_stride, width, rows, swap, 2u);
}

void lut_haze_rows(const LutTable *t, uint8_t *y, uint8_t *c, uint32_t width, uint32_t rows, uint32_t swap)
{
    apply_rows(t, y, c, width, width, width, rows, swap, 8u);
}
