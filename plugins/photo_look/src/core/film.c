/* Film look, grain and haze removal. See film.h.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include "film.h"
#pragma STDC FP_CONTRACT OFF       /* the same tables on every machine */

typedef int32_t v4 __attribute__((vector_size(16)));
typedef int16_t h4 __attribute__((vector_size(8)));

static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float absf(float v) { return v < 0 ? -v : v; }
static inline float maxf(float a, float b) { return a > b ? a : b; }
static float rootf(float v)                 /* no maths library in the module */
{
    float r = v > 1.0f ? v : 1.0f;
    for (int i = 0; i < 40; ++i) r = 0.5f * (r + v / r);
    return r;
}
static inline int32_t roundi(float v) { return (int32_t)(v < 0 ? v - 0.5f : v + 0.5f); }

/* ---- the looks ----
 * Own recipes, written down as a tone curve, saturation by hue and brightness, small hue turns and a tint
 * for shadows and highlights. */
typedef struct {
    float contrast;                 /* S curve, 0..0.9 */
    float lift, drop;               /* black goes up to lift, white down to 1-drop */
    float mid;                      /* brightens (+) or darkens (-) the middle */
    float sat, sat_dark, sat_light; /* saturation in the middle, factors for shadows and highlights */
    float blue, green, red;         /* extra saturation per hue */
    float turn_blue, turn_green, turn_red;   /* hue turn, + = towards Cr */
    float deep;                     /* saturated colours get darker */
    float sh_cb, sh_cr, hi_cb, hi_cr;        /* tint of shadows and highlights */
} Look;
static const Look looks[FILM_LOOKS] = {
    {0},
    /* 1 classic: quiet colours, firm contrast */
    {0.45f, 0.010f, 0.010f, -0.010f, 0.78f, 0.90f, 0.80f, -0.10f, -0.12f, 0.02f, -0.06f, 0.06f, 0.00f, 0.16f, 0.006f, -0.004f, -0.004f, 0.002f},
    /* 2 vivid: slide film */
    {0.60f, 0.000f, 0.000f, 0.000f, 1.28f, 1.05f, 0.95f, 0.14f, 0.12f, 0.04f, -0.05f, -0.03f, 0.00f, 0.18f, 0.003f, -0.002f, -0.002f, 0.002f},
    /* 3 soft: portraits */
    {-0.10f, 0.014f, 0.014f, 0.030f, 0.94f, 0.95f, 0.88f, -0.08f, -0.08f, 0.00f, -0.02f, 0.03f, 0.03f, 0.03f, 0.000f, 0.000f, -0.004f, 0.005f},
    /* 4 negative: hard, cool green shadows, warm highlights */
    {0.62f, 0.022f, 0.024f, -0.005f, 0.86f, 0.72f, 0.82f, -0.14f, -0.06f, 0.10f, -0.14f, 0.10f, -0.05f, 0.14f, 0.008f, -0.014f, -0.014f, 0.010f},
    /* 5 cinema: flat and calm */
    {-0.18f, 0.034f, 0.040f, 0.015f, 0.70f, 0.90f, 0.86f, -0.05f, -0.06f, 0.05f, -0.10f, 0.05f, 0.02f, 0.06f, 0.012f, -0.010f, -0.008f, 0.004f},
    /* 6 nostalgic: amber highlights, rich shadows */
    {0.18f, 0.018f, 0.026f, 0.012f, 0.96f, 1.12f, 0.92f, -0.16f, -0.08f, 0.08f, -0.08f, 0.09f, 0.00f, 0.08f, 0.002f, 0.006f, -0.034f, 0.016f},
    /* 7 black and white */
    {0.50f, 0.006f, 0.004f, 0.000f, 0.0f, 0.0f, 0.0f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},
};

static float tone(const Look *k, float y)
{
    float v = y + k->contrast * y * (1.0f - y) * (2.0f * y - 1.0f) + k->mid * 4.0f * y * (1.0f - y);
    return k->lift + v * (1.0f - k->lift - k->drop);
}

/* one colour: y 0..1, cb and cr -0.5..0.5; y0 is the tone curve's result for the same luma */
static void colour(const Look *k, uint32_t look, float y, float cb, float cr, float *y_out, float *cb_out, float *cr_out)
{
    float yo = tone(k, y);
    if (look == 0) { *y_out = y; *cb_out = cb; *cr_out = cr; return; }
    if (look == 7) {                                          /* a light orange filter: skies darker, skin lighter */
        *y_out = clampf(tone(k, clampf(y + 0.30f * cr - 0.14f * cb, 0.0f, 1.0f)), 0.0f, 1.0f);
        *cb_out = *cr_out = 0.0f;
        return;
    }
    float a = absf(cb), b = absf(cr), mag = a > b ? a + 0.4f * b : b + 0.4f * a;
    float part = mag > 1e-4f ? 1.0f / mag : 0.0f;
    float wb = maxf(0.0f, cb - 0.5f * maxf(cr, 0.0f)) * part;           /* how blue, green, red the hue is, 0..1 */
    float wg = maxf(0.0f, -0.5f * cb - 0.7f * cr) * part * 1.2f;
    float wr = maxf(0.0f, cr - 0.3f * absf(cb)) * part;
    float dark = (1.0f - y) * (1.0f - y), light = y * y;
    float s = k->sat * (1.0f + dark * (k->sat_dark - 1.0f) + light * (k->sat_light - 1.0f));
    s += k->sat * (k->blue * wb + k->green * wg + k->red * wr);
    float turn = k->turn_blue * wb + k->turn_green * wg + k->turn_red * wr;
    float cb1 = (cb - turn * cr) * s, cr1 = (cr + turn * cb) * s;
    yo -= k->deep * mag * 4.0f * y * (1.0f - y) * (0.5f + wb * 0.5f);
    /* the tint fades out at pure black and pure white */
    float ends = 1.0f - (2.0f * y - 1.0f) * (2.0f * y - 1.0f) * (2.0f * y - 1.0f) * (2.0f * y - 1.0f);
    cb1 += ends * (k->sh_cb * dark + k->hi_cb * light) * 2.0f;
    cr1 += ends * (k->sh_cr * dark + k->hi_cr * light) * 2.0f;
    yo = clampf(yo, 0.0f, 1.0f);
    /* colours that would leave the RGB range lose saturation instead of clipping, but never more than the
       original picture had: a colour the camera already put on the edge stays as strong as it was */
    float r = 1.402f * cr1, g = -0.344136f * cb1 - 0.714136f * cr1, u = 1.772f * cb1, q = 1.0f;
    float hi = maxf(r, maxf(g, u)), lo = -maxf(-r, maxf(-g, -u));
    if (yo + hi > 1.0f && hi > 1e-5f) q = (1.0f - yo) / hi;
    if (yo + lo < 0.0f && lo < -1e-5f) { float p = yo / -lo; if (p < q) q = p; }
    *y_out = yo; *cb_out = cb1 * q; *cr_out = cr1 * q;
}

void film_tables(FilmTables *t, uint32_t look, uint32_t grain, uint32_t haze)
{
    if (look >= FILM_LOOKS) look = 0;
    if (grain >= FILM_GRAINS) grain = 0;
    if (haze >= FILM_HAZES) haze = 0;
    t->look = look; t->grain = grain; t->haze = haze;
    const Look *k = &looks[look];
    for (uint32_t i = 0; i < 256; ++i) {
        float y = (float)i / 255.0f, o, cb, cr;
        colour(k, look, y, 0.0f, 0.0f, &o, &cb, &cr);
        t->tone[i] = (uint8_t)clampi(roundi(o * 255.0f), 0, 255);
    }
    for (uint32_t r = 0; r < FILM_N; ++r)
        for (uint32_t b = 0; b < FILM_N; ++b)
            for (uint32_t l = 0; l < FILM_N; ++l) {
                float y = (float)(l * 16u) / 255.0f, cb = ((float)(b * 16u) - 128.0f) / 255.0f,
                      cr = ((float)(r * 16u) - 128.0f) / 255.0f, yo, bo, ro, grey, z0, z1;
                if (y > 1.0f) y = 1.0f;
                colour(k, look, y, cb, cr, &yo, &bo, &ro);
                colour(k, look, y, 0.0f, 0.0f, &grey, &z0, &z1);
                int16_t *n = t->node[r][b][l];
                n[0] = (int16_t)roundi((yo - grey) * 255.0f * 32.0f);
                n[1] = (int16_t)roundi((bo * 255.0f + 128.0f) * 32.0f);
                n[2] = (int16_t)roundi((ro * 255.0f + 128.0f) * 32.0f);
                n[3] = 0;
            }
    /* grain: strongest in the lower middle tones, little in highlights, none on pure black and white */
    static const uint8_t strength[4] = {0, 40, 72, 116};          /* 1/16 levels of standard deviation */
    uint32_t s = strength[grain ? (grain - 1u) % 3u + 1u : 0u];
    for (uint32_t i = 0; i < 256; ++i) {
        float y = (float)i / 255.0f, w = 4.0f * y * (1.0f - y);
        w = w * (1.18f - 0.36f * y);
        if (w > 1.0f) w = 1.0f;
        w = w * 0.85f + 0.15f * clampf(y * 8.0f, 0.0f, 1.0f) * clampf((1.0f - y) * 12.0f, 0.0f, 1.0f);
        t->amp[i] = (uint8_t)roundi((float)s * w);
    }
}

/* ---- grain tiles ---- */

/* white noise at (x, y), the same value every time: nothing but the output tile has to be kept */
static int32_t white(uint32_t x, uint32_t y)
{
    uint32_t h = (x * 0x9e3779b1u) ^ (y * 0x85ebca77u) ^ 0x2545f491u;
    h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 12; h *= 0x297a2d39u; h ^= h >> 15;
    return (int32_t)(h & 0xffu) + (int32_t)(h >> 8 & 0xffu) + (int32_t)(h >> 16 & 0xffu) + (int32_t)(h >> 24) - 510;
}

/* One row takes the noise of seven, and the next row all of them but one: they are kept in a ring. */
void film_grain_begin(FilmGrain *g, uint32_t grain) { g->next = 0u; g->coarse = grain > 3u; }
int film_grain_rows(FilmWork *w, FilmGrain *g, uint32_t rows)
{
    /* 7x7 separable filters; fine: about one pixel, coarse: about two, both with the slow part taken out
       by subtracting a wider blur, so the grain does not look like blotches */
    static const int32_t f[2][2][7] = {{{0, 0, 3, 10, 3, 0, 0}, {1, 2, 3, 4, 3, 2, 1}},
                                       {{0, 3, 8, 11, 8, 3, 0}, {4, 5, 5, 5, 5, 5, 4}}};
    for (; rows && g->next < FILM_TILE; --rows, ++g->next) {
        const uint32_t k = g->coarse, y = g->next;
        if (!y) {
            int64_t power = 0;
            int32_t sa = 0, sb = 0;
            for (uint32_t i = 0; i < 7; ++i) { sa += f[k][0][i]; sb += f[k][1][i]; }
            for (uint32_t i = 0; i < 7; ++i)
                for (uint32_t j = 0; j < 7; ++j) {
                    int32_t a = f[k][0][i] * f[k][0][j] * 4096 / (sa * sa), b = f[k][1][i] * f[k][1][j] * 4096 / (sb * sb);
                    g->kernel[i][j] = a - b * 7 / 10;
                    power += (int64_t)g->kernel[i][j] * g->kernel[i][j];
                }
            /* white() has a standard deviation of 147.8; scale the result to 32 */
            float dev = rootf((float)power) * 147.8f;
            g->scale = 32.0f / dev;
        }
        for (uint32_t i = y ? 6u : 0u; i < 7u; ++i)
            for (uint32_t x = 0; x < FILM_TILE + 6u; ++x) g->noise[(y + i) % 7u][x] = (int16_t)white(x, y + i + k * 1000u);
        for (uint32_t x = 0; x < FILM_TILE; ++x) {
            int32_t v = 0;
            for (uint32_t i = 0; i < 7; ++i) {
                const int16_t *n = g->noise[(y + i) % 7u] + x;
                for (uint32_t j = 0; j < 7; ++j) v += g->kernel[i][j] * n[j];
            }
            w->tile[y * FILM_TILE + x] = (int8_t)clampi(roundi((float)v * g->scale), -127, 127);
        }
    }
    return g->next < FILM_TILE;
}
void film_work_init(FilmWork *w, uint32_t grain)
{
    FilmGrain g;
    film_grain_begin(&g, grain);
    while (film_grain_rows(w, &g, FILM_TILE)) {}
}

/* ---- haze ---- */
static uint32_t cell_size(uint32_t v, uint32_t cells)        /* cells of the same size, at most `cells` of them */
{
    uint32_t s = (v + cells - 2u) / (cells - 1u);
    s = (s + 7u) & ~7u;
    return s < 32u ? 32u : s;
}

int film_haze_begin(const FilmImage *im, const FilmTables *t, FilmWork *w)
{
    uint32_t cw = cell_size(im->w, FILM_GRID_W), ch = cell_size(im->h, FILM_GRID_H);
    uint32_t gw = (im->w + cw - 1u) / cw, gh = (im->h + ch - 1u) / ch;
    if (!t->haze || gw < 4u || gh < 4u || gw > FILM_GRID_W || gh > FILM_GRID_H) return 0;
    for (uint32_t i = 0; i < 256; ++i) w->hist[i] = 0, w->light[i][0] = w->light[i][1] = w->light[i][2] = 0;
    return 1;
}

/* darkest colour channel, averaged over 8x8-spaced samples of each cell; its low part per cell */
void film_haze_row(const FilmImage *im, FilmWork *w, uint32_t y, const uint8_t *yr, const uint8_t *cr)
{
    uint32_t cw = cell_size(im->w, FILM_GRID_W), ch = cell_size(im->h, FILM_GRID_H), gw = (im->w + cw - 1u) / cw;
    uint32_t cbi = im->swap ? 1u : 0u;
    if (y % ch == 0) for (uint32_t gx = 0; gx < gw; ++gx) w->least[gx] = 255, w->sum[gx] = w->n[gx] = 0;
    for (uint32_t x = 0; x + 1u < im->w; x += 8u) {
        int32_t l = (yr[x] + yr[x + 1u] + 1) >> 1, b = cr[x + cbi] - 128, r = cr[x + (cbi ^ 1u)] - 128;
        int32_t R = l + ((359 * r) >> 8), G = l - ((88 * b + 183 * r) >> 8), B = l + ((454 * b) >> 8);
        int32_t m = clampi(R < G ? (R < B ? R : B) : (G < B ? G : B), 0, 255);
        uint32_t gx = x / cw;
        if ((uint32_t)m < w->least[gx]) w->least[gx] = (uint32_t)m;
        w->sum[gx] += (uint32_t)m; ++w->n[gx]; ++w->hist[m];
        w->light[m][0] += l; w->light[m][1] += b; w->light[m][2] += r;
    }
    if (y % ch + 8u >= ch || y + 8u >= im->h)                   /* the last sampled row of these cells */
        for (uint32_t gx = 0; gx < gw; ++gx)
            w->veil[y / ch * FILM_GRID_W + gx] = (uint8_t)(w->n[gx] ? (3u * w->least[gx] + w->sum[gx] / w->n[gx]) / 4u : 0u);
}

int film_haze_measure(const FilmImage *im, const FilmTables *t, FilmWork *w, FilmAir *air)
{
    if (!film_haze_begin(im, t, w)) return 0;
    for (uint32_t y = 0; y < im->h; y += 8u)
        film_haze_row(im, w, y, im->y + (uint64_t)y * im->y_stride, im->c + (uint64_t)y * im->c_stride);
    return film_haze_end(im, t, w, air);
}

int film_haze_end(const FilmImage *im, const FilmTables *t, FilmWork *w, FilmAir *air)
{
    static const uint16_t part[FILM_HAZES] = {0, 100, 150, 205};         /* how much of the haze goes, 1/256 */
    uint32_t cw = cell_size(im->w, FILM_GRID_W), ch = cell_size(im->h, FILM_GRID_H);
    uint32_t gw = (im->w + cw - 1u) / cw, gh = (im->h + ch - 1u) / ch, samples = 0;
    for (uint32_t i = 0; i < 256; ++i) samples += w->hist[i];
    if (!samples) return 0;
    /* the air light: mean colour of the haziest half percent */
    uint32_t top = samples / 200u + 1u, level = 255, count = 0;
    while (level > 0 && (count += w->hist[level]) < top) --level;
    int64_t sy = 0, sb = 0, sr = 0, sn = 0;
    for (uint32_t i = level; i < 256; ++i) {
        sy += w->light[i][0]; sb += w->light[i][1]; sr += w->light[i][2]; sn += w->hist[i];
    }
    if (!sn) return 0;
    air->y = (int32_t)(sy / sn); air->cb = (int32_t)(sb / sn) / 2 + 128; air->cr = (int32_t)(sr / sn) / 2 + 128;
    if (air->y < 110) return 0;                                 /* a night picture has no haze to remove */
    if (air->y > 245) air->y = 245;
    /* smooth: 5x5 mean, twice */
    for (uint32_t pass = 0; pass < 2; ++pass) {
        for (uint32_t gy = 0; gy < gh; ++gy)
            for (uint32_t gx = 0; gx < gw; ++gx) {
                uint32_t sum = 0, n = 0;
                for (int32_t j = -2; j <= 2; ++j)
                    for (int32_t i = -2; i <= 2; ++i) {
                        int32_t yy = (int32_t)gy + j, xx = (int32_t)gx + i;
                        if (yy < 0 || xx < 0 || yy >= (int32_t)gh || xx >= (int32_t)gw) continue;
                        sum += w->veil[(uint32_t)yy * FILM_GRID_W + (uint32_t)xx]; ++n;
                    }
                w->tmp[gy * FILM_GRID_W + gx] = (uint8_t)((sum + n / 2u) / n);
            }
        for (uint32_t gy = 0; gy < gh; ++gy)
            for (uint32_t gx = 0; gx < gw; ++gx) w->veil[gy * FILM_GRID_W + gx] = w->tmp[gy * FILM_GRID_W + gx];
    }
    uint32_t most = 256;
    for (uint32_t gy = 0; gy < gh; ++gy)
        for (uint32_t gx = 0; gx < gw; ++gx) {
            uint32_t v = w->veil[gy * FILM_GRID_W + gx];
            v = v > 6u ? v - 6u : 0u;                           /* ordinary blacks are not haze */
            uint32_t veil = v * part[t->haze] / (uint32_t)air->y;       /* 0..256 of the light is haze */
            if (veil > 128u) veil = 128u;                       /* at most twice the contrast */
            uint32_t g = 65536u / (256u - veil);
            if (g > most) most = g;
            w->gain[gy * FILM_GRID_W + gx] = (uint16_t)g;
        }
    return most > 260u;
}

/* ---- the picture ---- */
static uint32_t mix(uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t h = a * 0x9e3779b1u ^ b * 0x85ebca77u ^ c * 0xc2b2ae3du;
    h ^= h >> 15; h *= 0x2c1b3c6du; h ^= h >> 13; h *= 0x297a2d39u; h ^= h >> 16;
    return h;
}

static void look_row(const FilmTables *t, uint8_t *restrict y, uint8_t *restrict c, uint32_t w, uint32_t swap)
{
    const h4 *nodes = (const h4 *)(const void *)t->node;
    uint32_t bi = swap ? 1u : 0u;
    for (uint32_t x = 0; x + 1u < w; x += 2u) {
        uint32_t y0 = y[x], y1 = y[x + 1u], cb = c[x + bi], cr = c[x + (bi ^ 1u)], l = y0 + y1;     /* l 0..510 */
        const h4 *n = nodes + (cr >> 4) * (FILM_N * FILM_N) + (cb >> 4) * FILM_N + (l >> 5);
        int32_t fr = (int32_t)(cr & 15u), fb = (int32_t)(cb & 15u), fl = (int32_t)(l & 31u);
#define V(p) __builtin_convertvector((p), v4)
        v4 a = V(n[0]) * (32 - fl) + V(n[1]) * fl;
        v4 b = V(n[FILM_N]) * (32 - fl) + V(n[FILM_N + 1u]) * fl;
        n += FILM_N * FILM_N;
        v4 d = V(n[0]) * (32 - fl) + V(n[1]) * fl;
        v4 e = V(n[FILM_N]) * (32 - fl) + V(n[FILM_N + 1u]) * fl;
#undef V
        a = a * 16 + (b - a) * fb;
        d = d * 16 + (e - d) * fb;
        v4 v = a * 16 + (d - a) * fr;     /* node units << 13 */
        v = (v + (1 << 17)) >> 18;                                                       /* 1/32 levels -> levels */
        /* Apply the shared luma correction to both tones and clamp Y0, Y1, Cb, Cr together. */
        v4 q = __builtin_shufflevector(v, v, 0, 0, 1, 2) + (v4){t->tone[y0], t->tone[y1], 0, 0};
        q &= q > 0;
        q -= (q - 255) & (q > 255);
        y[x] = (uint8_t)q[0]; y[x + 1u] = (uint8_t)q[1];
        c[x + bi] = (uint8_t)q[2]; c[x + (bi ^ 1u)] = (uint8_t)q[3];
    }
}

static void haze_row(const FilmImage *im, const FilmWork *k, const FilmAir *air, uint8_t *restrict y, uint8_t *restrict c, uint32_t row)
{
    uint32_t cw = cell_size(im->w, FILM_GRID_W), ch = cell_size(im->h, FILM_GRID_H);
    uint32_t gw = (im->w + cw - 1u) / cw, gh = (im->h + ch - 1u) / ch;
    int32_t py = (int32_t)row - (int32_t)ch / 2;                 /* cell centres */
    if (py < 0) py = 0;
    uint32_t gy = (uint32_t)py / ch, fy = (uint32_t)py % ch;
    if (gy >= gh - 1u) { gy = gh - 2u; fy = ch; }
    const uint16_t *a = k->gain + gy * FILM_GRID_W, *b = a + FILM_GRID_W;
    int32_t cba = im->swap ? air->cr : air->cb, cra = im->swap ? air->cb : air->cr;
    for (uint32_t gx = 0; gx <= gw; ++gx) {
        /* the stretch between two cell centres (half a cell at both ends) */
        uint32_t x0 = gx ? (gx - 1u) * cw + cw / 2u : 0u, x1 = gx * cw + cw / 2u;
        if (x0 >= im->w) break;
        if (x1 > im->w) x1 = im->w;
        uint32_t i0 = gx ? gx - 1u : 0u, i1 = gx < gw ? gx : gw - 1u;
        if (i0 >= gw) i0 = gw - 1u;
        int32_t g0 = (int32_t)((a[i0] * (ch - fy) + b[i0] * fy) * 16u / ch), g1 = (int32_t)((a[i1] * (ch - fy) + b[i1] * fy) * 16u / ch);
        int32_t span = gx ? (int32_t)cw : (int32_t)cw / 2, step = (g1 - g0) * 256 / span, g = g0 * 256;
        for (uint32_t x = x0; x + 1u < x1 + 1u && x + 1u < im->w; x += 2u, g += 2 * step) {
            int32_t q = g >> 12;                                 /* 1/256 */
            y[x] = (uint8_t)clampi(air->y + (((y[x] - air->y) * q + 128) >> 8), 0, 255);
            y[x + 1u] = (uint8_t)clampi(air->y + (((y[x + 1u] - air->y) * q + 128) >> 8), 0, 255);
            c[x] = (uint8_t)clampi(cba + (((c[x] - cba) * q + 128) >> 8), 0, 255);
            c[x + 1u] = (uint8_t)clampi(cra + (((c[x + 1u] - cra) * q + 128) >> 8), 0, 255);
        }
    }
}

static void grain_row(const FilmTables *t, const FilmWork *k, uint8_t *restrict y, uint32_t w, uint32_t row, uint32_t seed)
{
    const int8_t *tile = k->tile;
    for (uint32_t x = 0; x < w; x += 64u) {
        uint32_t h = mix(seed, x >> 6, row >> 6), n = w - x < 64u ? w - x : 64u;
        const int8_t *g = tile + ((h & 255u) + (row & 63u)) * FILM_TILE + (h >> 8 & 255u);
        int32_t sign = h >> 16 & 1u ? -1 : 1;
        uint8_t *p = y + x;
        for (uint32_t i = 0; i < n; ++i) p[i] = (uint8_t)clampi(p[i] + ((sign * g[i] * t->amp[p[i]] + 256) >> 9), 0, 255);
    }
}

void film_rows(const FilmImage *im, const FilmTables *t, const FilmWork *w, const FilmAir *air, uint32_t seed,
               uint32_t first, uint32_t count)
{
    for (uint32_t r = first; r < first + count && r < im->h; ++r) {
        uint8_t *y = im->y + (uint64_t)(r - im->top) * im->y_stride, *c = im->c + (uint64_t)(r - im->top) * im->c_stride;
        if (air) haze_row(im, w, air, y, c, r);
        if (t->look) look_row(t, y, c, im->w, im->swap);
        if (t->grain) grain_row(t, w, y, im->w, r, seed);
    }
}
