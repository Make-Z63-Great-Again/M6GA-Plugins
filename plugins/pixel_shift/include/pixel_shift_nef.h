#ifndef PIXEL_SHIFT_NEF_H
#define PIXEL_SHIFT_NEF_H
#include <stdint.h>
#include "nefx_merge_core.h"

/* One reply at a time. Never keep a pointer into the service exchange. */
#define PXS_NEF_CHUNK 768u
#define PXS_NEF_SUBIFDS 8u

typedef struct {
    uint32_t width, height, strip, length;
    uint32_t orientation, iso, exposure[2], aperture[2], focal[2];
    uint32_t burst, ordinal, shutter;
    uint8_t body[8], black[8], crop[8];
    uint8_t shift_mode, shift_code;
} pxs_nef_frame;

typedef struct {
    pxs_nef_frame frame;
    uint32_t offset, bytes, size, phase;
    uint32_t sub[PXS_NEF_SUBIFDS], count, index, maker, maker_size;
    uint8_t note[2u * PXS_NEF_CHUNK];
} pxs_nef_probe;

enum { PXS_NEF_INVALID = -1, PXS_NEF_MORE = 0, PXS_NEF_READY = 1 };
int pxs_nef_start(pxs_nef_probe *p, uint64_t size);
/* Supply exactly [offset, offset + bytes). Only READY publishes frame. */
int pxs_nef_feed(pxs_nef_probe *p, const uint8_t *data, uint32_t bytes);
/* The frame code identifies the commanded position, not measured motion. */
typedef struct {
    pxs_nef_frame first;
    uint32_t seen, group;
} pxs_nef_burst;
int pxs_nef_add(pxs_nef_burst *burst, const pxs_nef_frame *frame, uint32_t group);
/* C2.01 nominal RAW source coordinates in capture order, before rotation. */
int pxs_nef_job(const pxs_nef_burst *burst, nefx_job *job);
#endif
