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

int vcl_va_build_record(const vcl_lut3d_state *lut, uint32_t strength,
                        uint32_t log_type, uint32_t kind,
                        uint8_t out[VCL_VA_RECORD_BYTES])
{
    if (!out || log_type >= VCL_LOG_COUNT)
        return 0;
    for (uint32_t i = 0u; i < VCL_VA_RECORD_BYTES; ++i)
        out[i] = 0u;
    if (strength > 100u)
        strength = 100u;
    uint32_t w = (strength * 32768u + 50u) / 100u;
    uint32_t inv = 32768u - w;
    int active = lut && vcl_lut3d_active(lut);
    uint16_t pr[3] = {0u, 0u, 0u};
    uint16_t pg[3] = {0u, 0u, 0u};
    uint16_t pb[3] = {0u, 0u, 0u};
    int sampled = active &&
        vcl_lut3d_sample_q16(lut, 16384u, 0u, 0u, pr) &&
        vcl_lut3d_sample_q16(lut, 0u, 16384u, 0u, pg) &&
        vcl_lut3d_sample_q16(lut, 0u, 0u, 16384u, pb);
    out[0] = 1u;
    out[1] = 1u;
    for (uint32_t o = 0u; o < 3u; ++o) {
        int64_t raw[3] = {0, 0, 0};
        if (sampled) {
            raw[0] = ((int64_t)pr[o] * 1024 + 8192) / 16384;
            raw[1] = ((int64_t)pg[o] * 1024 + 8192) / 16384;
            raw[2] = ((int64_t)pb[o] * 1024 + 8192) / 16384;
        }
        int64_t sum = raw[0] + raw[1] + raw[2];
        int64_t coeff[3] = {0, 0, 0};
        if (!sampled || sum <= 0) {
            coeff[o] = 1024;
        } else {
            for (uint32_t c = 0u; c < 3u; ++c) {
                int64_t n = raw[c];
                if (n < 0)
                    coeff[c] = -((-n * 1024 + sum / 2) / sum);
                else
                    coeff[c] = (n * 1024 + sum / 2) / sum;
            }
            coeff[2] = 1024 - coeff[0] - coeff[1];
        }
        for (uint32_t c = 0u; c < 3u; ++c) {
            int64_t ident = o == c ? 1024 : 0;
            int64_t num = coeff[c] * (int64_t)w + ident * (int64_t)inv;
            int64_t v = num >= 0 ? (num + 16384) / 32768
                                 : -((-num + 16384) / 32768);
            if (v < -2047)
                v = -2047;
            if (v > 2047)
                v = 2047;
            va_put16(out + 2u + 2u * (o * 3u + c), (uint16_t)(int16_t)v);
        }
    }
    va_put32(out + 20u, 1u);

    uint8_t *ca = out + 0x18u;
    uint16_t decode[33];
    if (kind == VCL_LUT3D_KIND_PASSTHROUGH) {
        for (uint32_t i = 0u; i < 33u; ++i)
            decode[i] = (uint16_t)(i * 0x100u);
    } else if (!vcl_log_decode_curve33(log_type, decode)) {
        return 0;
    }
    for (uint32_t i = 0u; i < 33u; ++i)
        va_put16(ca + 2u * i, decode[i]);
    for (uint32_t i = 0u; i < 31u; ++i)
        va_put16(ca + 0x42u + 2u * i, vcl_va_curve_a_c2[i]);

    uint8_t *cb = out + 0x98u;
    for (uint32_t i = 0u; i < 33u; ++i) {
        uint32_t u = (i * 65535u + 16u) / 32u;
        uint16_t rgb[3] = {0u, 0u, 0u};
        uint16_t q = 0u;
        if (active &&
            vcl_lut3d_sample_q16(lut, (uint16_t)u, (uint16_t)u,
                                 (uint16_t)u, rgb)) {
            uint64_t avg = ((uint64_t)rgb[0] + rgb[1] + rgb[2] + 1u) / 3u;
            uint64_t v = (avg * 8192u + 32767u) / 65535u;
            if (v > 0x2000u)
                v = 0x2000u;
            uint64_t ident = (uint64_t)i * 0x100u;
            uint64_t mixed = (v * w + ident * inv + 16384u) >> 15;
            if (mixed > 0x2000u)
                mixed = 0x2000u;
            q = (uint16_t)mixed;
        }
        va_put16(cb + 2u * i, q);
    }
    for (uint32_t i = 0u; i < 31u; ++i)
        va_put16(cb + 0x42u + 2u * i, vcl_va_curve_b_c2[i]);
    return 1;
}
