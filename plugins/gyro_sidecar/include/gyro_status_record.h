#ifndef M6GA_GYRO_STATUS_RECORD_H
#define M6GA_GYRO_STATUS_RECORD_H

/*
 * A small text file on the card that says what the recorder saw and did since
 * the camera started: FENESTRA\GYROSTAT.TXT. It is written once when the plugin
 * runs and again after each recording, never while the camera records. A Port
 * that has no FX_Z63_GYRO_TRACE gets no file.
 */

#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"
#include "gyro_clip_writer.h"

#define GYRO_RECORD_PATH "A:\\FENESTRA\\GYROSTAT.TXT"
#define GYRO_RECORD_TEXT_MAX 3072u
#define GYRO_RECORD_POLL_MS 1000u
#define GYRO_RECORD_TRIES 3u

typedef struct {
    uint64_t retry_at;
    uint32_t step;
    uint32_t off;            /* the Port cannot answer, or the card refuses */
    uint32_t written;        /* the file holds revision and clips below */
    uint32_t revision;
    uint32_t clips;
    uint32_t new_revision;
    uint32_t new_clips;
    uint32_t fd;
    uint32_t bad;
    uint32_t failures;
    uint32_t busy_tries;
    uint32_t length;
    uint32_t sent;
    uint32_t sending;
    char text[GYRO_RECORD_TEXT_MAX];
} GyroStatusRecord;

void gyro_record_reset(GyroStatusRecord *r);
/* 1 while the file is being written. */
int gyro_record_busy(const GyroStatusRecord *r);
/* The Port closed the file, or will: forget the one being written. */
void gyro_record_abandon(GyroStatusRecord *r);
/* Submits the next request. 1 when one was submitted, 0 when nothing is due.
 * Only call it while no recording is being written to the card. */
int gyro_record_submit(GyroStatusRecord *r, FxSdkClient *client,
                       const FxServiceModule *api, uint64_t binding);
void gyro_record_reply(GyroStatusRecord *r, const FxServiceModule *api,
                       const GyroClipWriter *writer, const FxServiceReply *reply);
/* The text for one state. Whole lines only; returns its length. */
uint32_t gyro_record_format(char *out, uint32_t cap, const FxZ63GyroTrace *trace,
                            const GyroClipWriter *writer);

#endif
