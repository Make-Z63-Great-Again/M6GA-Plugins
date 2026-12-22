#ifndef M6GA_PHOTO_ENHANCE_POLICY_H
#define M6GA_PHOTO_ENHANCE_POLICY_H

#include <stddef.h>
#include <stdint.h>

#define PE_PHOTO_FULL_WIDTH UINT32_C(6048)
#define PE_PHOTO_FULL_HEIGHT UINT32_C(4032)
#define PE_UNKNOWN UINT32_MAX

enum {
    PE_PHOTO_AREA_FX = 0u,
    PE_PHOTO_AREA_DX = 1u,
    PE_PHOTO_AREA_43 = 2u,
    PE_PHOTO_AREA_239 = 3u,
    PE_PHOTO_AREA_169 = 4u,
    PE_PHOTO_AREA_6524 = 6u,
    PE_PHOTO_AREA_11 = 8u,
};

enum {
    PE_COLOR_READ = 0u,
    PE_COLOR_NEXT_PC = 1u,
    PE_COLOR_NEXT_WB = 2u,
    PE_COLOR_NEXT_WB_VARIANT = 3u,
    PE_COLOR_NEXT_NP3 = 4u,
};

enum {
    PE_COLOR_ACTION_OK = 1,
    PE_COLOR_ACTION_INVALID = 0,
    PE_COLOR_ACTION_UNAVAILABLE = -1,
};

typedef struct {
    uint32_t picture_control;
    uint32_t wb_mode;
    uint32_t wb_variant;
} pe_color_state;

/* Invalid readbacks become PE_UNKNOWN, matching the service reply sentinel. */
void pe_color_normalize(uint32_t picture_control, uint32_t wb_mode,
                        uint32_t wb_variant, pe_color_state *out);

/* Advances one menu cycle. NP3 is intentionally unavailable until a safe
 * creative-slot writer exists. */
int pe_color_advance(uint32_t action, pe_color_state *state);

int pe_color_request_valid(uint32_t action, uint32_t reserved_arg,
                           uint32_t payload_bytes);
int pe_color_write_allowed(uint32_t movie_state, uint32_t photo_context);

typedef struct {
    uint16_t width;
    uint16_t height;
} pe_crop_dims_t;

typedef struct {
    uint16_t x0;
    uint16_t y0;
    uint16_t width;
    uint16_t height;
} pe_crop_rect_t;

enum {
    PE_XMP_ASPECT_4_3 = 0u,
    PE_XMP_ASPECT_239_100 = 1u,
    PE_XMP_ASPECT_65_24 = 2u,
};

int pe_crop_dims(uint32_t area, uint32_t base_width, uint32_t base_height,
                 pe_crop_dims_t *out);
int pe_crop_rect(uint32_t area, pe_crop_rect_t *out);
int pe_crop_xmp_aspect(uint32_t area, uint32_t *out);

typedef struct {
    pe_crop_rect_t crop;
    uint32_t offset_x;
    uint32_t offset_y;
    uint32_t scale_q16;
    uint32_t shown_width;
    uint32_t shown_height;
} pe_crop_view_t;

int pe_crop_view(uint32_t area, uint32_t view_width, uint32_t view_height,
                 pe_crop_view_t *out);
int pe_crop_view_to_sensor_y(const pe_crop_view_t *view, uint16_t display_y,
                             uint16_t *sensor_y);
int pe_crop_view_height_to_sensor(const pe_crop_view_t *view,
                                  uint16_t display_height,
                                  uint16_t *sensor_height);

int pe_raw_selectable(int ordinary_photo, int raw_uncropped, int record_busy);
int pe_raw_frames(int ordinary_photo, int raw_uncropped, int record_busy,
                  uint32_t area, pe_crop_rect_t *nef,
                  pe_crop_rect_t *compressed);
int pe_raw_xmp_aspect(int ordinary_photo, int raw_uncropped, int record_busy,
                      uint32_t area, uint32_t *aspect);

#define PE_ROI_FX_L_W UINT32_C(6048)
#define PE_ROI_FX_L_H UINT32_C(4032)
#define PE_ROI_FX_BASE_W UINT32_C(6064)
#define PE_ROI_FX_BASE_H UINT32_C(4040)
#define PE_ROI_FX_BASE_X UINT32_C(8)
#define PE_ROI_FX_BASE_Y UINT32_C(4)
#define PE_ROI_RATIO_239_NUM UINT32_C(239)
#define PE_ROI_RATIO_239_DEN UINT32_C(100)
#define PE_ROI_RATIO_6524_NUM UINT32_C(65)
#define PE_ROI_RATIO_6524_DEN UINT32_C(24)
#define PE_ROI_ALIGN UINT32_C(8)
#define PE_ROI_CFA_ALIGN UINT32_C(2)

enum {
    PE_ROI_AREA_FX = 0u,
    PE_ROI_AREA_DX = 1u,
    PE_ROI_AREA_169 = 2u,
    PE_ROI_AREA_11 = 3u,
    PE_ROI_AREA_239 = 4u,
    PE_ROI_AREA_6524 = 5u,
};

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
} pe_roi_rect;

typedef struct {
    uint32_t full_w;
    uint32_t full_h;
    uint32_t hsub;
    uint32_t vsub;
    uint32_t bytes_per_sample;
    uint64_t pitch;
    uint64_t offset;
    uint64_t capacity;
} pe_roi_plane;

typedef struct {
    uint64_t first;
    uint64_t end;
    uint64_t row_bytes;
} pe_roi_span;

int pe_roi_in_bounds(uint32_t full_w, uint32_t full_h,
                     const pe_roi_rect *roi);
int pe_roi_aligned(const pe_roi_rect *roi, uint32_t align);
int pe_roi_ratio_ok(const pe_roi_rect *roi, uint32_t ratio_num,
                    uint32_t ratio_den, uint32_t align);
int pe_roi_valid(uint32_t full_w, uint32_t full_h, const pe_roi_rect *roi,
                 uint32_t ratio_num, uint32_t ratio_den, uint32_t align);
int pe_roi_fit(uint32_t full_w, uint32_t full_h, uint32_t ratio_num,
               uint32_t ratio_den, uint32_t align, pe_roi_rect *out);
int pe_roi_area(uint32_t area, uint32_t full_w, uint32_t full_h,
                pe_roi_rect *out);
int pe_roi_plane_span(const pe_roi_rect *roi, const pe_roi_plane *plane,
                      pe_roi_span *out);
int pe_roi_copy_plane(const pe_roi_rect *roi, const pe_roi_plane *plane,
                      const uint8_t *src, uint8_t *dst, uint64_t dst_pitch,
                      uint64_t dst_capacity);
int pe_roi_rect_contains(const pe_roi_rect *rect, uint32_t x, uint32_t y);
int pe_roi_view_to_source(const pe_roi_rect *roi, const pe_roi_rect *view,
                          uint32_t u, uint32_t v, uint32_t *sx, uint32_t *sy);
int pe_roi_source_to_view(const pe_roi_rect *roi, const pe_roi_rect *view,
                          uint32_t sx, uint32_t sy, uint32_t *u, uint32_t *v);
int pe_roi_af_inner(const pe_roi_rect *roi, const pe_roi_rect *stock_af,
                    uint32_t radius, pe_roi_rect *out);
int pe_roi_af_box(const pe_roi_rect *roi, const pe_roi_rect *stock_af,
                  uint32_t cx, uint32_t cy, uint32_t radius,
                  pe_roi_rect *out_box);

enum {
    PE_FLICKER_SMOOTH_OFF = 0u,
    PE_FLICKER_SMOOTH_LOW = 1u,
    PE_FLICKER_SMOOTH_HIGH = 2u,
    PE_FLICKER_SMOOTH_COUNT = 3u,
    PE_DARK_CURRENT_STOCK = 0u,
    PE_DARK_CURRENT_EXTENDED = 1u,
    PE_DARK_CURRENT_COUNT = 2u,
};

#define PE_DARK_CURRENT_LENR_FLOOR UINT32_C(192)
#define PE_ENHANCE_CFG_BYTES UINT32_C(16)

typedef enum {
    PE_OK = 0,
    PE_ERR_ARGUMENT = -1,
    PE_ERR_BOUNDS = -2,
    PE_ERR_STATE = -3,
    PE_ERR_CAPABILITY = -4,
    PE_ERR_INTEGRITY = -5,
    PE_ERR_IO = -6,
} pe_status;

typedef struct {
    uint32_t seen;
    uint32_t desired;
    uint32_t applied;
    uint32_t sample;
} pe_exposure_state;

pe_status pe_enhance_cfg_encode(uint8_t *out, size_t capacity,
                                uint32_t flicker_level,
                                uint32_t dark_current_level);
int pe_enhance_cfg_decode(const uint8_t *raw, size_t length,
                          uint32_t *flicker_level,
                          uint32_t *dark_current_level);
uint32_t pe_enhance_smooth_gradient(uint32_t level, uint32_t delta_ev_q8,
                                    uint32_t sample_index);
uint32_t pe_enhance_dark_threshold(uint32_t extended,
                                   uint32_t exposure_seconds,
                                   uint32_t sensor_c);
uint32_t pe_enhance_flicker_limit_q8(uint32_t level);
uint32_t pe_enhance_lenr_units_floor(uint32_t dark_current_level);
int pe_enhance_runtime_allowed(int master_on, int feature_allowed);
int pe_enhance_menu_allowed(int master_on, int feature_allowed,
                            int record_busy);
int pe_enhance_select_allowed(int master_on, int feature_allowed,
                              int preimage_ok, int record_busy,
                              int ordinary_photo, int dark_current,
                              uint32_t level);
uint32_t pe_enhance_flicker_stock_value(uint32_t level);
int pe_enhance_selected(uint32_t flicker_level, uint32_t dark_current_level);
uint32_t pe_exposure_filter(uint32_t flicker_level, pe_exposure_state *state,
                            uint32_t value);
uint32_t pe_lenr_should_run(int runtime_allowed, int preimage_ok,
                            uint32_t stock_on, uint32_t dark_current_level,
                            uint32_t exposure_units);

#define PE_NEF_INFO0B_CRC_AT UINT32_C(12)
#define PE_NEF_INFO0B_CRC_SPAN UINT32_C(12)

uint16_t pe_nef_crc16(const uint8_t *bytes, size_t length);
pe_status pe_nef_write_crop45(uint8_t *record, const pe_crop_rect_t *rect);
pe_status pe_nef_write_info0b(uint8_t *record, const pe_crop_rect_t *rect);
int pe_nef_rect_full_frame(const pe_crop_rect_t *rect);
int pe_nef_patch_rect(int ordinary_photo, int raw_uncropped,
                      int record_busy, uint32_t area, pe_crop_rect_t *out);
const char *pe_nef_xpacket_begin(void);
const char *pe_nef_xpacket_end(void);
size_t pe_nef_xpacket_measure(size_t core_required);

#endif
