#ifndef FENESTRA_OPENGATE_SERVICE_H
#define FENESTRA_OPENGATE_SERVICE_H

#include <stdint.h>

/* z63.opengate v2. The opengate WLM owns the Open Gate format/tier policy
 * and publishes it once through POLICY. Port keeps the fixed geometry/AF
 * tables, validates the set and applies the policy to the fixed hooks; no
 * address or pointer ever crosses this ABI. */
enum {
    FX_Z63_OPENGATE_STATUS = 0u,
    FX_Z63_OPENGATE_SELECT = 1u,
    FX_Z63_OPENGATE_CLEAR = 2u,
    FX_Z63_OPENGATE_FILE_ALLOWED = 3u,
    FX_Z63_OPENGATE_RECORD_HEIGHT = 4u,
    FX_Z63_OPENGATE_PRORES_ROW_BPS = 5u,
    FX_Z63_OPENGATE_POLICY = 6u,
};

typedef struct {
    uint16_t index, twin_index, expected_id, twin_id, text_id, pad;
} FxZ63OpenGateRowMap;

typedef struct {
    uint16_t w, h, x0, y0, x1, y1, ny0, ny1;
} FxZ63OpenGateAfBound;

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
    FxZ63OpenGateAfBound af_bounds[3];
    uint32_t frame_map_count;
    FxZ63OpenGateRowMap frame_maps[14];
    uint32_t reserved[4];
} FxZ63OpenGatePolicy;

typedef struct {
    uint32_t expected_revision;
    FxZ63OpenGatePolicy p;
} FxZ63OpenGatePolicySet;

_Static_assert(sizeof(FxZ63OpenGatePolicySet) <= 768u,
               "Z63 Open Gate policy fits one exchange");

#endif
