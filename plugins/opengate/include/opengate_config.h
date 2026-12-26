#ifndef M6GA_OPEN_GATE_CONFIG_H
#define M6GA_OPEN_GATE_CONFIG_H

#include <stdint.h>

/*
 * Open Gate format/tier policy published to the Port through z63.opengate v2
 * (POLICY). The layout mirrors FxZ63OpenGatePolicy; module.c asserts the wire
 * sizes match. Native geometry/AF/HDR tables stay in the Port. No addresses,
 * no pointers and no I/O live here.
 */

typedef struct {
    uint16_t index, twin_index, expected_id, twin_id, text_id, pad;
} og_row_map_t;

typedef struct {
    uint16_t w, h, x0, y0, x1, y1, ny0, ny1;
} og_af_bound_t;

typedef struct {
    uint32_t file_h265_8, file_h265_10;
    uint32_t file_prores_422, file_prores_raw, file_nraw;
    uint32_t movie_ready, pipe_running, pipe_class_first, pipe_class_last;
    uint32_t prores_422_base, prores_raw_base, prores_request_span;
    uint32_t plan_area, plan_6k_mask, plan_4k_mask;
    uint32_t select_always_mask, select_ext_mask, select_ext_min;
    uint32_t select_ext_areas_mask, select_noext_area4_mask;
    uint32_t select_area4_mask, select_area45_mask;
    uint32_t select_flags_mask, select_fallback_max_area;
    uint32_t classify_in0, classify_first, classify_last, classify_mode;
    uint32_t frame8_first, frame8_last, frame10_first, frame10_last, frame_add;
    uint32_t rate_nraw_6k_mask, rate_nraw_4k_mask;
    uint32_t rate_p422_6k_mask, rate_p422_4k_mask;
    uint32_t rate_praw_6k_mask, rate_praw_4k_mask;
    uint32_t rate_h265_mask;
    uint32_t prores_geom[4][3];
    uint32_t af_6k_mask, af_4k_mask;
    og_af_bound_t af_bounds[3];
    uint32_t frame_map_count;
    og_row_map_t frame_maps[14];
    uint32_t reserved[4];
} og_policy_config_t;

int og_policy_config(og_policy_config_t *out);

#endif
