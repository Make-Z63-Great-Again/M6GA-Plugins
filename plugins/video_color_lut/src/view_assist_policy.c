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
