#ifndef VCL_LUT_FRAME_H
#define VCL_LUT_FRAME_H

#include "vcl_lut3d.h"

/* Explicit host/producer contract only. Never infer packing from pitch. NV12
 * uses one byte per sample. Three 10-bit samples per 32-bit word for the
 * other formats. XV15/20 use little-endian bits 0/10/20, BE10_420/422
 * use big-endian bits 22/12/2. Chroma is interleaved Cb then Cr.
 * Limited-range non-constant-luminance Y'CbCr. Input and output use the same
 * matrix. Chroma is shared within each 2x1 or 2x2 block. */
enum { VCL_XV15 = 1, VCL_XV20 = 2, VCL_BE10_420 = 3, VCL_NV12 = 4, VCL_BE10_422 = 5 };
enum { VCL_MATRIX_709 = 1, VCL_MATRIX_2020 = 2 };

typedef struct {
    uint8_t *y, *uv;
    uint32_t y_bytes, uv_bytes, y_pitch, uv_pitch;
} vcl_planes;

typedef struct {
    uint64_t generation;
    uint32_t width, height, packing, matrix;
    uint32_t video, log_type, grid_log, kind, route, strength;
} vcl_frame_spec;

typedef struct {
    const vcl_planes *monitor, *record;
} vcl_frame_outputs;

/* One ungraded frame. Pin the grid throughout this call. Keep input and scratch
 * leased until every consumer, including repeated submissions, has finished.
 * The caller supplies non-overlapping control objects and exclusively writable
 * scratch. On failure no output is published. */
int vcl_lut3d_render_frame(const vcl_lut3d_state *grid, const vcl_frame_spec *spec,
                           const vcl_planes *src, const vcl_planes *scratch,
                           vcl_frame_outputs *out);

#endif
