#ifndef M6GA_GYRO_CLIP_WRITER_H
#define M6GA_GYRO_CLIP_WRITER_H

/* The GRAW2 writer submits a single asynchronous request per step. */

#include <stddef.h>
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "gyro_sidecar_policy.h"

#define GYRO_WRITER_POLL_MS 66u
#define GYRO_WRITER_RETRY_MS 250u
#define GYRO_WRITER_BUSY_MS 20u
#define GYRO_WRITER_BUSY_TRIES 50u

#define GYRO_PACKET_BATCH (FX_Z63_GYRO_MAX_PACKETS * FX_Z63_GYRO_PACKET_BYTES)
_Static_assert(GYRO_PACKET_BATCH <= FX_Z63_GYRO_WRITE_BYTES, "packet batch size");

typedef struct {
    char magic[8];
    FxZ63GyroClipMeta meta;
    FxZ63GyroClipTiming timing;
} GyroRawHeader;
_Static_assert(sizeof(GyroRawHeader) == 144u, "raw file header");

typedef struct {
    gyro_sidecar_clip_results results;
    uint64_t retry_at;
    uint32_t step;
    uint32_t clip;
    uint32_t in_flight;
    uint32_t busy_tries;
    uint32_t rename_tries;
    uint32_t prewritten;
    uint32_t legacy_poll;
    uint32_t ending;
    uint64_t start_ticks;
    uint32_t clip_samples;
    uint32_t clip_tick_hz;
    uint32_t clip_dropped;
    uint32_t fd;
    GyroRawHeader binary;
    uint32_t csv_pass;
    uint32_t failed;
    uint32_t rows;
    uint32_t pending_rows;
    uint32_t clips_done;
    uint32_t last_error;
    uint32_t clips_seen;
    uint32_t paths_seen;
    char path[GYRO_SIDECAR_PATH_MAX];
    char temp[GYRO_SIDECAR_PATH_MAX];
    uint8_t batch[GYRO_PACKET_BATCH];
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
