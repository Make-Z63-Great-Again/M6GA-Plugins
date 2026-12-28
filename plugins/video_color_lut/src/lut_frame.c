#include "vcl_lut_frame.h"

#include <stddef.h>

/* Inverse matrix scaled by 65535 * 4096, forward by 2^20 / 65535.
 * Y spans 876 codes, Cb/Cr span 896. Apply the RGB difference to the
 * original codes so identity cubes also preserve excursions and headroom. */
typedef struct {
    int r_cr, g_cb, g_cr, b_cb;
    int yr, yg, yb, ur, ug, vg, vb;
} coefficients;

static const coefficients bt709 = {
    471792, -56120, -140245, 555917, 2980, 10024, 1012, -1643, -5525, -6511, -657
};
static const coefficients bt2020 = {
    441773, -49298, -171171, 563646, 3682, 9503, 831, -2002, -5166, -6591, -577
};

static int fits(const uint8_t *p, uint32_t bytes, uint32_t pitch, uint32_t row, uint32_t count)
{
    return p && (uintptr_t)p <= UINTPTR_MAX - bytes && pitch >= row &&
           (uint64_t)(count - 1u) * pitch + row <= bytes;
}

static int overlaps(const void *p, size_t n, const void *q, size_t m)
{
    uintptr_t a = (uintptr_t)p, b = (uintptr_t)q;
    return a <= b ? b - a < n : a - b < m;
}

static int valid(const vcl_planes *p, uint32_t row, uint32_t h, uint32_t ch)
{
    return p && fits(p->y, p->y_bytes, p->y_pitch, row, h) &&
           fits(p->uv, p->uv_bytes, p->uv_pitch, row, ch) &&
           !overlaps(p->y, p->y_bytes, p->uv, p->uv_bytes);
}

static int writable(const vcl_lut3d_state *grid, const vcl_planes *src,
                    const uint8_t *p, uint32_t bytes)
{
    return !overlaps(p, bytes, grid, sizeof(*grid)) &&
           !overlaps(p, bytes, src->y, src->y_bytes) &&
           !overlaps(p, bytes, src->uv, src->uv_bytes);
}

static int sample(const uint8_t *p, uint32_t x, unsigned packing)
{
    if (packing == VCL_NV12)
        return p[x] * 4;
    int be = packing == VCL_BE10_420 || packing == VCL_BE10_422;
    uint32_t lane = x % 3u, shift = be ? 6u - lane * 2u : lane * 2u;
    p += (x / 3u) * 4u + lane;
    return ((p[be] | (p[!be] << 8)) >> shift) & 1023;
}

static void put(uint8_t *p, uint32_t x, int code, int64_t delta, uint32_t bits, unsigned packing)
{
    /* Round the signed difference only once, in native sample units. */
    if (packing == VCL_NV12) {
        bits += 2;
        code >>= 2;
    }
    int64_t half = (int64_t)1 << (bits - 1u);
    code += (int)(delta < 0 ? -((-delta + half) >> bits) : (delta + half) >> bits);
    if (packing == VCL_NV12) {
        p[x] = (uint8_t)(code < 0 ? 0 : code > 255 ? 255 : code);
        return;
    }
    int be = packing == VCL_BE10_420 || packing == VCL_BE10_422;
    code = code < 0 ? 0 : code > 1023 ? 1023 : code;
    uint32_t lane = x % 3u, shift = be ? 6u - lane * 2u : lane * 2u;
    p += (x / 3u) * 4u + lane;
    int word = ((p[be] | (p[!be] << 8)) & ~(1023 << shift)) | (code << shift);
    p[be] = (uint8_t)word;
    p[!be] = (uint8_t)(word >> 8);
}

static uint16_t rgb(int q12)
{
    return q12 <= 0 ? 0 : q12 >= 65535 * 4096 ? 65535 : (uint16_t)((q12 + 2048) >> 12);
}

static uint16_t decode(const uint16_t curve[33], uint16_t code)
{
    uint32_t pos = (uint32_t)code * 32u, i = pos / 65535u, f = pos % 65535u;
    uint32_t a = curve[i], b = curve[i + (i < 32u)];
    return (uint16_t)((a * (65535u - f) + b * f + 4096u) / 8192u);
}

int vcl_lut3d_render_frame(const vcl_lut3d_state *grid, const vcl_frame_spec *spec,
                           const vcl_planes *src, const vcl_planes *scratch,
                           vcl_frame_outputs *out)
{
    if (!out)
        return 0;
    out->monitor = out->record = NULL;
    if (!spec || spec->video != 1u || spec->log_type >= VCL_LOG_COUNT ||
        (spec->packing != VCL_XV15 && spec->packing != VCL_XV20 &&
         spec->packing != VCL_BE10_420 && spec->packing != VCL_NV12 &&
         spec->packing != VCL_BE10_422) ||
        (spec->matrix != VCL_MATRIX_709 && spec->matrix != VCL_MATRIX_2020) ||
        spec->kind >= VCL_LUT3D_KIND_COUNT || spec->route >= VCL_VA_MODE_COUNT ||
        spec->strength > 100u || !spec->width || spec->width > UINT16_MAX ||
        (spec->width & 1u) || !spec->height || spec->height > UINT16_MAX)
        return 0;
    unsigned packing = spec->packing;
    uint32_t rows = (packing == VCL_XV20 || packing == VCL_BE10_422) ? 1u : 2u;
    uint32_t row = packing == VCL_NV12 ? spec->width : (spec->width + 2u) / 3u * 4u;
    uint32_t ch = spec->height / rows;
    if (spec->height % rows || !valid(src, row, spec->height, ch))
        return 0;
    if (!spec->route || !spec->strength) {
        out->monitor = out->record = src;
        return 1;
    }
    if (!vcl_lut3d_active(grid) || spec->generation != grid->generation ||
        spec->grid_log != spec->log_type || !valid(scratch, row, spec->height, ch) ||
        !writable(grid, src, scratch->y, scratch->y_bytes) ||
        !writable(grid, src, scratch->uv, scratch->uv_bytes))
        return 0;
    const coefficients *m = spec->matrix == VCL_MATRIX_709 ? &bt709 : &bt2020;
    uint16_t curve[33];
    int creative = spec->kind == VCL_LUT3D_KIND_CREATIVE;
    if (creative && !vcl_log_decode_curve33(spec->log_type, curve))
        return 0;
    for (uint32_t y = 0; y < ch; ++y) {
        const uint8_t *uv = src->uv + y * src->uv_pitch;
        uint8_t *dst_uv = scratch->uv + y * scratch->uv_pitch;
        /* Seed spare bits and any incomplete word. Leave row padding alone. */
        for (uint32_t i = 0; i < row; ++i)
            dst_uv[i] = uv[i];
        for (uint32_t j = 0; j < rows; ++j) {
            uint32_t line = rows * y + j;
            for (uint32_t i = 0; i < row; ++i)
                scratch->y[line * scratch->y_pitch + i] = src->y[line * src->y_pitch + i];
        }
        for (uint32_t x = 0; x < spec->width; x += 2u) {
            int u = sample(uv, x, packing) - 512, v = sample(uv, x+1, packing) - 512;
            int64_t du = 0, dv = 0;
            for (uint32_t j = 0; j < rows; ++j) {
                uint32_t line = rows * y + j;
                const uint8_t *luma = src->y + line * src->y_pitch;
                uint8_t *dst = scratch->y + line * scratch->y_pitch;
                for (uint32_t k = x; k < x + 2; ++k) {
                    int code = sample(luma, k, packing), t = (code - 64) * 306428;
                    uint16_t r = rgb(t + m->r_cr * v), g = rgb(t + m->g_cb * u + m->g_cr * v);
                    uint16_t b = rgb(t + m->b_cb * u), mapped[3];
                    if (!vcl_lut3d_sample_mix_q16(grid, creative ? decode(curve, r) : r,
                            creative ? decode(curve, g) : g, creative ? decode(curve, b) : b,
                            spec->strength, mapped))
                        return 0;
                    int dr = mapped[0] - r, dg = mapped[1] - g, db = mapped[2] - b;
                    put(dst, k, code, m->yr * dr + m->yg * dg + m->yb * db, 20, packing);
                    du += m->ur * dr + m->ug * dg + 7168 * db;
                    dv += 7168 * dr + m->vg * dg + m->vb * db;
                }
            }
            put(dst_uv, x, u + 512, du, rows == 2 ? 22 : 21, packing);
            put(dst_uv, x+1, v + 512, dv, rows == 2 ? 22 : 21, packing);
        }
    }
    out->monitor = (spec->route & VCL_VA_MODE_MONITOR) ? scratch : src;
    out->record = (spec->route & VCL_VA_MODE_BURN) ? scratch : src;
    return 1;
}
