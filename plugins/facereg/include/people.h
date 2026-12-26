/* Registered people, and whether a subject of the camera is one of them. No camera, no card, no menu in here.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef PEOPLE_H
#define PEOPLE_H
#include "face_model.h"

enum { PEOPLE_MAX = 4u, PRINTS_MAX = 5u, PRINTS_MIN = 3u, TRACKS_MAX = 26u,
       LOOKS_KEPT = 6u, LOOKS_NEEDED = 4u };               /* a verdict is the mean of 4 to 6 looks */

/* Anti-jitter hysteresis and short-term occlusion retention (RAM policy only; FACES.DAT stays unchanged). */
enum {
    SWITCH_STREAK_NEEDED = 3u,                             /* consecutive frames a challenger must lead to switch */
    SWITCH_MARGIN = 50,                                    /* extra mean score required over current locked target */
    HOLD_SCORE_MIN = (FACE_SAME + FACE_OTHER) / 2 - 20,    /* 750: lower hold threshold for an already locked target */
    RECONNECT_MS = 3500u                                   /* keep locked identity through brief occlusion/turn-away */
};

/* FACEREG.CFG: backward compatible with legacy 4-byte ASCII format, writes checksummed 12-byte record. */
enum {
    FACEREG_CFG_LEGACY_MIN = 4u,
    FACEREG_CFG_BYTES = 12u,
    FACEREG_DBG_OFF = 0u,
    FACEREG_DBG_SCORE = 1u,
    FACEREG_DBG_BOX = 2u,
    FACEREG_DBG_BOTH = 3u
};

typedef struct {
    uint32_t priority;
    uint32_t who;
    uint32_t samples;
    uint32_t debug_mode;
    uint32_t is_legacy;
} FaceregConfig;

uint16_t facereg_cfg_crc16(const uint8_t *data, uint32_t len);
uint32_t facereg_cfg_encode(const FaceregConfig *cfg, char out[FACEREG_CFG_BYTES]);
int facereg_cfg_decode(const char *data, uint32_t len, uint32_t samples_max, FaceregConfig *out);

typedef struct { uint32_t prints; FacePrint print[PRINTS_MAX]; } Person;      /* prints 0: free */
/* the file FACES.DAT as it is on the card (unchanged format) */
typedef struct { char magic[4]; uint32_t version, model, bytes, crc, reserved[3]; Person person[PEOPLE_MAX]; } People;
void people_seal(People *p);
int people_valid(const People *p, uint32_t bytes);
uint32_t people_count(const People *p);
int32_t person_score(const Person *p, const FacePrint *f);                    /* the best of a person's prints */
/* A look to register: 1 kept, 0 nothing new, -1 does not belong to the others. */
int person_add(Person *p, const FacePrint *f);

typedef struct {
    uint64_t birth;                                        /* 0: free */
    int32_t id;
    uint32_t looks, next_ms, seen, seen_ms, who;                    /* who: 0 nobody, else person + 1 */
    int16_t score[PEOPLE_MAX][LOOKS_KEPT];
} Track;
Track *track_find(Track *t, int32_t id, uint64_t birth);                      /* also a new one; 0: no room */
uint32_t track_clear_reused(Track *t, int32_t id, uint64_t birth);            /* drops stale tracks reusing id */
void track_add(Track *t, const People *p, const FacePrint *f);
int32_t track_mean(const Track *t, uint32_t person);                          /* -1000 without a look */
/* Decides for all tracks; one person is at most one track. */
void tracks_judge(Track *t, const People *p);
enum { TRACK_NEW = 0u, TRACK_NOBODY, TRACK_UNSURE, TRACK_KNOWN };
uint32_t track_state(const Track *t, const People *p);

/* Hysteresis target lock for wish.id with brief occlusion/birth reconnect and ID-reuse guard. */
typedef struct {
    uint64_t lock_birth;
    int32_t lock_id;
    uint32_t lock_who;
    uint32_t lock_seen_ms;
    int32_t lock_score;
    uint32_t lock_occluded;
    uint32_t id_reused;
    uint64_t cand_birth;
    int32_t cand_id;
    uint32_t cand_streak;
} TargetLock;

void target_lock_reset(TargetLock *lock);
const Track *target_lock_update(TargetLock *lock, const Track *tracks, const People *p, uint32_t who_filter, uint32_t now);

/* Lightweight 4-corner L-bracket geometry helper (zero overdraw, max 8 rects). */
enum { FACEREG_CORNER_RECTS = 8u };
typedef struct { uint16_t x, y, w, h; } FaceregRect;
uint32_t facereg_corner_brackets(int32_t cx, int32_t cy, int32_t bw, int32_t bh,
                                 int32_t img_w, int32_t img_h,
                                 uint16_t view_x, uint16_t view_y, uint16_t view_w, uint16_t view_h,
                                 FaceregRect out[FACEREG_CORNER_RECTS]);
#endif
