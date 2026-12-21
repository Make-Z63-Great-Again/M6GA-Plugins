#include "opengate_config.h"

int og_policy_config(og_policy_config_t *out)
{
    if (!out)
        return 0;
    og_policy_config_t c = {0};
    c.kind_4k = 4u;
    c.kind_6k = 6u;
    c.kind_h265 = 2u;
    c.file_h265_8 = 2u;
    c.file_h265_10 = 3u;
    c.file_prores_422 = 4u;
    c.file_prores_raw = 5u;
    c.file_nraw = 6u;
    c.movie_ready = 1u;
    c.pipe_running = 2u;
    c.pipe_class_first = 6u;
    c.pipe_class_last = 11u;
    c.nraw_rate_first = 6u;
    c.nraw_rate_last = 8u;
    c.prores_422_base = 1u;
    c.prores_raw_base = 3u;
    c.prores_request_span = 2u;
    c.prores_rate_first = 6u;
    c.prores_rate_last = 8u;
    c.plan_area = 4u;
    c.plan_6k_mask = (1u << 5) | (1u << 6) | (1u << 9) | (1u << 10) | (1u << 12);
    c.plan_4k_mask = (1u << 11) | (1u << 13);
    c.select_always_mask = (1u << 0) | (1u << 1) | (1u << 23);
    c.select_ext_mask = (1u << 2) | (1u << 3) | (1u << 4) | (1u << 8);
    c.select_ext_min = 2u;
    c.select_ext_areas_mask = (1u << 4) | (1u << 5);
    c.select_noext_area4_mask = (1u << 4) | (1u << 8);
    c.select_area4_mask = (1u << 5) | (1u << 10) | (1u << 12);
    c.select_area45_mask = (1u << 6) | (1u << 9) | (1u << 11) | (1u << 13);
    c.select_flags_mask = 1u;
    c.select_fallback_max_area = 1u;
    static const uint32_t sync[OG_POLICY_SYNC_COUNT * 3u] = {
        3432u, 4040u, 0u, /* RAW stream source rows, area 3 */
        3432u, 4040u, 0u, /* readout rows, area 3 */
        3432u, 4038u, 4u, /* 4K reduction record input rows */
        3432u, 4038u, 4u, /* 4K vertical block input rows */
        2288u, 2692u, 4u, /* 4K vertical block output rows */
        3432u, 4040u, 0u, /* size function rectangle rows */
        3402u, 4032u, 6u, /* 6K active rows */
        14u, 4u, 6u,      /* 6K active top */
        2268u, 2688u, 4u, /* 4K active rows */
        10u, 2u, 4u,      /* 4K active top */
    };
    for (uint32_t i = 0u; i < OG_POLICY_SYNC_COUNT * 3u; ++i)
        c.sync[i] = sync[i];
    c.rec6_width = 6064u;
    c.rec6_open_rows = 4040u;
    c.hdr_stock_rows[0] = 2276u;
    c.hdr_stock_rows[1] = 3410u;
    c.hdr_open_rows[0] = 2692u;
    c.hdr_open_rows[1] = 4040u;
    c.hdr_ratio_stock[0] = 4u;
    c.hdr_ratio_stock[1] = 6u;
    c.hdr_ratio_open[0] = 6u;
    c.hdr_ratio_open[1] = 6u;
    c.hdr_ratio_tail = 4u;
    c.hdr_ifd_area_stock[0] = 4u;
    c.hdr_ifd_area_stock[1] = 6u;
    c.hdr_ifd_area_open[0] = 6u;
    c.hdr_ifd_area_open[1] = 6u;
    c.hdr_ifd_ratio_stock[0] = 4u;
    c.hdr_ifd_ratio_stock[1] = 4u;
    c.hdr_ifd_ratio_open[0] = 4u;
    c.hdr_ifd_ratio_open[1] = 4u;
    c.hdr_ifd_width_stock[0] = 4032u;
    c.hdr_ifd_width_stock[1] = 6048u;
    c.hdr_ifd_width_open[0] = 4032u;
    c.hdr_ifd_width_open[1] = 6048u;
    c.hdr_ifd_rows_stock[0] = 2268u;
    c.hdr_ifd_rows_stock[1] = 3402u;
    c.hdr_ifd_rows_open[0] = 2688u;
    c.hdr_ifd_rows_open[1] = 4032u;
    c.dims_width = 6064u;
    c.dims_rows_stock = 3432u;
    c.dims_rows_open = 4040u;
    c.sens_width = 6064u;
    c.sens_rows_open = 4040u;
    c.row_mixed_a = 3432u;
    c.row_mixed_b = 4040u;
    c.leaf_in0_val = 0u;
    c.leaf_in14_val = 1u;
    c.leaf_in24_min = 3u;
    c.leaf_in24_max = 4u;
    c.leaf_in4_val = 3u;
    c.leaf_sel_area = 4u;
    c.leaf_field1c_val = 1u;
    c.eb40_h265_width = 6064u;
    c.eb40_h265_rin = 3432u;
    c.eb40_h265_rout = 4040u;
    c.eb40_4k_width = 4040u;
    c.eb40_4k_rin = 2288u;
    c.eb40_4k_rout = 2692u;
    c.ebc0_h265_width = 6064u;
    c.ebc0_h265_rin = 3432u;
    c.ebc0_h265_rout = 4040u;
    c.ebc0_4k_width = 4040u;
    c.ebc0_4k_rin = 2276u;
    c.ebc0_4k_rout = 2692u;
    c.ebc0_6k_width = 6060u;
    c.ebc0_6k_rin = 3410u;
    c.ebc0_6k_rout = 4040u;
    c.ec38_width_a = 3466u;
    c.ec38_width_b = 4032u;
    c.ec38_rin = 2268u;
    c.ec38_rout = 2688u;
    c.ee00_h265_width = 5760u;
    c.ee00_h265_rin = 3240u;
    c.ee00_h265_rout = 3840u;
    c.ee00_6k_width = 6048u;
    c.ee00_6k_rin = 3402u;
    c.ee00_6k_rout = 4032u;
    c.ee_field0c_val = 4u;
    c.ee_field1c_exclude = 1u;
    c.ee_sel_b2 = 7u;
    c.ee_sel_b1 = 2u;
    c.ee_sel_flag = 1u;
    c.ee_sel7 = 7u;
    c.ee_sel_h265 = 2u;
    c.classify_in0 = 5u;
    c.classify_first = 10u;
    c.classify_last = 13u;
    c.classify_mode = 8u;
    c.frame8_first = UINT32_C(0x3109);
    c.frame8_last = UINT32_C(0x310b);
    c.frame10_first = UINT32_C(0x311a);
    c.frame10_last = UINT32_C(0x311c);
    c.frame_add = 7u;
    static const uint32_t prores[OG_POLICY_PRORES_ROWS * 5u] = {
        4u, 6u, 5376u, 3024u, 3584u,
        4u, 4u, 3840u, 2160u, 2560u,
        5u, 6u, 6060u, 3410u, 4040u,
        5u, 4u, 4040u, 2276u, 2692u,
    };
    for (uint32_t i = 0u; i < OG_POLICY_PRORES_ROWS * 5u; ++i)
        c.prores_rows[i] = prores[i];
    *out = c;
    return 1;
}

int og_af_policy_config(og_af_policy_config_t *out)
{
    if (!out)
        return 0;
    og_af_policy_config_t c = {0};
    c.af_area = 4u;
    c.af_zero_area = 0u;
    c.af_prop_key = UINT32_C(0x2024);
    c.af_type_6k_mask = (1u << 10) | (1u << 12);
    c.af_type_4k_mask = (1u << 11) | (1u << 13);
    c.af_grid_type = 0xCu;
    c.af_grid_type_mask = ~(uint32_t)1u;
    c.af_grid_selector_offset = 8u;
    c.af_grid_kind_count = 76u;
    c.af_grid_kind_limit = 8u;
    c.af_disp_area = 4u;
    c.af_disp_row = 2u;
    c.af_disp_new_area = 0u;
    c.af_disp_new_row = 2u;
    c.af_lit_stock = 4u;
    c.af_lit_area = 4u;
    c.af_lit_exclude_w1 = 6u;
    c.af_lit_new = 0u;
    static const uint32_t bounds[OG_POLICY_AF_BOUNDS * 8u] = {
        1024u, 682u, 0u, 54u, 1024u, 630u, 0u, 682u,
        1600u, 1200u, 0u, 152u, 1600u, 1052u, 66u, 1132u,
        1600u, 1200u, 160u, 238u, 1440u, 958u, 174u, 1026u,
    };
    for (uint32_t i = 0u; i < OG_POLICY_AF_BOUNDS * 8u; ++i)
        c.af_bounds[i] = bounds[i];
    *out = c;
    return 1;
}
