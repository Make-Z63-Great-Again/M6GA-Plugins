#ifndef M6GA_PHOTO_TOOLS_POLICY_H
#define M6GA_PHOTO_TOOLS_POLICY_H

/*
 * Pure C2.01 photo-tools geometry, crop and Route B policy.
 *
 * No SDK headers, firmware addresses, atomics, allocation, or I/O live here.
 * Callers supply a state snapshot and execute returned decisions through
 * camera.photo.tools / z63.menu / z63.gate.
 */

#include <stdint.h>

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PT_FX_WIDTH UINT32_C(6048)
#define PT_FX_HEIGHT UINT32_C(4032)
#define PT_FX_BASE_WIDTH UINT32_C(6064)
#define PT_FX_BASE_HEIGHT UINT32_C(4040)
#define PT_FX_BASE_X UINT32_C(8)
#define PT_FX_BASE_Y UINT32_C(4)

#define PT_RATIO_239_NUM UINT32_C(239)
#define PT_RATIO_239_DEN UINT32_C(100)
#define PT_RATIO_6524_NUM UINT32_C(65)
#define PT_RATIO_6524_DEN UINT32_C(24)
#define PT_ROI_ALIGN UINT32_C(8)

#define PT_ROUTEB_DESC_BYTES UINT32_C(0x28)

#define PT_SDR_MODE_JPEG UINT32_C(0)
#define PT_SDR_MODE_HEIF UINT32_C(1)
#define PT_DCF_TYPE_HEIF UINT32_C(1)
#define PT_CONTAINER_HEIF UINT32_C(3)
#define PT_TONE_MODE_SDR UINT32_C(0)
#define PT_TONE_MODE_HLG UINT32_C(1)

enum {
    PT_ROUTEB_EVIDENCE_QUEUE = 1u << 0,
    PT_ROUTEB_EVIDENCE_LIVEVIEW = 1u << 1,
    PT_ROUTEB_EVIDENCE_AF = 1u << 2,
    PT_ROUTEB_EVIDENCE_ALL = PT_ROUTEB_EVIDENCE_QUEUE |
                             PT_ROUTEB_EVIDENCE_LIVEVIEW |
                             PT_ROUTEB_EVIDENCE_AF
};

typedef enum {
    PT_IMAGE_AREA_FX = 0,
    PT_IMAGE_AREA_DX = 1,
    PT_IMAGE_AREA_43 = 2,
    PT_IMAGE_AREA_239 = 3,
    PT_IMAGE_AREA_169 = 4,
    PT_IMAGE_AREA_6524 = 6,
    PT_IMAGE_AREA_11 = 8
} pt_image_area;

/*
 * Geometry selectors are private and never written to stock ImageFrame.
 * They intentionally differ from the retired ImageFrame values 3 and 6.
 */
typedef enum {
    PT_ROI_AREA_FX = 0,
    PT_ROI_AREA_DX = 1,
    PT_ROI_AREA_169 = 2,
    PT_ROI_AREA_11 = 3,
    PT_ROI_AREA_239 = 4,
    PT_ROI_AREA_6524 = 5
} pt_roi_selector;

typedef enum {
    PT_FORMAT_JPEG = 0,
    PT_FORMAT_HEIF = 1
} pt_format;

typedef enum {
    PT_OK = 0,
    PT_ERR_ARGUMENT,
    PT_ERR_CAPABILITY,
    PT_ERR_BUSY,
    PT_ERR_INTEGRITY
} pt_result;

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h; /* half-open [x, x+w) x [y, y+h) */
} pt_rect;

typedef struct {
    uint32_t full_w;
    uint32_t full_h;
    uint32_t hsub;
    uint32_t vsub;
    uint32_t bytes_per_sample;
    uint64_t pitch;
    uint64_t offset;
    uint64_t capacity;
} pt_plane;

typedef struct {
    uint64_t first;
    uint64_t end;
    uint64_t row_bytes;
} pt_span;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t stride;
} pt_routeb_view;

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
} pt_routeb_af_box;

typedef struct {
    uint32_t pitch;
    uint32_t row_bytes;
    uint64_t base;
    uint64_t capacity;
} pt_routeb_desc;

typedef struct {
    uint32_t format;
    pt_rect roi;
    pt_routeb_desc source;
    uint64_t copy_bytes;
    uint64_t total_bytes;
} pt_routeb_plan;

typedef struct {
    int feature_allowed;
    int sdr_wired;
    int preimage_ok;
    int routeb_preimage_ok;
    int ordinary_release;
    int record_busy;
    int lock_busy;
    int routeb_buffer_busy;
    uint32_t tone_mode;
    uint32_t current_stock_area;
    uint32_t stored_stock_area;
    uint32_t active_stock_area;
    uint32_t sdr_heif;
    uint32_t raw_uncropped;
    uint32_t selected_custom;
} pt_state;

/* Crop of the stock FX frame (6048x4032) for each image-area selector. */
typedef struct {
    uint32_t x0;
    uint32_t y0;
    uint32_t width;
    uint32_t height;
} pt_crop_rect;

/* Fields of camera.photo.tools v2 REPORT and ROUTEB_CONFIG, policy only. */
typedef struct {
    uint32_t flags;
    uint32_t image_area;
    uint32_t selected_custom;
} pt_report;

/* Bit values of pt_report.flags (same layout as the service REPORT). */
#define PT_REPORT_F_SDR_HEIF UINT32_C(1)
#define PT_REPORT_F_RAW_UNCROPPED UINT32_C(2)
#define PT_REPORT_F_ROUTEB_ACTIVE UINT32_C(4)
#define PT_REPORT_F_WIDE_DIRTY UINT32_C(8)
#define PT_REPORT_F_SDR_READY UINT32_C(16)

typedef struct {
    uint32_t selector; /* 0 none, else PT_IMAGE_AREA_239 / PT_IMAGE_AREA_6524 */
    uint32_t lv_num;
    uint32_t lv_den;
    pt_rect roi;
} pt_routeb_config;

/* NEF tag records written by the plugin and installed by the Port hook. */
#define PT_NEF_CROP45_BYTES 8u
#define PT_NEF_INFO0B_BYTES 16u
#define PT_NEF_INFO0B_CRC_AT 12u
#define PT_NEF_INFO0B_CRC_SPAN 12u

int pt_stock_area_valid(uint32_t area);
int pt_retired_area(uint32_t area);
int pt_wide_area(uint32_t area);
uint32_t pt_normalize_image_area(uint32_t area, uint32_t fallback);

int pt_menu_allowed(const pt_state *state);
int pt_ordinary_photo_mode(const pt_state *state);
int pt_common_selectable(const pt_state *state);
int pt_sdr_menu_allowed(const pt_state *state);
int pt_sdr_heif_selected(const pt_state *state);
int pt_sdr_route_ready(const pt_state *state);
uint32_t pt_sdr_effective_mode(const pt_state *state, uint32_t stock_mode,
                               uint32_t combo);
uint32_t pt_sdr_chain_mode(const pt_state *state, uint32_t stock_mode,
                           uint32_t combo, uint32_t dcf_type,
                           uint32_t container_job);
int pt_raw_uncropped_active(const pt_state *state);
uint32_t pt_effective_image_area(const pt_state *state);

pt_result pt_select_sdr_result(const pt_state *state, int heif);
pt_result pt_select_area_result(const pt_state *state, uint32_t area);
pt_result pt_toggle_raw_result(const pt_state *state);
int pt_sync_image_area(const pt_state *state, uint32_t persisted,
                       uint32_t *out_area);

int pt_routeb_ready(const pt_state *state);
int pt_routeb_selected_area(const pt_state *state, uint32_t *out_area);
int pt_routeb_selectable(const pt_state *state);
pt_result pt_routeb_select_result(const pt_state *state, uint32_t area);
int pt_routeb_observe_allowed(const pt_state *state, uint32_t evidence);
int pt_routeb_active(const pt_state *state);
uint32_t pt_display_area(const pt_state *state);

int pt_crop_dims(uint32_t area, uint32_t base_width, uint32_t base_height,
                 pt_crop_rect *out);
int pt_crop_rect_area(uint32_t area, pt_crop_rect *out);
int pt_raw_frames(const pt_state *state, pt_crop_rect *nef,
                  pt_crop_rect *compressed);
pt_result pt_report_flags(const pt_state *state, uint32_t *out_flags);
pt_result pt_routeb_config_build(const pt_state *state, pt_routeb_config *out);

uint16_t pt_nef_crc16(const uint8_t *bytes, size_t length);
pt_result pt_nef_write_crop45(uint8_t record[PT_NEF_CROP45_BYTES],
                              const pt_crop_rect *rect);
pt_result pt_nef_write_info0b(uint8_t record[PT_NEF_INFO0B_BYTES],
                              const pt_crop_rect *rect);

int pt_rect_in_bounds(uint32_t full_w, uint32_t full_h, const pt_rect *rect);
int pt_rect_aligned(const pt_rect *rect, uint32_t align);
int pt_rect_ratio_ok(const pt_rect *rect, uint32_t ratio_num,
                     uint32_t ratio_den, uint32_t align);
int pt_rect_valid(uint32_t full_w, uint32_t full_h, const pt_rect *rect,
                  uint32_t ratio_num, uint32_t ratio_den, uint32_t align);
int pt_rect_fit(uint32_t full_w, uint32_t full_h, uint32_t ratio_num,
                uint32_t ratio_den, uint32_t align, pt_rect *out);
int pt_roi_area(uint32_t roi_area, uint32_t full_w, uint32_t full_h,
                pt_rect *out);
int pt_plane_span(const pt_rect *roi, const pt_plane *plane, pt_span *out);
int pt_plane_copy(const pt_rect *roi, const pt_plane *plane,
                  const uint8_t *src, uint8_t *dst, uint64_t dst_pitch,
                  uint64_t dst_capacity);
int pt_rect_contains(const pt_rect *rect, uint32_t x, uint32_t y);
int pt_view_to_source(const pt_rect *roi, const pt_rect *view,
                      uint32_t u, uint32_t v, uint32_t *sx, uint32_t *sy);
int pt_source_to_view(const pt_rect *roi, const pt_rect *view,
                      uint32_t sx, uint32_t sy, uint32_t *u, uint32_t *v);
int pt_af_inner(const pt_rect *roi, const pt_rect *stock_af, uint32_t radius,
                pt_rect *out);
int pt_af_box(const pt_rect *roi, const pt_rect *stock_af,
              uint32_t cx, uint32_t cy, uint32_t radius,
              pt_rect *out_box);

uint32_t pt_crop_422(uint32_t image_area, const uint8_t *src, uint64_t pitch,
                     uint64_t capacity, uint8_t *dst, uint64_t dst_capacity);

int pt_routeb_crop(const pt_state *state, uint32_t format,
                   const uint8_t *src, const pt_plane *plane,
                   uint8_t *dst, uint64_t dst_pitch, uint64_t dst_capacity,
                   pt_rect *out_roi);
int pt_routeb_liveview(const pt_state *state, uint32_t view_w,
                       uint32_t view_h, pt_routeb_view *out);
int pt_routeb_af_map(const pt_state *state, const int32_t in_corners[4],
                     int32_t out_corners[4]);
int pt_routeb_af(const pt_state *state, const pt_rect *stock_af,
                 uint32_t cx, uint32_t cy, uint32_t radius,
                 pt_routeb_af_box *out);

int pt_routeb_desc_parse(const uint8_t descriptor[PT_ROUTEB_DESC_BYTES],
                         uint32_t format, pt_routeb_desc *out);
int pt_routeb_prepare_plan(
    const pt_state *state, uint32_t format,
    const uint8_t descriptor[PT_ROUTEB_DESC_BYTES], pt_routeb_plan *out);
int pt_routeb_copy_crop(const uint8_t *src, const pt_routeb_desc *desc,
                        const pt_rect *roi, uint8_t *dst,
                        uint64_t dst_capacity);
int pt_routeb_repack_descriptor(
    const uint8_t stock[PT_ROUTEB_DESC_BYTES], const pt_rect *roi,
    uint64_t base, uint64_t end, uint8_t out[PT_ROUTEB_DESC_BYTES]);

#ifdef __cplusplus
}
#endif

#endif
