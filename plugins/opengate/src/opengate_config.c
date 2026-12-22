#include "opengate_config.h"

int og_policy_config(og_policy_config_t *out)
{
    if (!out)
        return 0;
    og_policy_config_t c = {0};
    c.file_h265_8 = 2u;
    c.file_h265_10 = 3u;
    c.file_prores_422 = 4u;
    c.file_prores_raw = 5u;
    c.file_nraw = 6u;
    c.movie_ready = 1u;
    c.pipe_running = 2u;
    c.pipe_class_first = 6u;
    c.pipe_class_last = 11u;
    c.prores_422_base = 1u;
    c.prores_raw_base = 3u;
    c.prores_request_span = 2u;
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
    c.classify_in0 = 5u;
    c.classify_first = 10u;
    c.classify_last = 13u;
    c.classify_mode = 8u;
    c.frame8_first = UINT32_C(0x3109);
    c.frame8_last = UINT32_C(0x310b);
    c.frame10_first = UINT32_C(0x311a);
    c.frame10_last = UINT32_C(0x311c);
    c.frame_add = 7u;
    *out = c;
    return 1;
}
