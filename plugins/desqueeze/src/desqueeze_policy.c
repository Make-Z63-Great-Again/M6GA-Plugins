#include "desqueeze_policy.h"

static const uint32_t desq_numerators[FX_Z63_DESQ_COUNT] = {
    100u, 125u, 130u, 133u, 150u, 160u, 180u, 200u,
};

static int32_t round_div(int64_t numerator, int32_t denominator) {
    if (denominator <= 0) return 0;
    if (numerator >= 0)
        return (int32_t)((numerator + denominator / 2) / denominator);
    return -(int32_t)((-numerator + denominator / 2) / denominator);
}

static uint32_t pack_rows(uint16_t y0, uint16_t y1) {
    return (uint32_t)y0 | ((uint32_t)y1 << 16);
}

uint32_t fx_z63_desq_ratio_numerator(uint32_t ratio) {
    if (ratio >= FX_Z63_DESQ_COUNT) return 0u;
    return desq_numerators[ratio];
}

int fx_z63_desq_fit_height(uint16_t *y0, uint16_t *y1, uint32_t ratio) {
    if (!y0 || !y1 || ratio == FX_Z63_DESQ_OFF || ratio >= FX_Z63_DESQ_COUNT ||
        *y1 <= *y0)
        return 0;
    uint32_t height = (uint32_t)(*y1 - *y0);
    uint32_t scaled = height * 100u;
    uint32_t denominator = 2u * desq_numerators[ratio];
    uint32_t q = scaled / denominator;
    uint32_t r = scaled % denominator;
    if (2u * r > denominator || (2u * r == denominator && (q & 1u))) ++q;
    uint32_t next = 2u * q;
    if (!next || next >= height) return 0;
    uint16_t origin = (uint16_t)(*y0 + 2u * ((height - next) / 4u));
    *y0 = origin;
    *y1 = (uint16_t)(origin + next);
    return 1;
}

int fx_z63_desq_fit_open_rows(uint32_t ratio, uint16_t *y0, uint16_t *y1) {
    if (!y0 || !y1 || ratio == FX_Z63_DESQ_OFF || ratio >= FX_Z63_DESQ_COUNT)
        return 0;
    uint16_t open_y0 = 0u;
    uint16_t open_y1 = FX_Z63_DESQ_OPEN_Y1;
    if (!fx_z63_desq_fit_height(&open_y0, &open_y1, ratio)) return 0;
    *y0 = open_y0;
    *y1 = open_y1;
    return 1;
}

int fx_z63_desq_pack_selection(uint16_t normal_y0, uint16_t normal_y1,
                               uint16_t open_y0, uint16_t open_y1,
                               uint32_t *value) {
    if (!value || (normal_y0 & 1u) || (normal_y1 & 1u) ||
        (open_y0 & 1u) || (open_y1 & 1u) ||
        normal_y0 < FX_Z63_DESQ_MOVIE_Y0 || normal_y1 > FX_Z63_DESQ_MOVIE_Y1 ||
        normal_y1 <= normal_y0 || open_y1 <= open_y0 ||
        open_y1 > FX_Z63_DESQ_OPEN_Y1 || (normal_y0 >> 1) > 0x7fu ||
        (open_y0 >> 1) > 0x7fu)
        return 0;
    *value = (uint32_t)(normal_y0 >> 1) |
             ((uint32_t)(normal_y1 >> 1) << 7) |
             ((uint32_t)(open_y0 >> 1) << 16) |
             ((uint32_t)(open_y1 >> 1) << 23);
    return 1;
}

uint16_t fx_z63_desq_map_y(uint16_t y, uint16_t shown_y0, uint16_t shown_y1,
                           uint16_t native_y0, uint16_t native_y1) {
    int32_t hs = (int32_t)shown_y1 - (int32_t)shown_y0;
    int32_t hn = (int32_t)native_y1 - (int32_t)native_y0;
    if (hs <= 0 || hn <= 0) return y;
    int32_t mapped = (int32_t)native_y0 +
        round_div((int64_t)((int32_t)y - (int32_t)shown_y0) * hn, hs);
    int32_t low = (int32_t)native_y0;
    int32_t high = (int32_t)native_y1 - 1;
    if (mapped < low) mapped = low;
    if (mapped > high) mapped = high;
    return (uint16_t)mapped;
}

uint16_t fx_z63_desq_scale_height(uint16_t height, uint16_t shown_height,
                                  uint16_t native_height) {
    if (!height || !shown_height || !native_height) return height;
    int32_t scaled = round_div((int64_t)height * native_height, shown_height);
    if (scaled < 2) scaled = 2;
    return (uint16_t)scaled;
}

int fx_z63_desq_window_in_scope(uint64_t output, uint64_t window_class,
                                const FxZ63DesqRect *rect) {
    if (output != FX_Z63_DESQ_OUTPUT_LCD ||
        window_class != FX_Z63_DESQ_MOVIE_CLASS || !rect)
        return 0;
    return rect->x0 == 0u && rect->x1 == FX_Z63_DESQ_MOVIE_WIDTH &&
           rect->y0 == FX_Z63_DESQ_MOVIE_Y0 && rect->y1 == FX_Z63_DESQ_MOVIE_Y1;
}

FxZ63DesqWindowAction fx_z63_desq_window_policy(
    uint64_t output, uint64_t window_class, FxZ63DesqRect *rect,
    uint32_t ratio, uint64_t *rows_out) {
    if (output != FX_Z63_DESQ_OUTPUT_LCD) return FX_Z63_DESQ_WINDOW_IGNORE;
    if (rows_out) *rows_out = 0u;
    if (!rows_out || !fx_z63_desq_window_in_scope(output, window_class, rect))
        return FX_Z63_DESQ_WINDOW_CLEAR;
    if (ratio >= FX_Z63_DESQ_COUNT) ratio = FX_Z63_DESQ_OFF;
    uint32_t native = pack_rows(rect->y0, rect->y1);
    uint16_t y0 = rect->y0;
    uint16_t y1 = rect->y1;
    if (ratio != FX_Z63_DESQ_OFF && fx_z63_desq_fit_height(&y0, &y1, ratio)) {
        rect->y0 = y0;
        rect->y1 = y1;
    }
    *rows_out = ((uint64_t)native << 32) | pack_rows(rect->y0, rect->y1);
    return FX_Z63_DESQ_WINDOW_APPLY;
}

int fx_z63_desq_active_mapping(uint32_t ratio, uint64_t window_rows,
                               uint16_t *native_y0, uint16_t *native_y1,
                               uint16_t *shown_y0, uint16_t *shown_y1) {
    if (ratio == FX_Z63_DESQ_OFF || ratio >= FX_Z63_DESQ_COUNT ||
        !native_y0 || !native_y1 || !shown_y0 || !shown_y1)
        return 0;
    uint32_t native = (uint32_t)(window_rows >> 32);
    uint32_t shown = (uint32_t)window_rows;
    uint16_t ny0 = (uint16_t)native;
    uint16_t ny1 = (uint16_t)(native >> 16);
    uint16_t sy0 = (uint16_t)shown;
    uint16_t sy1 = (uint16_t)(shown >> 16);
    if (ny1 <= ny0 || sy1 <= sy0 ||
        (uint32_t)(sy1 - sy0) >= (uint32_t)(ny1 - ny0))
        return 0;
    *native_y0 = ny0;
    *native_y1 = ny1;
    *shown_y0 = sy0;
    *shown_y1 = sy1;
    return 1;
}

int fx_z63_desq_adjust_lit_points(FxZ63DesqLitRect *points, uint32_t count,
                                  int32_t inset, uint16_t shown_y0,
                                  uint16_t shown_y1) {
    if (!points || !count || shown_y1 <= shown_y0) return 0;
    if (count > FX_Z63_DESQ_LIT_MAX_POINTS) count = FX_Z63_DESQ_LIT_MAX_POINTS;
    uint32_t base_height = FX_Z63_DESQ_BASE_HEIGHT;
    uint32_t shown_height = (uint32_t)(shown_y1 - shown_y0);
    uint32_t gap = shown_height > base_height ? shown_height - base_height :
                                                  base_height - shown_height;
    if (!shown_height || gap <= base_height / 64u) return 0;
    inset = (inset + (inset < 0 ? 1 : 0)) / 2;
    for (uint32_t i = 0u; i < count; ++i) {
        FxZ63DesqLitRect *r = &points[i];
        int32_t y0 = round_div((int64_t)((int32_t)r->y0 - inset) *
                                   (int32_t)shown_height,
                               (int32_t)base_height) + inset;
        int32_t y1 = round_div((int64_t)((int32_t)r->y1 + inset) *
                                   (int32_t)shown_height,
                               (int32_t)base_height) - inset;
        r->y0 = (int16_t)y0;
        r->y1 = (int16_t)y1;
    }
    return 1;
}

uint32_t fx_z63_desq_mask_delta(uint32_t wanted_ratio, uint32_t *seen_ratio) {
    if (!seen_ratio) return 0u;
    if (wanted_ratio >= FX_Z63_DESQ_COUNT) wanted_ratio = FX_Z63_DESQ_OFF;
    if (*seen_ratio == wanted_ratio) return 0u;
    *seen_ratio = wanted_ratio;
    return FX_Z63_DESQ_MASK_CHANGE_BITS;
}
