#ifndef M6GA_PIXEL_SHIFT_POLICY_H
#define M6GA_PIXEL_SHIFT_POLICY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pure Pixel-shift sequencing and metadata policy extracted from Fenestra.
 * No SDK headers, firmware addresses, card I/O, atoms, or route assembly live
 * here. The adapter supplies authorization/busy state and executes accepted
 * plans through Port services.
 */

#define PXS_BINDING               "camera.photo.pixel_shift"
#define PXS_GATE_ID               "pixel_shift_merge"
#define PXS_MAX_FRAMES            32u
#define PXS_PATH_BYTES            128u
#define PXS_GROUP_DEFAULT         4u
#define PXS_NEFX_HEADER_BYTES     64u
#define PXS_NEFX_MAGIC            "FNX1"
#define PXS_NEFX_VERSION          1u
#define PXS_NEFX_SUFFIX           "_MERGED.FNX1"
#define PXS_NEFX_TEMP_SUFFIX      ".TMP"

enum {
    PXS_MERGE_IDLE = 0u,
    PXS_MERGE_RUNNING,
    PXS_MERGE_DONE,
    PXS_MERGE_FAILED,
    PXS_MERGE_CANCELLED
};

typedef enum {
    PXS_RUN_OK = 0,
    PXS_RUN_STATE,
    PXS_RUN_CAPABILITY
} pxs_run_result;

typedef struct {
    char path[PXS_PATH_BYTES];
    uint64_t bytes;
    uint32_t scan_index;
} pxs_frame;

int pxs_allowed(int master_on, int gate_allowed);
int pxs_editable(int master_on, int gate_allowed, int busy);

int pxs_supported_group(uint32_t group_size);
uint32_t pxs_effective_group(uint32_t stored_size);
uint32_t pxs_next_group(uint32_t stored_size);
/* Returns 4/8/16/32 for firmware preferences 0..3, otherwise 0 (no change). */
uint32_t pxs_preferred_group(uint32_t firmware_preference);
uint32_t pxs_selected_count(uint32_t mask);

int pxs_cycle_group(uint32_t stored_size, int editable,
                    uint32_t *next_size, uint32_t *next_mask);
int pxs_toggle_frame(uint32_t mask, uint32_t index, uint32_t frame_count,
                     int editable, uint32_t *next_mask);
int pxs_clear_frames(int editable, uint32_t *next_mask);
int pxs_group_valid(int allowed, uint32_t stored_size, uint32_t mask,
                    uint32_t frame_count, uint32_t *selected_count);
int pxs_merge_request_valid(int allowed, uint32_t stored_size, uint32_t mask,
                            uint32_t frame_count, uint32_t job_frame_count,
                            uint32_t *selected_count);
pxs_run_result pxs_run_preflight(int allowed, uint32_t stored_size,
                                 uint32_t mask, uint32_t frame_count, int busy,
                                 int runner_present,
                                 uint32_t *selected_count);

uint32_t pxs_merge_state(int result_ok, int result_cancelled);
uint32_t pxs_run_state(int result_ok);
uint32_t pxs_on_complete_state(uint32_t status, int busy,
                               uint32_t current_state);
uint32_t pxs_reset_state(int busy, uint32_t current_state);
int pxs_progress_total(uint32_t width, uint32_t height, uint32_t *pixels);

int pxs_frame_path_valid(const char *path);
int pxs_is_nef_name(const char *name);
int pxs_output_path(const char *input, char *out, uint32_t capacity);
int pxs_set_frames(pxs_frame *frames, const char *const *paths,
                   const uint64_t *bytes, uint32_t count,
                   uint32_t *frame_count);
int pxs_sort_frames(pxs_frame *frames, uint32_t count);

/* Internal FNX1 header. Layout 0 = Bayer, 1 = RGB, 2 = half-pixel RGB grid. */
typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t frame_count;
    uint32_t sample_bits;
    uint32_t channels;
    uint32_t ref_x;
    uint32_t ref_y;
    uint32_t cfa;
    uint32_t layout;
    uint64_t byte_count;
} pxs_nefx_metadata;

int pxs_nefx_header_encode(const pxs_nefx_metadata *metadata,
                           uint8_t out[PXS_NEFX_HEADER_BYTES]);

/* State 0 = closed, 1 = staging open; the Port owns the real descriptor. */
typedef struct {
    uint32_t state;
    uint32_t channels;
    int fd_valid;
    uint64_t payload_bytes;
    uint64_t written;
} pxs_sink_state;

int pxs_sink_prepare_paths(const char *final_path, uint32_t frame_count,
                           char *final_copy, uint32_t final_capacity,
                           char *temp_path, uint32_t temp_capacity);
int pxs_sink_can_begin(int has_ops, int has_output, uint32_t state);
int pxs_sink_stage_length(const pxs_sink_state *state, int has_ops,
                          int has_bytes, uint32_t pixels,
                          uint32_t *out_length);
int pxs_sink_can_commit(const pxs_sink_state *state, int has_ops,
                        int final_exists);
int pxs_sink_abort_removes_temp(uint32_t state);

#ifdef __cplusplus
}
#endif

#endif
