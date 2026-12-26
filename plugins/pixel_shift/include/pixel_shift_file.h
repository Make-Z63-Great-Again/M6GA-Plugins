#ifndef M6GA_PIXEL_SHIFT_FILE_H
#define M6GA_PIXEL_SHIFT_FILE_H

#include <stdint.h>
#include "nefx_merge_core.h"
#include "pixel_shift_policy.h"

typedef struct {
    void *ctx;
    int (*open_write)(void *ctx, const char *path);
    int (*write)(void *ctx, int fd, const uint8_t *bytes, uint32_t length);
    int (*close)(void *ctx, int fd);
    int (*exists)(void *ctx, const char *path);
    int (*rename_path)(void *ctx, const char *from, const char *to);
    int (*remove_path)(void *ctx, const char *path);
} FxPixelNefxFileOps;

typedef struct {
    const FxPixelNefxFileOps *ops;
    char final_path[PXS_PATH_BYTES];
    char temp_path[PXS_PATH_BYTES + 8u];
    uint32_t frame_count, channels, state;
    int fd;
    uint64_t payload_bytes, written;
} FxPixelNefxFileSink;

int fx_pixel_nefx_file_sink_prepare(FxPixelNefxFileSink *sink,
                                    const FxPixelNefxFileOps *ops,
                                    const char *final_path,
                                    uint32_t frame_count);
void fx_pixel_nefx_file_sink_bind(FxPixelNefxFileSink *sink, nefx_sink *out);

#endif
