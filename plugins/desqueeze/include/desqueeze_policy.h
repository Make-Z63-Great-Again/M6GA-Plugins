#ifndef M6GA_DESQUEEZE_POLICY_H
#define M6GA_DESQUEEZE_POLICY_H

/*
 * Pure aspect-ratio / fit / remap policy for the rear-LCD desqueeze view.
 * Extracted from M6GA-Fenestra 9085628 desqueeze.c/.h per split design
 * sections 1.2 and 2. No SDK headers, firmware addresses, route assembly,
 * or I/O live here; the Port feeds state in and performs service calls.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FX_Z63_DESQ_OUTPUT_LCD 0u
#define FX_Z63_DESQ_MOVIE_CLASS 1u
#define FX_Z63_DESQ_MOVIE_WIDTH 1024u
#define FX_Z63_DESQ_MOVIE_Y0 54u
#define FX_Z63_DESQ_MOVIE_Y1 630u
#define FX_Z63_DESQ_OPEN_Y1 682u
#define FX_Z63_DESQ_BASE_HEIGHT (FX_Z63_DESQ_MOVIE_WIDTH * 9u / 16u)
#define FX_Z63_DESQ_LIT_MAX_POINTS 0x12bu
#define FX_Z63_DESQ_MASK_CHANGE_BITS 5u

enum {
    FX_Z63_DESQ_OFF = 0u,
    FX_Z63_DESQ_125 = 1u,
    FX_Z63_DESQ_130 = 2u,
    FX_Z63_DESQ_133 = 3u,
    FX_Z63_DESQ_150 = 4u,
    FX_Z63_DESQ_160 = 5u,
    FX_Z63_DESQ_180 = 6u,
    FX_Z63_DESQ_200 = 7u,
    FX_Z63_DESQ_COUNT = 8u,
};

typedef struct {
    uint16_t x0, y0, x1, y1;
} FxZ63DesqRect;

typedef struct {
    int16_t x0, y0, x1, y1;
} FxZ63DesqLitRect;

typedef enum {
    FX_Z63_DESQ_WINDOW_IGNORE = 0,
    FX_Z63_DESQ_WINDOW_CLEAR,
    FX_Z63_DESQ_WINDOW_APPLY,
} FxZ63DesqWindowAction;

/* Aspect ratio in percent (100 = 1.00x, 200 = 2.00x); 0 when out of range. */
uint32_t fx_z63_desq_ratio_numerator(uint32_t ratio);

int fx_z63_desq_fit_height(uint16_t *y0, uint16_t *y1, uint32_t ratio);
/* Open-gate (0..682) rows fitted for a ratio; OFF is rejected so the Port
 * keeps the native open rows for pass-through. */
int fx_z63_desq_fit_open_rows(uint32_t ratio, uint16_t *y0, uint16_t *y1);
/* Publish both shown-row pairs in one 32-bit z63.menu value. All rows are
 * even, so X/2 fits: normal_y0 7 bits, normal_y1 9 bits, open_y0 7 bits,
 * open_y1 9 bits. */
int fx_z63_desq_pack_selection(uint16_t normal_y0, uint16_t normal_y1,
                               uint16_t open_y0, uint16_t open_y1,
                               uint32_t *value);
uint16_t fx_z63_desq_map_y(uint16_t y, uint16_t shown_y0, uint16_t shown_y1,
                           uint16_t native_y0, uint16_t native_y1);
uint16_t fx_z63_desq_scale_height(uint16_t height, uint16_t shown_height,
                                  uint16_t native_height);

int fx_z63_desq_window_in_scope(uint64_t output, uint64_t window_class,
                                const FxZ63DesqRect *rect);
FxZ63DesqWindowAction fx_z63_desq_window_policy(
    uint64_t output, uint64_t window_class, FxZ63DesqRect *rect,
    uint32_t ratio, uint64_t *rows_out);
int fx_z63_desq_active_mapping(uint32_t ratio, uint64_t window_rows,
                               uint16_t *native_y0, uint16_t *native_y1,
                               uint16_t *shown_y0, uint16_t *shown_y1);

int fx_z63_desq_adjust_lit_points(FxZ63DesqLitRect *points, uint32_t count,
                                  int32_t inset, uint16_t shown_y0,
                                  uint16_t shown_y1);
uint32_t fx_z63_desq_mask_delta(uint32_t wanted_ratio, uint32_t *seen_ratio);

#ifdef __cplusplus
}
#endif

#endif
