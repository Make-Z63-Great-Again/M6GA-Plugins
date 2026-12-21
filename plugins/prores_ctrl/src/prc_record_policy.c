#include "prc_record_policy.h"

int prc_record_policy_config(prc_record_policy_config_t *out)
{
    if (!out)
        return 0;
    prc_record_policy_config_t c = {0};
    c.stock_slot = UINT32_C(0x9f3400);
    c.open_slot = UINT32_C(0xbb5600);
    c.stock_count = 5u;
    c.open_count = 4u;
    c.stock_header = UINT32_C(0x20000);
    c.handle_tag = UINT32_C(0x50);
    c.handle_index_max = 10u;
    c.file_type_h265 = 2u;
    c.file_type_h26510 = 3u;
    c.uhd_size = 2u;
    c.rate_first = 6u;
    c.rate_last = 8u;
    c.mode_explicit = 2u;
    c.opengate_kind = 2u; /* FX_Z63_H265_OPENGATE */
    c.auto_enabled = 1u;
    c.stage_reject = 5u;
    c.kind_h265 = 1u; /* FX_Z63_RECORD_KIND_H265 */
    c.pair_key = 2u;
    c.pair_open[0] = UINT32_C(0x0f00);
    c.pair_open[1] = UINT32_C(0x0a00);
    c.reg_in_size[0] = UINT32_C(0x7e9000);
    c.reg_in_size[1] = UINT32_C(0xa8c000);
    c.reg_in_half[0] = UINT32_C(0x0f00);
    c.reg_in_half[1] = UINT32_C(0x1400);
    c.reg_in_rows[0] = UINT32_C(0x870);
    c.reg_in_rows[1] = UINT32_C(0x870);
    c.reg_out_size[0] = UINT32_C(0x960000);
    c.reg_out_size[1] = UINT32_C(0xc80000);
    c.reg_out_half[0] = UINT32_C(0x500000);
    c.reg_out_half[1] = UINT32_C(0x640000);
    c.reg_out_rows[0] = UINT32_C(0xa00);
    c.reg_out_rows[1] = UINT32_C(0xa00);
    c.bld_rows_low[0] = UINT32_C(0x870);
    c.bld_rows_low[1] = UINT32_C(0x880);
    c.bld_rows_high = UINT32_C(0x440);
    c.bld_size_in[0] = UINT32_C(0x440000);
    c.bld_size_in[1] = UINT32_C(0x550000);
    c.bld_size_out[0] = UINT32_C(0x500000);
    c.bld_size_out[1] = UINT32_C(0x640000);
    c.bld_half_in[0] = UINT32_C(0xa8c000);
    c.bld_half_in[1] = UINT32_C(0xaa0000);
    c.bld_half_in[2] = UINT32_C(0x7e9000);
    c.bld_half_in[3] = UINT32_C(0x7f8000);
    c.bld_half_out[0] = UINT32_C(0xc80000);
    c.bld_half_out[1] = UINT32_C(0xc80000);
    c.bld_half_out[2] = UINT32_C(0x960000);
    c.bld_half_out[3] = UINT32_C(0x960000);
    c.bld_rows_out = UINT32_C(0xa00);
    c.bld_rows_out_low = UINT32_C(0x500);
    c.bld_extra_in = UINT32_C(0x400440);
    c.bld_extra_out = UINT32_C(0x400500);
    c.stop_open_arg = 3u;
    c.stop_stock_arg = 2u;
    c.stop_surface_rows = UINT32_C(0xa00);
    c.geom_width = 6064u;
    c.geom_height_in = 3432u;
    c.geom_height_out = 4040u;
    c.geom_sel_idx = 14u;
    c.geom_default_idx = 3u;
    c.rate_k0 = 1u;
    c.rate_k1_max = 1u;
    c.rate_k2 = 2u;
    c.rate_in_rows = UINT32_C(0x870);
    c.rate_out_rows = UINT32_C(0xa00);
    c.nctg_mode = 2u;
    c.nctg_proxy = 0u;
    c.nctg_in = UINT32_C(0x08700f00);
    c.nctg_out = UINT32_C(0x0a000f00);
    *out = c;
    return 1;
}

uint32_t prc_record_choice(const prc_record_policy_config_t *policy,
                           uint32_t type, uint32_t uhd_size, uint32_t rate,
                           uint32_t size10, uint32_t rate10, uint32_t mode)
{
    if (!policy)
        return 0u;
    uint32_t size = type == policy->file_type_h26510 ? size10 : uhd_size;
    uint32_t chosen = type == policy->file_type_h26510 ? rate10 : rate;
    if ((type != policy->file_type_h265 && type != policy->file_type_h26510) ||
        size != policy->uhd_size ||
        chosen < policy->rate_first || chosen > policy->rate_last ||
        mode != policy->mode_explicit)
        return 0u;
    return type;
}

int prc_record_reg_rewrite(const prc_record_policy_config_t *policy,
                           uint32_t *size, uint32_t *half, uint32_t *rows)
{
    if (!policy || !size || !half || !rows)
        return 0;
    for (uint32_t i = 0u; i < PRC_REC_REG_RULES; ++i) {
        if (*size == policy->reg_in_size[i] &&
            *half == policy->reg_in_half[i] &&
            *rows == policy->reg_in_rows[i]) {
            *size = policy->reg_out_size[i];
            *half = policy->reg_out_half[i];
            *rows = policy->reg_out_rows[i];
            return 1;
        }
    }
    return 0;
}

static uint32_t prc_bld_size(const prc_record_policy_config_t *policy,
                             uint32_t value)
{
    for (uint32_t i = 0u; i < PRC_REC_SIZE_RULES; ++i)
        if (value == policy->bld_size_in[i])
            return policy->bld_size_out[i];
    return 0u;
}

static uint32_t prc_bld_half(const prc_record_policy_config_t *policy,
                             uint32_t value)
{
    for (uint32_t i = 0u; i < PRC_REC_HALF_RULES; ++i)
        if (value == policy->bld_half_in[i])
            return policy->bld_half_out[i];
    return 0u;
}

int prc_record_bld_rewrite(const prc_record_policy_config_t *policy,
                           uint32_t *size, uint32_t *half, uint32_t *rows,
                           uint32_t *extra)
{
    if (!policy || !size || !half || !rows || !extra)
        return 0;
    uint32_t out_size = prc_bld_size(policy, *size);
    uint32_t out_half = prc_bld_half(policy, *half);
    if (!out_size || !out_half)
        return 0;
    int low = *rows == policy->bld_rows_low[0] ||
              *rows == policy->bld_rows_low[1];
    if (low) {
        *size = out_size;
        *half = out_half;
        *rows = policy->bld_rows_out;
        return 1;
    }
    if (*rows == policy->bld_rows_high && *extra == policy->bld_extra_in) {
        *size = out_size;
        *half = out_half;
        *rows = policy->bld_rows_out_low;
        *extra = policy->bld_extra_out;
        return 1;
    }
    return 0;
}

uint32_t prc_record_stop_arg(const prc_record_policy_config_t *policy,
                             uint32_t arg, uint32_t record_id,
                             uint32_t surface_id, uint32_t surface_rows,
                             int surface_ok)
{
    if (policy && surface_ok && arg == policy->stop_open_arg &&
        surface_id == record_id &&
        surface_rows == policy->stop_surface_rows)
        return policy->stop_stock_arg;
    return arg;
}

uint32_t prc_record_fix_rows(const prc_record_policy_config_t *policy,
                             uint32_t width, uint32_t height)
{
    if (policy && width == policy->geom_width &&
        height == policy->geom_height_in)
        return policy->geom_height_out;
    return height;
}

uint32_t prc_record_rate_rows(const prc_record_policy_config_t *policy,
                              const uint32_t key[4], uint32_t rows)
{
    if (policy && key && key[0] == policy->rate_k0 &&
        key[1] <= policy->rate_k1_max && key[2] == policy->rate_k2 &&
        key[3] >= policy->rate_first && key[3] <= policy->rate_last &&
        rows == policy->rate_in_rows)
        return policy->rate_out_rows;
    return rows;
}

uint32_t prc_record_nctg_value(const prc_record_policy_config_t *policy,
                               uint32_t mode, uint32_t proxy, uint32_t value)
{
    if (policy && mode == policy->nctg_mode &&
        proxy == policy->nctg_proxy && value == policy->nctg_in)
        return policy->nctg_out;
    return value;
}
