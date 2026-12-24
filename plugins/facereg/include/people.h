/* Registered people, and whether a subject of the camera is one of them. No camera, no card, no menu in here.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#ifndef PEOPLE_H
#define PEOPLE_H
#include "face_model.h"

enum { PEOPLE_MAX = 4u, PRINTS_MAX = 5u, PRINTS_MIN = 3u, TRACKS_MAX = 26u,
       LOOKS_KEPT = 6u, LOOKS_NEEDED = 4u };               /* a verdict is the mean of 4 to 6 looks */

typedef struct { uint32_t prints; FacePrint print[PRINTS_MAX]; } Person;      /* prints 0: free */
/* the file FACES.DAT as it is on the card */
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
void track_add(Track *t, const People *p, const FacePrint *f);
int32_t track_mean(const Track *t, uint32_t person);                          /* -1000 without a look */
/* Decides for all tracks; one person is at most one track. */
void tracks_judge(Track *t, const People *p);
enum { TRACK_NEW = 0u, TRACK_NOBODY, TRACK_UNSURE, TRACK_KNOWN };
uint32_t track_state(const Track *t, const People *p);
#endif
