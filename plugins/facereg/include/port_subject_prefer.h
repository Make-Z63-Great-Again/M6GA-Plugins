/* "camera.af.prefer" version 1: ask the autofocus to follow one subject it has already found.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The camera chooses a subject by itself when several are in the picture. A module names one of the camera's subjects
 * (id and birth from "camera.af.subjects"), and while that subject is there, the camera's own choice is replaced by
 * it. The Port changes nothing but the autofocus' private copy of one request, for each request anew; the camera's
 * settings and the original of the request are never touched.
 *
 * The camera's own behaviour stays as it is in every other case: the wish is older than its lease; the subject is
 * gone, is not one the camera would follow itself, or its number belongs to somebody else now; the user chose a
 * subject, a point or 3D-tracking; the camera looks for animals or vehicles; the camera is focusing on somebody at
 * that moment. With PREFER_CLEAR, and when the module stops, faults or closes the binding, the wish is gone.
 *
 * All messages are little endian, without pointers; reserved fields are zero. */
#ifndef PORT_SUBJECT_PREFER_H
#define PORT_SUBJECT_PREFER_H
#include <stdint.h>
#define PREFER_NAME "camera.af.prefer"
#define PREFER_VERSION 1u
#define PREFER_LEASE_MAX 3000u
enum {
    PREFER_STATUS = 1u,          /* no data. Reply: PreferStatus */
    PREFER_SET,                  /* PreferSubject. Reply: PreferStatus. FX_ARGUMENT; FX_STATE: not installed, see `reason` */
    PREFER_CLEAR                 /* no data. Reply: PreferStatus */
};
enum { PREFER_READY = 0u,
       PREFER_TAKEN,             /* the place holds neither the camera's instruction nor the Port's */
       PREFER_FAILED };
/* what happened to the last request while a wish was there */
enum { PREFER_NONE = 0u,         /* no request yet */
       PREFER_DONE,              /* the wished subject was asked for */
       PREFER_ALREADY,           /* the camera follows it by itself */
       PREFER_USERS_CHOICE,      /* the user chose; the camera's way until that subject is gone */
       PREFER_FOCUSING,          /* the camera focuses on somebody else and is not disturbed */
       PREFER_GONE,              /* the subject is not there, or its number belongs to somebody else */
       PREFER_NOT_OFFERED,       /* the camera itself would not follow it now, for example outside the AF area */
       PREFER_NOT_PEOPLE,        /* detection is off or looks for something else */
       PREFER_OTHER_MODE,        /* a kind of request this service does not touch */
       PREFER_OLD };             /* the lease ran out */
typedef struct {
    uint64_t birth;
    int32_t id;
    uint32_t lease_ms;           /* 1..PREFER_LEASE_MAX: say it again before that time is over */
} PreferSubject;
typedef struct {
    uint64_t birth;              /* the wish; 0: none */
    int32_t id;                  /* -1: none */
    uint32_t reason;             /* PREFER_READY.. */
    uint32_t requests;           /* requests to the autofocus since the start; does not count on while it rests */
    uint32_t changed;            /* of these with the wished subject put in */
    uint32_t last;               /* PREFER_NONE.. */
    uint32_t mode;               /* the camera's own request at that time, as the firmware numbers it */
} PreferStatus;
_Static_assert(sizeof(PreferSubject) == 16u && sizeof(PreferStatus) == 32u, "camera.af.prefer v1");
#endif
