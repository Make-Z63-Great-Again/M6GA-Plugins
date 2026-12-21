#ifndef FENESTRA_OPENGATE_SERVICE_H
#define FENESTRA_OPENGATE_SERVICE_H

#include <stdint.h>

/* Test-only mirror of the z63.opengate v2 policy wire structs. The Port
 * validates and applies these sets; no address or pointer crosses the ABI. */
#define FX_Z63_OPENGATE_SYNC_COUNT 10u
#define FX_Z63_OPENGATE_PRORES_ROWS 4u
#define FX_Z63_OPENGATE_AF_BOUNDS 3u

enum {
    FX_Z63_OPENGATE_STATUS = 0u,
    FX_Z63_OPENGATE_SELECT = 1u,
    FX_Z63_OPENGATE_CLEAR = 2u,
    FX_Z63_OPENGATE_FILE_ALLOWED = 3u,
    FX_Z63_OPENGATE_RECORD_HEIGHT = 4u,
    FX_Z63_OPENGATE_PRORES_ROW_BPS = 5u,
    FX_Z63_OPENGATE_POLICY = 6u,
    FX_Z63_OPENGATE_AF_POLICY = 7u,
};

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
    uint32_t sync[FX_Z63_OPENGATE_SYNC_COUNT * 3u];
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
    uint32_t prores_rows[FX_Z63_OPENGATE_PRORES_ROWS * 5u];
    uint32_t reserved[4];
} FxZ63OpenGatePolicy;

typedef struct {
    uint32_t expected_revision;
    FxZ63OpenGatePolicy p;
} FxZ63OpenGatePolicySet;

typedef struct {
    uint32_t af_area, af_zero_area, af_prop_key;
    uint32_t af_type_6k_mask, af_type_4k_mask;
    uint32_t af_grid_type, af_grid_type_mask, af_grid_selector_offset;
    uint32_t af_grid_kind_count, af_grid_kind_limit;
    uint32_t af_disp_area, af_disp_row, af_disp_new_area, af_disp_new_row;
    uint32_t af_lit_stock, af_lit_area, af_lit_exclude_w1, af_lit_new;
    uint32_t af_bounds[FX_Z63_OPENGATE_AF_BOUNDS * 8u];
    uint32_t reserved[4];
} FxZ63OpenGateAfPolicy;

typedef struct {
    uint32_t expected_revision;
    FxZ63OpenGateAfPolicy p;
} FxZ63OpenGateAfPolicySet;

_Static_assert(sizeof(FxZ63OpenGatePolicySet) <= 768u,
               "Z63 Open Gate policy fits one exchange");
_Static_assert(sizeof(FxZ63OpenGateAfPolicySet) <= 768u,
               "Z63 Open Gate AF policy fits one exchange");

#endif
