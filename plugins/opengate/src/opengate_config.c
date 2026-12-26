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
    {
        /* 30/25/24p only (rates 6..8). ProRes RAW 6K stays off at 30p. */
        const uint32_t std_rates = (1u << 6) | (1u << 7) | (1u << 8);
        const uint32_t praw6_rates = (1u << 7) | (1u << 8);
        c.rate_nraw_6k_mask = std_rates;
        c.rate_nraw_4k_mask = std_rates;
        /* 422 lacks a qualified ring and H.265 lacks a session owner.
         * Leave their rate masks empty even on a Port without these checks. */
        c.rate_praw_6k_mask = praw6_rates;
        c.rate_praw_4k_mask = std_rates;
    }
    c.prores_geom[0][0] = 5376u; c.prores_geom[0][1] = 3024u; c.prores_geom[0][2] = 3584u;
    c.prores_geom[1][0] = 3840u; c.prores_geom[1][1] = 2160u; c.prores_geom[1][2] = 2560u;
    c.prores_geom[2][0] = 6060u; c.prores_geom[2][1] = 3410u; c.prores_geom[2][2] = 4040u;
    c.prores_geom[3][0] = 4040u; c.prores_geom[3][1] = 2276u; c.prores_geom[3][2] = 2692u;
    c.af_6k_mask = (1u << 10) | (1u << 12);
    c.af_4k_mask = (1u << 11) | (1u << 13);
    c.af_bounds[0] = (og_af_bound_t){1024u, 682u, 0u, 54u, 1024u, 630u, 0u, 682u};
    c.af_bounds[1] = (og_af_bound_t){1600u, 1200u, 0u, 152u, 1600u, 1052u, 66u, 1132u};
    c.af_bounds[2] = (og_af_bound_t){1600u, 1200u, 160u, 238u, 1440u, 958u, 174u, 1026u};
    {
        static const og_row_map_t k_maps[14] = {
            {70u, 75u, 0x3192u, 0x3203u, 3319u + 0u, 0u},
            {71u, 76u, 0x3193u, 0x3204u, 3319u + 1u, 0u},
            {72u, 77u, 0x3194u, 0x3205u, 3319u + 2u, 0u},
            {82u, 87u, 0x3199u, 0x3208u, 3319u + 3u, 0u},
            {83u, 88u, 0x319au, 0x3209u, 3319u + 4u, 0u},
            {84u, 89u, 0x319bu, 0x320au, 3319u + 5u, 0u},
            {69u, 74u, 0x3191u, 0x3202u, 3319u + 6u, 0u},
            {81u, 86u, 0x3198u, 0x3207u, 3319u + 7u, 0u},
            {12u, 24u, 0x3109u, 0x3110u, 3319u + 0u, 0u},
            {13u, 25u, 0x310au, 0x3111u, 3319u + 1u, 0u},
            {14u, 26u, 0x310bu, 0x3112u, 3319u + 2u, 0u},
            {36u, 48u, 0x311au, 0x3121u, 3319u + 3u, 0u},
            {37u, 49u, 0x311bu, 0x3122u, 3319u + 4u, 0u},
            {38u, 50u, 0x311cu, 0x3123u, 3319u + 5u, 0u},
        };
        c.frame_map_count = 14u;
        for (uint32_t i = 0u; i < 14u; ++i)
            c.frame_maps[i] = k_maps[i];
    }
    *out = c;
    return 1;
}
