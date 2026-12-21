#include "fenestra_opengate_service.h"
#include "opengate_config.h"
#include "opengate_policy.h"

#include <stdio.h>
#include <string.h>

static unsigned checks;
static unsigned failures;

#define CHECK(expr)                                                            \
    do {                                                                       \
        ++checks;                                                              \
        if (!(expr)) {                                                         \
            ++failures;                                                        \
            printf("FAIL opengate_config_test.c:%u: %s\n",                     \
                   (unsigned)__LINE__, #expr);                                 \
        }                                                                      \
    } while (0)

int main(void) {
    og_policy_config_t c;
    og_af_policy_config_t a;
    CHECK(!og_policy_config(NULL));
    CHECK(!og_af_policy_config(NULL));
    CHECK(og_policy_config(&c));
    CHECK(og_af_policy_config(&a));

    static const uint32_t reserved[4] = {0u, 0u, 0u, 0u};
    CHECK(memcmp(c.reserved, reserved, sizeof(reserved)) == 0);
    CHECK(memcmp(a.reserved, reserved, sizeof(reserved)) == 0);
    CHECK(c.kind_4k == OG_KIND_4K && c.kind_6k == OG_KIND_6K);
    CHECK(c.kind_h265 == 2u);
    CHECK(c.file_h265_8 == 2u);
    CHECK(c.file_h265_10 == 3u);
    CHECK(c.file_prores_422 == 4u);
    CHECK(c.file_prores_raw == 5u);
    CHECK(c.file_nraw == 6u);
    CHECK(c.movie_ready == 1u && c.pipe_running == 2u);
    CHECK(c.pipe_class_first == 6u && c.pipe_class_last == 11u);
    CHECK(c.nraw_rate_first == OG_NRAW_RATE_30 &&
          c.nraw_rate_last == OG_NRAW_RATE_24);
    CHECK(c.prores_rate_first == OG_NRAW_RATE_30 &&
          c.prores_rate_last == OG_NRAW_RATE_24);
    CHECK(c.plan_area == 4u);
    CHECK((c.plan_6k_mask & (1u << 5)) != 0u);
    CHECK((c.plan_6k_mask & (1u << 6)) != 0u);
    CHECK((c.plan_6k_mask & (1u << 9)) != 0u);
    CHECK((c.plan_6k_mask & (1u << 10)) != 0u);
    CHECK((c.plan_6k_mask & (1u << 12)) != 0u);
    CHECK((c.plan_4k_mask & (1u << 11)) != 0u);
    CHECK((c.plan_4k_mask & (1u << 13)) != 0u);
    CHECK((c.plan_6k_mask & c.plan_4k_mask) == 0u);
    for (uint32_t i = 0u; i < OG_SYNC_WORD_COUNT; ++i) {
        CHECK(c.sync[i * 3u] == og_sync_words[i].stock);
        CHECK(c.sync[i * 3u + 1u] == og_sync_words[i].open);
        CHECK(c.sync[i * 3u + 2u] == og_sync_words[i].kind);
    }
    CHECK(c.rec6_width == 6064u && c.rec6_open_rows == 4040u);
    CHECK(c.hdr_stock_rows[0] == 2276u && c.hdr_open_rows[0] == 2692u);
    CHECK(c.hdr_stock_rows[1] == 3410u && c.hdr_open_rows[1] == 4040u);
    CHECK(c.hdr_ratio_stock[0] == 4u && c.hdr_ratio_open[0] == 6u);
    CHECK(c.hdr_ratio_stock[1] == 6u && c.hdr_ratio_open[1] == 6u);
    CHECK(c.hdr_ratio_tail == 4u);
    CHECK(c.hdr_ifd_area_stock[0] == 4u && c.hdr_ifd_area_open[0] == 6u);
    CHECK(c.hdr_ifd_width_stock[0] == 4032u &&
          c.hdr_ifd_width_open[0] == 4032u);
    CHECK(c.hdr_ifd_width_stock[1] == 6048u &&
          c.hdr_ifd_width_open[1] == 6048u);
    CHECK(c.hdr_ifd_rows_stock[0] == 2268u &&
          c.hdr_ifd_rows_open[0] == 2688u);
    CHECK(c.hdr_ifd_rows_stock[1] == 3402u &&
          c.hdr_ifd_rows_open[1] == 4032u);
    CHECK(c.dims_width == 6064u && c.dims_rows_stock == 3432u &&
          c.dims_rows_open == 4040u);
    CHECK(c.sens_width == 6064u && c.sens_rows_open == 4040u);
    CHECK(c.row_mixed_a == 3432u && c.row_mixed_b == 4040u);
    CHECK(c.leaf_in0_val == 0u && c.leaf_in14_val == 1u);
    CHECK(c.leaf_in24_min == 3u && c.leaf_in24_max == 4u);
    CHECK(c.leaf_in4_val == 3u && c.leaf_sel_area == 4u);
    CHECK(c.eb40_4k_rin == 2288u && c.eb40_4k_rout == 2692u);
    CHECK(c.ebc0_6k_rin == 3410u && c.ebc0_6k_rout == 4040u);
    CHECK(c.ec38_width_a == 3466u && c.ec38_width_b == 4032u);
    CHECK(c.ee00_6k_rin == 3402u && c.ee00_6k_rout == 4032u);
    CHECK(c.classify_in0 == 5u && c.classify_first == 10u &&
          c.classify_last == 13u && c.classify_mode == 8u);
    CHECK(c.frame8_first == 0x3109u && c.frame8_last == 0x310bu);
    CHECK(c.frame10_first == 0x311au && c.frame10_last == 0x311cu);
    CHECK(c.frame_add == 7u);
    CHECK(c.prores_rows[0] == 4u && c.prores_rows[1] == 6u &&
          c.prores_rows[2] == 5376u && c.prores_rows[3] == 3024u &&
          c.prores_rows[4] == 3584u);
    CHECK(c.prores_rows[15] == 5u && c.prores_rows[16] == 4u &&
          c.prores_rows[17] == 4040u && c.prores_rows[18] == 2276u &&
          c.prores_rows[19] == 2692u);

    CHECK(a.af_area == 4u && a.af_zero_area == 0u && a.af_prop_key == 0x2024u);
    CHECK(a.af_type_6k_mask == ((1u << 10) | (1u << 12)));
    CHECK(a.af_type_4k_mask == ((1u << 11) | (1u << 13)));
    CHECK(a.af_grid_type == 0xCu &&
          a.af_grid_type_mask == UINT32_C(0xfffffffe));
    CHECK(a.af_grid_selector_offset == 8u);
    CHECK(a.af_grid_kind_count == OG_AF_GRID_KIND_COUNT &&
          a.af_grid_kind_limit == 8u);
    CHECK(a.af_disp_area == 4u && a.af_disp_row == 2u &&
          a.af_disp_new_area == 0u && a.af_disp_new_row == 2u);
    CHECK(a.af_lit_stock == 4u && a.af_lit_area == 4u &&
          a.af_lit_exclude_w1 == 6u && a.af_lit_new == 0u);
    CHECK(a.af_bounds[0] == 1024u && a.af_bounds[1] == 682u &&
          a.af_bounds[6] == 0u && a.af_bounds[7] == 682u);
    CHECK(a.af_bounds[8] == 1600u && a.af_bounds[8 + 7] == 1132u);
    CHECK(a.af_bounds[16] == 1600u && a.af_bounds[16 + 7] == 1026u);

    CHECK(sizeof(og_policy_config_t) + sizeof(uint32_t) ==
          sizeof(FxZ63OpenGatePolicySet));
    CHECK(sizeof(og_af_policy_config_t) + sizeof(uint32_t) ==
          sizeof(FxZ63OpenGateAfPolicySet));

    if (failures) {
        printf("FAIL opengate_config: %u/%u assertions failed\n", failures, checks);
        return 1;
    }
    printf("PASS opengate_config: %u assertions\n", checks);
    return 0;
}
