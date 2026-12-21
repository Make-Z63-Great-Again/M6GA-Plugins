#include "photo_enhance_policy.h"

#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

enum {
    PE_PC_BASE_STYLES = 8u,
    PE_PC_MAX = 36u,
    PE_WB_MAX = 9u,
    PE_WB_AUTO_MAX = 2u,
};

static uint32_t round8(uint64_t numerator, uint64_t denominator)
{
    if (denominator == 0u) return 0u;
    uint64_t value = (numerator + denominator / 2u) / denominator;
    value = (value + 4u) / 8u * 8u;
    return value > UINT32_C(0xffff) ? UINT32_C(0xffff) : (uint32_t)value;
}

void pe_color_normalize(uint32_t picture_control, uint32_t wb_mode,
                        uint32_t wb_variant, pe_color_state *out)
{
    if (!out) return;
    out->picture_control =
        picture_control <= PE_PC_MAX ? picture_control : UINT32_MAX;
    out->wb_mode = wb_mode <= PE_WB_MAX ? wb_mode : UINT32_MAX;
    out->wb_variant =
        wb_mode == 0u && wb_variant <= PE_WB_AUTO_MAX ? wb_variant : UINT32_MAX;
}

int pe_color_advance(uint32_t action, pe_color_state *state)
{
    if (!state) return PE_COLOR_ACTION_INVALID;
    switch (action) {
    case PE_COLOR_READ:
        return PE_COLOR_ACTION_OK;
    case PE_COLOR_NEXT_PC:
        if (state->picture_control >= PE_PC_BASE_STYLES)
            return PE_COLOR_ACTION_INVALID;
        state->picture_control =
            (state->picture_control + 1u) % PE_PC_BASE_STYLES;
        return PE_COLOR_ACTION_OK;
    case PE_COLOR_NEXT_WB:
        if (state->wb_mode > PE_WB_MAX) return PE_COLOR_ACTION_INVALID;
        state->wb_mode = (state->wb_mode + 1u) % (PE_WB_MAX + 1u);
        return PE_COLOR_ACTION_OK;
    case PE_COLOR_NEXT_WB_VARIANT:
        if (state->wb_mode != 0u || state->wb_variant > PE_WB_AUTO_MAX)
            return PE_COLOR_ACTION_INVALID;
        state->wb_variant =
            (state->wb_variant + 1u) % (PE_WB_AUTO_MAX + 1u);
        return PE_COLOR_ACTION_OK;
    case PE_COLOR_NEXT_NP3:
        return PE_COLOR_ACTION_UNAVAILABLE;
    default:
        return PE_COLOR_ACTION_INVALID;
    }
}

int pe_color_request_valid(uint32_t action, uint32_t reserved_arg,
                           uint32_t payload_bytes)
{
    if (action > PE_COLOR_NEXT_NP3 || reserved_arg != 0u) return 0;
    return payload_bytes == (action == PE_COLOR_NEXT_NP3
                                 ? (uint32_t)sizeof(uint32_t)
                                 : 0u);
}

int pe_color_write_allowed(uint32_t movie_state, uint32_t photo_context)
{
    return movie_state == 0u && photo_context == 0u;
}

int pe_crop_dims(uint32_t area, uint32_t base_width, uint32_t base_height,
                 pe_crop_dims_t *out)
{
    if (!out || base_width == 0u || base_height == 0u ||
        base_width > UINT32_C(0xffff) || base_height > UINT32_C(0xffff))
        return 0;
    uint32_t width = base_width;
    uint32_t height = base_height;
    switch (area) {
    case PE_PHOTO_AREA_FX:
        break;
    case PE_PHOTO_AREA_DX:
        width = round8((uint64_t)base_width * 2u, 3u);
        height = round8((uint64_t)base_height * 2u, 3u);
        break;
    case PE_PHOTO_AREA_43:
        width = round8((uint64_t)base_height * 4u, 3u);
        if (width > base_width) width = base_width;
        break;
    case PE_PHOTO_AREA_239:
        height = round8((uint64_t)base_width * 100u, 239u);
        if (height > base_height) height = base_height;
        break;
    case PE_PHOTO_AREA_6524:
        height = round8((uint64_t)base_width * 24u, 65u);
        if (height > base_height) height = base_height;
        break;
    case PE_PHOTO_AREA_169:
        height = round8((uint64_t)base_width * 9u, 16u);
        if (height > base_height) height = base_height;
        break;
    case PE_PHOTO_AREA_11:
        width = base_width < base_height ? round8(base_width, 1u)
                                         : round8(base_height, 1u);
        height = width;
        break;
    default:
        return 0;
    }
    if (width == 0u || height == 0u) return 0;
    out->width = (uint16_t)width;
    out->height = (uint16_t)height;
    return 1;
}

int pe_crop_rect(uint32_t area, pe_crop_rect_t *out)
{
    if (!out) return 0;
    pe_crop_dims_t dims;
    if (!pe_crop_dims(area, PE_PHOTO_FULL_WIDTH, PE_PHOTO_FULL_HEIGHT,
                      &dims))
        return 0;
    out->x0 = (uint16_t)((PE_PHOTO_FULL_WIDTH - dims.width) / 2u);
    out->y0 = (uint16_t)((PE_PHOTO_FULL_HEIGHT - dims.height) / 2u);
    out->width = dims.width;
    out->height = dims.height;
    return 1;
}

int pe_crop_xmp_aspect(uint32_t area, uint32_t *out)
{
    if (!out) return 0;
    switch (area) {
    case PE_PHOTO_AREA_43:
        *out = PE_XMP_ASPECT_4_3;
        return 1;
    case PE_PHOTO_AREA_239:
        *out = PE_XMP_ASPECT_239_100;
        return 1;
    case PE_PHOTO_AREA_6524:
        *out = PE_XMP_ASPECT_65_24;
        return 1;
    default:
        return 0;
    }
}

int pe_crop_view(uint32_t area, uint32_t view_width, uint32_t view_height,
                 pe_crop_view_t *out)
{
    if (!out || view_width == 0u || view_height == 0u ||
        view_width > UINT32_C(0xffff) || view_height > UINT32_C(0xffff))
        return 0;
    if (area != PE_PHOTO_AREA_239 && area != PE_PHOTO_AREA_6524) return 0;
    pe_crop_rect_t crop;
    if (!pe_crop_rect(area, &crop)) return 0;
    uint64_t sx = ((uint64_t)view_width << 16) / crop.width;
    uint64_t sy = ((uint64_t)view_height << 16) / crop.height;
    uint32_t scale = (uint32_t)(sx < sy ? sx : sy);
    if (scale == 0u) return 0;
    uint32_t shown_w = (uint32_t)(((uint64_t)crop.width * scale) >> 16);
    uint32_t shown_h = (uint32_t)(((uint64_t)crop.height * scale) >> 16);
    if (shown_w == 0u || shown_h == 0u) return 0;
    out->crop = crop;
    out->scale_q16 = scale;
    out->shown_width = shown_w;
    out->shown_height = shown_h;
    out->offset_x = (view_width - shown_w) / 2u;
    out->offset_y = (view_height - shown_h) / 2u;
    return 1;
}

int pe_crop_view_to_sensor_y(const pe_crop_view_t *view, uint16_t display_y,
                             uint16_t *sensor_y)
{
    if (!view || !sensor_y || view->scale_q16 == 0u) return 0;
    if ((uint32_t)display_y < view->offset_y) return 0;
    uint32_t rel = (uint32_t)display_y - view->offset_y;
    if (rel >= view->shown_height) return 0;
    uint64_t native = ((uint64_t)rel << 16) / view->scale_q16;
    if (native >= view->crop.height) native = view->crop.height - 1u;
    uint32_t total = view->crop.y0 + (uint32_t)native;
    if (total > UINT32_C(0xffff)) return 0;
    *sensor_y = (uint16_t)total;
    return 1;
}

int pe_crop_view_height_to_sensor(const pe_crop_view_t *view,
                                  uint16_t display_height,
                                  uint16_t *sensor_height)
{
    if (!view || !sensor_height || view->scale_q16 == 0u) return 0;
    uint64_t native = (((uint64_t)display_height << 16) +
                       view->scale_q16 / 2u) / view->scale_q16;
    if (native == 0u) native = 1u;
    if (native > view->crop.height) native = view->crop.height;
    if (native > UINT32_C(0xffff)) return 0;
    *sensor_height = (uint16_t)native;
    return 1;
}

int pe_raw_selectable(int ordinary_photo, int raw_uncropped, int record_busy)
{
    return ordinary_photo && raw_uncropped && !record_busy;
}

int pe_raw_frames(int ordinary_photo, int raw_uncropped, int record_busy,
                  uint32_t area, pe_crop_rect_t *nef,
                  pe_crop_rect_t *compressed)
{
    if (!nef || !compressed) return 0;
    pe_crop_rect_t crop;
    if (!pe_crop_rect(area, &crop)) return 0;
    *compressed = crop;
    if (pe_raw_selectable(ordinary_photo, raw_uncropped, record_busy) &&
        area != PE_PHOTO_AREA_FX) {
        nef->x0 = 0u;
        nef->y0 = 0u;
        nef->width = (uint16_t)PE_PHOTO_FULL_WIDTH;
        nef->height = (uint16_t)PE_PHOTO_FULL_HEIGHT;
    } else {
        *nef = crop;
    }
    return 1;
}

int pe_raw_xmp_aspect(int ordinary_photo, int raw_uncropped, int record_busy,
                      uint32_t area, uint32_t *aspect)
{
    if (!aspect || !pe_raw_selectable(ordinary_photo, raw_uncropped,
                                      record_busy))
        return 0;
    return pe_crop_xmp_aspect(area, aspect);
}

static int align_valid(uint32_t align)
{
    return align >= 2u && (align & (align - 1u)) == 0u;
}

static int roi_rect_nonzero(const pe_roi_rect *rect)
{
    return rect && rect->w != 0u && rect->h != 0u;
}

static int roi_rect_ends(const pe_roi_rect *rect, uint64_t *x1, uint64_t *y1)
{
    if (!roi_rect_nonzero(rect)) return 0;
    uint64_t ex = (uint64_t)rect->x + (uint64_t)rect->w;
    uint64_t ey = (uint64_t)rect->y + (uint64_t)rect->h;
    if (ex > UINT64_C(0x100000000) || ey > UINT64_C(0x100000000)) return 0;
    *x1 = ex;
    *y1 = ey;
    return 1;
}

static int add_u64(uint64_t a, uint64_t b, uint64_t *out)
{
    if (a > UINT64_MAX - b) return 0;
    *out = a + b;
    return 1;
}

static int mul_u64(uint64_t a, uint64_t b, uint64_t *out)
{
    if (a != 0u && b > UINT64_MAX / a) return 0;
    *out = a * b;
    return 1;
}

static int mul_div_u64(uint64_t a, uint64_t b, uint64_t divisor,
                       uint64_t *out)
{
    uint64_t product;
    if (divisor == 0u || !mul_u64(a, b, &product)) return 0;
    *out = product / divisor;
    return 1;
}

static uint64_t align_down_u64(uint64_t value, uint32_t align)
{
    return value & ~((uint64_t)align - 1u);
}

int pe_roi_in_bounds(uint32_t full_w, uint32_t full_h,
                     const pe_roi_rect *roi)
{
    if (full_w == 0u || full_h == 0u || !roi_rect_nonzero(roi)) return 0;
    if (roi->w > full_w || roi->h > full_h) return 0;
    return roi->x <= full_w - roi->w && roi->y <= full_h - roi->h;
}

int pe_roi_aligned(const pe_roi_rect *roi, uint32_t align)
{
    if (!roi_rect_nonzero(roi) || !align_valid(align)) return 0;
    if ((roi->x & 1u) != 0u || (roi->y & 1u) != 0u) return 0;
    return (roi->w % align) == 0u && (roi->h % align) == 0u;
}

int pe_roi_ratio_ok(const pe_roi_rect *roi, uint32_t ratio_num,
                    uint32_t ratio_den, uint32_t align)
{
    uint64_t lhs;
    uint64_t rhs;
    uint64_t tol;
    if (!roi_rect_nonzero(roi) || ratio_num == 0u || ratio_den == 0u ||
        !align_valid(align))
        return 0;
    if (!mul_u64(roi->w, ratio_den, &lhs) ||
        !mul_u64(roi->h, ratio_num, &rhs))
        return 0;
    if (lhs >= rhs) {
        if (!mul_u64(align, ratio_num, &tol)) return 0;
        return lhs - rhs < tol;
    }
    if (!mul_u64(align, ratio_den, &tol)) return 0;
    return rhs - lhs < tol;
}

int pe_roi_valid(uint32_t full_w, uint32_t full_h, const pe_roi_rect *roi,
                 uint32_t ratio_num, uint32_t ratio_den, uint32_t align)
{
    return pe_roi_in_bounds(full_w, full_h, roi) &&
           pe_roi_aligned(roi, align) &&
           pe_roi_ratio_ok(roi, ratio_num, ratio_den, align);
}

int pe_roi_fit(uint32_t full_w, uint32_t full_h, uint32_t ratio_num,
               uint32_t ratio_den, uint32_t align, pe_roi_rect *out)
{
    uint64_t lhs;
    uint64_t rhs;
    uint64_t pw;
    uint64_t ph;
    uint64_t other;
    if (!out || full_w == 0u || full_h == 0u || full_w < align ||
        full_h < align || ratio_num == 0u || ratio_den == 0u ||
        !align_valid(align))
        return 0;
    if (!mul_u64(full_w, ratio_den, &lhs) ||
        !mul_u64(full_h, ratio_num, &rhs))
        return 0;
    if (lhs <= rhs) {
        pw = align_down_u64(full_w, align);
        if (!mul_div_u64(pw, ratio_den, ratio_num, &other)) return 0;
        ph = align_down_u64(other, align);
    } else {
        ph = align_down_u64(full_h, align);
        if (!mul_div_u64(ph, ratio_num, ratio_den, &other)) return 0;
        pw = align_down_u64(other, align);
    }
    if (pw == 0u || ph == 0u || pw > full_w || ph > full_h ||
        pw > UINT32_MAX || ph > UINT32_MAX)
        return 0;
    pe_roi_rect result;
    result.w = (uint32_t)pw;
    result.h = (uint32_t)ph;
    result.x = ((full_w - result.w) / 2u) & ~UINT32_C(1);
    result.y = ((full_h - result.h) / 2u) & ~UINT32_C(1);
    if (!pe_roi_valid(full_w, full_h, &result, ratio_num, ratio_den, align))
        return 0;
    *out = result;
    return 1;
}

int pe_roi_area(uint32_t area, uint32_t full_w, uint32_t full_h,
                pe_roi_rect *out)
{
    pe_roi_rect rect;
    if (!out || full_w == 0u || full_h == 0u) return 0;
    switch (area) {
    case PE_ROI_AREA_FX:
    case PE_ROI_AREA_DX:
    case PE_ROI_AREA_169:
    case PE_ROI_AREA_11:
        rect.x = 0u;
        rect.y = 0u;
        rect.w = full_w;
        rect.h = full_h;
        if (!pe_roi_in_bounds(full_w, full_h, &rect)) return 0;
        *out = rect;
        return 1;
    case PE_ROI_AREA_239:
        if (full_w != PE_ROI_FX_L_W || full_h != PE_ROI_FX_L_H) return 0;
        return pe_roi_fit(full_w, full_h, PE_ROI_RATIO_239_NUM,
                          PE_ROI_RATIO_239_DEN, PE_ROI_ALIGN, out);
    case PE_ROI_AREA_6524:
        if (full_w != PE_ROI_FX_L_W || full_h != PE_ROI_FX_L_H) return 0;
        return pe_roi_fit(full_w, full_h, PE_ROI_RATIO_6524_NUM,
                          PE_ROI_RATIO_6524_DEN, PE_ROI_ALIGN, out);
    default:
        return 0;
    }
}

int pe_roi_plane_span(const pe_roi_rect *roi, const pe_roi_plane *plane,
                      pe_roi_span *out)
{
    uint64_t full_row_bytes;
    uint64_t row_bytes;
    uint64_t x_bytes;
    uint64_t y_bytes;
    uint64_t tmp;
    uint64_t first;
    uint64_t tail_rows;
    uint64_t end;
    if (!roi || !plane || !out) return 0;
    if (plane->full_w == 0u || plane->full_h == 0u) return 0;
    if (plane->hsub != 1u && plane->hsub != 2u) return 0;
    if (plane->vsub != 1u && plane->vsub != 2u) return 0;
    if (plane->bytes_per_sample != 1u && plane->bytes_per_sample != 2u &&
        plane->bytes_per_sample != 4u)
        return 0;
    if ((plane->full_w % plane->hsub) != 0u ||
        (plane->full_h % plane->vsub) != 0u)
        return 0;
    if (!pe_roi_in_bounds(plane->full_w, plane->full_h, roi)) return 0;
    if ((roi->x % plane->hsub) != 0u || (roi->w % plane->hsub) != 0u ||
        (roi->y % plane->vsub) != 0u || (roi->h % plane->vsub) != 0u)
        return 0;
    if (!mul_u64(plane->full_w / plane->hsub, plane->bytes_per_sample,
                 &full_row_bytes))
        return 0;
    if (plane->pitch < full_row_bytes) return 0;
    uint32_t px = roi->x / plane->hsub;
    uint32_t py = roi->y / plane->vsub;
    uint32_t pw = roi->w / plane->hsub;
    uint32_t ph = roi->h / plane->vsub;
    if (pw == 0u || ph == 0u) return 0;
    if (!mul_u64(pw, plane->bytes_per_sample, &row_bytes) ||
        !mul_u64(px, plane->bytes_per_sample, &x_bytes) ||
        !mul_u64(py, plane->pitch, &y_bytes))
        return 0;
    if (!add_u64(plane->offset, y_bytes, &tmp) ||
        !add_u64(tmp, x_bytes, &first))
        return 0;
    if (!mul_u64((uint64_t)ph - 1u, plane->pitch, &tail_rows) ||
        !add_u64(first, tail_rows, &tmp) || !add_u64(tmp, row_bytes, &end))
        return 0;
    if (end > plane->capacity) return 0;
    out->first = first;
    out->end = end;
    out->row_bytes = row_bytes;
    return 1;
}

int pe_roi_copy_plane(const pe_roi_rect *roi, const pe_roi_plane *plane,
                      const uint8_t *src, uint8_t *dst, uint64_t dst_pitch,
                      uint64_t dst_capacity)
{
    pe_roi_span span;
    if (!src || !dst || dst_pitch == 0u ||
        !pe_roi_plane_span(roi, plane, &span))
        return 0;
    uint64_t rows = (uint64_t)roi->h / plane->vsub;
    if (dst_pitch < span.row_bytes || rows == 0u ||
        rows > (UINT64_MAX / dst_pitch) ||
        (rows - 1u) * dst_pitch > dst_capacity ||
        span.row_bytes > dst_capacity - (rows - 1u) * dst_pitch)
        return 0;
    uint64_t written = (rows - 1u) * dst_pitch + span.row_bytes;
    uintptr_t s = (uintptr_t)src;
    uintptr_t d = (uintptr_t)dst;
    if (plane->capacity > UINTPTR_MAX - s || written > UINTPTR_MAX - d ||
        (d < s + plane->capacity && s < d + written))
        return 0;
    for (uint64_t y = 0u; y < rows; ++y) {
        uint64_t src_off = span.first + y * plane->pitch;
        uint64_t dst_off = y * dst_pitch;
        for (uint64_t i = 0u; i < span.row_bytes; ++i)
            dst[dst_off + i] = src[src_off + i];
    }
    return 1;
}

int pe_roi_rect_contains(const pe_roi_rect *rect, uint32_t x, uint32_t y)
{
    uint64_t x1;
    uint64_t y1;
    if (!roi_rect_ends(rect, &x1, &y1)) return 0;
    return (uint64_t)x >= rect->x && (uint64_t)x < x1 &&
           (uint64_t)y >= rect->y && (uint64_t)y < y1;
}

int pe_roi_view_to_source(const pe_roi_rect *roi, const pe_roi_rect *view,
                          uint32_t u, uint32_t v, uint32_t *sx, uint32_t *sy)
{
    uint64_t roi_x1;
    uint64_t roi_y1;
    uint64_t view_x1;
    uint64_t view_y1;
    uint64_t x_off;
    uint64_t y_off;
    uint64_t src_x;
    uint64_t src_y;
    if (!roi || !view || !sx || !sy) return 0;
    if (!roi_rect_ends(roi, &roi_x1, &roi_y1) ||
        !roi_rect_ends(view, &view_x1, &view_y1))
        return 0;
    if ((uint64_t)u < view->x || (uint64_t)u >= view_x1 ||
        (uint64_t)v < view->y || (uint64_t)v >= view_y1)
        return 0;
    uint64_t rel_x = (uint64_t)u - view->x;
    uint64_t rel_y = (uint64_t)v - view->y;
    if (!mul_div_u64(rel_x, roi->w, view->w, &x_off) ||
        !mul_div_u64(rel_y, roi->h, view->h, &y_off))
        return 0;
    if (!add_u64(roi->x, x_off, &src_x) || !add_u64(roi->y, y_off, &src_y))
        return 0;
    uint64_t max_x = roi_x1 - 1u;
    uint64_t max_y = roi_y1 - 1u;
    if (src_x > max_x) src_x = max_x;
    if (src_y > max_y) src_y = max_y;
    if (src_x > UINT32_MAX || src_y > UINT32_MAX) return 0;
    *sx = (uint32_t)src_x;
    *sy = (uint32_t)src_y;
    return 1;
}

int pe_roi_source_to_view(const pe_roi_rect *roi, const pe_roi_rect *view,
                          uint32_t sx, uint32_t sy, uint32_t *u, uint32_t *v)
{
    uint64_t roi_x1;
    uint64_t roi_y1;
    uint64_t view_x1;
    uint64_t view_y1;
    uint64_t x_off;
    uint64_t y_off;
    uint64_t dst_u;
    uint64_t dst_v;
    if (!roi || !view || !u || !v) return 0;
    if (!roi_rect_ends(roi, &roi_x1, &roi_y1) ||
        !roi_rect_ends(view, &view_x1, &view_y1))
        return 0;
    if ((uint64_t)sx < roi->x || (uint64_t)sx >= roi_x1 ||
        (uint64_t)sy < roi->y || (uint64_t)sy >= roi_y1)
        return 0;
    uint64_t rel_x = (uint64_t)sx - roi->x;
    uint64_t rel_y = (uint64_t)sy - roi->y;
    if (!mul_div_u64(rel_x, view->w, roi->w, &x_off) ||
        !mul_div_u64(rel_y, view->h, roi->h, &y_off))
        return 0;
    if (!add_u64(view->x, x_off, &dst_u) ||
        !add_u64(view->y, y_off, &dst_v))
        return 0;
    uint64_t max_u = view_x1 - 1u;
    uint64_t max_v = view_y1 - 1u;
    if (dst_u > max_u) dst_u = max_u;
    if (dst_v > max_v) dst_v = max_v;
    if (dst_u > UINT32_MAX || dst_v > UINT32_MAX) return 0;
    *u = (uint32_t)dst_u;
    *v = (uint32_t)dst_v;
    return 1;
}

static int intersect_rects(const pe_roi_rect *a, const pe_roi_rect *b,
                           uint64_t *x0, uint64_t *y0, uint64_t *x1,
                           uint64_t *y1)
{
    uint64_t ax1;
    uint64_t ay1;
    uint64_t bx1;
    uint64_t by1;
    if (!roi_rect_ends(a, &ax1, &ay1) || !roi_rect_ends(b, &bx1, &by1))
        return 0;
    *x0 = a->x > b->x ? (uint64_t)a->x : (uint64_t)b->x;
    *y0 = a->y > b->y ? (uint64_t)a->y : (uint64_t)b->y;
    *x1 = ax1 < bx1 ? ax1 : bx1;
    *y1 = ay1 < by1 ? ay1 : by1;
    return *x0 < *x1 && *y0 < *y1;
}

int pe_roi_af_inner(const pe_roi_rect *roi, const pe_roi_rect *stock_af,
                    uint32_t radius, pe_roi_rect *out)
{
    uint64_t x0;
    uint64_t y0;
    uint64_t x1;
    uint64_t y1;
    uint64_t shrink;
    uint64_t ix0;
    uint64_t iy0;
    if (!out || !intersect_rects(roi, stock_af, &x0, &y0, &x1, &y1))
        return 0;
    if (!mul_u64(radius, 2u, &shrink)) return 0;
    if ((x1 - x0) <= shrink || (y1 - y0) <= shrink) return 0;
    if (!add_u64(x0, radius, &ix0) || !add_u64(y0, radius, &iy0)) return 0;
    uint64_t iw = (x1 - x0) - shrink;
    uint64_t ih = (y1 - y0) - shrink;
    if (ix0 > UINT32_MAX || iy0 > UINT32_MAX || iw > UINT32_MAX ||
        ih > UINT32_MAX)
        return 0;
    out->x = (uint32_t)ix0;
    out->y = (uint32_t)iy0;
    out->w = (uint32_t)iw;
    out->h = (uint32_t)ih;
    return 1;
}

int pe_roi_af_box(const pe_roi_rect *roi, const pe_roi_rect *stock_af,
                  uint32_t cx, uint32_t cy, uint32_t radius,
                  pe_roi_rect *out_box)
{
    pe_roi_rect inner;
    uint64_t side_minus_one;
    uint64_t side;
    if (!out_box || !pe_roi_af_inner(roi, stock_af, radius, &inner))
        return 0;
    if (!pe_roi_rect_contains(&inner, cx, cy)) return 0;
    if (!mul_u64(radius, 2u, &side_minus_one) ||
        side_minus_one >= UINT32_MAX)
        return 0;
    side = side_minus_one + 1u;
    if ((uint64_t)cx < radius || (uint64_t)cy < radius) return 0;
    uint64_t x0 = (uint64_t)cx - radius;
    uint64_t y0 = (uint64_t)cy - radius;
    if (x0 + side > UINT64_C(0x100000000) ||
        y0 + side > UINT64_C(0x100000000))
        return 0;
    out_box->x = (uint32_t)x0;
    out_box->y = (uint32_t)y0;
    out_box->w = (uint32_t)side;
    out_box->h = (uint32_t)side;
    return 1;
}

static uint32_t cfg_crc32(const uint8_t *data, size_t bytes)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0u; i < bytes; ++i) {
        crc ^= data[i];
        for (uint32_t bit = 0u; bit < 8u; ++bit) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (UINT32_C(0xedb88320) & mask);
        }
    }
    return ~crc;
}

static void put_le32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value & UINT32_C(0xff));
    out[1] = (uint8_t)((value >> 8) & UINT32_C(0xff));
    out[2] = (uint8_t)((value >> 16) & UINT32_C(0xff));
    out[3] = (uint8_t)(value >> 24);
}

static uint32_t load_le32(const uint8_t *in)
{
    return (uint32_t)in[0] | ((uint32_t)in[1] << 8) |
           ((uint32_t)in[2] << 16) | ((uint32_t)in[3] << 24);
}

pe_status pe_enhance_cfg_encode(uint8_t *out, size_t capacity,
                                uint32_t flicker_level,
                                uint32_t dark_current_level)
{
    static const uint8_t magic[8] = {'F', 'X', 'P', 'H', '1', 0u, 0u, 0u};
    if (!out) return PE_ERR_ARGUMENT;
    if (flicker_level >= PE_FLICKER_SMOOTH_COUNT ||
        dark_current_level >= PE_DARK_CURRENT_COUNT ||
        capacity < PE_ENHANCE_CFG_BYTES)
        return PE_ERR_BOUNDS;
    memcpy(out, magic, sizeof(magic));
    out[8] = (uint8_t)flicker_level;
    out[9] = (uint8_t)dark_current_level;
    out[10] = 0u;
    out[11] = 0u;
    put_le32(out + 12u, cfg_crc32(out, 12u));
    return PE_OK;
}

int pe_enhance_cfg_decode(const uint8_t *raw, size_t length,
                          uint32_t *flicker_level,
                          uint32_t *dark_current_level)
{
    static const uint8_t magic[8] = {'F', 'X', 'P', 'H', '1', 0u, 0u, 0u};
    if (!raw || !flicker_level || !dark_current_level ||
        length != PE_ENHANCE_CFG_BYTES)
        return 0;
    if (memcmp(raw, magic, sizeof(magic)) != 0) return 0;
    if (load_le32(raw + 12u) != cfg_crc32(raw, 12u)) return 0;
    if (raw[10] != 0u || raw[11] != 0u) return 0;
    if (raw[8] >= PE_FLICKER_SMOOTH_COUNT ||
        raw[9] >= PE_DARK_CURRENT_COUNT)
        return 0;
    *flicker_level = raw[8];
    *dark_current_level = raw[9];
    return 1;
}

uint32_t pe_enhance_smooth_gradient(uint32_t level, uint32_t delta_ev_q8,
                                    uint32_t sample_index)
{
    if (level >= PE_FLICKER_SMOOTH_COUNT) return 0u;
    if (level == PE_FLICKER_SMOOTH_OFF) return delta_ev_q8;
    uint32_t limit = level == PE_FLICKER_SMOOTH_HIGH ? 43u : 86u;
    uint32_t step = delta_ev_q8 > limit ? limit : delta_ev_q8;
    uint32_t gain = sample_index >= 6u ? 6u : sample_index + 1u;
    return (step * gain + 5u) / 6u;
}

uint32_t pe_enhance_dark_threshold(uint32_t extended,
                                   uint32_t exposure_seconds,
                                   uint32_t sensor_c)
{
    uint32_t seconds = exposure_seconds > 3600u ? 3600u : exposure_seconds;
    uint32_t temp = sensor_c > 60u ? 60u : sensor_c;
    uint32_t base = 32u + seconds / 4u + temp * 2u;
    if (!extended || base <= 128u)
        return base > 1023u ? 1023u : base;
    uint32_t grown = 128u + ((base - 128u) * 2u);
    return grown > 1023u ? 1023u : grown;
}

uint32_t pe_enhance_flicker_limit_q8(uint32_t level)
{
    if (level == PE_FLICKER_SMOOTH_HIGH) return 43u;
    if (level == PE_FLICKER_SMOOTH_LOW) return 86u;
    return 0u;
}

uint32_t pe_enhance_lenr_units_floor(uint32_t dark_current_level)
{
    return dark_current_level == PE_DARK_CURRENT_EXTENDED ? 352u : 0u;
}

int pe_enhance_runtime_allowed(int master_on, int feature_allowed)
{
    return master_on && feature_allowed;
}

int pe_enhance_menu_allowed(int master_on, int feature_allowed,
                            int record_busy)
{
    return pe_enhance_runtime_allowed(master_on, feature_allowed) &&
           !record_busy;
}

int pe_enhance_select_allowed(int master_on, int feature_allowed,
                              int preimage_ok, int record_busy,
                              int ordinary_photo, int dark_current,
                              uint32_t level)
{
    if (!pe_enhance_runtime_allowed(master_on, feature_allowed) ||
        !preimage_ok || record_busy || !ordinary_photo)
        return 0;
    return level < (dark_current ? PE_DARK_CURRENT_COUNT
                                 : PE_FLICKER_SMOOTH_COUNT);
}

uint32_t pe_enhance_flicker_stock_value(uint32_t level)
{
    if (level >= PE_FLICKER_SMOOTH_COUNT) return 0u;
    return level == PE_FLICKER_SMOOTH_OFF ? 0u : 1u;
}

int pe_enhance_selected(uint32_t flicker_level, uint32_t dark_current_level)
{
    return (flicker_level < PE_FLICKER_SMOOTH_COUNT &&
            flicker_level != PE_FLICKER_SMOOTH_OFF) ||
           (dark_current_level < PE_DARK_CURRENT_COUNT &&
            dark_current_level != PE_DARK_CURRENT_STOCK);
}

uint32_t pe_exposure_filter(uint32_t flicker_level, pe_exposure_state *state,
                            uint32_t value)
{
    if (!state || flicker_level == PE_FLICKER_SMOOTH_OFF ||
        flicker_level >= PE_FLICKER_SMOOTH_COUNT)
        return value;
    if (!state->seen) {
        state->seen = 1u;
        state->desired = value;
        state->applied = value;
        state->sample = 6u;
        return value;
    }
    uint32_t applied = state->applied;
    uint32_t desired_before = state->desired;
    uint32_t sample = state->sample;
    if (desired_before == applied ||
        (desired_before > applied) != (value > applied) ||
        (desired_before < applied) != (value < applied))
        sample = 0u;
    uint32_t delta = value > applied ? value - applied : applied - value;
    uint32_t next = value;
    if (delta) {
        uint32_t delta_q8 =
            (uint32_t)(((uint64_t)delta * 256u) / 6u);
        uint32_t allowed_q8 =
            pe_enhance_smooth_gradient(flicker_level, delta_q8, sample);
        uint32_t ticks = (allowed_q8 * 6u) / 256u;
        if (!ticks) ticks = 1u;
        if (ticks > delta) ticks = delta;
        next = value > applied ? applied + ticks : applied - ticks;
        if (sample < 6u) ++sample;
    } else {
        sample = 6u;
    }
    state->seen = 1u;
    state->desired = value;
    state->applied = next;
    state->sample = sample;
    return next;
}

uint32_t pe_lenr_should_run(int runtime_allowed, int preimage_ok,
                            uint32_t stock_on, uint32_t dark_current_level,
                            uint32_t exposure_units)
{
    if (!runtime_allowed || !preimage_ok) return stock_on ? 1u : 0u;
    if (stock_on || dark_current_level != PE_DARK_CURRENT_EXTENDED)
        return stock_on ? 1u : 0u;
    uint32_t threshold =
        pe_enhance_dark_threshold(1u, exposure_units, 20u);
    return threshold >= PE_DARK_CURRENT_LENR_FLOOR ? 1u : 0u;
}

uint16_t pe_nef_crc16(const uint8_t *bytes, size_t length)
{
    if (!bytes && length) return 0u;
    uint16_t crc = UINT16_C(0xffff);
    for (size_t i = 0u; i < length; ++i) {
        crc ^= (uint16_t)((uint16_t)bytes[i] << 8);
        for (unsigned bit = 0u; bit < 8u; ++bit)
            crc = (uint16_t)((crc & UINT16_C(0x8000))
                                 ? (uint16_t)((crc << 1) ^ UINT16_C(0x1021))
                                 : (uint16_t)(crc << 1));
    }
    return crc;
}

static void put_le16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)(value & UINT16_C(0xff));
    out[1] = (uint8_t)(value >> 8);
}

pe_status pe_nef_write_crop45(uint8_t *record, const pe_crop_rect_t *rect)
{
    if (!record || !rect) return PE_ERR_ARGUMENT;
    if (rect->width == 0u || rect->height == 0u) return PE_ERR_BOUNDS;
    put_le16(record + 0u, rect->x0);
    put_le16(record + 2u, rect->y0);
    put_le16(record + 4u, rect->width);
    put_le16(record + 6u, rect->height);
    return PE_OK;
}

pe_status pe_nef_write_info0b(uint8_t *record, const pe_crop_rect_t *rect)
{
    if (!record || !rect) return PE_ERR_ARGUMENT;
    if (rect->width == 0u || rect->height == 0u) return PE_ERR_BOUNDS;
    put_le16(record + 4u, rect->x0);
    put_le16(record + 6u, rect->y0);
    put_le16(record + 8u, rect->width);
    put_le16(record + 10u, rect->height);
    put_le16(record + PE_NEF_INFO0B_CRC_AT,
             pe_nef_crc16(record, PE_NEF_INFO0B_CRC_SPAN));
    return PE_OK;
}

int pe_nef_rect_full_frame(const pe_crop_rect_t *rect)
{
    return rect && rect->x0 == 0u && rect->y0 == 0u &&
           rect->width == PE_PHOTO_FULL_WIDTH &&
           rect->height == PE_PHOTO_FULL_HEIGHT;
}

int pe_nef_patch_rect(int ordinary_photo, int raw_uncropped,
                      int record_busy, uint32_t area, pe_crop_rect_t *out)
{
    pe_crop_rect_t nef;
    pe_crop_rect_t compressed;
    if (!out || !pe_raw_frames(ordinary_photo, raw_uncropped, record_busy,
                               area, &nef, &compressed))
        return 0;
    if (!pe_raw_selectable(ordinary_photo, raw_uncropped, record_busy) ||
        !pe_nef_rect_full_frame(&nef))
        return 0;
    *out = nef;
    return 1;
}

static const char xpacket_begin[] =
    "<?xpacket begin=\"\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>";
static const char xpacket_end[] = "<?xpacket end=\"w\"?>";

const char *pe_nef_xpacket_begin(void) { return xpacket_begin; }

const char *pe_nef_xpacket_end(void) { return xpacket_end; }

size_t pe_nef_xpacket_measure(size_t core_required)
{
    if (core_required <= 1u) return 0u;
    size_t prefix = sizeof(xpacket_begin) - 1u;
    size_t core = core_required - 1u;
    size_t suffix = sizeof(xpacket_end) - 1u;
    if (core > SIZE_MAX - prefix || suffix > SIZE_MAX - prefix - core)
        return 0u;
    return prefix + core + suffix;
}
