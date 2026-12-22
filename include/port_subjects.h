/* "camera.af.subjects" version 1: what the camera's subject detection has found, read only.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The Port reads the firmware's subject table and the ring of small tracking images, checks every address before it
 * reads it, and copies plain values. It changes nothing and does not influence the autofocus. Nothing goes on between
 * two calls, so stopping needs no work.
 *
 * All messages are little endian; `address` is a buffer inside the calling module, never an address of the camera.
 * Reserved fields are zero. */
#ifndef PORT_SUBJECTS_H
#define PORT_SUBJECTS_H
#include <stdint.h>
#define SUBJECTS_NAME "camera.af.subjects"
#define SUBJECTS_VERSION 1u
enum {
    SUBJECTS_LOOK = 1u,          /* SubjectsBuffer. Fills the buffer with up to bytes / sizeof(Subject) subjects; reply:
                                    SubjectsLook. FX_EMPTY: the camera has no table now; FX_BOUNDS: bytes < one Subject */
    SUBJECTS_IMAGE               /* SubjectsBuffer. Copies the newest complete tracking image; reply: SubjectsImage.
                                    FX_EMPTY: none; FX_BOUNDS: the buffer is too small, `bytes` of the reply says how
                                    much is needed */
};
#define SUBJECTS_MAX 26u
#define SUBJECT_CLASSES 14u      /* 0 face, 2 head; the others are numbered as in the firmware */
typedef struct { uint64_t address; uint32_t bytes, reserved; } SubjectsBuffer;
typedef struct { int16_t x, y, w, h; uint32_t source; } SubjectPart;     /* x, y: centre, in pixels of the tracking image */
typedef struct {
    uint32_t number;             /* place in the camera's table */
    int32_t id;                  /* the camera's own number of this subject */
    uint32_t role, kind, blocked;
    uint32_t parts;              /* bit c: part[c] is there */
    SubjectPart part[SUBJECT_CLASSES];
} Subject;
typedef struct {
    uint32_t frame;              /* number of the newest frame */
    uint32_t total;              /* the count the camera keeps */
    uint32_t written;            /* subjects in the buffer */
    uint32_t af_request, af_mode, af_id, af_ready;       /* the subject the autofocus was asked for */
    uint32_t reserved;
} SubjectsLook;
typedef struct {
    uint32_t frame;
    int32_t width, height;
    uint32_t bytes;              /* width * height * 3 */
    uint32_t torn;               /* 1: the camera wrote a new image into the place during the copy */
    uint32_t words;              /* valid words below */
    uint32_t raw[104];           /* the ring's entry as the firmware has it, to find out what its fields mean */
} SubjectsImage;
_Static_assert(sizeof(SubjectsBuffer) == 16u && sizeof(SubjectPart) == 12u && sizeof(Subject) == 192u, "camera.af.subjects v1");
_Static_assert(sizeof(SubjectsLook) == 32u && sizeof(SubjectsImage) == 440u, "camera.af.subjects v1 replies");
#endif
