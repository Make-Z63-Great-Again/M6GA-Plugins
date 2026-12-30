#ifndef NP3_PARSE_H
#define NP3_PARSE_H

#include <stdint.h>

#define NP3_MAX_BYTES 1024u
#define NP3_UNSET 127      /* Wire 0xff, also used for absent 0300 fields. */
#define NP3_HUE_UNSET 65535u
#define NP3_DETAIL_RAW_ZERO (-128) /* Wire 0x00, meaning unspecified. Neutral is 0x80. */

typedef struct {
    uint16_t hue; /* Degrees 0..359 or NP3_HUE_UNSET. */
    int8_t chroma, brightness;
} Np3Grade;

typedef struct {
    char name[21];
    uint32_t version;      /* 0x0300 or 0x0310 */
    uint32_t curve_offset; /* File offset of tag 2 payload; samples start at +64. */
    uint16_t curve[257];   /* Host order, 0..32767. */
    /* Quarter steps, NP3_DETAIL_RAW_ZERO or NP3_UNSET. */
    int8_t sharpen_q4, clarity_q4, mid_sharpen_q4;
    /* Signed -100..100, except grading chroma and blending 0..100. */
    int8_t saturation;
    int8_t mixer[8][3]; /* R, orange, Y, G, cyan, B, purple, M x hue/chroma/brightness */
    Np3Grade grading[3]; /* Highlights, midtones, shadows. */
    int8_t blending, balance;
} Np3Recipe;

/* Complete recipes with a custom curve only. Input and output must not overlap.
 * Returns 1 on success, 0 with out unchanged on any error. */
int np3_parse(const uint8_t *data, uint32_t bytes, Np3Recipe *out);

#endif
