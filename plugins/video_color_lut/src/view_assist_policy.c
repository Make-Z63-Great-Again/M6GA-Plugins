#include "vcl_view_assist.h"

int vcl_va_feature_allowed(uint32_t master, uint32_t allowed_mask,
                           uint32_t feature)
{
    return master != 0u && feature != 0u &&
           (allowed_mask & feature) == feature;
}

uint32_t vcl_va_log_type(const vcl_va_state *st)
{
    if (!st || !st->log_type_ok || st->log_type >= VCL_LOG_COUNT ||
        !vcl_va_feature_allowed(st->master, st->allowed_mask,
                                VCL_ITEM51_ALLOW_LOG_TYPE))
        return VCL_LOG_NLOG;
    return st->log_type;
}

int vcl_va_active(const vcl_va_state *st)
{
    if (!st)
        return 0;
    int lut_selected = st->lut3d_selected && st->lut3d_active;
    if (!vcl_va_feature_allowed(st->master, st->allowed_mask,
                                VCL_ITEM51_ALLOW_VIEW_ASSIST) ||
        (!st->view_assist_selected && !lut_selected))
        return 0;
    /* View Assist/LUT is a video live-view path; never leak into photo
     * preview or playback contexts that share the native tables. */
    if (st->photo_context)
        return 0;
    return st->native_va_ok && st->native_va == VCL_VA_ON;
}

int vcl_va_custom_lut_allowed(const vcl_va_state *st)
{
    if (!st || !st->lut3d_active ||
        !vcl_va_feature_allowed(st->master, st->allowed_mask,
                                VCL_ITEM51_ALLOW_LUT3D))
        return 0;
    uint32_t mode = st->lut3d_route;
    if (mode >= VCL_VA_MODE_COUNT)
        return 0;
    if (mode != VCL_VA_MODE_MONITOR && mode != VCL_VA_MODE_BOTH)
        return 0;
    if (st->photo_context)
        return st->photo_log_effective;
    return 1;
}

uint32_t vcl_va_effective_strength(const vcl_va_state *st)
{
    if (!st ||
        !vcl_va_feature_allowed(st->master, st->allowed_mask,
                                VCL_ITEM51_ALLOW_LUT3D))
        return VCL_LUT3D_STRENGTH_DEFAULT;
    uint32_t strength = st->lut3d_strength;
    if (strength != VCL_LUT3D_STRENGTH_100 &&
        strength != VCL_LUT3D_STRENGTH_75 &&
        strength != VCL_LUT3D_STRENGTH_50 &&
        strength != VCL_LUT3D_STRENGTH_25)
        return VCL_LUT3D_STRENGTH_DEFAULT;
    return strength;
}

uint32_t vcl_va_effective_kind(const vcl_va_state *st, uint32_t log_type)
{
    if (!st || log_type >= VCL_LOG_COUNT ||
        !vcl_va_feature_allowed(st->master, st->allowed_mask,
                                VCL_ITEM51_ALLOW_LUT3D))
        return VCL_LUT3D_KIND_CREATIVE;
    return (st->lut3d_kind_mask & (UINT32_C(1) << log_type))
        ? VCL_LUT3D_KIND_PASSTHROUGH
        : VCL_LUT3D_KIND_CREATIVE;
}

int vcl_va_select_table(const vcl_va_state *st, uint32_t role,
                        vcl_va_table_selection *out)
{
    if (!st || !out)
        return 0;
    out->source = VCL_VA_SOURCE_NONE;
    out->group = 0u;
    out->variant = 0u;
    out->log_type = VCL_LOG_NLOG;
    if (!vcl_va_active(st) || st->va_index > 1u || st->va_variant > 1u)
        return 0;
    uint32_t type = st->photo_log_effective ? VCL_LOG_NLOG
                                            : vcl_va_log_type(st);
    out->log_type = type;
    out->variant = st->va_variant;
    if (role == VCL_VA_TABLE_CURVE_A) {
        if (!vcl_va_custom_lut_allowed(st))
            return 0;
        out->source = VCL_VA_SOURCE_CUSTOM;
        out->group = type < VCL_LOG_COUNT ? type : 0u;
        return 1;
    }
    if (role != VCL_VA_TABLE_MATRIX && role != VCL_VA_TABLE_CURVE_B)
        return 0;
    if (vcl_va_custom_lut_allowed(st)) {
        out->source = VCL_VA_SOURCE_CUSTOM;
        out->group = type < VCL_LOG_COUNT ? type : 0u;
        return 1;
    }
    if (type == VCL_LOG_NLOG)
        return 0;
    out->source = VCL_VA_SOURCE_STOCK;
    out->group = type - 1u;
    return 1;
}

uint8_t vcl_va_cache_invalidate_value(void)
{
    return VCL_VA_CACHE_BYTE_INVALID;
}

int vcl_va_table_cache_valid(uint8_t cache_byte, uint8_t va_index)
{
    return va_index <= 1u && cache_byte == va_index;
}

static void va_put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void va_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* Stock C2.01 curve_a table: exact sRGB EOTF in Q13 (0..8192)
 * at uniform x = 0, 1/32, ..., 32/32.  The View Assist pipeline runs:
 *   x_in -> curve_a (33 uniform knots) -> 3x3 Q10 matrix -> curve_b (33 knots
 *   at the log-spaced c2 x-positions below). */
static const uint16_t vcl_va_curve_a_srgb[33] = {
    0u, 20u, 42u, 74u, 118u, 172u, 240u, 322u,
    416u, 526u, 652u, 792u, 950u, 1124u, 1316u, 1526u,
    1754u, 2000u, 2266u, 2550u, 2854u, 3180u, 3526u, 3892u,
    4280u, 4690u, 5122u, 5576u, 6052u, 6552u, 7076u, 7622u,
    8192u,
};
static const uint16_t vcl_va_curve_a_c2[31] = {
    0x0020u, 0x0040u, 0x0060u, 0x0080u, 0x00a0u, 0x00c0u, 0x00e0u, 0x0100u,
    0x0120u, 0x0140u, 0x0160u, 0x0180u, 0x01a0u, 0x01c0u, 0x01e0u, 0x0200u,
    0x0220u, 0x0240u, 0x0260u, 0x0280u, 0x02a0u, 0x02c0u, 0x02e0u, 0x0300u,
    0x0320u, 0x0340u, 0x0360u, 0x0380u, 0x03a0u, 0x03c0u, 0x03e0u,
};
static const uint16_t vcl_va_curve_b_c2[31] = {
    0x0002u, 0x0004u, 0x0006u, 0x0008u, 0x000cu, 0x0010u, 0x0018u, 0x0020u,
    0x0030u, 0x0040u, 0x0060u, 0x0080u, 0x00c0u, 0x0100u, 0x0180u, 0x0200u,
    0x0300u, 0x0400u, 0x0600u, 0x0800u, 0x0a00u, 0x0c00u, 0x0e00u, 0x1000u,
    0x1200u, 0x1400u, 0x1600u, 0x1800u, 0x1a00u, 0x1c00u, 0x1e00u,
};
/* Precomputed inverse of vcl_va_curve_a_srgb at {0, c2[0..30], 0x2000}:
 * curve_b(i) must be sampled at u = inv_ca(cb_x[i]) so neutral greys satisfy
 * curve_b(curve_a(u)) = LUT(u, u, u) across the full non-uniform axis. */
static const uint16_t vcl_va_cb_u_q16[33] = {
    0u, 204u, 409u, 614u, 819u, 1228u, 1638u, 2420u,
    3165u, 4480u, 5504u, 7168u, 8571u, 10842u, 12687u, 15686u,
    18171u, 22176u, 25447u, 30809u, 35185u, 38979u, 42329u, 45380u,
    48180u, 50790u, 53238u, 55536u, 57720u, 59798u, 61785u, 63696u,
    65535u,
};
static const uint16_t vcl_va_cb_ident_q13[33] = {
    0u, 26u, 51u, 77u, 102u, 154u, 205u, 303u,
    396u, 560u, 688u, 896u, 1071u, 1355u, 1586u, 1961u,
    2271u, 2772u, 3181u, 3851u, 4398u, 4872u, 5291u, 5673u,
    6023u, 6349u, 6655u, 6942u, 7215u, 7475u, 7723u, 7962u,
    8192u,
};

static uint16_t va_cb_x_q13(uint32_t i)
{
    if (i == 0u)
        return 0u;
    if (i >= 32u)
        return 0x2000u;
    return vcl_va_curve_b_c2[i - 1u];
}

static uint32_t va_eval_ca_q13(uint32_t u_q16)
{
    uint32_t pos = u_q16 * 32u;
    uint32_t i = pos >> 16;
    if (i >= 32u)
        return 8192u;
    uint32_t frac = pos & 0xffffu;
    uint32_t a = vcl_va_curve_a_srgb[i];
    uint32_t b = vcl_va_curve_a_srgb[i + 1u];
    return (a * (65536u - frac) + b * frac + 32768u) >> 16;
}

static uint32_t va_inv_cb_q13(const uint16_t cb[33], uint32_t y_q13)
{
    if (y_q13 <= cb[0])
        return 0u;
    if (y_q13 >= cb[32])
        return 8192u;
    for (uint32_t i = 0u; i < 32u; ++i) {
        if (cb[i + 1u] > cb[i] && y_q13 <= cb[i + 1u]) {
            uint32_t d = (uint32_t)(cb[i + 1u] - cb[i]);
            uint32_t t = y_q13 - (uint32_t)cb[i];
            uint32_t x0 = va_cb_x_q13(i);
            uint32_t x1 = va_cb_x_q13(i + 1u);
            return x0 + (t * (x1 - x0) + d / 2u) / d;
        }
    }
    return 8192u;
}

static int64_t va_iabs64(int64_t v)
{
    return v < 0 ? -v : v;
}

static int64_t va_div_round64(int64_t num, int64_t den)
{
    if (den == 0)
        return 0;
    if (den < 0) {
        num = -num;
        den = -den;
    }
    if (num >= 0)
        return (num + den / 2) / den;
    return -((-num + den / 2) / den);
}

/* Pure int64 Gauss-Jordan solver for 3x3 normal equations in Q20 -> Q10. */
static int va_solve3x3_q10(const int64_t a_in[3][3],
                           const int64_t b_in[3],
                           int32_t out[3])
{
    int64_t max_v = 0;
    for (uint32_t i = 0u; i < 3u; ++i) {
        for (uint32_t j = 0u; j < 3u; ++j) {
            int64_t av = va_iabs64(a_in[i][j]);
            if (av > max_v)
                max_v = av;
        }
        int64_t bv = va_iabs64(b_in[i]);
        if (bv > max_v)
            max_v = bv;
    }
    if (max_v <= 0)
        return 0;
    uint32_t sh = 0u;
    while ((max_v >> sh) > 16384)
        ++sh;
    int64_t m[3][4];
    int64_t max_diag = 0;
    for (uint32_t i = 0u; i < 3u; ++i) {
        for (uint32_t j = 0u; j < 3u; ++j)
            m[i][j] = (a_in[i][j] >> sh) * 64;
        m[i][3] = (b_in[i] >> sh) * 64;
        if (m[i][i] > max_diag)
            max_diag = m[i][i];
    }
    int64_t ridge = max_diag / 512;
    if (ridge < 1)
        ridge = 1;
    for (uint32_t i = 0u; i < 3u; ++i)
        m[i][i] += ridge;

    for (uint32_t col = 0u; col < 3u; ++col) {
        uint32_t piv_r = col;
        int64_t piv_abs = va_iabs64(m[col][col]);
        for (uint32_t r = col + 1u; r < 3u; ++r) {
            int64_t ra = va_iabs64(m[r][col]);
            if (ra > piv_abs) {
                piv_abs = ra;
                piv_r = r;
            }
        }
        if (piv_abs < 16)
            return 0;
        if (piv_r != col) {
            for (uint32_t c = col; c < 4u; ++c) {
                int64_t tmp = m[col][c];
                m[col][c] = m[piv_r][c];
                m[piv_r][c] = tmp;
            }
        }
        int64_t pv = m[col][col];
        for (uint32_t c = col; c < 4u; ++c) {
            int64_t v = m[col][c];
            int64_t q = (v == pv) ? (INT64_C(1) << 20)
                                  : va_div_round64(v * (INT64_C(1) << 20), pv);
            m[col][c] = q;
        }
        for (uint32_t r = 0u; r < 3u; ++r) {
            if (r == col)
                continue;
            int64_t f = m[r][col];
            m[r][col] = 0;
            for (uint32_t c = col + 1u; c < 4u; ++c) {
                int64_t prod = f * m[col][c];
                int64_t sub = prod >= 0 ? (prod + (INT64_C(1) << 19)) >> 20
                                        : -((-prod + (INT64_C(1) << 19)) >> 20);
                m[r][c] -= sub;
            }
        }
    }
    for (uint32_t i = 0u; i < 3u; ++i) {
        int64_t v = m[i][3] >= 0 ? (m[i][3] + 512) >> 10
                                 : -((-m[i][3] + 512) >> 10);
        if (v < -2047)
            v = -2047;
        if (v > 2047)
            v = 2047;
        out[i] = (int32_t)v;
    }
    return 1;
}

/* Neutral axis of the LUT at one code, as a code again. */
static uint32_t va_neutral_q16(const vcl_lut3d_state *lut, uint16_t u)
{
    uint16_t rgb[3] = {0u, 0u, 0u};
    if (!vcl_lut3d_sample_q16(lut, u, u, u, rgb))
        return u;
    return ((uint32_t)rgb[0] + rgb[1] + rgb[2] + 1u) / 3u;
}

/* The public service accepts one profile for both displays. Use the legacy
 * rear monitor calibration, with the stock curve A and curve B knot spacing. */
static const struct {
    int16_t matrix[9];
    uint16_t curve_b[33];
} builtin_preview[2] = {
    { /* S-Log3 */
        {1743, -736, 18, -188, 1377, -166, 8, -316, 1332},
        {0, 0, 0, 0, 0, 0, 0, 1, 1, 9, 97,
         277, 423, 651, 843, 1241, 1640, 2425, 3289, 4861, 5978, 6640,
         7092, 7395, 7608, 7759, 7872, 7931, 8131, 8140, 8140, 8140, 8140},
    },
    { /* Log3G10 */
        {2030, -922, -84, -182, 1536, -330, -104, -548, 1676},
        {0, 0, 0, 0, 0, 0, 0, 0, 0, 28, 96,
         316, 542, 900, 1230, 1882, 2518, 3826, 4972, 6360, 7078, 7484,
         7724, 7876, 7972, 8038, 8084, 8116, 8140, 8158, 8170, 8182, 8190},
    },
};

int vcl_va_build_record(const vcl_lut3d_state *lut, uint32_t strength,
                        uint32_t log_type, uint32_t kind, int tone_recorded,
                        uint8_t out[VCL_VA_RECORD_BYTES])
{
    if (!out || log_type >= VCL_LOG_COUNT || kind >= VCL_LUT3D_KIND_COUNT)
        return 0;
    for (uint32_t i = 0u; i < VCL_VA_RECORD_BYTES; ++i)
        out[i] = 0u;
    if (strength > 100u)
        strength = 100u;
    uint32_t w = (strength * 32768u + 50u) / 100u;
    uint32_t inv = 32768u - w;
    int active = lut && vcl_lut3d_active(lut);

    int builtin = !active && log_type != VCL_LOG_NLOG;
    int creative = active && !tone_recorded && kind == VCL_LUT3D_KIND_CREATIVE;
    uint16_t decode[33];
    if (creative && !vcl_log_decode_curve33(log_type, decode))
        return 0;
    uint16_t cb_lut[33];
    for (uint32_t i = 0u; i < 33u; ++i) {
        uint16_t q = 0u;
        if (active) {
            uint16_t u = vcl_va_cb_u_q16[i];
            uint16_t rgb[3] = {0u, 0u, 0u};
            if (vcl_lut3d_sample_q16(lut, u, u, u, rgb)) {
                uint64_t avg = ((uint64_t)rgb[0] + rgb[1] + rgb[2] + 1u) / 3u;
                uint64_t v = (avg * 8192u + 32767u) / 65535u;
                if (v > 0x2000u)
                    v = 0x2000u;
                q = (uint16_t)v;
            }
        }
        cb_lut[i] = active && tone_recorded ? vcl_va_cb_ident_q13[i] : q;
    }

    int32_t fit_mat[3][3] = {
        {1024, 0, 0},
        {0, 1024, 0},
        {0, 0, 1024},
    };
    if (active) {
        static const uint16_t grid[] = {
            13107u, 18022u, 22937u, 27852u, 32768u,
            37683u, 42598u, 47513u, 52428u,
        };
        int64_t xtx[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
        int64_t xtz[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}};
        uint32_t samples = 0u;
        /* What the display stage receives for each grid code. */
        enum { N = sizeof(grid) / sizeof(grid[0]) };
        int64_t seen[N];
        for (uint32_t i = 0u; i < N; ++i)
            seen[i] = va_eval_ca_q13(tone_recorded ? va_neutral_q16(lut, grid[i]) : grid[i]);
        for (uint32_t ri = 0u; ri < N; ++ri) {
            int64_t xr = seen[ri];
            for (uint32_t gi = 0u; gi < N; ++gi) {
                int64_t xg = seen[gi];
                for (uint32_t bi = 0u; bi < N; ++bi) {
                    uint16_t rgb[3] = {0u, 0u, 0u};
                    if (!vcl_lut3d_sample_q16(lut, grid[ri], grid[gi],
                                              grid[bi], rgb))
                        continue;
                    uint32_t yq[3];
                    int clipped = 0;
                    for (uint32_t c = 0u; c < 3u; ++c) {
                        yq[c] = (uint32_t)(((uint64_t)rgb[c] * 8192u +
                                            32767u) / 65535u);
                        if (yq[c] <= 123u || yq[c] >= 8028u) {
                            clipped = 1;
                            break;
                        }
                    }
                    if (clipped)
                        continue;
                    int64_t x[3] = {
                        xr, xg, seen[bi],
                    };
                    int64_t z[3] = {
                        va_inv_cb_q13(cb_lut, yq[0]),
                        va_inv_cb_q13(cb_lut, yq[1]),
                        va_inv_cb_q13(cb_lut, yq[2]),
                    };
                    for (uint32_t i = 0u; i < 3u; ++i) {
                        for (uint32_t j = 0u; j < 3u; ++j)
                            xtx[i][j] += x[i] * x[j];
                        for (uint32_t o = 0u; o < 3u; ++o)
                            xtz[o][i] += x[i] * z[o];
                    }
                    ++samples;
                }
            }
        }
        if (samples >= 8u) {
            int32_t solved[3][3];
            int ok = 1;
            for (uint32_t o = 0u; o < 3u; ++o) {
                if (!va_solve3x3_q10(xtx, xtz[o], solved[o])) {
                    ok = 0;
                    break;
                }
            }
            if (ok) {
                for (uint32_t o = 0u; o < 3u; ++o)
                    for (uint32_t c = 0u; c < 3u; ++c)
                        fit_mat[o][c] = solved[o][c];
            }
        }
    }

    out[0] = 1u;
    out[1] = 1u;
    for (uint32_t o = 0u; o < 3u; ++o) {
        for (uint32_t c = 0u; c < 3u; ++c) {
            int64_t ident = o == c ? 1024 : 0;
            int64_t num = (int64_t)fit_mat[o][c] * (int64_t)w +
                          ident * (int64_t)inv;
            int64_t v = num >= 0 ? (num + 16384) / 32768
                                 : -((-num + 16384) / 32768);
            if (builtin)
                v = builtin_preview[log_type - 1u].matrix[o * 3u + c];
            if (v < -2047)
                v = -2047;
            if (v > 2047)
                v = 2047;
            va_put16(out + 2u + 2u * (o * 3u + c), (uint16_t)(int16_t)v);
        }
    }
    va_put32(out + 20u, 1u);

    uint8_t *ca = out + 0x18u;
    /* Creative cubes expect decoded input. Recorded tone must not be applied twice. */
    for (uint32_t i = 0u; i < 33u; ++i) {
        uint16_t q = creative ?
            (uint16_t)va_eval_ca_q13((uint32_t)decode[i] << 3) : vcl_va_curve_a_srgb[i];
        va_put16(ca + 2u * i, q);
    }
    for (uint32_t i = 0u; i < 31u; ++i)
        va_put16(ca + 0x42u + 2u * i, vcl_va_curve_a_c2[i]);

    uint8_t *cb = out + 0x98u;
    for (uint32_t i = 0u; i < 33u; ++i) {
        uint16_t q = 0u;
        if (active) {
            uint64_t ident = (uint64_t)vcl_va_cb_ident_q13[i];
            uint64_t mixed = ((uint64_t)cb_lut[i] * w + ident * inv +
                              16384u) >> 15;
            if (mixed > 0x2000u)
                mixed = 0x2000u;
            q = (uint16_t)mixed;
        }
        va_put16(cb + 2u * i, builtin ? builtin_preview[log_type - 1u].curve_b[i] : q);
    }
    for (uint32_t i = 0u; i < 31u; ++i)
        va_put16(cb + 0x42u + 2u * i, vcl_va_curve_b_c2[i]);
    return 1;
}
