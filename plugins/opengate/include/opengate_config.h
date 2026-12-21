#ifndef M6GA_OPEN_GATE_CONFIG_H
#define M6GA_OPEN_GATE_CONFIG_H

#include <stdint.h>

/*
 * Open Gate policy tables published to the Port through z63.opengate v2
 * (POLICY and AF_POLICY). The layout mirrors FxZ63OpenGatePolicy and
 * FxZ63OpenGateAfPolicy; module.c asserts the wire sizes match. No addresses,
 * no pointers and no I/O live here.
 */

#define OG_POLICY_SYNC_COUNT 10u
#define OG_POLICY_PRORES_ROWS 4u
#define OG_POLICY_AF_BOUNDS 3u

typedef struct {
    uint32_t kind_4k, kind_6k, kind_h265;
    uint32_t file_h265_8, file_h265_10;
    uint32_t file_prores_422, file_prores_raw, file_nraw;
    uint32_t movie_ready, pipe_running, pipe_class_first, pipe_class_last;
    uint32_t nraw_rate_first, nraw_rate_last;
    uint32_t prores_422_base, prores_raw_base, prores_request_span;
    uint32_t prores_rate_first, prores_rate_last;
    uint32_t plan_area, plan_6k_mask, plan_4k_mask;
    uint32_t select_always_mask, select_ext_mask, select_ext_min;
    uint32_t select_ext_areas_mask, select_noext_area4_mask;
    uint32_t select_area4_mask, select_area45_mask;
    uint32_t select_flags_mask, select_fallback_max_area;
    uint32_t sync[OG_POLICY_SYNC_COUNT * 3u];
    uint32_t rec6_width, rec6_open_rows;
    uint32_t hdr_stock_rows[2], hdr_open_rows[2];
    uint32_t hdr_ratio_stock[2], hdr_ratio_open[2], hdr_ratio_tail;
    uint32_t hdr_ifd_area_stock[2], hdr_ifd_area_open[2];
    uint32_t hdr_ifd_ratio_stock[2], hdr_ifd_ratio_open[2];
    uint32_t hdr_ifd_width_stock[2], hdr_ifd_width_open[2];
    uint32_t hdr_ifd_rows_stock[2], hdr_ifd_rows_open[2];
    uint32_t dims_width, dims_rows_stock, dims_rows_open;
    uint32_t sens_width, sens_rows_open;
    uint32_t row_mixed_a, row_mixed_b;
    uint32_t leaf_in0_val, leaf_in14_val, leaf_in24_min, leaf_in24_max;
    uint32_t leaf_in4_val, leaf_sel_area, leaf_field1c_val;
    uint32_t eb40_h265_width, eb40_h265_rin, eb40_h265_rout;
    uint32_t eb40_4k_width, eb40_4k_rin, eb40_4k_rout;
    uint32_t ebc0_h265_width, ebc0_h265_rin, ebc0_h265_rout;
    uint32_t ebc0_4k_width, ebc0_4k_rin, ebc0_4k_rout;
    uint32_t ebc0_6k_width, ebc0_6k_rin, ebc0_6k_rout;
    uint32_t ec38_width_a, ec38_width_b, ec38_rin, ec38_rout;
    uint32_t ee00_h265_width, ee00_h265_rin, ee00_h265_rout;
    uint32_t ee00_6k_width, ee00_6k_rin, ee00_6k_rout;
    uint32_t ee_field0c_val, ee_field1c_exclude;
    uint32_t ee_sel_b2, ee_sel_b1, ee_sel_flag, ee_sel7, ee_sel_h265;
    uint32_t classify_in0, classify_first, classify_last, classify_mode;
    uint32_t frame8_first, frame8_last, frame10_first, frame10_last, frame_add;
    uint32_t prores_rows[OG_POLICY_PRORES_ROWS * 5u];
    uint32_t reserved[4];
} og_policy_config_t;

typedef struct {
    uint32_t af_area, af_zero_area, af_prop_key;
    uint32_t af_type_6k_mask, af_type_4k_mask;
    uint32_t af_grid_type, af_grid_type_mask, af_grid_selector_offset;
    uint32_t af_grid_kind_count, af_grid_kind_limit;
    uint32_t af_disp_area, af_disp_row, af_disp_new_area, af_disp_new_row;
    uint32_t af_lit_stock, af_lit_area, af_lit_exclude_w1, af_lit_new;
    uint32_t af_bounds[OG_POLICY_AF_BOUNDS * 8u];
    uint32_t reserved[4];
} og_af_policy_config_t;

int og_policy_config(og_policy_config_t *out);
int og_af_policy_config(og_af_policy_config_t *out);

#endif
