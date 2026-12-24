#ifndef M6GA_GYRO_CLIP_WRITER_H
#define M6GA_GYRO_CLIP_WRITER_H

/*
 * Writes one Gyroflow .gcsv file next to each finished recording. Every step is
 * one copied request to camera.motion.gyro; the module submits it and hands the
 * reply back, so nothing here waits.
 *
 * The Port keeps recordings apart, so a file can be written while the next
 * recording runs. It needs the clip requests of camera.motion.gyro; an older
 * Port refuses them and no file is written.
 */

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "gyro_sidecar_policy.h"

#define GYRO_WRITER_READ_SAMPLES 48u
#define GYRO_WRITER_POLL_MS 200u
#define GYRO_WRITER_RETRY_MS 250u
#define GYRO_WRITER_BUSY_MS 20u
#define GYRO_WRITER_BUSY_TRIES 50u
#define GYRO_WRITER_LATE_MS 1000u
#define GYRO_WRITER_LATE_TRIES 5u
#define GYRO_WRITER_LATE_MAX 4u

#define GYRO_WRITER_HISTORY 4u
#define GYRO_WRITER_NOTE_PATH 60u

/* What became of one recording. */
typedef struct {
    gyro_sidecar_clip_results results;
    uint32_t samples;
    uint32_t dropped;
    uint32_t rows;
    uint32_t span_ms;    /* from the first to the last sample written */
    char path[GYRO_WRITER_NOTE_PATH];
} GyroClipNote;

/* A finished file that could not get its name yet. */
typedef struct {
    uint32_t tries;             /* 0 = unused */
    uint32_t number;            /* of the recording, as in history */
    char path[GYRO_SIDECAR_PATH_MAX];
    char temp[GYRO_SIDECAR_PATH_MAX];
} GyroLateName;

typedef struct {
    gyro_sidecar_clip_results results;
    uint64_t retry_at;
    uint32_t step;
    uint32_t clip;
    uint32_t in_flight;
    uint32_t busy_tries;
    uint32_t ending;
    uint64_t start_ticks;
    uint32_t next_sample;
    uint32_t sample_count;
    uint32_t fd;
    uint32_t failed;
    uint32_t rows;
    uint32_t pending_rows;
    uint32_t batch_bytes;
    uint32_t clips_done;
    uint32_t last_error;
    uint32_t clips_seen;
    uint32_t paths_seen;
    uint32_t ended;             /* recordings dealt with, also empty ones */
    uint32_t tick_hz;
    uint64_t last_ticks;        /* of the last row, from the start */
    GyroClipNote note;          /* the one being dealt with */
    GyroClipNote history[GYRO_WRITER_HISTORY]; /* number n (from 0) at n % size */
    GyroLateName late[GYRO_WRITER_LATE_MAX];
    uint64_t late_at;
    uint32_t late_next;         /* the one to try next */
    uint32_t late_done;         /* named after all */
    uint32_t header_length;
    char path[GYRO_SIDECAR_PATH_MAX];
    char temp[GYRO_SIDECAR_PATH_MAX];
    char header[GYRO_SIDECAR_HEADER_MAX];
    FxZ63GyroSampleWire samples[GYRO_WRITER_READ_SAMPLES];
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
/* Close the file and stop. Rows already on the card stay, as a shorter .gcsv;
 * a file without rows is removed. Go on submitting until it is no longer busy.
 * reply_lost: the reply to the request in flight will never come. */
void gyro_writer_finish(GyroClipWriter *w, int reply_lost);
/* Write files again. One that is being closed is still closed first. */
void gyro_writer_start(GyroClipWriter *w);

#endif
