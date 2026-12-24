/* "camera.af.subjects" version 1: what the camera's subject detection has found, read only.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * The Port reads the firmware's subject table and the ring of small tracking images, checks every address before it
 * reads it, and copies plain values. It changes nothing and does not influence the autofocus. Nothing goes on between
 * two calls, so stopping needs no work. It does not know who a person is; it keeps nothing and writes nothing.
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
    SUBJECTS_AREA,               /* SubjectsArea. Copies the brightness (one byte per pixel) of a rectangle of a tracking
                                    image; reply: SubjectsImage. FX_EMPTY: no image, or not the wanted frame any more;
                                    FX_BOUNDS: the rectangle leaves the image or does not fit the buffer */
    SUBJECTS_ENTRY               /* no data. Reply: SubjectsEntry, the newest image's description as the firmware has it,
                                    to find out what its fields mean. FX_EMPTY: none */
};
#define SUBJECTS_MAX 26u
#define SUBJECT_CLASSES 14u      /* 0 face, 2 head; the others are numbered as in the firmware */
typedef struct { uint64_t address; uint32_t bytes, reserved; } SubjectsBuffer;
typedef struct { int16_t x, y, w, h; uint32_t source; } SubjectPart;     /* x, y: centre, in pixels of the tracking image */
typedef struct {
    uint64_t birth;              /* when the camera took this place for a new subject, in its own time. The camera uses a
                                    number again for somebody else; (id, birth) belongs to one subject only */
    uint32_t number;             /* place in the camera's table */
    int32_t id;                  /* the camera's own number of this subject */
    uint32_t role, kind, blocked;
    uint32_t parts;              /* bit c: part[c] is there */
    SubjectPart part[SUBJECT_CLASSES];
} Subject;
typedef struct {
    uint32_t frame;              /* number of the newest complete tracking image */
    uint32_t total;              /* the count the camera keeps */
    uint32_t written;            /* subjects in the buffer */
    uint32_t af_request, af_mode;          /* the last request to the autofocus */
    int32_t af_id;                         /* the subject the autofocus follows now, -1: none */
    uint32_t af_ready;
    int32_t width, height;       /* of the tracking image; 0: no image */
    uint32_t reserved;
} SubjectsLook;
typedef struct {
    uint64_t address;
    uint32_t bytes;
    uint32_t frame;              /* 0: the newest complete image, else this one */
    int32_t x, y, w, h;          /* left, top, size: inside the image */
    uint32_t step;               /* 1..8: the mean of step * step pixels becomes one; w and h are multiples of it.
                                    Needs (w / step) * (h / step) bytes, rows without gaps */
    uint32_t reserved;
} SubjectsArea;
typedef struct {
    uint32_t frame;
    int32_t width, height;       /* of the whole tracking image */
    uint32_t bytes;              /* written */
    uint32_t torn;               /* 1: the camera wrote a new image into the place during the copy */
    uint32_t reserved;
} SubjectsImage;
typedef struct {
    uint32_t frame, words;
    uint32_t raw[104];
} SubjectsEntry;
_Static_assert(sizeof(SubjectsBuffer) == 16u && sizeof(SubjectPart) == 12u && sizeof(Subject) == 200u, "camera.af.subjects v1");
_Static_assert(sizeof(SubjectsLook) == 40u && sizeof(SubjectsArea) == 40u && sizeof(SubjectsImage) == 24u &&
               sizeof(SubjectsEntry) == 424u, "camera.af.subjects v1 replies");
#endif
