#include "photo_enhance_policy.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void test_color_policy(void)
{
    pe_color_state state;
    pe_color_normalize(36u, 9u, 2u, &state);
    assert(state.picture_control == 36u);
    assert(state.wb_mode == 9u);
    assert(state.wb_variant == PE_UNKNOWN);
    pe_color_normalize(37u, 10u, 3u, &state);
    assert(state.picture_control == PE_UNKNOWN);
    assert(state.wb_mode == PE_UNKNOWN);
    pe_color_normalize(0u, 0u, 2u, &state);
    assert(state.wb_variant == 2u);

    state = (pe_color_state){7u, 9u, 2u};
    assert(pe_color_advance(PE_COLOR_READ, &state) == PE_COLOR_ACTION_OK);
    assert(state.picture_control == 7u);
    assert(pe_color_advance(PE_COLOR_NEXT_PC, &state) ==
           PE_COLOR_ACTION_OK);
    assert(state.picture_control == 0u);
    state.picture_control = 8u;
    assert(pe_color_advance(PE_COLOR_NEXT_PC, &state) ==
           PE_COLOR_ACTION_INVALID);
    assert(state.picture_control == 8u);
    assert(pe_color_advance(PE_COLOR_NEXT_WB, &state) ==
           PE_COLOR_ACTION_OK);
    assert(state.wb_mode == 0u);
    assert(pe_color_advance(PE_COLOR_NEXT_WB_VARIANT, &state) ==
           PE_COLOR_ACTION_OK);
    assert(state.wb_variant == 0u);
    state.wb_mode = 1u;
    assert(pe_color_advance(PE_COLOR_NEXT_WB_VARIANT, &state) ==
           PE_COLOR_ACTION_INVALID);
    state.wb_mode = 10u;
    assert(pe_color_advance(PE_COLOR_NEXT_WB, &state) ==
           PE_COLOR_ACTION_INVALID);
    assert(pe_color_advance(PE_COLOR_NEXT_NP3, &state) ==
           PE_COLOR_ACTION_UNAVAILABLE);

    assert(pe_color_request_valid(PE_COLOR_READ, 0u, 0u));
    assert(pe_color_request_valid(PE_COLOR_NEXT_WB, 0u, 0u));
    assert(pe_color_request_valid(PE_COLOR_NEXT_NP3, 0u, 4u));
    assert(!pe_color_request_valid(PE_COLOR_NEXT_NP3, 0u, 0u));
    assert(!pe_color_request_valid(PE_COLOR_READ, 0u, 4u));
    assert(!pe_color_request_valid(5u, 0u, 0u));
    assert(!pe_color_request_valid(PE_COLOR_READ, 1u, 0u));
    assert(pe_color_write_allowed(0u, 0u));
    assert(!pe_color_write_allowed(1u, 0u));
    assert(!pe_color_write_allowed(0u, 1u));
    puts("PASS color policy");
}

static void test_crop_policy(void)
{
    pe_crop_dims_t dims;
    assert(pe_crop_dims(PE_PHOTO_AREA_FX, 6048u, 4032u, &dims));
    assert(dims.width == 6048u && dims.height == 4032u);
    assert(pe_crop_dims(PE_PHOTO_AREA_DX, 6048u, 4032u, &dims));
    assert(dims.width == 4032u && dims.height == 2688u);
    assert(pe_crop_dims(PE_PHOTO_AREA_43, 6048u, 4032u, &dims));
    assert(dims.width == 5376u && dims.height == 4032u);
    assert(pe_crop_dims(PE_PHOTO_AREA_239, 6048u, 4032u, &dims));
    assert(dims.width == 6048u && dims.height == 2528u);
    assert(pe_crop_dims(PE_PHOTO_AREA_169, 6048u, 4032u, &dims));
    assert(dims.width == 6048u && dims.height == 3400u);
    assert(pe_crop_dims(PE_PHOTO_AREA_6524, 6048u, 4032u, &dims));
    assert(dims.width == 6048u && dims.height == 2232u);
    assert(pe_crop_dims(PE_PHOTO_AREA_11, 6048u, 4032u, &dims));
    assert(dims.width == 4032u && dims.height == 4032u);
    assert(!pe_crop_dims(7u, 6048u, 4032u, &dims));
    assert(!pe_crop_dims(PE_PHOTO_AREA_FX, 0u, 4032u, &dims));
    assert(!pe_crop_dims(PE_PHOTO_AREA_FX, 65536u, 4032u, &dims));

    pe_crop_rect_t rect;
    assert(pe_crop_rect(PE_PHOTO_AREA_43, &rect));
    assert(rect.x0 == 336u && rect.y0 == 0u &&
           rect.width == 5376u && rect.height == 4032u);
    assert(pe_crop_rect(PE_PHOTO_AREA_239, &rect));
    assert(rect.x0 == 0u && rect.y0 == 752u &&
           rect.width == 6048u && rect.height == 2528u);
    assert(pe_crop_rect(PE_PHOTO_AREA_6524, &rect));
    assert(rect.x0 == 0u && rect.y0 == 900u &&
           rect.width == 6048u && rect.height == 2232u);
    assert(!pe_crop_rect(7u, &rect));

    uint32_t aspect = 99u;
    assert(pe_crop_xmp_aspect(PE_PHOTO_AREA_43, &aspect));
    assert(aspect == PE_XMP_ASPECT_4_3);
    assert(pe_crop_xmp_aspect(PE_PHOTO_AREA_239, &aspect));
    assert(aspect == PE_XMP_ASPECT_239_100);
    assert(pe_crop_xmp_aspect(PE_PHOTO_AREA_6524, &aspect));
    assert(aspect == PE_XMP_ASPECT_65_24);
    assert(!pe_crop_xmp_aspect(PE_PHOTO_AREA_169, &aspect));
    puts("PASS crop policy");
}

static void test_crop_view_policy(void)
{
    pe_crop_view_t view;
    assert(!pe_crop_view(PE_PHOTO_AREA_DX, 1024u, 682u, &view));
    assert(pe_crop_view(PE_PHOTO_AREA_239, 1024u, 682u, &view));
    assert(view.scale_q16 == 11096u);
    assert(view.shown_width == 1023u && view.shown_height == 428u);
    assert(view.offset_x == 0u && view.offset_y == 127u);
    uint16_t sensor_y = 0u;
    uint16_t sensor_h = 0u;
    assert(pe_crop_view_to_sensor_y(&view, (uint16_t)view.offset_y,
                                    &sensor_y));
    assert(sensor_y == 752u);
    assert(!pe_crop_view_to_sensor_y(&view, 0u, &sensor_y));
    assert(!pe_crop_view_to_sensor_y(&view, 682u, &sensor_y));
    assert(pe_crop_view_height_to_sensor(&view,
                                         (uint16_t)view.shown_height,
                                         &sensor_h));
    assert(sensor_h == 2528u);

    assert(pe_crop_view(PE_PHOTO_AREA_6524, 1024u, 682u, &view));
    assert(view.shown_width == 1023u && view.shown_height == 377u);
    assert(view.offset_x == 0u && view.offset_y == 152u);
    assert(pe_crop_view_to_sensor_y(&view, (uint16_t)view.offset_y,
                                    &sensor_y));
    assert(sensor_y == 900u);
    assert(pe_crop_view_height_to_sensor(&view,
                                         (uint16_t)view.shown_height,
                                         &sensor_h));
    assert(sensor_h == 2227u);
    assert(!pe_crop_view(PE_PHOTO_AREA_239, 0u, 682u, &view));
    assert(!pe_crop_view(PE_PHOTO_AREA_239, 65536u, 682u, &view));
    puts("PASS crop view policy");
}

static void test_raw_policy(void)
{
    assert(pe_raw_selectable(1, 1, 0));
    assert(!pe_raw_selectable(0, 1, 0));
    assert(!pe_raw_selectable(1, 0, 0));
    assert(!pe_raw_selectable(1, 1, 1));

    pe_crop_rect_t nef;
    pe_crop_rect_t compressed;
    pe_crop_rect_t expected;
    assert(pe_crop_rect(PE_PHOTO_AREA_DX, &expected));
    assert(pe_raw_frames(1, 1, 0, PE_PHOTO_AREA_DX, &nef, &compressed));
    assert(nef.x0 == 0u && nef.y0 == 0u &&
           nef.width == 6048u && nef.height == 4032u);
    assert(memcmp(&compressed, &expected, sizeof(expected)) == 0);

    assert(pe_raw_frames(1, 0, 0, PE_PHOTO_AREA_DX, &nef, &compressed));
    assert(memcmp(&nef, &expected, sizeof(expected)) == 0);
    assert(memcmp(&compressed, &expected, sizeof(expected)) == 0);
    assert(pe_raw_frames(1, 1, 1, PE_PHOTO_AREA_DX, &nef, &compressed));
    assert(memcmp(&nef, &expected, sizeof(expected)) == 0);

    assert(pe_raw_frames(1, 1, 0, PE_PHOTO_AREA_FX, &nef, &compressed));
    assert(memcmp(&nef, &compressed, sizeof(nef)) == 0);
    assert(nef.width == 6048u && nef.height == 4032u);
    assert(!pe_raw_frames(1, 1, 0, 7u, &nef, &compressed));

    uint32_t aspect = 99u;
    assert(pe_raw_xmp_aspect(1, 1, 0, PE_PHOTO_AREA_239, &aspect));
    assert(aspect == PE_XMP_ASPECT_239_100);
    assert(pe_raw_xmp_aspect(1, 1, 0, PE_PHOTO_AREA_43, &aspect));
    assert(aspect == PE_XMP_ASPECT_4_3);
    assert(pe_raw_xmp_aspect(1, 1, 0, PE_PHOTO_AREA_6524, &aspect));
    assert(aspect == PE_XMP_ASPECT_65_24);
    assert(!pe_raw_xmp_aspect(1, 1, 0, PE_PHOTO_AREA_DX, &aspect));
    assert(!pe_raw_xmp_aspect(1, 1, 1, PE_PHOTO_AREA_239, &aspect));
    assert(!pe_raw_xmp_aspect(1, 0, 0, PE_PHOTO_AREA_239, &aspect));
    puts("PASS raw policy");
}

static void test_roi_geometry_policy(void)
{
    pe_roi_rect roi = {0u, 752u, 6048u, 2528u};
    assert(pe_roi_in_bounds(6048u, 4032u, &roi));
    assert(!pe_roi_in_bounds(6047u, 4032u, &roi));
    assert(pe_roi_aligned(&roi, PE_ROI_ALIGN));
    assert(pe_roi_aligned(&roi, PE_ROI_CFA_ALIGN));
    roi.x = 1u;
    assert(!pe_roi_aligned(&roi, PE_ROI_CFA_ALIGN));
    roi.x = 0u;
    assert(pe_roi_ratio_ok(&roi, 239u, 100u, PE_ROI_ALIGN));
    assert(!pe_roi_ratio_ok(&roi, 16u, 9u, PE_ROI_ALIGN));
    assert(pe_roi_valid(6048u, 4032u, &roi, 239u, 100u, PE_ROI_ALIGN));

    pe_roi_rect fit;
    assert(pe_roi_fit(6048u, 4032u, 239u, 100u, 8u, &fit));
    assert(fit.x == 0u && fit.y == 752u && fit.w == 6048u &&
           fit.h == 2528u);
    assert(pe_roi_fit(6048u, 4032u, 65u, 24u, 8u, &fit));
    assert(fit.x == 0u && fit.y == 900u && fit.w == 6048u &&
           fit.h == 2232u);
    assert(pe_roi_fit(3000u, 3000u, 16u, 9u, 8u, &fit));
    assert(fit.x == 0u && fit.y == 660u && fit.w == 3000u &&
           fit.h == 1680u);
    assert(!pe_roi_fit(7u, 7u, 1u, 1u, 8u, &fit));
    assert(!pe_roi_fit(3000u, 3000u, 0u, 1u, 8u, &fit));
    assert(!pe_roi_fit(3000u, 3000u, 1u, 1u, 3u, &fit));

    assert(pe_roi_area(PE_ROI_AREA_FX, 6048u, 4032u, &fit));
    assert(fit.x == 0u && fit.y == 0u && fit.w == 6048u &&
           fit.h == 4032u);
    assert(pe_roi_area(PE_ROI_AREA_239, 6048u, 4032u, &fit));
    assert(fit.y == 752u && fit.h == 2528u);
    assert(pe_roi_area(PE_ROI_AREA_6524, 6048u, 4032u, &fit));
    assert(fit.y == 900u && fit.h == 2232u);
    assert(!pe_roi_area(PE_ROI_AREA_239, 6000u, 4000u, &fit));
    assert(!pe_roi_area(99u, 6048u, 4032u, &fit));
    puts("PASS roi geometry policy");
}

static void test_roi_plane_policy(void)
{
    uint8_t src[120];
    uint8_t dst[8] = {0u};
    for (uint32_t i = 0u; i < (uint32_t)sizeof(src); ++i)
        src[i] = (uint8_t)i;
    pe_roi_rect roi = {2u, 2u, 6u, 4u};
    pe_roi_plane plane = {
        16u, 8u, 2u, 2u, 1u, 10u, 4u, (uint64_t)sizeof(src)
    };
    pe_roi_span span;
    assert(pe_roi_plane_span(&roi, &plane, &span));
    assert(span.first == 15u && span.end == 28u && span.row_bytes == 3u);
    assert(pe_roi_copy_plane(&roi, &plane, src, dst, 5u, sizeof(dst)));
    assert(dst[0] == 15u && dst[1] == 16u && dst[2] == 17u);
    assert(dst[3] == 0u && dst[4] == 0u);
    assert(dst[5] == 25u && dst[6] == 26u && dst[7] == 27u);
    assert(!pe_roi_copy_plane(&roi, &plane, src, dst, 2u, sizeof(dst)));
    assert(!pe_roi_copy_plane(&roi, &plane, src, dst, 5u, 7u));
    assert(!pe_roi_copy_plane(&roi, &plane, src, src + 20u, 5u, 40u));
    plane.capacity = 27u;
    assert(!pe_roi_plane_span(&roi, &plane, &span));
    plane.capacity = (uint64_t)sizeof(src);
    plane.hsub = 3u;
    assert(!pe_roi_plane_span(&roi, &plane, &span));
    puts("PASS roi plane policy");
}

static void test_roi_mapping_policy(void)
{
    pe_roi_rect roi = {0u, 752u, 6048u, 2528u};
    pe_roi_rect view = {0u, 0u, 1024u, 682u};
    assert(pe_roi_rect_contains(&roi, 0u, 752u));
    assert(pe_roi_rect_contains(&roi, 6047u, 3279u));
    assert(!pe_roi_rect_contains(&roi, 0u, 751u));
    assert(!pe_roi_rect_contains(&roi, 6048u, 752u));

    uint32_t sx = 0u;
    uint32_t sy = 0u;
    assert(pe_roi_view_to_source(&roi, &view, 0u, 0u, &sx, &sy));
    assert(sx == 0u && sy == 752u);
    assert(pe_roi_view_to_source(&roi, &view, 1023u, 681u, &sx, &sy));
    assert(sx == 6042u && sy == 3276u);
    assert(!pe_roi_view_to_source(&roi, &view, 1024u, 0u, &sx, &sy));
    assert(!pe_roi_view_to_source(&roi, &view, 0u, 682u, &sx, &sy));

    uint32_t u = 0u;
    uint32_t v = 0u;
    assert(pe_roi_source_to_view(&roi, &view, 0u, 752u, &u, &v));
    assert(u == 0u && v == 0u);
    assert(pe_roi_source_to_view(&roi, &view, 6047u, 3279u, &u, &v));
    assert(u == 1023u && v == 681u);
    assert(!pe_roi_source_to_view(&roi, &view, 0u, 751u, &u, &v));
    assert(!pe_roi_source_to_view(&roi, &view, 6048u, 752u, &u, &v));

    pe_roi_rect stock_af = {0u, 0u, 6048u, 4032u};
    pe_roi_rect inner;
    assert(pe_roi_af_inner(&roi, &stock_af, 64u, &inner));
    assert(inner.x == 64u && inner.y == 816u &&
           inner.w == 5920u && inner.h == 2400u);
    pe_roi_rect box;
    assert(pe_roi_af_box(&roi, &stock_af, 1024u, 1024u, 64u, &box));
    assert(box.x == 960u && box.y == 960u &&
           box.w == 129u && box.h == 129u);
    assert(!pe_roi_af_box(&roi, &stock_af, 0u, 752u, 64u, &box));
    assert(!pe_roi_af_inner(&roi, &stock_af, 5000u, &inner));
    puts("PASS roi mapping policy");
}

static void test_enhance_formula_policy(void)
{
    assert(pe_enhance_smooth_gradient(PE_FLICKER_SMOOTH_OFF, 300u, 0u) ==
           300u);
    assert(pe_enhance_smooth_gradient(PE_FLICKER_SMOOTH_HIGH, 300u, 5u) ==
           43u);
    assert(pe_enhance_smooth_gradient(PE_FLICKER_SMOOTH_LOW, 300u, 5u) ==
           86u);
    assert(pe_enhance_smooth_gradient(PE_FLICKER_SMOOTH_HIGH, 20u, 5u) ==
           20u);
    assert(pe_enhance_smooth_gradient(PE_FLICKER_SMOOTH_HIGH, 43u, 0u) ==
           8u);
    assert(pe_enhance_smooth_gradient(PE_FLICKER_SMOOTH_HIGH, 64u, 0u) ==
           8u);
    assert(pe_enhance_smooth_gradient(PE_FLICKER_SMOOTH_COUNT, 64u, 5u) ==
           0u);
    assert(pe_enhance_flicker_limit_q8(PE_FLICKER_SMOOTH_OFF) == 0u);
    assert(pe_enhance_flicker_limit_q8(PE_FLICKER_SMOOTH_LOW) == 86u);
    assert(pe_enhance_flicker_limit_q8(PE_FLICKER_SMOOTH_HIGH) == 43u);
    assert(pe_enhance_flicker_limit_q8(PE_FLICKER_SMOOTH_COUNT) == 0u);
    assert(pe_enhance_lenr_units_floor(PE_DARK_CURRENT_STOCK) == 0u);
    assert(pe_enhance_lenr_units_floor(PE_DARK_CURRENT_EXTENDED) == 352u);

    assert(pe_enhance_dark_threshold(0u, 0u, 20u) == 72u);
    assert(pe_enhance_dark_threshold(0u, 400u, 20u) == 172u);
    assert(pe_enhance_dark_threshold(1u, 400u, 20u) == 216u);
    assert(pe_enhance_dark_threshold(1u, 9999u, 99u) == 1023u);

    assert(pe_enhance_runtime_allowed(1, 1));
    assert(!pe_enhance_runtime_allowed(0, 1));
    assert(pe_enhance_menu_allowed(1, 1, 0));
    assert(!pe_enhance_menu_allowed(1, 1, 1));
    assert(pe_enhance_select_allowed(1, 1, 1, 0, 1, 0, 2u));
    assert(!pe_enhance_select_allowed(1, 1, 1, 0, 1, 0, 3u));
    assert(pe_enhance_select_allowed(1, 1, 1, 0, 1, 1, 1u));
    assert(!pe_enhance_select_allowed(1, 1, 1, 0, 1, 1, 2u));
    assert(!pe_enhance_select_allowed(1, 1, 0, 0, 1, 0, 1u));
    assert(!pe_enhance_select_allowed(1, 1, 1, 1, 1, 0, 1u));
    assert(!pe_enhance_select_allowed(1, 1, 1, 0, 0, 0, 1u));
    assert(pe_enhance_flicker_stock_value(PE_FLICKER_SMOOTH_OFF) == 0u);
    assert(pe_enhance_flicker_stock_value(PE_FLICKER_SMOOTH_LOW) == 1u);
    assert(pe_enhance_flicker_stock_value(PE_FLICKER_SMOOTH_COUNT) == 0u);
    assert(!pe_enhance_selected(PE_FLICKER_SMOOTH_OFF,
                                PE_DARK_CURRENT_STOCK));
    assert(pe_enhance_selected(PE_FLICKER_SMOOTH_HIGH,
                               PE_DARK_CURRENT_STOCK));
    assert(pe_enhance_selected(PE_FLICKER_SMOOTH_OFF,
                               PE_DARK_CURRENT_EXTENDED));

    assert(pe_lenr_should_run(0, 1, 0u, PE_DARK_CURRENT_EXTENDED, 400u) ==
           0u);
    assert(pe_lenr_should_run(1, 0, 0u, PE_DARK_CURRENT_EXTENDED, 400u) ==
           0u);
    assert(pe_lenr_should_run(1, 1, 0u, PE_DARK_CURRENT_STOCK, 400u) == 0u);
    assert(pe_lenr_should_run(1, 1, 0u, PE_DARK_CURRENT_EXTENDED, 400u) ==
           1u);
    assert(pe_lenr_should_run(1, 1, 1u, PE_DARK_CURRENT_EXTENDED, 0u) == 1u);
    puts("PASS enhance formula policy");
}

static void test_enhance_config_policy(void)
{
    static const uint8_t expected[16] = {
        0x46u, 0x58u, 0x50u, 0x48u, 0x31u, 0x00u, 0x00u, 0x00u,
        0x02u, 0x01u, 0x00u, 0x00u, 0x16u, 0x3eu, 0x04u, 0x58u,
    };
    uint8_t record[16];
    assert(pe_enhance_cfg_encode(record, sizeof(record), 2u, 1u) == PE_OK);
    assert(memcmp(record, expected, sizeof(expected)) == 0);
    uint32_t flicker = 99u;
    uint32_t dark = 99u;
    assert(pe_enhance_cfg_decode(record, sizeof(record), &flicker, &dark));
    assert(flicker == 2u && dark == 1u);
    assert(!pe_enhance_cfg_decode(record, sizeof(record) - 1u,
                                  &flicker, &dark));
    assert(!pe_enhance_cfg_decode(record, sizeof(record) + 1u,
                                  &flicker, &dark));
    record[12] ^= 1u;
    assert(!pe_enhance_cfg_decode(record, sizeof(record), &flicker, &dark));
    assert(pe_enhance_cfg_encode(record, sizeof(record), 0u, 0u) == PE_OK);
    record[0] ^= 1u;
    assert(!pe_enhance_cfg_decode(record, sizeof(record), &flicker, &dark));
    assert(pe_enhance_cfg_encode(record, sizeof(record), 1u, 1u) == PE_OK);
    record[10] = 1u;
    assert(!pe_enhance_cfg_decode(record, sizeof(record), &flicker, &dark));
    assert(pe_enhance_cfg_encode(record, sizeof(record), 1u, 1u) == PE_OK);
    record[8] = 3u;
    assert(!pe_enhance_cfg_decode(record, sizeof(record), &flicker, &dark));
    assert(pe_enhance_cfg_encode(record, sizeof(record), 3u, 0u) ==
           PE_ERR_BOUNDS);
    assert(pe_enhance_cfg_encode(record, sizeof(record), 0u, 2u) ==
           PE_ERR_BOUNDS);
    assert(pe_enhance_cfg_encode(record, sizeof(record) - 1u, 0u, 0u) ==
           PE_ERR_BOUNDS);
    assert(pe_enhance_cfg_encode(NULL, sizeof(record), 0u, 0u) ==
           PE_ERR_ARGUMENT);
    puts("PASS enhance config policy");
}

static void test_exposure_filter_policy(void)
{
    pe_exposure_state state = {0u, 0u, 0u, 0u};
    assert(pe_exposure_filter(PE_FLICKER_SMOOTH_OFF, &state, 120u) == 120u);
    assert(state.seen == 0u && state.applied == 0u);
    assert(pe_exposure_filter(PE_FLICKER_SMOOTH_COUNT, &state, 120u) ==
           120u);
    assert(state.seen == 0u);

    assert(pe_exposure_filter(PE_FLICKER_SMOOTH_HIGH, &state, 120u) == 120u);
    assert(state.seen == 1u && state.desired == 120u &&
           state.applied == 120u && state.sample == 6u);
    assert(pe_exposure_filter(PE_FLICKER_SMOOTH_HIGH, &state, 140u) == 121u);
    assert(state.desired == 140u && state.applied == 121u &&
           state.sample == 1u);
    assert(pe_exposure_filter(PE_FLICKER_SMOOTH_HIGH, &state, 140u) == 122u);
    assert(state.applied == 122u && state.sample == 2u);
    assert(pe_exposure_filter(PE_FLICKER_SMOOTH_HIGH, &state, 122u) == 122u);
    assert(state.applied == 122u && state.sample == 6u);

    assert(pe_exposure_filter(PE_FLICKER_SMOOTH_LOW, &state, 5000u) == 123u);
    assert(state.desired == 5000u && state.applied == 123u &&
           state.sample == 1u);
    assert(pe_exposure_filter(PE_FLICKER_SMOOTH_LOW, &state, 100u) == 122u);
    assert(state.desired == 100u && state.applied == 122u &&
           state.sample == 1u);
    puts("PASS exposure filter policy");
}

static void test_nef_policy(void)
{
    static const uint8_t check[] = "123456789";
    assert(pe_nef_crc16(check, sizeof(check) - 1u) == 0x29b1u);
    assert(pe_nef_crc16(NULL, 0u) == 0xffffu);
    assert(pe_nef_crc16(NULL, 1u) == 0u);

    pe_crop_rect_t rect = {336u, 0u, 5376u, 4032u};
    uint8_t crop45[8] = {0u};
    assert(pe_nef_write_crop45(crop45, &rect) == PE_OK);
    const uint8_t expected45[8] = {
        0x50u, 0x01u, 0x00u, 0x00u, 0x00u, 0x15u, 0xc0u, 0x0fu,
    };
    assert(memcmp(crop45, expected45, sizeof(expected45)) == 0);
    assert(pe_nef_write_crop45(NULL, &rect) == PE_ERR_ARGUMENT);
    pe_crop_rect_t empty = {0u, 0u, 0u, 0u};
    assert(pe_nef_write_crop45(crop45, &empty) == PE_ERR_BOUNDS);

    uint8_t info[16] = {
        1u, 2u, 3u, 4u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0xaau, 0xbbu,
    };
    assert(pe_nef_write_info0b(info, &rect) == PE_OK);
    assert(info[0] == 1u && info[1] == 2u && info[2] == 3u && info[3] == 4u);
    assert(info[4] == 0x50u && info[5] == 0x01u);
    assert(info[8] == 0x00u && info[9] == 0x15u);
    assert(info[10] == 0xc0u && info[11] == 0x0fu);
    uint16_t crc = pe_nef_crc16(info, 12u);
    assert(info[12] == (uint8_t)(crc & 0xffu));
    assert(info[13] == (uint8_t)(crc >> 8));
    assert(info[14] == 0xaau && info[15] == 0xbbu);
    assert(pe_nef_write_info0b(NULL, &rect) == PE_ERR_ARGUMENT);
    assert(pe_nef_write_info0b(info, &empty) == PE_ERR_BOUNDS);

    assert(pe_nef_rect_full_frame(&(pe_crop_rect_t){0u, 0u, 6048u, 4032u}));
    assert(!pe_nef_rect_full_frame(&rect));
    pe_crop_rect_t patch;
    assert(pe_nef_patch_rect(1, 1, 0, PE_PHOTO_AREA_DX, &patch));
    assert(pe_nef_rect_full_frame(&patch));
    assert(!pe_nef_patch_rect(1, 0, 0, PE_PHOTO_AREA_DX, &patch));
    assert(!pe_nef_patch_rect(1, 1, 1, PE_PHOTO_AREA_DX, &patch));
    assert(pe_nef_patch_rect(1, 1, 0, PE_PHOTO_AREA_239, &patch));
    assert(pe_nef_rect_full_frame(&patch));
    assert(!pe_nef_patch_rect(1, 1, 0, 7u, &patch));
    assert(pe_nef_patch_rect(1, 1, 0, PE_PHOTO_AREA_FX, &patch));

    const char *begin = pe_nef_xpacket_begin();
    const char *end = pe_nef_xpacket_end();
    assert(strcmp(begin,
                  "<?xpacket begin=\"\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>") ==
           0);
    assert(strcmp(end, "<?xpacket end=\"w\"?>") == 0);
    assert(pe_nef_xpacket_measure(0u) == 0u);
    assert(pe_nef_xpacket_measure(1u) == 0u);
    assert(pe_nef_xpacket_measure(2u) ==
           strlen(begin) + 1u + strlen(end));
    assert(pe_nef_xpacket_measure(SIZE_MAX) == 0u);
    puts("PASS nef policy");
}

int main(void)
{
    test_color_policy();
    test_crop_policy();
    test_crop_view_policy();
    test_raw_policy();
    test_roi_geometry_policy();
    test_roi_plane_policy();
    test_roi_mapping_policy();
    test_enhance_formula_policy();
    test_enhance_config_policy();
    test_exposure_filter_policy();
    test_nef_policy();
    puts("all photo_enhance policy cases passed");
    return 0;
}
