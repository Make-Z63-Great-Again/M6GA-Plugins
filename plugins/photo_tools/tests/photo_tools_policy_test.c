#include "photo_tools_policy.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks_run;
static int checks_failed;

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++checks_run;                                                        \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            ++checks_failed;                                                 \
        }                                                                    \
    } while (0)

#define FIX8(value) ((int32_t)((uint64_t)(value) << 8))

static void wr16le(uint8_t *base, size_t offset, uint16_t value)
{
    base[offset] = (uint8_t)(value & UINT16_C(0xff));
    base[offset + 1u] = (uint8_t)(value >> 8);
}

static void wr32le(uint8_t *base, size_t offset, uint32_t value)
{
    base[offset] = (uint8_t)(value & UINT32_C(0xff));
    base[offset + 1u] = (uint8_t)((value >> 8) & UINT32_C(0xff));
    base[offset + 2u] = (uint8_t)((value >> 16) & UINT32_C(0xff));
    base[offset + 3u] = (uint8_t)(value >> 24);
}

static void wr64le(uint8_t *base, size_t offset, uint64_t value)
{
    for (uint32_t i = 0u; i < 8u; ++i)
        base[offset + (size_t)i] = (uint8_t)(value >> (i * 8u));
}

static uint16_t rd16le(const uint8_t *base, size_t offset)
{
    return (uint16_t)((uint16_t)base[offset] |
                      (uint16_t)((uint16_t)base[offset + 1u] << 8));
}

static uint64_t rd64le(const uint8_t *base, size_t offset)
{
    uint64_t value = 0u;
    for (uint32_t i = 0u; i < 8u; ++i)
        value |= (uint64_t)base[offset + (size_t)i] << (i * 8u);
    return value;
}

static void make_descriptor(uint8_t desc[PT_ROUTEB_DESC_BYTES],
                            uint32_t format, uint16_t pitch,
                            uint64_t base, uint64_t end)
{
    memset(desc, 0, PT_ROUTEB_DESC_BYTES);
    wr32le(desc, 0x04u, format == (uint32_t)PT_FORMAT_HEIF ? 3u : 0u);
    wr16le(desc, 0x08u, pitch);
    wr16le(desc, 0x0au, pitch);
    wr16le(desc, 0x0cu, (uint16_t)PT_FX_WIDTH);
    wr16le(desc, 0x0eu, (uint16_t)PT_FX_HEIGHT);
    wr16le(desc, 0x10u, (uint16_t)PT_FX_WIDTH);
    wr16le(desc, 0x12u, (uint16_t)PT_FX_HEIGHT);
    wr16le(desc, 0x14u, (uint16_t)PT_FX_BASE_X);
    wr16le(desc, 0x16u, (uint16_t)PT_FX_BASE_Y);
    wr64le(desc, 0x18u, base);
    wr64le(desc, 0x20u, end);
}

static pt_state base_state(void)
{
    pt_state state;
    memset(&state, 0, sizeof(state));
    state.feature_allowed = 1;
    state.sdr_wired = 1;
    state.preimage_ok = 1;
    state.routeb_preimage_ok = 1;
    state.ordinary_release = 1;
    state.tone_mode = PT_TONE_MODE_SDR;
    state.current_stock_area = (uint32_t)PT_IMAGE_AREA_FX;
    state.stored_stock_area = (uint32_t)PT_IMAGE_AREA_FX;
    state.active_stock_area = (uint32_t)PT_IMAGE_AREA_FX;
    return state;
}

static pt_state heif_state(void)
{
    pt_state state = base_state();
    state.sdr_heif = 1u;
    return state;
}

static pt_state routeb_state(uint32_t area)
{
    pt_state state = base_state();
    state.selected_custom = area;
    return state;
}

static void test_area_and_gate_policy(void)
{
    CHECK(pt_stock_area_valid(0u));
    CHECK(pt_stock_area_valid(1u));
    CHECK(pt_stock_area_valid(4u));
    CHECK(pt_stock_area_valid(8u));
    CHECK(!pt_stock_area_valid(2u));
    CHECK(!pt_stock_area_valid(3u));
    CHECK(!pt_stock_area_valid(6u));
    CHECK(!pt_stock_area_valid(5u));
    CHECK(!pt_stock_area_valid(99u));

    CHECK(pt_retired_area(2u));
    CHECK(pt_retired_area(3u));
    CHECK(pt_retired_area(6u));
    CHECK(!pt_retired_area(0u));
    CHECK(!pt_retired_area(1u));
    CHECK(!pt_retired_area(4u));
    CHECK(!pt_retired_area(8u));
    CHECK(pt_wide_area(3u));
    CHECK(pt_wide_area(6u));
    CHECK(!pt_wide_area(2u));
    CHECK(!pt_wide_area(4u));

    CHECK(pt_normalize_image_area(4u, 1u) == 4u);
    CHECK(pt_normalize_image_area(3u, 1u) == 1u);
    CHECK(pt_normalize_image_area(6u, 8u) == 8u);
    CHECK(pt_normalize_image_area(99u, 6u) == 0u);
    CHECK(pt_normalize_image_area(99u, 1u) == 1u);

    pt_state state = base_state();
    CHECK(pt_menu_allowed(&state));
    CHECK(pt_ordinary_photo_mode(&state));
    CHECK(pt_common_selectable(&state));
    CHECK(!pt_menu_allowed(NULL));
    CHECK(!pt_ordinary_photo_mode(NULL));
    CHECK(!pt_common_selectable(NULL));

    state.feature_allowed = 0;
    CHECK(!pt_menu_allowed(&state));
    CHECK(!pt_ordinary_photo_mode(&state));
    CHECK(!pt_common_selectable(&state));
    CHECK(!pt_sdr_menu_allowed(&state));
    CHECK(!pt_raw_uncropped_active(&state));
    CHECK(pt_effective_image_area(&state) == (uint32_t)PT_IMAGE_AREA_FX);

    state = base_state();
    state.active_stock_area = (uint32_t)PT_IMAGE_AREA_DX;
    CHECK(pt_effective_image_area(&state) == (uint32_t)PT_IMAGE_AREA_DX);
    state.active_stock_area = (uint32_t)PT_IMAGE_AREA_239;
    CHECK(pt_effective_image_area(&state) == (uint32_t)PT_IMAGE_AREA_FX);
    CHECK(pt_effective_image_area(NULL) == (uint32_t)PT_IMAGE_AREA_FX);

    state = base_state();
    state.raw_uncropped = 1u;
    CHECK(pt_raw_uncropped_active(&state));
    state.feature_allowed = 0;
    CHECK(!pt_raw_uncropped_active(&state));

    state = base_state();
    state.preimage_ok = 0;
    CHECK(!pt_common_selectable(&state));
    CHECK(!pt_sdr_menu_allowed(&state));
    state = base_state();
    state.record_busy = 1;
    CHECK(!pt_common_selectable(&state));
    state = base_state();
    state.ordinary_release = 0;
    CHECK(!pt_ordinary_photo_mode(&state));
    CHECK(pt_common_selectable(&state));
    state = base_state();
    state.sdr_wired = 0;
    CHECK(!pt_sdr_menu_allowed(&state));
}

static void test_sdr_policy(void)
{
    pt_state state = heif_state();
    CHECK(pt_sdr_menu_allowed(&state));
    CHECK(pt_sdr_heif_selected(&state));
    CHECK(pt_sdr_route_ready(&state));
    CHECK(pt_sdr_effective_mode(&state, PT_SDR_MODE_JPEG, 0u) ==
          PT_SDR_MODE_HEIF);
    CHECK(pt_sdr_effective_mode(&state, PT_SDR_MODE_JPEG, 3u) ==
          PT_SDR_MODE_HEIF);
    CHECK(pt_sdr_effective_mode(&state, PT_SDR_MODE_HEIF, 0u) ==
          PT_SDR_MODE_HEIF);
    CHECK(pt_sdr_effective_mode(&state, 2u, 0u) == 2u);
    CHECK(pt_sdr_effective_mode(&state, 9u, 0u) == 9u);
    CHECK(pt_sdr_effective_mode(&state, PT_SDR_MODE_JPEG, 1u) ==
          PT_SDR_MODE_JPEG);
    CHECK(pt_sdr_effective_mode(&state, PT_SDR_MODE_JPEG, 2u) ==
          PT_SDR_MODE_JPEG);

    CHECK(pt_sdr_chain_mode(&state, PT_SDR_MODE_JPEG, 0u, 1u, 3u) ==
          PT_SDR_MODE_HEIF);
    CHECK(pt_sdr_chain_mode(&state, PT_SDR_MODE_JPEG, 3u, 1u, 3u) ==
          PT_SDR_MODE_HEIF);
    CHECK(pt_sdr_chain_mode(&state, PT_SDR_MODE_JPEG, 0u, 0u, 3u) ==
          PT_SDR_MODE_JPEG);
    CHECK(pt_sdr_chain_mode(&state, PT_SDR_MODE_JPEG, 0u, 1u, 2u) ==
          PT_SDR_MODE_JPEG);
    CHECK(pt_sdr_chain_mode(&state, PT_SDR_MODE_JPEG, 0u, 2u, 3u) ==
          PT_SDR_MODE_JPEG);
    CHECK(pt_sdr_chain_mode(&state, PT_SDR_MODE_JPEG, 1u, 1u, 3u) ==
          PT_SDR_MODE_JPEG);
    CHECK(pt_sdr_chain_mode(&state, PT_SDR_MODE_HEIF, 0u, 0u, 0u) ==
          PT_SDR_MODE_HEIF);
    CHECK(pt_sdr_chain_mode(&state, 2u, 0u, 1u, 3u) == 2u);

    state = heif_state();
    state.tone_mode = PT_TONE_MODE_HLG;
    CHECK(!pt_sdr_route_ready(&state));
    CHECK(pt_sdr_effective_mode(&state, PT_SDR_MODE_JPEG, 0u) ==
          PT_SDR_MODE_JPEG);
    CHECK(pt_sdr_chain_mode(&state, PT_SDR_MODE_JPEG, 0u, 1u, 3u) ==
          PT_SDR_MODE_JPEG);
    state = heif_state();
    state.ordinary_release = 0;
    CHECK(!pt_sdr_route_ready(&state));
    state = heif_state();
    state.record_busy = 1;
    CHECK(!pt_sdr_route_ready(&state));
    state = heif_state();
    state.active_stock_area = (uint32_t)PT_IMAGE_AREA_239;
    CHECK(!pt_sdr_route_ready(&state));
    state = heif_state();
    state.raw_uncropped = 1u;
    CHECK(!pt_sdr_route_ready(&state));
    state = heif_state();
    state.sdr_heif = 0u;
    CHECK(!pt_sdr_heif_selected(&state));
    CHECK(!pt_sdr_route_ready(&state));
    state = heif_state();
    state.sdr_wired = 0;
    CHECK(!pt_sdr_heif_selected(&state));
    state = heif_state();
    state.preimage_ok = 0;
    CHECK(!pt_sdr_heif_selected(&state));
    CHECK(!pt_sdr_route_ready(NULL));

    CHECK(pt_select_sdr_result(NULL, 0) == PT_ERR_ARGUMENT);
    state = base_state();
    CHECK(pt_select_sdr_result(&state, 0) == PT_OK);
    CHECK(pt_select_sdr_result(&state, 1) == PT_OK);
    state.ordinary_release = 0;
    CHECK(pt_select_sdr_result(&state, 0) == PT_OK);
    CHECK(pt_select_sdr_result(&state, 1) == PT_ERR_CAPABILITY);
    state = base_state();
    state.sdr_wired = 0;
    CHECK(pt_select_sdr_result(&state, 0) == PT_ERR_CAPABILITY);
    state = base_state();
    state.preimage_ok = 0;
    CHECK(pt_select_sdr_result(&state, 0) == PT_ERR_CAPABILITY);
    state = base_state();
    state.record_busy = 1;
    CHECK(pt_select_sdr_result(&state, 0) == PT_ERR_CAPABILITY);
    state = base_state();
    state.lock_busy = 1;
    CHECK(pt_select_sdr_result(&state, 0) == PT_ERR_BUSY);
}

static void test_selection_and_routeb_policy(void)
{
    pt_state state = base_state();
    CHECK(pt_select_area_result(NULL, 0u) == PT_ERR_ARGUMENT);
    CHECK(pt_select_area_result(&state, (uint32_t)PT_IMAGE_AREA_43) ==
          PT_ERR_CAPABILITY);
    CHECK(pt_select_area_result(&state, (uint32_t)PT_IMAGE_AREA_239) ==
          PT_ERR_CAPABILITY);
    CHECK(pt_select_area_result(&state, (uint32_t)PT_IMAGE_AREA_6524) ==
          PT_ERR_CAPABILITY);
    CHECK(pt_select_area_result(&state, 5u) == PT_ERR_ARGUMENT);
    CHECK(pt_select_area_result(&state, 0u) == PT_OK);
    CHECK(pt_select_area_result(&state, 1u) == PT_OK);
    CHECK(pt_select_area_result(&state, 4u) == PT_OK);
    CHECK(pt_select_area_result(&state, 8u) == PT_OK);
    state.preimage_ok = 0;
    CHECK(pt_select_area_result(&state, 1u) == PT_ERR_CAPABILITY);
    state = base_state();
    state.record_busy = 1;
    CHECK(pt_select_area_result(&state, 1u) == PT_ERR_CAPABILITY);
    state = base_state();
    state.lock_busy = 1;
    CHECK(pt_select_area_result(&state, 1u) == PT_ERR_BUSY);
    state = base_state();
    state.routeb_buffer_busy = 1;
    CHECK(pt_select_area_result(&state, 1u) == PT_ERR_BUSY);

    CHECK(pt_toggle_raw_result(NULL) == PT_ERR_ARGUMENT);
    state = base_state();
    CHECK(pt_toggle_raw_result(&state) == PT_OK);
    state.selected_custom = (uint32_t)PT_IMAGE_AREA_239;
    CHECK(pt_toggle_raw_result(&state) == PT_ERR_CAPABILITY);
    state.selected_custom = (uint32_t)PT_IMAGE_AREA_6524;
    CHECK(pt_toggle_raw_result(&state) == PT_ERR_CAPABILITY);
    state = base_state();
    state.ordinary_release = 0;
    CHECK(pt_toggle_raw_result(&state) == PT_ERR_CAPABILITY);
    state = base_state();
    state.record_busy = 1;
    CHECK(pt_toggle_raw_result(&state) == PT_ERR_CAPABILITY);
    state = base_state();
    state.lock_busy = 1;
    CHECK(pt_toggle_raw_result(&state) == PT_ERR_BUSY);

    uint32_t area = 99u;
    state = base_state();
    CHECK(!pt_sync_image_area(NULL, 0u, &area));
    CHECK(!pt_sync_image_area(&state, 0u, NULL));
    state.preimage_ok = 0;
    CHECK(!pt_sync_image_area(&state, 0u, &area));
    state = base_state();
    CHECK(pt_sync_image_area(&state, (uint32_t)PT_IMAGE_AREA_DX, &area));
    CHECK(area == (uint32_t)PT_IMAGE_AREA_DX);
    state.stored_stock_area = (uint32_t)PT_IMAGE_AREA_169;
    CHECK(pt_sync_image_area(&state, (uint32_t)PT_IMAGE_AREA_239, &area));
    CHECK(area == (uint32_t)PT_IMAGE_AREA_169);
    state.stored_stock_area = (uint32_t)PT_IMAGE_AREA_6524;
    CHECK(pt_sync_image_area(&state, 7u, &area));
    CHECK(area == (uint32_t)PT_IMAGE_AREA_FX);

    CHECK(!pt_routeb_ready(NULL));
    CHECK(pt_routeb_ready(&state));
    state.routeb_preimage_ok = 0;
    CHECK(!pt_routeb_ready(&state));
    state = base_state();
    state.preimage_ok = 0;
    CHECK(!pt_routeb_ready(&state));
    state = base_state();
    state.feature_allowed = 0;
    CHECK(!pt_routeb_ready(&state));

    state = routeb_state((uint32_t)PT_IMAGE_AREA_239);
    CHECK(pt_routeb_selected_area(&state, &area));
    CHECK(area == (uint32_t)PT_IMAGE_AREA_239);
    CHECK(pt_routeb_selected_area(&state, NULL));
    state.selected_custom = (uint32_t)PT_IMAGE_AREA_6524;
    CHECK(pt_routeb_selected_area(&state, &area));
    CHECK(area == (uint32_t)PT_IMAGE_AREA_6524);
    state.selected_custom = 0u;
    CHECK(!pt_routeb_selected_area(&state, &area));
    state.selected_custom = (uint32_t)PT_IMAGE_AREA_43;
    CHECK(!pt_routeb_selected_area(&state, &area));

    state = routeb_state((uint32_t)PT_IMAGE_AREA_239);
    CHECK(pt_routeb_selectable(&state));
    state.ordinary_release = 0;
    CHECK(!pt_routeb_selectable(&state));
    state = routeb_state((uint32_t)PT_IMAGE_AREA_239);
    state.record_busy = 1;
    CHECK(!pt_routeb_selectable(&state));

    state = routeb_state(0u);
    CHECK(pt_routeb_select_result(NULL, 0u) == PT_ERR_ARGUMENT);
    CHECK(pt_routeb_select_result(&state, 0u) == PT_OK);
    CHECK(pt_routeb_select_result(&state, (uint32_t)PT_IMAGE_AREA_FX) ==
          PT_OK);
    CHECK(pt_routeb_select_result(&state, (uint32_t)PT_IMAGE_AREA_239) ==
          PT_OK);
    CHECK(pt_routeb_select_result(&state, (uint32_t)PT_IMAGE_AREA_6524) ==
          PT_OK);
    CHECK(pt_routeb_select_result(&state, (uint32_t)PT_IMAGE_AREA_DX) ==
          PT_ERR_CAPABILITY);
    CHECK(pt_routeb_select_result(&state, (uint32_t)PT_IMAGE_AREA_43) ==
          PT_ERR_CAPABILITY);
    state.lock_busy = 1;
    CHECK(pt_routeb_select_result(&state, 3u) == PT_ERR_BUSY);
    state = routeb_state(0u);
    state.routeb_buffer_busy = 1;
    CHECK(pt_routeb_select_result(&state, 3u) == PT_ERR_BUSY);
    state = routeb_state(0u);
    state.ordinary_release = 0;
    CHECK(pt_routeb_select_result(&state, 3u) == PT_ERR_CAPABILITY);

    state = routeb_state((uint32_t)PT_IMAGE_AREA_239);
    state.active_stock_area = (uint32_t)PT_IMAGE_AREA_DX;
    CHECK(pt_routeb_active(&state));
    CHECK(pt_display_area(&state) == (uint32_t)PT_IMAGE_AREA_239);
    state.routeb_preimage_ok = 0;
    CHECK(!pt_routeb_active(&state));
    CHECK(pt_display_area(&state) == (uint32_t)PT_IMAGE_AREA_DX);
    state = base_state();
    state.active_stock_area = (uint32_t)PT_IMAGE_AREA_169;
    CHECK(pt_display_area(&state) == (uint32_t)PT_IMAGE_AREA_169);
    state.active_stock_area = (uint32_t)PT_IMAGE_AREA_6524;
    CHECK(pt_display_area(&state) == (uint32_t)PT_IMAGE_AREA_FX);
    CHECK(pt_display_area(NULL) == (uint32_t)PT_IMAGE_AREA_FX);

    state = routeb_state((uint32_t)PT_IMAGE_AREA_239);
    CHECK(!pt_routeb_observe_allowed(NULL, 0u));
    CHECK(!pt_routeb_observe_allowed(&state, UINT32_C(8)));
    CHECK(pt_routeb_observe_allowed(&state, 0u));
    CHECK(pt_routeb_observe_allowed(&state, PT_ROUTEB_EVIDENCE_QUEUE));
    CHECK(pt_routeb_observe_allowed(&state, PT_ROUTEB_EVIDENCE_ALL));
    state.routeb_preimage_ok = 0;
    CHECK(pt_routeb_observe_allowed(&state, 0u));
    CHECK(!pt_routeb_observe_allowed(&state, PT_ROUTEB_EVIDENCE_AF));
}

static void test_roi_geometry(void)
{
    pt_rect rect;
    CHECK(pt_roi_area(PT_ROI_AREA_FX, PT_FX_WIDTH, PT_FX_HEIGHT, &rect));
    CHECK(rect.x == 0u && rect.y == 0u);
    CHECK(rect.w == PT_FX_WIDTH && rect.h == PT_FX_HEIGHT);
    CHECK(pt_roi_area(PT_ROI_AREA_DX, 3000u, 2000u, &rect));
    CHECK(rect.w == 3000u && rect.h == 2000u);
    CHECK(pt_roi_area(PT_ROI_AREA_169, 1920u, 1080u, &rect));
    CHECK(pt_roi_area(PT_ROI_AREA_11, 1024u, 1024u, &rect));
    CHECK(pt_roi_area(PT_ROI_AREA_239, PT_FX_WIDTH, PT_FX_HEIGHT, &rect));
    CHECK(rect.x == 0u && rect.y == 752u);
    CHECK(rect.w == 6048u && rect.h == 2528u);
    CHECK(pt_roi_area(PT_ROI_AREA_6524, PT_FX_WIDTH, PT_FX_HEIGHT, &rect));
    CHECK(rect.x == 0u && rect.y == 900u);
    CHECK(rect.w == 6048u && rect.h == 2232u);
    CHECK(!pt_roi_area(PT_ROI_AREA_239, 6000u, 4000u, &rect));
    CHECK(!pt_roi_area(PT_ROI_AREA_6524, 6000u, 4000u, &rect));
    CHECK(!pt_roi_area(9u, PT_FX_WIDTH, PT_FX_HEIGHT, &rect));
    CHECK(!pt_roi_area(PT_ROI_AREA_FX, 0u, PT_FX_HEIGHT, &rect));
    CHECK(!pt_roi_area(PT_ROI_AREA_FX, PT_FX_WIDTH, PT_FX_HEIGHT, NULL));

    CHECK(pt_rect_fit(1000u, 500u, 1u, 1u, 8u, &rect));
    CHECK(rect.x == 252u && rect.y == 2u);
    CHECK(rect.w == 496u && rect.h == 496u);
    CHECK(pt_rect_fit(1001u, 1001u, PT_RATIO_239_NUM,
                      PT_RATIO_239_DEN, 8u, &rect));
    CHECK(rect.w == 1000u && rect.h == 416u);
    CHECK(rect.x == 0u && rect.y == 292u);
    CHECK(!pt_rect_fit(1u, 1u, 1u, 1u, 8u, &rect));
    CHECK(!pt_rect_fit(100u, 100u, 0u, 1u, 8u, &rect));
    CHECK(!pt_rect_fit(100u, 100u, 1u, 0u, 8u, &rect));
    CHECK(!pt_rect_fit(100u, 100u, 1u, 1u, 3u, &rect));
    CHECK(!pt_rect_fit(100u, 100u, 1u, 1u, 8u, NULL));

    pt_rect small = {0u, 0u, 100u, 100u};
    CHECK(pt_rect_in_bounds(100u, 100u, &small));
    small.x = 1u;
    CHECK(!pt_rect_in_bounds(100u, 100u, &small));
    small.x = 0u;
    small.w = 0u;
    CHECK(!pt_rect_in_bounds(100u, 100u, &small));
    CHECK(!pt_rect_in_bounds(100u, 100u, NULL));
    CHECK(!pt_rect_in_bounds(0u, 100u, &(pt_rect){0u, 0u, 1u, 1u}));

    pt_rect aligned = {2u, 4u, 8u, 16u};
    CHECK(pt_rect_aligned(&aligned, 8u));
    aligned.x = 3u;
    CHECK(!pt_rect_aligned(&aligned, 8u));
    aligned.x = 2u;
    aligned.y = 5u;
    CHECK(!pt_rect_aligned(&aligned, 8u));
    aligned.y = 4u;
    aligned.w = 12u;
    CHECK(!pt_rect_aligned(&aligned, 8u));
    aligned.w = 8u;
    CHECK(!pt_rect_aligned(&aligned, 3u));
    CHECK(!pt_rect_aligned(&aligned, 1u));
    CHECK(!pt_rect_aligned(NULL, 8u));

    pt_rect exact = {0u, 752u, 239u, 100u};
    CHECK(pt_rect_ratio_ok(&exact, 239u, 100u, 2u));
    exact.w = 240u;
    CHECK(pt_rect_ratio_ok(&exact, 239u, 100u, 2u));
    exact.w = 300u;
    CHECK(!pt_rect_ratio_ok(&exact, 239u, 100u, 2u));
    CHECK(!pt_rect_ratio_ok(&exact, 0u, 100u, 2u));
    CHECK(!pt_rect_ratio_ok(&exact, 239u, 0u, 2u));
    CHECK(!pt_rect_ratio_ok(NULL, 239u, 100u, 2u));

    pt_rect wide;
    CHECK(pt_roi_area(PT_ROI_AREA_239, PT_FX_WIDTH, PT_FX_HEIGHT, &wide));
    CHECK(pt_rect_valid(PT_FX_WIDTH, PT_FX_HEIGHT, &wide,
                        PT_RATIO_239_NUM, PT_RATIO_239_DEN,
                        PT_ROI_ALIGN));
    wide.h = 2520u;
    CHECK(!pt_rect_valid(PT_FX_WIDTH, PT_FX_HEIGHT, &wide,
                         PT_RATIO_239_NUM, PT_RATIO_239_DEN,
                         PT_ROI_ALIGN));
}

static void test_plane_and_crop(void)
{
    uint8_t src[64];
    uint8_t dst[16];
    for (uint32_t i = 0u; i < 64u; ++i) src[i] = (uint8_t)i;
    memset(dst, 0, sizeof(dst));

    pt_plane plane = {8u, 8u, 2u, 2u, 1u, 8u, 0u, 64u};
    pt_rect roi = {2u, 2u, 4u, 4u};
    pt_span span;
    CHECK(pt_plane_span(&roi, &plane, &span));
    CHECK(span.first == 9u && span.end == 19u && span.row_bytes == 2u);
    CHECK(pt_plane_copy(&roi, &plane, src, dst, 4u, 8u));
    CHECK(dst[0] == 9u && dst[1] == 10u);
    CHECK(dst[4] == 17u && dst[5] == 18u);
    CHECK(dst[2] == 0u && dst[3] == 0u);

    CHECK(!pt_plane_span(&roi, &plane, NULL));
    CHECK(!pt_plane_span(NULL, &plane, &span));
    plane.hsub = 3u;
    CHECK(!pt_plane_span(&roi, &plane, &span));
    plane.hsub = 2u;
    plane.vsub = 0u;
    CHECK(!pt_plane_span(&roi, &plane, &span));
    plane.vsub = 2u;
    plane.bytes_per_sample = 3u;
    CHECK(!pt_plane_span(&roi, &plane, &span));
    plane.bytes_per_sample = 1u;
    plane.pitch = 3u;
    CHECK(!pt_plane_span(&roi, &plane, &span));
    plane.pitch = 8u;
    plane.full_w = 7u;
    CHECK(!pt_plane_span(&roi, &plane, &span));
    plane.full_w = 8u;
    plane.capacity = 18u;
    CHECK(!pt_plane_span(&roi, &plane, &span));
    plane.capacity = 64u;
    pt_rect odd = {1u, 2u, 4u, 4u};
    CHECK(!pt_plane_span(&odd, &plane, &span));

    CHECK(!pt_plane_copy(&roi, &plane, NULL, dst, 4u, 8u));
    CHECK(!pt_plane_copy(&roi, &plane, src, NULL, 4u, 8u));
    CHECK(!pt_plane_copy(&roi, &plane, src, dst, 1u, 8u));
    CHECK(!pt_plane_copy(&roi, &plane, src, dst, 4u, 5u));
    CHECK(!pt_plane_copy(&roi, &plane, src, src, 4u, 8u));

    const uint64_t pitch = (uint64_t)PT_FX_WIDTH * 2u;
    const uint64_t src_bytes = pitch * (uint64_t)PT_FX_HEIGHT;
    const uint64_t dst_bytes = pitch * (uint64_t)PT_FX_HEIGHT;
    uint8_t *big_src = (uint8_t *)malloc((size_t)src_bytes);
    uint8_t *big_dst = (uint8_t *)malloc((size_t)dst_bytes);
    CHECK(big_src != NULL && big_dst != NULL);
    if (big_src && big_dst) {
        for (uint32_t y = 0u; y < PT_FX_HEIGHT; ++y) {
            uint8_t *row = big_src + (uint64_t)y * pitch;
            row[0] = (uint8_t)y;
            row[pitch - 1u] = (uint8_t)y;
        }
        memset(big_dst, 0xa5, (size_t)dst_bytes);
        CHECK(pt_crop_422((uint32_t)PT_IMAGE_AREA_239, big_src, pitch,
                          src_bytes, big_dst, dst_bytes) == 2528u);
        CHECK(big_dst[0] == (uint8_t)752u);
        CHECK(big_dst[(uint64_t)2527u * pitch] == (uint8_t)3279u);
        CHECK(big_dst[pitch - 1u] == (uint8_t)752u);
        memset(big_dst, 0xa5, (size_t)dst_bytes);
        CHECK(pt_crop_422((uint32_t)PT_IMAGE_AREA_6524, big_src, pitch,
                          src_bytes, big_dst, dst_bytes) == 2232u);
        CHECK(big_dst[0] == (uint8_t)900u);
        CHECK(big_dst[(uint64_t)2231u * pitch] == (uint8_t)3131u);
        CHECK(pt_crop_422((uint32_t)PT_IMAGE_AREA_FX, big_src, pitch,
                          src_bytes, big_dst, dst_bytes) == 0u);
        CHECK(pt_crop_422((uint32_t)PT_IMAGE_AREA_DX, big_src, pitch,
                          src_bytes, big_dst, dst_bytes) == 0u);
        CHECK(pt_crop_422((uint32_t)PT_IMAGE_AREA_239, big_src, pitch - 1u,
                          src_bytes, big_dst, dst_bytes) == 0u);
        CHECK(pt_crop_422((uint32_t)PT_IMAGE_AREA_239, big_src, pitch,
                          src_bytes, big_dst,
                          (uint64_t)2528u * pitch - 1u) == 0u);
        CHECK(pt_crop_422((uint32_t)PT_IMAGE_AREA_239, NULL, pitch,
                          src_bytes, big_dst, dst_bytes) == 0u);
    }
    free(big_dst);
    free(big_src);
}

static void test_view_and_af_geometry(void)
{
    pt_rect rect = {10u, 20u, 30u, 40u};
    CHECK(pt_rect_contains(&rect, 10u, 20u));
    CHECK(pt_rect_contains(&rect, 39u, 59u));
    CHECK(!pt_rect_contains(&rect, 40u, 59u));
    CHECK(!pt_rect_contains(&rect, 10u, 60u));
    CHECK(!pt_rect_contains(NULL, 10u, 20u));

    pt_rect roi = {10u, 20u, 100u, 50u};
    pt_rect view = {0u, 0u, 200u, 100u};
    uint32_t x = 0u;
    uint32_t y = 0u;
    CHECK(pt_view_to_source(&roi, &view, 0u, 0u, &x, &y));
    CHECK(x == 10u && y == 20u);
    CHECK(pt_view_to_source(&roi, &view, 199u, 99u, &x, &y));
    CHECK(x == 109u && y == 69u);
    CHECK(!pt_view_to_source(&roi, &view, 200u, 99u, &x, &y));
    CHECK(!pt_view_to_source(&roi, &view, 0u, 100u, &x, &y));
    CHECK(!pt_view_to_source(&roi, &view, 0u, 0u, NULL, &y));

    CHECK(pt_source_to_view(&roi, &view, 10u, 20u, &x, &y));
    CHECK(x == 0u && y == 0u);
    CHECK(pt_source_to_view(&roi, &view, 109u, 69u, &x, &y));
    CHECK(x == 198u && y == 98u);
    CHECK(!pt_source_to_view(&roi, &view, 9u, 20u, &x, &y));
    CHECK(!pt_source_to_view(&roi, &view, 110u, 69u, &x, &y));
    CHECK(!pt_source_to_view(&roi, &view, 10u, 20u, &x, NULL));

    pt_rect crop239 = {0u, 752u, 6048u, 2528u};
    pt_rect full = {0u, 0u, 6048u, 4032u};
    pt_rect inner;
    CHECK(pt_af_inner(&crop239, &full, 16u, &inner));
    CHECK(inner.x == 16u && inner.y == 768u);
    CHECK(inner.w == 6016u && inner.h == 2496u);
    pt_rect box;
    CHECK(pt_af_box(&crop239, &full, 3000u, 2000u, 16u, &box));
    CHECK(box.x == 2984u && box.y == 1984u);
    CHECK(box.w == 33u && box.h == 33u);
    CHECK(pt_af_box(&crop239, &full, 16u, 1000u, 16u, &box));
    CHECK(box.x == 0u && box.y == 984u && box.w == 33u);
    CHECK(pt_af_box(&crop239, &full, 3000u, 2000u, 0u, &box));
    CHECK(box.x == 3000u && box.y == 2000u && box.w == 1u);
    CHECK(!pt_af_box(&crop239, &full, 3000u, 767u, 16u, &box));
    CHECK(!pt_af_box(&crop239, &full, 15u, 2000u, 16u, &box));
    pt_rect outside = {0u, 0u, 6048u, 700u};
    CHECK(!pt_af_inner(&crop239, &outside, 16u, &inner));
    CHECK(!pt_af_inner(&crop239, &full, 2000u, &inner));
    CHECK(!pt_af_inner(&crop239, &full, UINT32_MAX, &inner));
    CHECK(!pt_af_inner(NULL, &full, 16u, &inner));
    CHECK(!pt_af_box(&crop239, &full, 3000u, 2000u, 16u, NULL));
}

static void test_routeb_liveview_and_af(void)
{
    pt_state state = routeb_state((uint32_t)PT_IMAGE_AREA_239);
    pt_routeb_view view;
    CHECK(pt_routeb_liveview(&state, 1600u, 1066u, &view));
    CHECK(view.width == 1600u && view.height == 668u);
    CHECK(view.stride == 1600u);
    CHECK(pt_routeb_liveview(&state, 1000u, 400u, &view));
    CHECK(view.width == 956u && view.height == 400u);
    CHECK(view.stride == 1000u);
    state.selected_custom = (uint32_t)PT_IMAGE_AREA_6524;
    CHECK(pt_routeb_liveview(&state, 1600u, 1066u, &view));
    CHECK(view.width == 1600u && view.height == 590u);
    CHECK(pt_routeb_liveview(&state, 1000u, 400u, &view));
    CHECK(view.width == 1000u && view.height == 368u);
    CHECK(!pt_routeb_liveview(&state, 1u, 1066u, &view));
    CHECK(!pt_routeb_liveview(&state, 1600u, 1u, &view));
    CHECK(!pt_routeb_liveview(&state, 1600u, 1066u, NULL));
    state.selected_custom = 0u;
    CHECK(!pt_routeb_liveview(&state, 1600u, 1066u, &view));

    state = routeb_state((uint32_t)PT_IMAGE_AREA_239);
    int32_t in[4] = {0, 0, FIX8(PT_FX_WIDTH), FIX8(PT_FX_HEIGHT)};
    int32_t out[4] = {7, 7, 7, 7};
    CHECK(pt_routeb_af_map(&state, in, out));
    CHECK(out[0] == 0 && out[1] == 0);
    CHECK(out[2] == FIX8(PT_FX_WIDTH) && out[3] == FIX8(2528u));
    in[1] = FIX8(700u);
    in[3] = FIX8(1000u);
    CHECK(pt_routeb_af_map(&state, in, out));
    CHECK(out[1] == 0 && out[3] == FIX8(248u));
    state.selected_custom = (uint32_t)PT_IMAGE_AREA_6524;
    in[1] = 0;
    in[3] = FIX8(PT_FX_HEIGHT);
    CHECK(pt_routeb_af_map(&state, in, out));
    CHECK(out[1] == 0 && out[3] == FIX8(2232u));
    state.selected_custom = 0u;
    CHECK(!pt_routeb_af_map(&state, in, out));
    state.selected_custom = (uint32_t)PT_IMAGE_AREA_239;
    int32_t bad[4] = {0, 0, FIX8(PT_FX_WIDTH) + 1, FIX8(PT_FX_HEIGHT)};
    int32_t mapped[4] = {1, 2, 3, 4};
    CHECK(!pt_routeb_af_map(&state, bad, mapped));
    CHECK(mapped[0] == 1 && mapped[3] == 4);
    bad[0] = -1;
    bad[2] = FIX8(PT_FX_WIDTH);
    CHECK(!pt_routeb_af_map(&state, bad, mapped));
    CHECK(!pt_routeb_af_map(&state, NULL, mapped));
    CHECK(!pt_routeb_af_map(&state, in, NULL));

    pt_rect stock_af = {0u, 0u, 6048u, 4032u};
    pt_routeb_af_box box;
    CHECK(pt_routeb_af(&state, &stock_af, 3000u, 2000u, 16u, &box));
    CHECK(box.x == 2984u && box.y == 1984u);
    CHECK(box.w == 33u && box.h == 33u);
    CHECK(!pt_routeb_af(&state, &stock_af, 3000u, 700u, 16u, &box));
    CHECK(!pt_routeb_af(&state, NULL, 3000u, 2000u, 16u, &box));
    CHECK(!pt_routeb_af(&state, &stock_af, 3000u, 2000u, 16u, NULL));
}

static void test_routeb_descriptor_and_crop(void)
{
    uint8_t jpeg[PT_ROUTEB_DESC_BYTES];
    uint8_t heif[PT_ROUTEB_DESC_BYTES];
    const uint16_t jpeg_pitch = (uint16_t)PT_FX_WIDTH;
    const uint16_t heif_pitch =
        (uint16_t)(((uint64_t)PT_FX_WIDTH * 3u / 2u + 31u) &
                   ~(uint64_t)31u);
    const uint64_t jpeg_base = UINT64_C(0x1000);
    const uint64_t jpeg_capacity =
        (uint64_t)jpeg_pitch * (uint64_t)PT_FX_HEIGHT;
    const uint64_t heif_capacity =
        (uint64_t)heif_pitch * (uint64_t)PT_FX_HEIGHT;
    make_descriptor(jpeg, (uint32_t)PT_FORMAT_JPEG, jpeg_pitch,
                    jpeg_base, jpeg_base + jpeg_capacity);
    make_descriptor(heif, (uint32_t)PT_FORMAT_HEIF, heif_pitch,
                    UINT64_C(0x2000), UINT64_C(0x2000) + heif_capacity);
    CHECK(jpeg_pitch == 6048u);
    CHECK(heif_pitch == 9088u);

    pt_routeb_desc desc;
    CHECK(pt_routeb_desc_parse(jpeg, (uint32_t)PT_FORMAT_JPEG, &desc));
    CHECK(desc.pitch == 6048u && desc.row_bytes == 6048u);
    CHECK(desc.base == jpeg_base && desc.capacity == jpeg_capacity);
    CHECK(pt_routeb_desc_parse(heif, (uint32_t)PT_FORMAT_HEIF, &desc));
    CHECK(desc.pitch == 9088u && desc.row_bytes == 9072u);
    CHECK(desc.base == UINT64_C(0x2000) && desc.capacity == heif_capacity);

    memset(&desc, 0xa5, sizeof(desc));
    pt_routeb_desc sentinel = desc;
    CHECK(!pt_routeb_desc_parse(NULL, 0u, &desc));
    CHECK(!pt_routeb_desc_parse(jpeg, 0u, NULL));
    CHECK(!pt_routeb_desc_parse(jpeg, 2u, &desc));
    CHECK(memcmp(&desc, &sentinel, sizeof(desc)) == 0);

    uint8_t bad[PT_ROUTEB_DESC_BYTES];
    memcpy(bad, jpeg, sizeof(bad));
    wr32le(bad, 0x04u, 3u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr16le(bad, 0x0cu, 6047u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr16le(bad, 0x0eu, 4031u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr16le(bad, 0x10u, 6047u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr16le(bad, 0x14u, 7u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr16le(bad, 0x16u, 5u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr16le(bad, 0x0au, 6080u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr16le(bad, 0x08u, 6064u);
    wr16le(bad, 0x0au, 6064u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr64le(bad, 0x18u, 0u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr64le(bad, 0x20u, jpeg_base);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr64le(bad, 0x20u, jpeg_base - 1u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr64le(bad, 0x20u, jpeg_base + jpeg_capacity - 1u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));
    memcpy(bad, jpeg, sizeof(bad));
    wr32le(bad, 0x04u, 3u);
    CHECK(!pt_routeb_desc_parse(bad, (uint32_t)PT_FORMAT_JPEG, &desc));

    pt_state state = routeb_state((uint32_t)PT_IMAGE_AREA_239);
    pt_routeb_plan plan;
    CHECK(pt_routeb_prepare_plan(&state, (uint32_t)PT_FORMAT_JPEG,
                                 jpeg, &plan));
    CHECK(plan.format == (uint32_t)PT_FORMAT_JPEG);
    CHECK(plan.roi.x == 0u && plan.roi.y == 752u);
    CHECK(plan.roi.w == 6048u && plan.roi.h == 2528u);
    CHECK(plan.source.pitch == 6048u);
    CHECK(plan.copy_bytes ==
          (uint64_t)2528u * (uint64_t)jpeg_pitch);
    CHECK(plan.total_bytes == plan.copy_bytes + PT_ROUTEB_DESC_BYTES);
    state.selected_custom = (uint32_t)PT_IMAGE_AREA_6524;
    CHECK(pt_routeb_prepare_plan(&state, (uint32_t)PT_FORMAT_HEIF,
                                 heif, &plan));
    CHECK(plan.roi.y == 900u && plan.roi.h == 2232u);
    CHECK(plan.copy_bytes ==
          (uint64_t)2232u * (uint64_t)heif_pitch);
    CHECK(plan.total_bytes == plan.copy_bytes + PT_ROUTEB_DESC_BYTES);
    state.selected_custom = 0u;
    CHECK(!pt_routeb_prepare_plan(&state, (uint32_t)PT_FORMAT_JPEG,
                                  jpeg, &plan));
    state.selected_custom = (uint32_t)PT_IMAGE_AREA_239;
    CHECK(!pt_routeb_prepare_plan(&state, (uint32_t)PT_FORMAT_JPEG,
                                  bad, &plan));
    CHECK(!pt_routeb_prepare_plan(&state, (uint32_t)PT_FORMAT_JPEG,
                                  jpeg, NULL));

    uint8_t *source = (uint8_t *)malloc((size_t)jpeg_capacity);
    uint8_t *dest = (uint8_t *)malloc((size_t)plan.copy_bytes);
    CHECK(source != NULL && dest != NULL);
    if (source && dest) {
        pt_rect crop;
        CHECK(pt_roi_area(PT_ROI_AREA_239, PT_FX_WIDTH, PT_FX_HEIGHT, &crop));
        for (uint32_t y = 0u; y < PT_FX_HEIGHT; ++y) {
            uint8_t *row = source + (uint64_t)y * jpeg_pitch;
            memset(row, (int)(y & UINT32_C(0xff)), jpeg_pitch);
        }
        memset(dest, 0xa5, (size_t)plan.copy_bytes);
        CHECK(pt_routeb_desc_parse(jpeg, (uint32_t)PT_FORMAT_JPEG, &desc));
        uint64_t copy_bytes =
            (uint64_t)2528u * (uint64_t)jpeg_pitch;
        CHECK(pt_routeb_copy_crop(source, &desc, &crop, dest, copy_bytes));
        CHECK(dest[0] == (uint8_t)752u);
        CHECK(dest[copy_bytes - 1u] == (uint8_t)3279u);
        CHECK(dest[jpeg_pitch - 1u] == (uint8_t)752u);
        CHECK(!pt_routeb_copy_crop(source, &desc, &crop, dest,
                                   copy_bytes - 1u));
        CHECK(!pt_routeb_copy_crop(source, &desc, &crop, source,
                                   jpeg_capacity));
        pt_rect bad_roi = crop;
        bad_roi.x = 1u;
        CHECK(!pt_routeb_copy_crop(source, &desc, &bad_roi, dest,
                                   copy_bytes));
        bad_roi = crop;
        bad_roi.w = 6047u;
        CHECK(!pt_routeb_copy_crop(source, &desc, &bad_roi, dest,
                                   copy_bytes));
        bad_roi = crop;
        bad_roi.h = 0u;
        CHECK(!pt_routeb_copy_crop(source, &desc, &bad_roi, dest,
                                   copy_bytes));
        pt_routeb_desc short_desc = desc;
        short_desc.capacity =
            (uint64_t)(crop.y + crop.h) * jpeg_pitch - 1u;
        CHECK(!pt_routeb_copy_crop(source, &short_desc, &crop, dest,
                                   copy_bytes));
        CHECK(!pt_routeb_copy_crop(NULL, &desc, &crop, dest, copy_bytes));
        CHECK(!pt_routeb_copy_crop(source, NULL, &crop, dest, copy_bytes));
        CHECK(!pt_routeb_copy_crop(source, &desc, &crop, NULL, copy_bytes));
    }
    free(dest);
    free(source);

    uint8_t repack[PT_ROUTEB_DESC_BYTES];
    memset(repack, 0x5a, sizeof(repack));
    pt_rect roi239 = {0u, 752u, 6048u, 2528u};
    const uint64_t new_base = UINT64_C(0x3000);
    const uint64_t new_end =
        new_base + (uint64_t)2528u * (uint64_t)jpeg_pitch;
    CHECK(pt_routeb_repack_descriptor(jpeg, &roi239,
                                      new_base, new_end, repack));
    CHECK(repack[0] == jpeg[0] && repack[4] == jpeg[4]);
    CHECK(rd16le(repack, 0x08u) == 6048u);
    CHECK(rd16le(repack, 0x0au) == 6048u);
    CHECK(rd16le(repack, 0x0cu) == 6048u);
    CHECK(rd16le(repack, 0x0eu) == 2528u);
    CHECK(rd16le(repack, 0x10u) == 6048u);
    CHECK(rd16le(repack, 0x12u) == 2528u);
    CHECK(rd16le(repack, 0x14u) == 0u);
    CHECK(rd16le(repack, 0x16u) == 0u);
    CHECK(rd64le(repack, 0x18u) == new_base);
    CHECK(rd64le(repack, 0x20u) == new_end);
    CHECK(!pt_routeb_repack_descriptor(NULL, &roi239,
                                       new_base, new_end, repack));
    CHECK(!pt_routeb_repack_descriptor(jpeg, &roi239,
                                       new_base, new_end, NULL));
    CHECK(!pt_routeb_repack_descriptor(jpeg, &roi239,
                                       0u, new_end, repack));
    CHECK(!pt_routeb_repack_descriptor(jpeg, &roi239,
                                       new_base, new_base, repack));
    CHECK(!pt_routeb_repack_descriptor(jpeg, &roi239,
                                       new_base, new_base + 16u, repack));
    pt_rect odd_roi = roi239;
    odd_roi.w = 6047u;
    CHECK(!pt_routeb_repack_descriptor(jpeg, &odd_roi,
                                       new_base, new_end, repack));
    odd_roi = roi239;
    odd_roi.h = 2529u;
    CHECK(!pt_routeb_repack_descriptor(jpeg, &odd_roi,
                                       new_base, new_end, repack));
}

static uint16_t rd16at(const uint8_t *base, size_t offset)
{
    return (uint16_t)((uint16_t)base[offset] |
                      (uint16_t)((uint16_t)base[offset + 1u] << 8));
}

/* Crop geometry, RAW frame decision, REPORT flags, Route B config and the
 * NEF crop records moved out of Port into this plugin. */
static void test_crop_raw_report_and_nef_records(void)
{
    pt_crop_rect dims;
    pt_crop_rect crop;
    pt_crop_rect nef;
    pt_crop_rect compressed;
    pt_report report;
    pt_routeb_config config;
    pt_state state;
    uint32_t flags = 0u;
    uint8_t rec45[PT_NEF_CROP45_BYTES];
    uint8_t rec0b[PT_NEF_INFO0B_BYTES];
    static const uint8_t check[] = "123456789";

    /* CRC-16/CCITT-FALSE reference value. */
    CHECK(pt_nef_crc16(check, sizeof(check) - 1u) == 0x29b1u);
    CHECK(pt_nef_crc16(NULL, 0u) == 0xffffu);
    CHECK(pt_nef_crc16(NULL, 4u) == 0u);

    /* Centred, 8-aligned crops of the 6048x4032 FX frame. */
    CHECK(pt_crop_dims((uint32_t)PT_IMAGE_AREA_FX, PT_FX_WIDTH, PT_FX_HEIGHT,
                       &dims));
    CHECK(dims.width == PT_FX_WIDTH && dims.height == PT_FX_HEIGHT);
    CHECK(pt_crop_dims((uint32_t)PT_IMAGE_AREA_DX, PT_FX_WIDTH, PT_FX_HEIGHT,
                       &dims));
    CHECK(dims.width == 4032u && dims.height == 2688u);
    CHECK(pt_crop_dims((uint32_t)PT_IMAGE_AREA_169, PT_FX_WIDTH, PT_FX_HEIGHT,
                       &dims));
    CHECK(dims.width == 6048u && dims.height == 3400u);
    CHECK(pt_crop_dims((uint32_t)PT_IMAGE_AREA_11, PT_FX_WIDTH, PT_FX_HEIGHT,
                       &dims));
    CHECK(dims.width == 4032u && dims.height == 4032u);
    CHECK(pt_crop_dims((uint32_t)PT_IMAGE_AREA_43, PT_FX_WIDTH, PT_FX_HEIGHT,
                       &dims));
    CHECK(dims.width == 5376u && dims.height == 4032u);
    CHECK(pt_crop_dims((uint32_t)PT_IMAGE_AREA_239, PT_FX_WIDTH, PT_FX_HEIGHT,
                       &dims));
    CHECK(dims.height == 2528u);
    CHECK(pt_crop_dims((uint32_t)PT_IMAGE_AREA_6524, PT_FX_WIDTH, PT_FX_HEIGHT,
                       &dims));
    CHECK(dims.height == 2232u);
    CHECK(!pt_crop_dims(99u, PT_FX_WIDTH, PT_FX_HEIGHT, &dims));
    CHECK(!pt_crop_dims(0u, 0u, PT_FX_HEIGHT, &dims));
    CHECK(!pt_crop_dims(0u, PT_FX_WIDTH, PT_FX_HEIGHT, NULL));
    CHECK(!pt_crop_dims(0u, 70000u, PT_FX_HEIGHT, &dims));

    /* 16:9 crop rect: x0 = (6048-6048)/2, y0 = (4032-3400)/2 = 316. */
    CHECK(pt_crop_rect_area((uint32_t)PT_IMAGE_AREA_169, &crop));
    CHECK(crop.x0 == 0u && crop.y0 == 316u);
    CHECK(crop.width == 6048u && crop.height == 3400u);
    /* 1:1: x0 = (6048-4032)/2 = 1008. */
    CHECK(pt_crop_rect_area((uint32_t)PT_IMAGE_AREA_11, &crop));
    CHECK(crop.x0 == 1008u && crop.y0 == 0u);
    CHECK(!pt_crop_rect_area(7u, &crop));
    CHECK(!pt_crop_rect_area(0u, NULL));

    /* DX stock writer reference from the Port fixture: {1008,672,4032,2688}
     * was the pre-split fixture value; ours is centred on the FX frame. */
    CHECK(pt_crop_rect_area((uint32_t)PT_IMAGE_AREA_DX, &crop));
    CHECK(crop.x0 == 1008u && crop.y0 == 672u);
    CHECK(crop.width == 4032u && crop.height == 2688u);

    /* NEF MakerNote 0x0045 and NEFInfo 0x000B records. */
    memset(rec45, 0, sizeof(rec45));
    crop.x0 = 336u; crop.y0 = 0u; crop.width = 5376u; crop.height = 4032u;
    CHECK(pt_nef_write_crop45(rec45, &crop) == PT_OK);
    CHECK(rec45[0] == 0x50u && rec45[1] == 0x01u);
    CHECK(rec45[4] == 0x00u && rec45[5] == 0x15u);
    CHECK(rec45[6] == 0xc0u && rec45[7] == 0x0fu);
    CHECK(pt_nef_write_crop45(NULL, &crop) == PT_ERR_ARGUMENT);
    CHECK(pt_nef_write_crop45(rec45, NULL) == PT_ERR_ARGUMENT);
    {
        pt_crop_rect empty = {0u, 0u, 0u, 0u};
        memset(rec45, 0xa5, sizeof(rec45));
        CHECK(pt_nef_write_crop45(rec45, &empty) == PT_ERR_INTEGRITY);
        CHECK(rec45[0] == 0xa5u); /* failure leaves the record untouched */
    }
    memset(rec0b, 0, sizeof(rec0b));
    rec0b[0] = 1u; rec0b[1] = 2u; rec0b[2] = 3u; rec0b[3] = 4u;
    CHECK(pt_nef_write_info0b(rec0b, &crop) == PT_OK);
    CHECK(rec0b[0] == 1u && rec0b[3] == 4u); /* version bytes kept */
    CHECK(rec0b[4] == 0x50u && rec0b[5] == 0x01u);
    CHECK(rec0b[8] == 0x00u && rec0b[9] == 0x15u);
    CHECK(rd16at(rec0b, PT_NEF_INFO0B_CRC_AT) ==
          pt_nef_crc16(rec0b, PT_NEF_INFO0B_CRC_SPAN));
    CHECK(pt_nef_write_info0b(NULL, &crop) == PT_ERR_ARGUMENT);

    /* REPORT flags follow the plugin selection. */
    state = base_state();
    CHECK(pt_report_flags(NULL, &flags) == PT_ERR_ARGUMENT);
    CHECK(pt_report_flags(&state, NULL) == PT_ERR_ARGUMENT);
    CHECK(pt_report_flags(&state, &flags) == PT_OK && flags == 0u);
    state.sdr_heif = 1u;
    CHECK(pt_report_flags(&state, &flags) == PT_OK);
    CHECK(flags == (PT_REPORT_F_SDR_HEIF | PT_REPORT_F_SDR_READY));
    state.tone_mode = PT_TONE_MODE_HLG;
    CHECK(pt_report_flags(&state, &flags) == PT_OK);
    CHECK(flags == PT_REPORT_F_SDR_HEIF);
    state = base_state();
    state.raw_uncropped = 1u;
    CHECK(pt_report_flags(&state, &flags) == PT_OK);
    CHECK(flags == PT_REPORT_F_RAW_UNCROPPED);
    state = routeb_state((uint32_t)PT_IMAGE_AREA_239);
    CHECK(pt_report_flags(&state, &flags) == PT_OK);
    CHECK(flags == (PT_REPORT_F_ROUTEB_ACTIVE | PT_REPORT_F_WIDE_DIRTY));
    state.feature_allowed = 0;
    CHECK(pt_report_flags(&state, &flags) == PT_ERR_CAPABILITY);

    /* Route B config: full-width crop, published ratio, AF == ROI. */
    state = routeb_state((uint32_t)PT_IMAGE_AREA_239);
    CHECK(pt_routeb_config_build(NULL, &config) == PT_ERR_ARGUMENT);
    CHECK(pt_routeb_config_build(&state, NULL) == PT_ERR_ARGUMENT);
    CHECK(pt_routeb_config_build(&state, &config) == PT_OK);
    CHECK(config.selector == (uint32_t)PT_IMAGE_AREA_239);
    CHECK(config.roi.x == 0u && config.roi.y == 752u);
    CHECK(config.roi.w == 6048u && config.roi.h == 2528u);
    CHECK(config.lv_num == 239u && config.lv_den == 100u);
    state.selected_custom = (uint32_t)PT_IMAGE_AREA_6524;
    CHECK(pt_routeb_config_build(&state, &config) == PT_OK);
    CHECK(config.selector == (uint32_t)PT_IMAGE_AREA_6524);
    CHECK(config.roi.y == 900u && config.roi.h == 2232u);
    CHECK(config.lv_num == 65u && config.lv_den == 24u);
    /* No selection publishes an empty config, never a stale one. */
    state = base_state();
    CHECK(pt_routeb_config_build(&state, &config) == PT_OK);
    CHECK(config.selector == 0u && config.roi.h == 0u);
    state = routeb_state((uint32_t)PT_IMAGE_AREA_DX);
    CHECK(pt_routeb_config_build(&state, &config) == PT_OK);
    CHECK(config.selector == 0u);

    /* RAW uncropped keeps the full FX frame in the NEF. */
    state = base_state();
    state.active_stock_area = (uint32_t)PT_IMAGE_AREA_DX;
    CHECK(pt_raw_frames(NULL, &nef, &compressed) == 0);
    CHECK(pt_raw_frames(&state, NULL, &compressed) == 0);
    CHECK(pt_raw_frames(&state, &nef, NULL) == 0);
    CHECK(pt_raw_frames(&state, &nef, &compressed) == 1);
    CHECK(nef.width == 4032u && compressed.width == 4032u);
    state.raw_uncropped = 1u;
    CHECK(pt_raw_frames(&state, &nef, &compressed) == 1);
    CHECK(nef.x0 == 0u && nef.y0 == 0u);
    CHECK(nef.width == PT_FX_WIDTH && nef.height == PT_FX_HEIGHT);
    CHECK(compressed.width == 4032u && compressed.height == 2688u);
    state.record_busy = 1;
    CHECK(pt_raw_frames(&state, &nef, &compressed) == 1);
    CHECK(nef.width == 4032u); /* busy: no uncropped NEF */
    state.record_busy = 0;
    state.active_stock_area = (uint32_t)PT_IMAGE_AREA_FX;
    CHECK(pt_raw_frames(&state, &nef, &compressed) == 1);
    CHECK(nef.width == PT_FX_WIDTH); /* FX is already full frame */
    state.active_stock_area = 99u;
    CHECK(pt_raw_frames(&state, &nef, &compressed) == 0);

    (void)report;
}


int main(void)
{
    test_area_and_gate_policy();
    test_sdr_policy();
    test_selection_and_routeb_policy();
    test_crop_raw_report_and_nef_records();
    test_roi_geometry();
    test_plane_and_crop();
    test_view_and_af_geometry();
    test_routeb_liveview_and_af();
    test_routeb_descriptor_and_crop();

    if (checks_failed != 0) {
        fprintf(stderr, "photo_tools policy: %d of %d checks failed\n",
                checks_failed, checks_run);
        return 1;
    }
    printf("photo_tools policy: %d checks passed\n", checks_run);
    return 0;
}
