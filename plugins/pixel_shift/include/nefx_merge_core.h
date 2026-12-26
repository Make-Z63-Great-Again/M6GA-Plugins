#ifndef NEFX_MERGE_CORE_H
#define NEFX_MERGE_CORE_H

#include <limits.h>
#include <stddef.h>
#include <stdint.h>

#if CHAR_BIT != 8
#error "NEFX merge requires 8-bit bytes"
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define NEFX_MAX_FRAMES 32u
#define NEFX_SPAN_SAMPLES 4096u
#define NEFX_WORKSPACE_LIMIT_BYTES (8ul * 1024ul * 1024ul)

typedef enum {
    NEFX_OK = 0,
    NEFX_INVALID_ARGUMENT,
    NEFX_UNSUPPORTED_FORMAT,
    NEFX_UNSUPPORTED_SHIFT,
    NEFX_NO_COMMON_AREA,
    NEFX_SIZE_OVERFLOW,
    NEFX_CANCELLED,
    NEFX_BEGIN_FAILED,
    NEFX_READ_FAILED,
    NEFX_SAMPLE_OUT_OF_RANGE,
    NEFX_STAGE_FAILED,
    NEFX_COMMIT_FAILED,
    NEFX_INCOMPLETE_COLOR
} nefx_status;

/* Pattern at source (0,0), in row-major order over one 2x2 CFA cell. */
typedef enum {
    NEFX_RGGB = 0, NEFX_GRBG, NEFX_GBRG, NEFX_BGGR
} nefx_cfa;

typedef enum {
    /* Bayer output: shifts must be even on both axes, so every frame
       contributes the same CFA site at each pixel. */
    NEFX_LAYOUT_BAYER = 0,
    /* RGB output: caller supplies integer shifts (including odd shifts).
       Each 2x2 phase must occur equally often. Average R, G, B independently
       and combine both green site types without interpolation. */
    NEFX_LAYOUT_RGB,
    /* Measured shifts in half-pixel units. Each 4x4 phase modulo the
       Bayer cell must occur equally often. No inferred shot order. */
    NEFX_LAYOUT_RGB_2X
} nefx_layout;

typedef struct { int32_t dx, dy; } nefx_shift;

typedef struct {
    uint32_t width, height;
    uint32_t frame_count;
    uint32_t sample_bits; /* All frames are identical 14- or 16-bit unsigned samples. */
    nefx_cfa cfa;
    /* Source position in frame i = (reference position + shift[i]) / scale.
       scale = 2 for RGB_2X, 1 otherwise. Only integral sites contribute.
       Frame 0 is the reference and must have zero shift. */
    nefx_shift shift[NEFX_MAX_FRAMES];
    nefx_layout layout;  /* Zero-initialization selects Bayer output. */
} nefx_job;

typedef struct {
    uint32_t ref_x, ref_y;  /* Common crop origin in output-grid units. */
    uint32_t width, height;
    uint32_t sample_bits;
    nefx_cfa cfa;         /* Input CFA; also the output CFA in Bayer mode. */
    nefx_layout layout;   /* Row-major LE words, no row padding or header. */
    uint32_t channels;    /* 1 for Bayer; 3 for interleaved R, G, B. */
    uint64_t byte_count;
} nefx_output;

/* Caller provides scratch (automatic, static, or heap storage) for each call.
   No library allocations. The I/O span is reused for input and output. */
typedef struct {
    uint32_t sum[3u][NEFX_SPAN_SAMPLES];
    uint8_t bytes[6u * NEFX_SPAN_SAMPLES];
} nefx_workspace;

typedef struct {
    void *ctx;
    /* 0 = fully filled; nonzero = read error. Writes exactly 2*samples bytes.
       Coordinates are in this source frame; row stride, decoding, and file
       access belong to caller. 14-bit data is right-aligned in 16-bit LE
       words (upper 2 bits must be zero). Only the common crop is read.
       Read calls are interleaved across frames, in forward raster order
       within each frame. This pointer is valid only for this call. */
    int (*read_span)(void *ctx, uint32_t frame, uint32_t row, uint32_t x,
                     uint32_t samples, uint8_t *bytes);
    /* Optional. Validate unused trailing rows before any output is published. */
    int (*finish)(void *ctx);
} nefx_source;

typedef struct {
    void *ctx;
    /* Transaction contract: 0 = success. begin creates only private staging.
       stage receives sequential, disjoint output-relative spans in raster
       order. Each span has pixels*channels*2 bytes. Consume/copy bytes
       synchronously, with no public visibility.
       The output pointer in begin and bytes pointer in stage are valid
       only during that callback. Commit publishes the full result atomically
       on 0; on nonzero it must leave the previously published result unchanged
       and staging abortable. abort must be safe after a failed/partial begin,
       discard private staging, and never alter the prior published result.
       Exactly one abort follows any begun attempt that does not commit; no
       abort follows successful commit. The core cannot enforce sink atomicity. */
    int (*begin)(void *ctx, const nefx_output *output);
    int (*stage)(void *ctx, uint32_t row, uint32_t x, uint32_t pixels,
                 const uint8_t *bytes);
    int (*commit)(void *ctx);
    void (*abort)(void *ctx);
} nefx_sink;

typedef enum {
    NEFX_PROGRESS_STAGING = 0, NEFX_PROGRESS_COMMITTED
} nefx_progress_phase;

typedef struct {
    void *ctx;
    /* Nonzero requests cancellation. Polled before begin, before each source
       span and sink stage, and immediately before commit. Commit cannot be
       interrupted after the last poll. Blocked callbacks are not preempted. */
    int (*cancelled)(void *ctx);
    /* Reports staged pixels (not bytes), starting at zero after begin. Staging
       can reach total before failure or cancellation; only COMMITTED means
       publication succeeded. Optional. */
    void (*progress)(void *ctx, nefx_progress_phase phase,
                     uint64_t staged, uint64_t total);
} nefx_observer;

/* Pure preflight. output is filled only on success. */
nefx_status nefx_merge_plan(const nefx_job *job, nefx_output *output);

/* Same-exposure, same-CFA, same-dimension input. Arithmetic mean of registered
   samples per output channel with round-half-up, output at the original
   bit depth in LE words. A single Bayer plane or interleaved RGB is returned
   on the requested grid. RGB uses direct CFA samples.
   This does not decode/encode NEF, register frames, demosaic, interpolate,
   or perform outlier rejection. Caller owns all
   pointers for duration; don't alias scratch with inputs/callback objects or
   mutate descriptors/scratch in callbacks, except through read_span bytes. */
nefx_status nefx_merge_run(const nefx_job *job, const nefx_source *source,
                          const nefx_sink *sink, const nefx_observer *observer,
                          nefx_workspace *workspace);

#ifdef __cplusplus
}
#endif

#endif
