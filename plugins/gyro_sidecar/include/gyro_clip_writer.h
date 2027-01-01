#ifndef M6GA_GYRO_CLIP_WRITER_H
#define M6GA_GYRO_CLIP_WRITER_H

/*
 * Writes .gvr from its own cursor before the shared .gcsv/.graw pass. Each step is
 * one copied request to camera.motion.gyro; the module submits it and hands the
 * reply back, so nothing here waits.
 *
 * The Port keeps recordings apart, so a file can be written while the next
 * recording runs. It needs the clip requests of camera.motion.gyro; an older
 * Port refuses them and no file is written.
 */

#include <stddef.h>
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "gyro_sidecar_policy.h"

#define GYRO_WRITER_READ_SAMPLES 48u
#define GYRO_WRITER_POLL_MS 200u
#define GYRO_WRITER_RETRY_MS 250u
#define GYRO_WRITER_BUSY_MS 20u
#define GYRO_WRITER_BUSY_TRIES 50u

/* One raw reply also fits a single FILE_WRITE, with no extra framing. */
#define GYRO_MOTION_BATCH (FX_Z63_GYRO_WRITE_BYTES / sizeof(FxZ63GyroMotionWire))
_Static_assert(GYRO_MOTION_BATCH <= FX_Z63_GYRO_MAX_MOTION_SAMPLES, "motion batch size");
#define GYRO_RESULT_BATCH (FX_Z63_GYRO_WRITE_BYTES / sizeof(FxZ63GyroResultWire))
_Static_assert(GYRO_RESULT_BATCH == FX_Z63_GYRO_MAX_RESULTS, "result batch size");
#define GYRO_RAW_BATCH (FX_Z63_GYRO_WRITE_BYTES / sizeof(FxZ63GyroRawWire))
_Static_assert(GYRO_RAW_BATCH <= FX_Z63_GYRO_MAX_RAW_SAMPLES, "raw batch size");

typedef struct {
    char magic[8];
    FxZ63GyroClipMeta meta;
    FxZ63GyroClipTiming timing;
} GyroRawHeader;
_Static_assert(sizeof(GyroRawHeader) == 144u, "raw file header");

typedef struct {
    GyroRawHeader base;
    uint32_t version, stride, rows, overflow;
    uint32_t result_version, result_stride, result_rows, result_lost;
} GyroMotionHeader;
_Static_assert(offsetof(GyroMotionHeader, result_version) == 160u, "motion v1 header");
_Static_assert(sizeof(GyroMotionHeader) == 176u, "motion v2 header");

typedef struct {
    gyro_sidecar_clip_results results;
    uint64_t retry_at;
    uint32_t step;
    uint32_t clip;
    uint32_t in_flight;
    uint32_t busy_tries;
    uint32_t ending;
    uint64_t start_ticks, last_ticks;
    uint32_t clip_samples;
    uint32_t clip_tick_hz;
    uint32_t clip_dropped;
    uint32_t has_meta;
    uint32_t ibis_published;
    uint32_t next_sample;
    uint32_t sample_count;
    uint32_t fd, raw_fd;
    uint32_t raw, raw_pending;
    uint32_t motion, motion_left;
    gyro_packet_stats stats;
    ibis_observer ibis;
    GyroMotionHeader binary;
    char raw_path[GYRO_SIDECAR_PATH_MAX];
    char raw_temp[GYRO_SIDECAR_PATH_MAX];
    uint32_t failed;
    uint32_t rows;
    uint32_t pending_rows;
    uint32_t batch_bytes;
    uint32_t clips_done;
    uint32_t last_error;
    uint32_t clips_seen;
    uint32_t paths_seen;
    uint32_t header_length;
    char path[GYRO_SIDECAR_PATH_MAX];
    char temp[GYRO_SIDECAR_PATH_MAX];
    char header[FX_Z63_GYRO_WRITE_BYTES];
    union {
        FxZ63GyroMotionWire packets[GYRO_MOTION_BATCH];
        FxZ63GyroResultWire outputs[GYRO_RESULT_BATCH];
        FxZ63GyroSampleWire samples[GYRO_WRITER_READ_SAMPLES];
        FxZ63GyroRawWire raw_samples[GYRO_RAW_BATCH];
    };
    uint8_t batch[FX_Z63_GYRO_WRITE_BYTES];
} GyroClipWriter;

void gyro_writer_reset(GyroClipWriter *w);
/* 1 while a clip is being written. */
int gyro_writer_busy(const GyroClipWriter *w);
/* Submits the next request. 1 when one was submitted, 0 when nothing is due. */
int gyro_writer_submit(GyroClipWriter *w, FxSdkClient *client,
                       const FxServiceModule *api, uint64_t binding);
void gyro_writer_reply(GyroClipWriter *w, const FxServiceModule *api,
                       const FxServiceReply *reply);
/* Stop polling, discard unfinished data and release the clip. Keep submitting
 * cleanup requests until the writer is no longer busy.
 * reply_lost: the reply to the request in flight will never come. */
void gyro_writer_finish(GyroClipWriter *w, int reply_lost);
/* Write files again. One that is being closed is still closed first. */
void gyro_writer_start(GyroClipWriter *w);

#endif
