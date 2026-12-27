#ifndef VCL_LUT3D_H
#define VCL_LUT3D_H

#include <stdint.h>

#include "vcl_log_curves.h"

#define VCL_LUT3D_SLOTS 4u
#define VCL_LUT3D_MAX_FILES 64u
#define VCL_LUT3D_OFF VCL_LUT3D_SLOTS
#define VCL_LUT3D_FILE_OFF VCL_LUT3D_MAX_FILES
#define VCL_LUT3D_SLOT_COUNT (VCL_LUT3D_SLOTS + 1u)
#define VCL_LUT3D_DIR "A:\\FENESTRA\\LUTS"
#define VCL_LUT3D_PREFIX VCL_LUT3D_DIR "\\"
/* One folder per in-camera Log tone mode (index = VCL_LOG_*). */
#define VCL_LUT3D_NLOG_DIR "A:\\FENESTRA\\LUTS\\NLOG"
#define VCL_LUT3D_NLOG_PREFIX VCL_LUT3D_NLOG_DIR "\\"
#define VCL_LUT3D_SLOG3_DIR "A:\\FENESTRA\\LUTS\\SLOG3"
#define VCL_LUT3D_SLOG3_PREFIX VCL_LUT3D_SLOG3_DIR "\\"
#define VCL_LUT3D_LOG3G10_DIR "A:\\FENESTRA\\LUTS\\LOG3G10"
#define VCL_LUT3D_LOG3G10_PREFIX VCL_LUT3D_LOG3G10_DIR "\\"
#define VCL_LUT3D_PATH_MAX 128u
#define VCL_LUT3D_NAME_MAX 32u
#define VCL_LUT3D_FILE_NAME_MAX 64u
#define VCL_LUT3D_FILE_MAX (16u * 1024u * 1024u)

enum {
    VCL_LUT3D_SRC_USER = 0u,
    VCL_LUT3D_SRC_COUNT = 1u,
};

#define VCL_LUT3D_ERR_FORMAT (-1)
#define VCL_LUT3D_ERR_IO (-2)
#define VCL_LUT3D_ERR_RANGE (-3)
#define VCL_LUT3D_ERR_LIMIT (-4)
#define VCL_LUT3D_ERR_INSTALL (-5)
#define VCL_LUT3D_ERR_SAVE (-6)
/* The folder of the Log being shot holds no cube. */
#define VCL_LUT3D_ERR_INPUT (-7)

enum {
    VCL_LUT3D_STRENGTH_100 = 100u,
    VCL_LUT3D_STRENGTH_75 = 75u,
    VCL_LUT3D_STRENGTH_50 = 50u,
    VCL_LUT3D_STRENGTH_25 = 25u,
};
#define VCL_LUT3D_STRENGTH_DEFAULT VCL_LUT3D_STRENGTH_100

enum {
    VCL_VA_MODE_OFF = 0u,
    VCL_VA_MODE_MONITOR = 1u,
    VCL_VA_MODE_BURN = 2u,
    VCL_VA_MODE_BOTH = 3u,
    VCL_VA_MODE_COUNT = 4u,
};
#define VCL_LUT3D_ROUTE_DEFAULT VCL_VA_MODE_BOTH

enum {
    VCL_LUT3D_KIND_CREATIVE = 0u,
    VCL_LUT3D_KIND_PASSTHROUGH = 1u,
    VCL_LUT3D_KIND_COUNT = 2u,
};

/* Returns bytes read, 0 at EOF, or a negative error. */
typedef int (*vcl_lut3d_read_fn)(void *ctx, uint8_t *dst, uint32_t cap);

#define VCL_LUT3D_MAX_SIZE 33u
#define VCL_LUT3D_MAX_ENTRIES (VCL_LUT3D_MAX_SIZE * VCL_LUT3D_MAX_SIZE * VCL_LUT3D_MAX_SIZE)
#define VCL_LUT3D_INACTIVE UINT32_MAX
#define VCL_LUT3D_LINE_MAX 256u

/* One working grid. Keep 17 and 33 intact and decimate 65 to 33. */
typedef struct {
    uint16_t table[1][VCL_LUT3D_MAX_ENTRIES * 3u];
    uint32_t active; /* 0 when valid, or VCL_LUT3D_INACTIVE */
    uint32_t size;   /* 17 or 33 */
    uint64_t generation;
} vcl_lut3d_state;

/* Incremental parser state for the asynchronous z63.file service. The host
 * may also drive it directly; vcl_lut3d_parse_stream() is the synchronous
 * wrapper. Call begin once, feed arbitrary byte chunks, then finish. */
typedef struct {
    vcl_lut3d_state *state;
    uint16_t *table;
    uint32_t target;
    uint32_t size;
    uint32_t target_grid;
    uint32_t total;
    uint32_t entries;
    uint32_t bytes;
    uint32_t line_len;
    char line[VCL_LUT3D_LINE_MAX];
    int seen_size;
    int seen_dmin;
    int seen_dmax;
    int seen_range;
    int seen_title;
    int started;
    int failed;
    int limited;
    int finished;
    int error;
} vcl_lut3d_parser;

void vcl_lut3d_init(vcl_lut3d_state *st);
void vcl_lut3d_clear(vcl_lut3d_state *st);
int vcl_lut3d_active(const vcl_lut3d_state *st);
uint32_t vcl_lut3d_size(const vcl_lut3d_state *st);
uint64_t vcl_lut3d_generation(const vcl_lut3d_state *st);

void vcl_lut3d_parse_begin(vcl_lut3d_parser *parser, vcl_lut3d_state *st);
/* Returns 0 while valid or a negative VCL_LUT3D_ERR_* code. */
int vcl_lut3d_parse_feed(vcl_lut3d_parser *parser, const uint8_t *data,
                         uint32_t bytes);
/* Validates completion and publishes the parsed grid. */
int vcl_lut3d_parse_finish(vcl_lut3d_parser *parser, uint32_t *out_size);

/* Streams a .cube file from a caller-provided reader (z63.file READ in the
 * real port) into the working buffer. Accepts 17/33/65 grids; 65 is sampled
 * down to 33 on the fly. Returns 0, or VCL_LUT3D_ERR_*. */
int vcl_lut3d_parse_stream(vcl_lut3d_state *st, vcl_lut3d_read_fn read,
                           void *ctx, uint32_t *out_size);

/* Normalized full-scale RGB in/out (0..65535), tetrahedral interpolation.
 * Returns 1 when applied. */
int vcl_lut3d_sample_q16(const vcl_lut3d_state *st, uint16_t r, uint16_t g,
                         uint16_t b, uint16_t out[3]);
/* Blend the LUT result with identity RGB using a strength percentage. */
int vcl_lut3d_sample_mix_q16(const vcl_lut3d_state *st, uint16_t r, uint16_t g,
                             uint16_t b, uint32_t strength, uint16_t out[3]);
/* Full-range RGB16 in the cube's input space, before any 1D burn or View Assist.
 * Hold the grid fixed and reserve a separate scratch span for both consumers. */
typedef struct {
    const uint16_t *monitor;
    const uint16_t *record;
} vcl_lut3d_outputs;

int vcl_lut3d_render_rgb16(const vcl_lut3d_state *st, uint64_t generation,
                           uint32_t route, uint32_t strength,
                           const uint16_t *src, uint32_t pixels,
                           uint16_t *scratch, uint32_t capacity_pixels,
                           vcl_lut3d_outputs *out);
/* Resample the active LUT along the neutral axis to a 229-point Q15 curve. */
int vcl_lut3d_resample_curve229_q15(const vcl_lut3d_state *st, uint32_t strength,
                                    const uint16_t base[229],
                                    uint16_t out[229]);

/* LUT path policy: only files directly inside the active Log's LUTS folder. */
const char *vcl_lut3d_log_prefix(uint32_t log_type);
int vcl_lut3d_path_valid(const char *path);

#endif
