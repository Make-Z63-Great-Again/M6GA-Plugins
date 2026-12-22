#ifndef M6GA_COMPOSE_POLICY_H
#define M6GA_COMPOSE_POLICY_H
/* Where the composition lines go, and what is kept on the card. No camera access. */
#include <stdint.h>

enum {
    COMPOSE_FRAME_OFF = 0u,
    COMPOSE_FRAME_239,      /* 2.39:1 */
    COMPOSE_FRAME_185,      /* 1.85:1 */
    COMPOSE_FRAME_4_3,
    COMPOSE_FRAME_1_1,
    COMPOSE_FRAME_9_16,
    COMPOSE_FRAMES
};
enum { COMPOSE_LINE = 2u, COMPOSE_EDGE = 2u, COMPOSE_ARM = 20u, COMPOSE_RECTS = 8u, COMPOSE_RECORD = 16u };
#define COMPOSE_WHITE 0xffffffu
#define COMPOSE_BLACK 0x000000u

typedef struct { uint32_t frame, cross; } ComposeSettings;
typedef struct { uint32_t x, y, w, h; } ComposeArea;
typedef struct { ComposeArea at; uint32_t rgb; } ComposeRect;

/* The largest box of the chosen shape in the middle of the picture. 0: no frame, or the picture is too small. */
int compose_box(uint32_t frame, const ComposeArea *picture, ComposeArea *box);
/* Every line just outside the box, white with a black line beside it, inside the picture. The later ones are on top.
 * Returns how many, up to COMPOSE_RECTS. */
uint32_t compose_rects(const ComposeSettings *set, const ComposeArea *picture, ComposeRect out[COMPOSE_RECTS]);

void compose_defaults(ComposeSettings *set);
void compose_encode(const ComposeSettings *set, uint8_t record[COMPOSE_RECORD]);
int compose_decode(const uint8_t record[COMPOSE_RECORD], ComposeSettings *set);  /* 0: not ours or damaged, set is unchanged */
#endif
