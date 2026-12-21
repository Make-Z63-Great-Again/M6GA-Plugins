#include "prc_record_policy.h"

#include <stdio.h>
#include <string.h>

static int checks_run;
static int checks_failed;

#define CHECK(cond)                                                         \
    do {                                                                    \
        ++checks_run;                                                       \
        if (!(cond)) {                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            ++checks_failed;                                                \
        }                                                                   \
    } while (0)

int main(void)
{
    prc_record_policy_config_t policy;
    memset(&policy, 0xa5, sizeof(policy));
    CHECK(prc_record_policy_config(&policy) == 1);
    CHECK(sizeof(policy) == 288u);
    CHECK(prc_record_policy_config(NULL) == 0);

    CHECK(policy.stock_slot == 0x009f3400u);
    CHECK(policy.open_slot == 0x00bb5600u);
    CHECK(policy.stock_count == 5u && policy.open_count == 4u);
    CHECK(policy.stock_header == 0x20000u);
    CHECK(policy.handle_tag == 0x50u && policy.handle_index_max == 10u);
    CHECK(policy.file_type_h265 == 2u && policy.file_type_h26510 == 3u);
    CHECK(policy.uhd_size == 2u);
    CHECK(policy.rate_first == 6u && policy.rate_last == 8u);
    CHECK(policy.mode_explicit == 2u && policy.opengate_kind == 2u);
    CHECK(policy.auto_enabled == 1u && policy.stage_reject == 5u);
    CHECK(policy.kind_h265 == 1u);
    CHECK(policy.pair_key == 2u && policy.pair_open[0] == 0x0f00u &&
          policy.pair_open[1] == 0x0a00u);
    CHECK(policy.reg_in_size[0] == 0x7e9000u &&
          policy.reg_in_size[1] == 0xa8c000u);
    CHECK(policy.reg_out_size[0] == 0x960000u &&
          policy.reg_out_size[1] == 0xc80000u);
    CHECK(policy.bld_rows_low[0] == 0x870u &&
          policy.bld_rows_low[1] == 0x880u &&
          policy.bld_rows_high == 0x440u);
    CHECK(policy.bld_rows_out == 0xa00u &&
          policy.bld_rows_out_low == 0x500u);
    CHECK(policy.bld_extra_in == 0x400440u &&
          policy.bld_extra_out == 0x400500u);
    CHECK(policy.stop_open_arg == 3u && policy.stop_stock_arg == 2u &&
          policy.stop_surface_rows == 0xa00u);
    CHECK(policy.geom_width == 6064u && policy.geom_height_in == 3432u &&
          policy.geom_height_out == 4040u);
    CHECK(policy.geom_sel_idx == 14u && policy.geom_default_idx == 3u);
    CHECK(policy.rate_k0 == 1u && policy.rate_k1_max == 1u &&
          policy.rate_k2 == 2u && policy.rate_in_rows == 0x870u &&
          policy.rate_out_rows == 0xa00u);
    CHECK(policy.nctg_mode == 2u && policy.nctg_proxy == 0u &&
          policy.nctg_in == 0x08700f00u && policy.nctg_out == 0x0a000f00u);
    CHECK(policy.reserved[0] == 0u && policy.reserved[1] == 0u &&
          policy.reserved[2] == 0u && policy.reserved[3] == 0u);

    /* Legal H.265 choice matrix. */
    CHECK(prc_record_choice(&policy, 2u, 2u, 6u, 2u, 7u, 2u) == 2u);
    CHECK(prc_record_choice(&policy, 2u, 2u, 8u, 2u, 7u, 2u) == 2u);
    CHECK(prc_record_choice(&policy, 3u, 2u, 6u, 2u, 7u, 2u) == 3u);
    CHECK(prc_record_choice(&policy, 2u, 1u, 7u, 2u, 7u, 2u) == 0u);
    CHECK(prc_record_choice(&policy, 2u, 2u, 5u, 2u, 7u, 2u) == 0u);
    CHECK(prc_record_choice(&policy, 2u, 2u, 9u, 2u, 7u, 2u) == 0u);
    CHECK(prc_record_choice(&policy, 2u, 2u, 7u, 2u, 7u, 1u) == 0u);
    CHECK(prc_record_choice(&policy, 6u, 2u, 7u, 2u, 7u, 2u) == 0u);
    CHECK(prc_record_choice(&policy, 3u, 2u, 7u, 2u, 5u, 2u) == 0u);
    CHECK(prc_record_choice(NULL, 2u, 2u, 7u, 2u, 7u, 2u) == 0u);

    /* writer registration rewrites both observed descriptors. */
    uint32_t size = 0x7e9000u, half = 0x0f00u, rows = 0x870u;
    CHECK(prc_record_reg_rewrite(&policy, &size, &half, &rows) == 1);
    CHECK(size == 0x960000u && half == 0x500000u && rows == 0xa00u);
    size = 0xa8c000u; half = 0x1400u; rows = 0x870u;
    CHECK(prc_record_reg_rewrite(&policy, &size, &half, &rows) == 1);
    CHECK(size == 0xc80000u && half == 0x640000u && rows == 0xa00u);
    size = 0x1234u; half = 0x0f00u; rows = 0x870u;
    CHECK(prc_record_reg_rewrite(&policy, &size, &half, &rows) == 0);
    CHECK(size == 0x1234u && half == 0x0f00u && rows == 0x870u);
    CHECK(prc_record_reg_rewrite(NULL, &size, &half, &rows) == 0);

    /* builder rewrites both descriptor shapes and rejects others. */
    size = 0x440000u; half = 0xa8c000u; rows = 0x870u; uint32_t extra = 0u;
    CHECK(prc_record_bld_rewrite(&policy, &size, &half, &rows, &extra) == 1);
    CHECK(size == 0x500000u && half == 0xc80000u && rows == 0xa00u &&
          extra == 0u);
    size = 0x550000u; half = 0x7e9000u; rows = 0x880u; extra = 0u;
    CHECK(prc_record_bld_rewrite(&policy, &size, &half, &rows, &extra) == 1);
    CHECK(size == 0x640000u && half == 0x960000u && rows == 0xa00u);
    size = 0x440000u; half = 0xaa0000u; rows = 0x440u; extra = 0x400440u;
    CHECK(prc_record_bld_rewrite(&policy, &size, &half, &rows, &extra) == 1);
    CHECK(size == 0x500000u && half == 0xc80000u && rows == 0x500u &&
          extra == 0x400500u);
    size = 0x440000u; half = 0xaa0000u; rows = 0x440u; extra = 0u;
    CHECK(prc_record_bld_rewrite(&policy, &size, &half, &rows, &extra) == 0);
    size = 0x7e9000u; half = 0xaa0000u; rows = 0x440u; extra = 0x400440u;
    CHECK(prc_record_bld_rewrite(&policy, &size, &half, &rows, &extra) == 0);

    /* stop, geometry, rate and NCTG rewrites. */
    CHECK(prc_record_stop_arg(&policy, 3u, 7u, 7u, 0xa00u, 1) == 2u);
    CHECK(prc_record_stop_arg(&policy, 3u, 7u, 8u, 0xa00u, 1) == 3u);
    CHECK(prc_record_stop_arg(&policy, 3u, 7u, 7u, 0x870u, 1) == 3u);
    CHECK(prc_record_stop_arg(&policy, 3u, 7u, 7u, 0xa00u, 0) == 3u);
    CHECK(prc_record_stop_arg(&policy, 2u, 7u, 7u, 0xa00u, 1) == 2u);
    CHECK(prc_record_fix_rows(&policy, 6064u, 3432u) == 4040u);
    CHECK(prc_record_fix_rows(&policy, 6064u, 3400u) == 3400u);
    CHECK(prc_record_fix_rows(&policy, 6000u, 3432u) == 3432u);
    const uint32_t key_ok[4] = {1u, 1u, 2u, 7u};
    const uint32_t key_bad[4] = {1u, 2u, 2u, 7u};
    CHECK(prc_record_rate_rows(&policy, key_ok, 0x870u) == 0xa00u);
    CHECK(prc_record_rate_rows(&policy, key_bad, 0x870u) == 0x870u);
    CHECK(prc_record_rate_rows(&policy, key_ok, 0x880u) == 0x880u);
    CHECK(prc_record_nctg_value(&policy, 2u, 0u, 0x08700f00u) == 0x0a000f00u);
    CHECK(prc_record_nctg_value(&policy, 2u, 1u, 0x08700f00u) == 0x08700f00u);
    CHECK(prc_record_nctg_value(&policy, 1u, 0u, 0x08700f00u) == 0x08700f00u);
    CHECK(prc_record_nctg_value(&policy, 2u, 0u, 0x08700e00u) == 0x08700e00u);

    if (checks_failed != 0) {
        fprintf(stderr, "prores_ctrl record policy: %d of %d checks failed\n",
                checks_failed, checks_run);
        return 1;
    }
    printf("prores_ctrl record policy: %d checks passed\n", checks_run);
    return 0;
}
