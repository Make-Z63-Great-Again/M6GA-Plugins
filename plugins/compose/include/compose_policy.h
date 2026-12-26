#ifndef M6GA_COMPOSE_POLICY_H
#define M6GA_COMPOSE_POLICY_H
/* Where the composition lines go, and what is kept on the card. No camera access. */
#include <stdint.h>
#include "port_orientation.h"

enum {
    COMPOSE_FRAME_OFF = 0u,
    COMPOSE_FRAME_239,      /* 2.39:1 */
    COMPOSE_FRAME_185,      /* 1.85:1 */
    COMPOSE_FRAME_4_3,
    COMPOSE_FRAME_1_1,
    COMPOSE_FRAME_9_16,
    COMPOSE_FRAMES
};
enum {
    COMPOSE_LINE = 2u,
    COMPOSE_EDGE = 2u,
    COMPOSE_INNER_LINE = 2u,
    COMPOSE_INNER_EDGE = 1u,
    COMPOSE_LOCK_BAR = 4u,
    COMPOSE_LOCK_EDGE = 2u,
    COMPOSE_ARM = 20u,
    COMPOSE_RECTS = 16u,            /* stays strictly below display_scene DS_COMMANDS (32) incl. CLEAR */
    COMPOSE_MAX_COMMANDS = 32u,     /* display_scene DS_COMMANDS */
    COMPOSE_MAX_PIXELS = 32768u,    /* display_scene DS_PIXELS */
    COMPOSE_RECORD = 16u,
    COMPOSE_RECORD_V1 = 1u,         /* legacy 16-byte record: frame, cross */
    COMPOSE_RECORD_V2 = 2u          /* current 16-byte record: frame, cross, auto_vertical */
};
#define COMPOSE_WHITE 0xffffffu
#define COMPOSE_BLACK 0x000000u
#define COMPOSE_LOCK_COLOR 0xffa500u

typedef struct { uint32_t frame, cross, auto_vertical; } ComposeSettings;
typedef struct { uint32_t x, y, w, h; } ComposeArea;
typedef struct { ComposeArea at; uint32_t rgb; } ComposeRect;

/* 1 when the camera posture is vertical (CCW90 / CW90). */
int compose_is_vertical(uint32_t posture);
/* Active frame shape: 9:16 when auto_vertical is enabled and posture is vertical; else the user's frame. */
uint32_t compose_effective_frame(const ComposeSettings *set, uint32_t posture);

/* The largest box of the chosen shape in the middle of the picture. 0: no frame, or the picture is too small. */
int compose_box(uint32_t frame, const ComposeArea *picture, ComposeArea *box);
/* Every line just outside the box, white with a black line beside it, inside the picture. The later ones are on top.
 * In auto-vertical mode with a vertical posture, draws 9:16 outer lines, 4:5 inner safe lines, and a lock edge bar.
 * Strictly bounded by COMPOSE_RECTS and COMPOSE_MAX_PIXELS. Returns how many, up to COMPOSE_RECTS. */
uint32_t compose_rects_for_posture(const ComposeSettings *set, uint32_t posture,
                                   const ComposeArea *picture, ComposeRect out[COMPOSE_RECTS]);
uint32_t compose_rects(const ComposeSettings *set, const ComposeArea *picture, ComposeRect out[COMPOSE_RECTS]);

void compose_defaults(ComposeSettings *set);
void compose_encode(const ComposeSettings *set, uint8_t record[COMPOSE_RECORD]);
int compose_decode(const uint8_t record[COMPOSE_RECORD], ComposeSettings *set);  /* 0: not ours or damaged, set is unchanged */
#endif
