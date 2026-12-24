/* The comparison of two faces: the part to replace when there is something better.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * A picture of a face with the places of both eyes becomes a print, a row of numbers; two prints give a score. What a
 * print contains is only this file's business. Another model brings its own FACE_MODEL, FACE_BYTES and the two limits;
 * the prints of another model on the card are then refused, and people are registered again.
 *
 * This one is written by hand and has learned nothing: the face is turned and scaled so that the eyes lie on fixed
 * places of a 40 x 48 picture, each point is taken relative to its surroundings (light and exposure drop out), and the
 * directions of the edges are counted in 99 overlapping fields, together with a coarse picture of light and dark.
 * No floating point, no memory of its own. */
#ifndef FACE_MODEL_H
#define FACE_MODEL_H
#include <stdint.h>

enum { FACE_MODEL = 1u,                  /* goes into the file on the card */
       FACE_BYTES = 1272 };              /* 99 fields * 8 directions + 20 * 24 points */
/* A score is -1000..1000. The mean of several looks: at or above FACE_SAME one person, below FACE_OTHER not, between
 * them unsure; and it has to be FACE_AHEAD better than that of anybody else around. Set with drawn faces only, see
 * README; pictures from the camera have to confirm or move them. */
enum { FACE_SAME = 820, FACE_OTHER = 720, FACE_AHEAD = 60 };
enum { FACE_EYES_MIN = 10 * 16 };        /* distance of the eyes a picture needs, in 1/16 pixel */

typedef struct {
    const uint8_t *luma;                 /* one byte per pixel, rows without gaps */
    int32_t width, height;
    int32_t left_x, left_y, right_x, right_y;   /* the eyes, left and right for an upright face, in 1/16 pixel; the
                                                   face may be turned by any angle */
} FacePicture;
typedef struct { int8_t v[FACE_BYTES]; } FacePrint;

enum { FACE_GOOD = 0u, FACE_SMALL,       /* the eyes are too close together */
       FACE_CUT,                         /* too much of it is outside the picture */
       FACE_FLAT };                      /* no contrast: too dark, too bright or out of focus */
uint32_t face_print(const FacePicture *p, FacePrint *out);
int32_t face_score(const FacePrint *a, const FacePrint *b);
#endif
