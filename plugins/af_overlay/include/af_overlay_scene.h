#ifndef M6GA_AF_OVERLAY_SCENE_H
#define M6GA_AF_OVERLAY_SCENE_H

/* Pure-C subject box planning for camera.display.scene (no SDK header dependency). */
#include <stdint.h>
#include "port_subjects.h"

enum {
    AF_OVERLAY_MAX_SUBJECTS = 4u,
    AF_OVERLAY_DS_COMMANDS = 32u,
    AF_OVERLAY_DS_PIXELS = 32768u,
    AF_OVERLAY_MAX_RECTS = 31u,         /* reserve 1 command slot for FX_SCENE_CLEAR */
    AF_OVERLAY_CORNER_RECTS = 8u,
    AF_OVERLAY_BOX_RECTS = 4u,
    AF_OVERLAY_COLOR_ACTIVE = 0x22ff66u, /* green: subject currently followed by AF */
    AF_OVERLAY_COLOR_FACE = 0x66d9ffu,   /* cyan: other subject with detected face */
    AF_OVERLAY_COLOR_OTHER = 0xffe066u   /* yellow: other detected subject */
};

typedef struct {
    uint16_t x, y, w, h;
} AfOverlayViewArea;

typedef struct {
    uint16_t x, y, w, h;
    uint32_t rgb;
} AfOverlayRect;

typedef struct {
    uint32_t rects;
    uint32_t pixels;
    uint32_t subjects_drawn;
} AfOverlayDrawStats;

/* One reported detection/tracking box, including the display's 4:2:2 rounding. */
uint32_t af_overlay_build_stock_box(const Subject *subjects, uint32_t count,
                                   int32_t img_w, int32_t img_h, int32_t af_id,
                                   const AfOverlayViewArea *view,
                                   uint32_t max_rects, uint32_t max_pixels,
                                   AfOverlayRect *out, AfOverlayDrawStats *stats);

/* Selects up to AF_OVERLAY_MAX_SUBJECTS unblocked subjects (active af_id first, then face/head/area),
 * maps tracking coordinates onto `view`, and emits zero-overdraw corner brackets / thin boxes strictly
 * within max_rects (<= AF_OVERLAY_MAX_RECTS) and max_pixels (<= AF_OVERLAY_DS_PIXELS). */
uint32_t af_overlay_build_scene(const Subject *subjects, uint32_t count,
                                int32_t img_w, int32_t img_h, int32_t af_id,
                                const AfOverlayViewArea *view,
                                uint32_t max_rects, uint32_t max_pixels,
                                AfOverlayRect *out, AfOverlayDrawStats *stats);

#endif
