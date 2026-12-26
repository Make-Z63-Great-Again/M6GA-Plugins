#include "photo_tools_policy.h"

#include <limits.h>
#include <stddef.h>
#ifdef FX_FREESTANDING
#include "fenestra_memory.h"
#else
#include <string.h>
#endif

#define PT_U32_LIMIT UINT64_C(0x100000000)

static int align_ok(uint32_t align)
{
    return align >= 2u && (align & (align - 1u)) == 0u;
}

static int rect_nonzero(const pt_rect *rect)
{
    return rect && rect->w != 0u && rect->h != 0u;
}

static int rect_ends(const pt_rect *rect, uint64_t *x1, uint64_t *y1)
{
    uint64_t ex;
    uint64_t ey;
    if (!rect_nonzero(rect)) return 0;
    ex = (uint64_t)rect->x + (uint64_t)rect->w;
    ey = (uint64_t)rect->y + (uint64_t)rect->h;
    if (ex > PT_U32_LIMIT || ey > PT_U32_LIMIT) return 0;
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

static uint16_t rd16le(const uint8_t *base, size_t offset)
{
    return (uint16_t)((uint16_t)base[offset] |
                      (uint16_t)((uint16_t)base[offset + 1u] << 8));
}

static uint32_t rd32le(const uint8_t *base, size_t offset)
{
    return (uint32_t)base[offset] |
           ((uint32_t)base[offset + 1u] << 8) |
           ((uint32_t)base[offset + 2u] << 16) |
           ((uint32_t)base[offset + 3u] << 24);
}

static uint64_t rd64le(const uint8_t *base, size_t offset)
{
    uint64_t value = 0u;
    for (uint32_t i = 0u; i < 8u; ++i)
        value |= (uint64_t)base[offset + (size_t)i] << (i * 8u);
    return value;
}

static void wr16le(uint8_t *base, size_t offset, uint16_t value)
{
    base[offset] = (uint8_t)(value & UINT16_C(0xff));
    base[offset + 1u] = (uint8_t)(value >> 8);
}

static void wr64le(uint8_t *base, size_t offset, uint64_t value)
{
    for (uint32_t i = 0u; i < 8u; ++i)
        base[offset + (size_t)i] = (uint8_t)(value >> (i * 8u));
}

static int routeb_roi_area(uint32_t image_area, uint32_t *out)
{
    if (image_area == (uint32_t)PT_IMAGE_AREA_239) {
        *out = (uint32_t)PT_ROI_AREA_239;
        return 1;
    }
    if (image_area == (uint32_t)PT_IMAGE_AREA_6524) {
        *out = (uint32_t)PT_ROI_AREA_6524;
        return 1;
    }
    return 0;
}

int pt_stock_area_valid(uint32_t area)
{
    return area == (uint32_t)PT_IMAGE_AREA_FX ||
           area == (uint32_t)PT_IMAGE_AREA_DX ||
           area == (uint32_t)PT_IMAGE_AREA_169 ||
           area == (uint32_t)PT_IMAGE_AREA_11;
}

int pt_retired_area(uint32_t area)
{
    return area == (uint32_t)PT_IMAGE_AREA_43 ||
           area == (uint32_t)PT_IMAGE_AREA_239 ||
           area == (uint32_t)PT_IMAGE_AREA_6524;
}

int pt_wide_area(uint32_t area)
{
    return area == (uint32_t)PT_IMAGE_AREA_239 ||
           area == (uint32_t)PT_IMAGE_AREA_6524;
}

uint32_t pt_normalize_image_area(uint32_t area, uint32_t fallback)
{
    if (pt_stock_area_valid(area)) return area;
    return pt_stock_area_valid(fallback) ? fallback
                                         : (uint32_t)PT_IMAGE_AREA_FX;
}

int pt_menu_allowed(const pt_state *state)
{
    return state && state->feature_allowed ? 1 : 0;
}

int pt_ordinary_photo_mode(const pt_state *state)
{
    return pt_menu_allowed(state) && state->ordinary_release ? 1 : 0;
}

int pt_common_selectable(const pt_state *state)
{
    return pt_menu_allowed(state) && !state->record_busy &&
                   state->preimage_ok
               ? 1
               : 0;
}

int pt_sdr_menu_allowed(const pt_state *state)
{
    return pt_menu_allowed(state) && state->sdr_wired &&
                   state->preimage_ok
               ? 1
               : 0;
}

int pt_sdr_heif_selected(const pt_state *state)
{
    return pt_sdr_menu_allowed(state) && state->sdr_heif != 0u ? 1 : 0;
}

int pt_sdr_route_ready(const pt_state *state)
{
    if (!pt_sdr_heif_selected(state) || !pt_menu_allowed(state) ||
        !state->ordinary_release || state->record_busy ||
        state->tone_mode != PT_TONE_MODE_SDR ||
        !pt_stock_area_valid(state->active_stock_area) ||
        state->raw_uncropped != 0u)
        return 0;
    return 1;
}

uint32_t pt_sdr_effective_mode(const pt_state *state, uint32_t stock_mode,
                               uint32_t combo)
{
    if (!pt_sdr_route_ready(state)) return stock_mode;
    if (combo != UINT32_C(0) && combo != UINT32_C(3)) return stock_mode;
    if (stock_mode == PT_SDR_MODE_HEIF) return PT_SDR_MODE_HEIF;
    if (stock_mode != PT_SDR_MODE_JPEG) return stock_mode;
    return PT_SDR_MODE_HEIF;
}

uint32_t pt_sdr_chain_mode(const pt_state *state, uint32_t stock_mode,
                           uint32_t combo, uint32_t dcf_type,
                           uint32_t container_job)
{
    uint32_t mode = pt_sdr_effective_mode(state, stock_mode, combo);
    if (mode == stock_mode) return stock_mode;
    if (dcf_type != PT_DCF_TYPE_HEIF ||
        container_job != PT_CONTAINER_HEIF)
        return stock_mode;
    return PT_SDR_MODE_HEIF;
}

int pt_raw_uncropped_active(const pt_state *state)
{
    return pt_menu_allowed(state) && state->raw_uncropped != 0u ? 1 : 0;
}

uint32_t pt_effective_image_area(const pt_state *state)
{
    if (!pt_menu_allowed(state)) return (uint32_t)PT_IMAGE_AREA_FX;
    return pt_stock_area_valid(state->active_stock_area)
               ? state->active_stock_area
               : (uint32_t)PT_IMAGE_AREA_FX;
}

pt_result pt_select_sdr_result(const pt_state *state, int heif)
{
    if (!state) return PT_ERR_ARGUMENT;
    if (!pt_sdr_menu_allowed(state) || !pt_common_selectable(state) ||
        (heif && !pt_ordinary_photo_mode(state)))
        return PT_ERR_CAPABILITY;
    if (state->lock_busy) return PT_ERR_BUSY;
    return PT_OK;
}

pt_result pt_select_area_result(const pt_state *state, uint32_t area)
{
    if (!state) return PT_ERR_ARGUMENT;
    if (pt_retired_area(area)) return PT_ERR_CAPABILITY;
    if (!pt_stock_area_valid(area)) return PT_ERR_ARGUMENT;
    if (!pt_common_selectable(state)) return PT_ERR_CAPABILITY;
    if (state->lock_busy) return PT_ERR_BUSY;
    if (state->routeb_buffer_busy) return PT_ERR_BUSY;
    return PT_OK;
}

pt_result pt_toggle_raw_result(const pt_state *state)
{
    if (!state) return PT_ERR_ARGUMENT;
    if (!pt_common_selectable(state) || !pt_ordinary_photo_mode(state))
        return PT_ERR_CAPABILITY;
    if (pt_wide_area(state->selected_custom)) return PT_ERR_CAPABILITY;
    if (state->lock_busy) return PT_ERR_BUSY;
    return PT_OK;
}

int pt_sync_image_area(const pt_state *state, uint32_t persisted,
                       uint32_t *out_area)
{
    if (!state || !out_area || !state->preimage_ok) return 0;
    if (!pt_stock_area_valid(persisted))
        persisted = pt_normalize_image_area(state->stored_stock_area,
                                            (uint32_t)PT_IMAGE_AREA_FX);
    *out_area = persisted;
    return 1;
}

int pt_routeb_ready(const pt_state *state)
{
    return state && state->feature_allowed && state->preimage_ok &&
                   state->routeb_preimage_ok
               ? 1
               : 0;
}

int pt_routeb_selected_area(const pt_state *state, uint32_t *out_area)
{
    if (!pt_routeb_ready(state) || !pt_wide_area(state->selected_custom))
        return 0;
    if (out_area) *out_area = state->selected_custom;
    return 1;
}

int pt_routeb_selectable(const pt_state *state)
{
    return pt_routeb_ready(state) && state->ordinary_release &&
                   !state->record_busy
               ? 1
               : 0;
}

pt_result pt_routeb_select_result(const pt_state *state, uint32_t area)
{
    if (!state) return PT_ERR_ARGUMENT;
    if (!pt_routeb_selectable(state)) return PT_ERR_CAPABILITY;
    if (area != 0u && area != (uint32_t)PT_IMAGE_AREA_FX &&
        !pt_wide_area(area))
        return PT_ERR_CAPABILITY;
    if (state->lock_busy || state->routeb_buffer_busy) return PT_ERR_BUSY;
    return PT_OK;
}

int pt_routeb_observe_allowed(const pt_state *state, uint32_t evidence)
{
    if (!state || (evidence & ~(uint32_t)PT_ROUTEB_EVIDENCE_ALL) != 0u)
        return 0;
    if (evidence == 0u) return 1;
    return pt_routeb_ready(state);
}

int pt_routeb_active(const pt_state *state)
{
    return pt_routeb_selected_area(state, NULL);
}

uint32_t pt_display_area(const pt_state *state)
{
    uint32_t area = 0u;
    if (pt_routeb_selected_area(state, &area)) return area;
    return pt_effective_image_area(state);
}

/* Stock C2.01 FX active frame; every crop is centred and rounded to an
 * 8-pixel boundary like the stock size table the Port used to consult. */
static uint32_t round8(uint64_t numerator, uint64_t denominator)
{
    uint64_t value;
    if (denominator == 0u) return 0u;
    value = (numerator + denominator / 2u) / denominator;
    value = (value + 4u) / 8u * 8u;
    return value > PT_FX_WIDTH * 2u ? 0u : (uint32_t)value;
}

int pt_crop_dims(uint32_t area, uint32_t base_width, uint32_t base_height,
                 pt_crop_rect *out)
{
    uint32_t width;
    uint32_t height;
    if (!out || base_width == 0u || base_height == 0u ||
        base_width > UINT16_MAX || base_height > UINT16_MAX)
        return 0;
    width = base_width;
    height = base_height;
    switch (area) {
    case (uint32_t)PT_IMAGE_AREA_FX:
        break;
    case (uint32_t)PT_IMAGE_AREA_DX:
        width = round8((uint64_t)base_width * 2u, 3u);
        height = round8((uint64_t)base_height * 2u, 3u);
        break;
    case (uint32_t)PT_IMAGE_AREA_43:
        width = round8((uint64_t)base_height * 4u, 3u);
        if (width > base_width) width = base_width;
        break;
    case (uint32_t)PT_IMAGE_AREA_239:
        height = round8((uint64_t)base_width * PT_RATIO_239_DEN,
                        PT_RATIO_239_NUM);
        if (height > base_height) height = base_height;
        break;
    case (uint32_t)PT_IMAGE_AREA_6524:
        height = round8((uint64_t)base_width * PT_RATIO_6524_DEN,
                        PT_RATIO_6524_NUM);
        if (height > base_height) height = base_height;
        break;
    case (uint32_t)PT_IMAGE_AREA_169:
        height = round8((uint64_t)base_width * 9u, 16u);
        if (height > base_height) height = base_height;
        break;
    case (uint32_t)PT_IMAGE_AREA_11:
        width = base_width < base_height ? round8(base_width, 1u)
                                         : round8(base_height, 1u);
        height = width;
        break;
    default:
        return 0;
    }
    if (width == 0u || height == 0u) return 0;
    out->x0 = 0u;
    out->y0 = 0u;
    out->width = width;
    out->height = height;
    return 1;
}

int pt_crop_rect_area(uint32_t area, pt_crop_rect *out)
{
    pt_crop_rect dims;
    if (!out) return 0;
    if (!pt_crop_dims(area, PT_FX_WIDTH, PT_FX_HEIGHT, &dims)) return 0;
    out->x0 = (PT_FX_WIDTH - dims.width) / 2u;
    out->y0 = (PT_FX_HEIGHT - dims.height) / 2u;
    out->width = dims.width;
    out->height = dims.height;
    return 1;
}

/* RAW uncropped: the NEF keeps the full FX frame while the compressed image,
 * preview, live view and AF follow the selected crop. Any other state keeps
 * NEF and compressed frames identical. */
int pt_raw_frames(const pt_state *state, pt_crop_rect *nef,
                  pt_crop_rect *compressed)
{
    pt_crop_rect crop;
    if (!state || !nef || !compressed) return 0;
    if (!pt_crop_rect_area(state->active_stock_area, &crop)) return 0;
    *compressed = crop;
    if (pt_raw_uncropped_active(state) && pt_ordinary_photo_mode(state) &&
        !state->record_busy &&
        state->active_stock_area != (uint32_t)PT_IMAGE_AREA_FX) {
        if (!pt_crop_rect_area((uint32_t)PT_IMAGE_AREA_FX, nef)) return 0;
    } else {
        *nef = crop;
    }
    return 1;
}

/* The plugin decides what the Port hooks and menu projection may assume. */
pt_result pt_report_flags(const pt_state *state, uint32_t *out_flags)
{
    uint32_t flags = 0u;
    if (!state || !out_flags) return PT_ERR_ARGUMENT;
    if (!pt_menu_allowed(state)) return PT_ERR_CAPABILITY;
    if (pt_sdr_heif_selected(state)) flags |= PT_REPORT_F_SDR_HEIF;
    if (pt_raw_uncropped_active(state)) flags |= PT_REPORT_F_RAW_UNCROPPED;
    if (pt_routeb_active(state)) flags |= PT_REPORT_F_ROUTEB_ACTIVE;
    /* The stock ImageFrame key is forced to FX while a private wide selector
     * is published, so the menu must say the stock frame is dirty. */
    if (pt_routeb_active(state)) flags |= PT_REPORT_F_WIDE_DIRTY;
    if (pt_sdr_route_ready(state)) flags |= PT_REPORT_F_SDR_READY;
    *out_flags = flags;
    return PT_OK;
}

/* Route B geometry the Port hooks consume: the full-frame crop, the live-view
 * ratio and the AF window (same rectangle as the ROI, in sensor pixels). */
pt_result pt_routeb_config_build(const pt_state *state, pt_routeb_config *out)
{
    pt_rect roi;
    if (!state || !out) return PT_ERR_ARGUMENT;
    if (!pt_routeb_active(state)) {
        out->selector = 0u;
        out->lv_num = 0u;
        out->lv_den = 0u;
        out->roi.x = 0u;
        out->roi.y = 0u;
        out->roi.w = 0u;
        out->roi.h = 0u;
        return PT_OK;
    }
    if (!pt_roi_area(state->selected_custom == (uint32_t)PT_IMAGE_AREA_239
                         ? (uint32_t)PT_ROI_AREA_239
                         : (uint32_t)PT_ROI_AREA_6524,
                     PT_FX_WIDTH, PT_FX_HEIGHT, &roi) ||
        (state->selected_custom != (uint32_t)PT_IMAGE_AREA_239 &&
         state->selected_custom != (uint32_t)PT_IMAGE_AREA_6524))
        return PT_ERR_INTEGRITY;
    out->selector = state->selected_custom;
    out->roi = roi;
    out->lv_num = state->selected_custom == (uint32_t)PT_IMAGE_AREA_239
        ? PT_RATIO_239_NUM : PT_RATIO_6524_NUM;
    out->lv_den = state->selected_custom == (uint32_t)PT_IMAGE_AREA_239
        ? PT_RATIO_239_DEN : PT_RATIO_6524_DEN;
    return PT_OK;
}

/* CRC-16/CCITT-FALSE (poly 0x1021, seed 0xffff), the stock NEFInfo 0x000B
 * integrity value. */
uint16_t pt_nef_crc16(const uint8_t *bytes, size_t length)
{
    uint16_t crc = UINT16_C(0xffff);
    size_t i;
    if (!bytes && length) return 0u;
    for (i = 0u; i < length; ++i) {
        unsigned bit;
        crc ^= (uint16_t)((uint16_t)bytes[i] << 8);
        for (bit = 0u; bit < 8u; ++bit)
            crc = (uint16_t)((crc & UINT16_C(0x8000))
                                 ? (uint16_t)((crc << 1) ^ UINT16_C(0x1021))
                                 : (uint16_t)(crc << 1));
    }
    return crc;
}

static void pt_put16(uint8_t *out, uint16_t value)
{
    out[0] = (uint8_t)(value & UINT16_C(0xff));
    out[1] = (uint8_t)(value >> 8);
}

pt_result pt_nef_write_crop45(uint8_t record[PT_NEF_CROP45_BYTES],
                              const pt_crop_rect *rect)
{
    if (!record || !rect) return PT_ERR_ARGUMENT;
    if (rect->width == 0u || rect->height == 0u ||
        rect->width > UINT16_MAX || rect->height > UINT16_MAX ||
        rect->x0 > UINT16_MAX || rect->y0 > UINT16_MAX)
        return PT_ERR_INTEGRITY;
    pt_put16(record + 0u, (uint16_t)rect->x0);
    pt_put16(record + 2u, (uint16_t)rect->y0);
    pt_put16(record + 4u, (uint16_t)rect->width);
    pt_put16(record + 6u, (uint16_t)rect->height);
    return PT_OK;
}

pt_result pt_nef_write_info0b(uint8_t record[PT_NEF_INFO0B_BYTES],
                              const pt_crop_rect *rect)
{
    uint16_t crc;
    if (!record || !rect) return PT_ERR_ARGUMENT;
    if (rect->width == 0u || rect->height == 0u ||
        rect->width > UINT16_MAX || rect->height > UINT16_MAX ||
        rect->x0 > UINT16_MAX || rect->y0 > UINT16_MAX)
        return PT_ERR_INTEGRITY;
    pt_put16(record + 4u, (uint16_t)rect->x0);
    pt_put16(record + 6u, (uint16_t)rect->y0);
    pt_put16(record + 8u, (uint16_t)rect->width);
    pt_put16(record + 10u, (uint16_t)rect->height);
    crc = pt_nef_crc16(record, PT_NEF_INFO0B_CRC_SPAN);
    pt_put16(record + PT_NEF_INFO0B_CRC_AT, crc);
    return PT_OK;
}

int pt_rect_in_bounds(uint32_t full_w, uint32_t full_h,
                      const pt_rect *rect)
{
    if (full_w == 0u || full_h == 0u || !rect_nonzero(rect)) return 0;
    if (rect->w > full_w || rect->h > full_h) return 0;
    return rect->x <= full_w - rect->w &&
           rect->y <= full_h - rect->h;
}

int pt_rect_aligned(const pt_rect *rect, uint32_t align)
{
    if (!rect_nonzero(rect) || !align_ok(align)) return 0;
    if ((rect->x & 1u) != 0u || (rect->y & 1u) != 0u) return 0;
    return (rect->w % align) == 0u && (rect->h % align) == 0u;
}

int pt_rect_ratio_ok(const pt_rect *rect, uint32_t ratio_num,
                     uint32_t ratio_den, uint32_t align)
{
    uint64_t lhs;
    uint64_t rhs;
    uint64_t tol;
    if (!rect_nonzero(rect) || ratio_num == 0u || ratio_den == 0u ||
        !align_ok(align))
        return 0;
    if (!mul_u64(rect->w, ratio_den, &lhs) ||
        !mul_u64(rect->h, ratio_num, &rhs))
        return 0;
    if (lhs >= rhs) {
        if (!mul_u64(align, ratio_num, &tol)) return 0;
        return lhs - rhs < tol;
    }
    if (!mul_u64(align, ratio_den, &tol)) return 0;
    return rhs - lhs < tol;
}

int pt_rect_valid(uint32_t full_w, uint32_t full_h, const pt_rect *rect,
                  uint32_t ratio_num, uint32_t ratio_den, uint32_t align)
{
    return pt_rect_in_bounds(full_w, full_h, rect) &&
           pt_rect_aligned(rect, align) &&
           pt_rect_ratio_ok(rect, ratio_num, ratio_den, align);
}

int pt_rect_fit(uint32_t full_w, uint32_t full_h, uint32_t ratio_num,
                uint32_t ratio_den, uint32_t align, pt_rect *out)
{
    uint64_t lhs;
    uint64_t rhs;
    uint64_t pw;
    uint64_t ph;
    uint64_t other;
    uint32_t w;
    uint32_t h;
    uint32_t x;
    uint32_t y;
    pt_rect result;
    if (!out || full_w == 0u || full_h == 0u || full_w < align ||
        full_h < align || ratio_num == 0u || ratio_den == 0u ||
        !align_ok(align))
        return 0;
    if (!mul_u64(full_w, ratio_den, &lhs) ||
        !mul_u64(full_h, ratio_num, &rhs))
        return 0;
    if (lhs <= rhs) {
        pw = align_down_u64((uint64_t)full_w, align);
        if (!mul_div_u64(pw, ratio_den, ratio_num, &other)) return 0;
        ph = align_down_u64(other, align);
    } else {
        ph = align_down_u64((uint64_t)full_h, align);
        if (!mul_div_u64(ph, ratio_num, ratio_den, &other)) return 0;
        pw = align_down_u64(other, align);
    }
    if (pw == 0u || ph == 0u || pw > full_w || ph > full_h ||
        pw > UINT32_MAX || ph > UINT32_MAX)
        return 0;
    w = (uint32_t)pw;
    h = (uint32_t)ph;
    x = ((full_w - w) / 2u) & ~UINT32_C(1);
    y = ((full_h - h) / 2u) & ~UINT32_C(1);
    result.x = x;
    result.y = y;
    result.w = w;
    result.h = h;
    if (!pt_rect_valid(full_w, full_h, &result, ratio_num, ratio_den,
                       align))
        return 0;
    *out = result;
    return 1;
}

int pt_roi_area(uint32_t roi_area, uint32_t full_w, uint32_t full_h,
                pt_rect *out)
{
    pt_rect rect;
    if (!out || full_w == 0u || full_h == 0u) return 0;
    switch (roi_area) {
    case PT_ROI_AREA_FX:
    case PT_ROI_AREA_DX:
    case PT_ROI_AREA_169:
    case PT_ROI_AREA_11:
        rect.x = 0u;
        rect.y = 0u;
        rect.w = full_w;
        rect.h = full_h;
        if (!pt_rect_in_bounds(full_w, full_h, &rect)) return 0;
        *out = rect;
        return 1;
    case PT_ROI_AREA_239:
        if (full_w != PT_FX_WIDTH || full_h != PT_FX_HEIGHT) return 0;
        return pt_rect_fit(full_w, full_h, PT_RATIO_239_NUM,
                           PT_RATIO_239_DEN, PT_ROI_ALIGN, out);
    case PT_ROI_AREA_6524:
        if (full_w != PT_FX_WIDTH || full_h != PT_FX_HEIGHT) return 0;
        return pt_rect_fit(full_w, full_h, PT_RATIO_6524_NUM,
                           PT_RATIO_6524_DEN, PT_ROI_ALIGN, out);
    default:
        return 0;
    }
}

int pt_plane_span(const pt_rect *roi, const pt_plane *plane, pt_span *out)
{
    uint64_t full_row_bytes;
    uint64_t row_bytes;
    uint64_t x_bytes;
    uint64_t y_bytes;
    uint64_t tmp;
    uint64_t first;
    uint64_t tail_rows;
    uint64_t end;
    uint32_t px;
    uint32_t py;
    uint32_t pw;
    uint32_t ph;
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
    if (!pt_rect_in_bounds(plane->full_w, plane->full_h, roi)) return 0;
    if ((roi->x % plane->hsub) != 0u ||
        (roi->w % plane->hsub) != 0u ||
        (roi->y % plane->vsub) != 0u ||
        (roi->h % plane->vsub) != 0u)
        return 0;
    if (!mul_u64(plane->full_w / plane->hsub,
                 plane->bytes_per_sample, &full_row_bytes))
        return 0;
    if (plane->pitch < full_row_bytes) return 0;
    px = roi->x / plane->hsub;
    py = roi->y / plane->vsub;
    pw = roi->w / plane->hsub;
    ph = roi->h / plane->vsub;
    if (pw == 0u || ph == 0u) return 0;
    if (!mul_u64(pw, plane->bytes_per_sample, &row_bytes) ||
        !mul_u64(px, plane->bytes_per_sample, &x_bytes) ||
        !mul_u64(py, plane->pitch, &y_bytes))
        return 0;
    if (!add_u64(plane->offset, y_bytes, &tmp) ||
        !add_u64(tmp, x_bytes, &first))
        return 0;
    if (!mul_u64((uint64_t)ph - 1u, plane->pitch, &tail_rows) ||
        !add_u64(first, tail_rows, &tmp) ||
        !add_u64(tmp, row_bytes, &end))
        return 0;
    if (end > plane->capacity) return 0;
    out->first = first;
    out->end = end;
    out->row_bytes = row_bytes;
    return 1;
}

int pt_plane_copy(const pt_rect *roi, const pt_plane *plane,
                  const uint8_t *src, uint8_t *dst, uint64_t dst_pitch,
                  uint64_t dst_capacity)
{
    pt_span span;
    uint64_t row_bytes;
    uint64_t rows;
    uint64_t y;
    uint64_t dst_tail;
    uint64_t written;
    uintptr_t s;
    uintptr_t d;
    if (!src || !dst || dst_pitch == 0u ||
        !pt_plane_span(roi, plane, &span))
        return 0;
    row_bytes = span.row_bytes;
    rows = (uint64_t)roi->h / plane->vsub;
    if (dst_pitch < row_bytes || rows == 0u ||
        rows > UINT64_MAX / dst_pitch)
        return 0;
    if (!mul_u64(rows - 1u, dst_pitch, &dst_tail) ||
        dst_tail > dst_capacity ||
        row_bytes > dst_capacity - dst_tail)
        return 0;
    written = dst_tail + row_bytes;
    s = (uintptr_t)src;
    d = (uintptr_t)dst;
    if (plane->capacity > (uint64_t)(UINTPTR_MAX - s) ||
        written > (uint64_t)(UINTPTR_MAX - d))
        return 0;
    if (d < s + (uintptr_t)plane->capacity &&
        s < d + (uintptr_t)written)
        return 0;
    for (y = 0u; y < rows; ++y) {
        uint64_t src_off = span.first + y * plane->pitch;
        uint64_t dst_off = y * dst_pitch;
        for (uint64_t i = 0u; i < row_bytes; ++i)
            dst[dst_off + i] = src[src_off + i];
    }
    return 1;
}

int pt_rect_contains(const pt_rect *rect, uint32_t x, uint32_t y)
{
    uint64_t x1;
    uint64_t y1;
    if (!rect_ends(rect, &x1, &y1)) return 0;
    return (uint64_t)x >= (uint64_t)rect->x && (uint64_t)x < x1 &&
           (uint64_t)y >= (uint64_t)rect->y && (uint64_t)y < y1;
}

int pt_view_to_source(const pt_rect *roi, const pt_rect *view,
                      uint32_t u, uint32_t v, uint32_t *sx, uint32_t *sy)
{
    uint64_t roi_x1;
    uint64_t roi_y1;
    uint64_t view_x1;
    uint64_t view_y1;
    uint64_t rel_x;
    uint64_t rel_y;
    uint64_t x_off;
    uint64_t y_off;
    uint64_t src_x;
    uint64_t src_y;
    uint64_t max_x;
    uint64_t max_y;
    if (!roi || !view || !sx || !sy) return 0;
    if (!rect_ends(roi, &roi_x1, &roi_y1) ||
        !rect_ends(view, &view_x1, &view_y1))
        return 0;
    if ((uint64_t)u < (uint64_t)view->x || (uint64_t)u >= view_x1 ||
        (uint64_t)v < (uint64_t)view->y || (uint64_t)v >= view_y1)
        return 0;
    rel_x = (uint64_t)u - (uint64_t)view->x;
    rel_y = (uint64_t)v - (uint64_t)view->y;
    if (!mul_div_u64(rel_x, roi->w, view->w, &x_off) ||
        !mul_div_u64(rel_y, roi->h, view->h, &y_off))
        return 0;
    if (!add_u64(roi->x, x_off, &src_x) ||
        !add_u64(roi->y, y_off, &src_y))
        return 0;
    max_x = roi_x1 - 1u;
    max_y = roi_y1 - 1u;
    if (src_x > max_x) src_x = max_x;
    if (src_y > max_y) src_y = max_y;
    if (src_x > UINT32_MAX || src_y > UINT32_MAX) return 0;
    *sx = (uint32_t)src_x;
    *sy = (uint32_t)src_y;
    return 1;
}

int pt_source_to_view(const pt_rect *roi, const pt_rect *view,
                      uint32_t sx, uint32_t sy, uint32_t *u, uint32_t *v)
{
    uint64_t roi_x1;
    uint64_t roi_y1;
    uint64_t view_x1;
    uint64_t view_y1;
    uint64_t rel_x;
    uint64_t rel_y;
    uint64_t x_off;
    uint64_t y_off;
    uint64_t dst_u;
    uint64_t dst_v;
    uint64_t max_u;
    uint64_t max_v;
    if (!roi || !view || !u || !v) return 0;
    if (!rect_ends(roi, &roi_x1, &roi_y1) ||
        !rect_ends(view, &view_x1, &view_y1))
        return 0;
    if ((uint64_t)sx < (uint64_t)roi->x || (uint64_t)sx >= roi_x1 ||
        (uint64_t)sy < (uint64_t)roi->y || (uint64_t)sy >= roi_y1)
        return 0;
    rel_x = (uint64_t)sx - (uint64_t)roi->x;
    rel_y = (uint64_t)sy - (uint64_t)roi->y;
    if (!mul_div_u64(rel_x, view->w, roi->w, &x_off) ||
        !mul_div_u64(rel_y, view->h, roi->h, &y_off))
        return 0;
    if (!add_u64(view->x, x_off, &dst_u) ||
        !add_u64(view->y, y_off, &dst_v))
        return 0;
    max_u = view_x1 - 1u;
    max_v = view_y1 - 1u;
    if (dst_u > max_u) dst_u = max_u;
    if (dst_v > max_v) dst_v = max_v;
    if (dst_u > UINT32_MAX || dst_v > UINT32_MAX) return 0;
    *u = (uint32_t)dst_u;
    *v = (uint32_t)dst_v;
    return 1;
}

static int intersect_rects(const pt_rect *a, const pt_rect *b,
                           uint64_t *x0, uint64_t *y0,
                           uint64_t *x1, uint64_t *y1)
{
    uint64_t ax1;
    uint64_t ay1;
    uint64_t bx1;
    uint64_t by1;
    if (!rect_ends(a, &ax1, &ay1) || !rect_ends(b, &bx1, &by1))
        return 0;
    *x0 = a->x > b->x ? (uint64_t)a->x : (uint64_t)b->x;
    *y0 = a->y > b->y ? (uint64_t)a->y : (uint64_t)b->y;
    *x1 = ax1 < bx1 ? ax1 : bx1;
    *y1 = ay1 < by1 ? ay1 : by1;
    return *x0 < *x1 && *y0 < *y1;
}

int pt_af_inner(const pt_rect *roi, const pt_rect *stock_af, uint32_t radius,
                pt_rect *out)
{
    uint64_t x0;
    uint64_t y0;
    uint64_t x1;
    uint64_t y1;
    uint64_t shrink;
    uint64_t ix0;
    uint64_t iy0;
    uint64_t iw;
    uint64_t ih;
    if (!out || !intersect_rects(roi, stock_af, &x0, &y0, &x1, &y1))
        return 0;
    if (!mul_u64(radius, 2u, &shrink)) return 0;
    if ((x1 - x0) <= shrink || (y1 - y0) <= shrink) return 0;
    if (!add_u64(x0, radius, &ix0) || !add_u64(y0, radius, &iy0))
        return 0;
    iw = (x1 - x0) - shrink;
    ih = (y1 - y0) - shrink;
    if (ix0 > UINT32_MAX || iy0 > UINT32_MAX ||
        iw > UINT32_MAX || ih > UINT32_MAX)
        return 0;
    out->x = (uint32_t)ix0;
    out->y = (uint32_t)iy0;
    out->w = (uint32_t)iw;
    out->h = (uint32_t)ih;
    return 1;
}

int pt_af_box(const pt_rect *roi, const pt_rect *stock_af,
              uint32_t cx, uint32_t cy, uint32_t radius,
              pt_rect *out_box)
{
    pt_rect inner;
    uint64_t side_minus_one;
    uint64_t side;
    uint64_t x0;
    uint64_t y0;
    if (!out_box || !pt_af_inner(roi, stock_af, radius, &inner)) return 0;
    if (!pt_rect_contains(&inner, cx, cy)) return 0;
    if (!mul_u64(radius, 2u, &side_minus_one) ||
        side_minus_one >= UINT32_MAX)
        return 0;
    side = side_minus_one + 1u;
    if ((uint64_t)cx < radius || (uint64_t)cy < radius) return 0;
    x0 = (uint64_t)cx - radius;
    y0 = (uint64_t)cy - radius;
    if (x0 + side > PT_U32_LIMIT || y0 + side > PT_U32_LIMIT) return 0;
    out_box->x = (uint32_t)x0;
    out_box->y = (uint32_t)y0;
    out_box->w = (uint32_t)side;
    out_box->h = (uint32_t)side;
    return 1;
}

uint32_t pt_crop_422(uint32_t image_area, const uint8_t *src, uint64_t pitch,
                     uint64_t capacity, uint8_t *dst, uint64_t dst_capacity)
{
    const uint32_t w = PT_FX_WIDTH;
    const uint32_t h = PT_FX_HEIGHT;
    pt_plane plane = {w, h, 1u, 1u, 2u, pitch, 0u, capacity};
    pt_rect roi;
    uint32_t ratio;
    if (!routeb_roi_area(image_area, &ratio)) return 0u;
    if (!pt_roi_area(ratio, w, h, &roi) ||
        !pt_plane_copy(&roi, &plane, src, dst, (uint64_t)w * 2u,
                       dst_capacity))
        return 0u;
    return roi.h;
}

int pt_routeb_crop(const pt_state *state, uint32_t format,
                   const uint8_t *src, const pt_plane *plane,
                   uint8_t *dst, uint64_t dst_pitch, uint64_t dst_capacity,
                   pt_rect *out_roi)
{
    pt_rect roi;
    uint32_t area;
    uint32_t ratio;
    if (!pt_routeb_selected_area(state, &area) ||
        (format != (uint32_t)PT_FORMAT_JPEG &&
         format != (uint32_t)PT_FORMAT_HEIF) ||
        !src || !plane || !dst || !out_roi)
        return 0;
    if (!routeb_roi_area(area, &ratio)) return 0;
    if (!pt_roi_area(ratio, PT_FX_WIDTH, PT_FX_HEIGHT, &roi) ||
        !pt_plane_copy(&roi, plane, src, dst, dst_pitch, dst_capacity))
        return 0;
    *out_roi = roi;
    return 1;
}

int pt_routeb_liveview(const pt_state *state, uint32_t view_w,
                       uint32_t view_h, pt_routeb_view *out)
{
    pt_rect roi;
    uint32_t area;
    uint32_t ratio;
    uint32_t num;
    uint32_t den;
    uint64_t fit_w;
    uint64_t fit_h;
    uint64_t limit_w;
    uint64_t limit_h;
    if (!out || !pt_routeb_selected_area(state, &area) ||
        view_w < 2u || view_h < 2u)
        return 0;
    if (!routeb_roi_area(area, &ratio)) return 0;
    if (ratio == (uint32_t)PT_ROI_AREA_239) {
        num = PT_RATIO_239_NUM;
        den = PT_RATIO_239_DEN;
    } else {
        num = PT_RATIO_6524_NUM;
        den = PT_RATIO_6524_DEN;
    }
    if (!pt_roi_area(ratio, PT_FX_WIDTH, PT_FX_HEIGHT, &roi)) return 0;
    limit_w = (uint64_t)(view_w & ~UINT32_C(1));
    limit_h = (uint64_t)(view_h & ~UINT32_C(1));
    fit_w = limit_w;
    fit_h = ((fit_w * (uint64_t)den) / (uint64_t)num) & ~(uint64_t)1u;
    if (fit_h > limit_h) {
        fit_h = limit_h;
        fit_w = ((fit_h * (uint64_t)num) / (uint64_t)den) &
                ~(uint64_t)1u;
    }
    if (fit_w == 0u || fit_h == 0u ||
        fit_w > (uint64_t)view_w || fit_h > (uint64_t)view_h)
        return 0;
    out->width = (uint32_t)fit_w;
    out->height = (uint32_t)fit_h;
    out->stride = view_w;
    return 1;
}

int pt_routeb_af_map(const pt_state *state, const int32_t in_corners[4],
                     int32_t out_corners[4])
{
    pt_rect roi;
    uint32_t area;
    uint32_t ratio;
    int64_t values[4];
    int64_t origin[4];
    int64_t limit[4];
    if (!in_corners || !out_corners ||
        !pt_routeb_selected_area(state, &area) ||
        !routeb_roi_area(area, &ratio) ||
        !pt_roi_area(ratio, PT_FX_WIDTH, PT_FX_HEIGHT, &roi))
        return 0;
    for (uint32_t i = 0u; i < 4u; ++i) values[i] = (int64_t)in_corners[i];
    if (values[0] < 0 || values[2] < 0 || values[1] < 0 ||
        values[3] < 0 ||
        (uint64_t)values[0] > ((uint64_t)PT_FX_WIDTH << 8) ||
        (uint64_t)values[2] > ((uint64_t)PT_FX_WIDTH << 8) ||
        (uint64_t)values[1] > ((uint64_t)PT_FX_HEIGHT << 8) ||
        (uint64_t)values[3] > ((uint64_t)PT_FX_HEIGHT << 8))
        return 0;
    origin[0] = origin[2] = (int64_t)roi.x << 8;
    origin[1] = origin[3] = (int64_t)roi.y << 8;
    limit[0] = limit[2] = (int64_t)roi.w << 8;
    limit[1] = limit[3] = (int64_t)roi.h << 8;
    for (uint32_t i = 0u; i < 4u; ++i) {
        int64_t shifted = values[i] - origin[i];
        if (shifted < 0) shifted = 0;
        if (shifted > limit[i]) shifted = limit[i];
        if (shifted > INT32_MAX) return 0;
        out_corners[i] = (int32_t)shifted;
    }
    return 1;
}

int pt_routeb_af(const pt_state *state, const pt_rect *stock_af,
                 uint32_t cx, uint32_t cy, uint32_t radius,
                 pt_routeb_af_box *out)
{
    pt_rect roi;
    pt_rect box;
    uint32_t area;
    uint32_t ratio;
    if (!out || !stock_af || !pt_routeb_selected_area(state, &area) ||
        !routeb_roi_area(area, &ratio))
        return 0;
    if (!pt_roi_area(ratio, PT_FX_WIDTH, PT_FX_HEIGHT, &roi) ||
        !pt_af_box(&roi, stock_af, cx, cy, radius, &box))
        return 0;
    out->x = box.x;
    out->y = box.y;
    out->w = box.w;
    out->h = box.h;
    return 1;
}

int pt_routeb_desc_parse(const uint8_t descriptor[PT_ROUTEB_DESC_BYTES],
                         uint32_t format, pt_routeb_desc *out)
{
    uint32_t width;
    uint32_t height;
    uint32_t pitch;
    uint64_t row;
    uint64_t aligned;
    uint64_t base;
    uint64_t end;
    uint64_t capacity;
    if (!descriptor || !out ||
        (format != (uint32_t)PT_FORMAT_JPEG &&
         format != (uint32_t)PT_FORMAT_HEIF))
        return 0;
    if (rd32le(descriptor, 0x04u) !=
        (format == (uint32_t)PT_FORMAT_HEIF ? 3u : 0u))
        return 0;
    width = rd16le(descriptor, 0x0cu);
    height = rd16le(descriptor, 0x0eu);
    if (width != PT_FX_WIDTH || height != PT_FX_HEIGHT ||
        rd16le(descriptor, 0x10u) != width ||
        rd16le(descriptor, 0x12u) != height ||
        rd16le(descriptor, 0x14u) != PT_FX_BASE_X ||
        rd16le(descriptor, 0x16u) != PT_FX_BASE_Y)
        return 0;
    if (rd16le(descriptor, 0x08u) != rd16le(descriptor, 0x0au)) return 0;
    pitch = rd16le(descriptor, 0x08u);
    row = format == (uint32_t)PT_FORMAT_HEIF
              ? ((uint64_t)width * 3u) / 2u
              : (uint64_t)width;
    if (row > UINT16_MAX) return 0;
    aligned = (row + 31u) & ~(uint64_t)31u;
    if (aligned > UINT16_MAX || (uint64_t)pitch != aligned) return 0;
    base = rd64le(descriptor, 0x18u);
    end = rd64le(descriptor, 0x20u);
    if (base == 0u || end <= base) return 0;
    capacity = end - base;
    if (capacity < (uint64_t)pitch * (uint64_t)height) return 0;
    out->pitch = pitch;
    out->row_bytes = (uint32_t)row;
    out->base = base;
    out->capacity = capacity;
    return 1;
}

int pt_routeb_prepare_plan(
    const pt_state *state, uint32_t format,
    const uint8_t descriptor[PT_ROUTEB_DESC_BYTES], pt_routeb_plan *out)
{
    pt_rect roi;
    pt_routeb_desc desc;
    uint32_t image_area;
    uint32_t ratio;
    uint64_t bytes;
    uint64_t total;
    if (!out || !pt_routeb_selected_area(state, &image_area) ||
        !routeb_roi_area(image_area, &ratio) ||
        !pt_routeb_desc_parse(descriptor, format, &desc) ||
        !pt_roi_area(ratio, PT_FX_WIDTH, PT_FX_HEIGHT, &roi))
        return 0;
    if (roi.x != 0u || roi.w != PT_FX_WIDTH ||
        !pt_rect_aligned(&roi, PT_ROI_ALIGN))
        return 0;
    if (!mul_u64(roi.h, desc.pitch, &bytes) ||
        !add_u64(bytes, PT_ROUTEB_DESC_BYTES, &total) ||
        total > UINT32_MAX)
        return 0;
    out->format = format;
    out->roi = roi;
    out->source = desc;
    out->copy_bytes = bytes;
    out->total_bytes = total;
    return 1;
}

int pt_routeb_copy_crop(const uint8_t *src, const pt_routeb_desc *desc,
                        const pt_rect *roi, uint8_t *dst,
                        uint64_t dst_capacity)
{
    uint64_t first;
    uint64_t span_bytes;
    uintptr_t source_addr;
    uintptr_t dst_addr;
    if (!src || !desc || !roi || !dst || roi->x != 0u ||
        roi->w != PT_FX_WIDTH || roi->h == 0u || desc->pitch == 0u)
        return 0;
    if (!mul_u64(roi->y, desc->pitch, &first) ||
        !mul_u64(roi->h, desc->pitch, &span_bytes))
        return 0;
    if (first > desc->capacity || span_bytes > desc->capacity - first ||
        dst_capacity < span_bytes)
        return 0;
    source_addr = (uintptr_t)src;
    dst_addr = (uintptr_t)dst;
    if (desc->capacity > (uint64_t)(UINTPTR_MAX - source_addr) ||
        span_bytes > (uint64_t)(UINTPTR_MAX - dst_addr))
        return 0;
    if (dst_addr < source_addr + (uintptr_t)desc->capacity &&
        source_addr < dst_addr + (uintptr_t)span_bytes)
        return 0;
    for (uint32_t y = 0u; y < roi->h; ++y) {
        uint64_t src_off = first + (uint64_t)y * desc->pitch;
        uint64_t dst_off = (uint64_t)y * desc->pitch;
        memcpy(dst + dst_off, src + src_off, (size_t)desc->pitch);
    }
    return 1;
}

int pt_routeb_repack_descriptor(
    const uint8_t stock[PT_ROUTEB_DESC_BYTES], const pt_rect *roi,
    uint64_t base, uint64_t end, uint8_t out[PT_ROUTEB_DESC_BYTES])
{
    uint32_t pitch;
    uint64_t capacity;
    uint64_t required;
    if (!stock || !roi || !out || roi->x != 0u ||
        roi->w != PT_FX_WIDTH || roi->h == 0u ||
        !pt_rect_aligned(roi, PT_ROI_ALIGN) || base == 0u || end <= base)
        return 0;
    pitch = rd16le(stock, 0x08u);
    if (pitch == 0u || pitch != rd16le(stock, 0x0au)) return 0;
    capacity = end - base;
    if (!mul_u64(roi->h, pitch, &required) || capacity < required)
        return 0;
    memcpy(out, stock, (size_t)PT_ROUTEB_DESC_BYTES);
    wr16le(out, 0x0cu, (uint16_t)roi->w);
    wr16le(out, 0x0eu, (uint16_t)roi->h);
    wr16le(out, 0x10u, (uint16_t)roi->w);
    wr16le(out, 0x12u, (uint16_t)roi->h);
    wr16le(out, 0x14u, 0u);
    wr16le(out, 0x16u, 0u);
    wr64le(out, 0x18u, base);
    wr64le(out, 0x20u, end);
    return 1;
}
