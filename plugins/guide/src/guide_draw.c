/* The guide's picture as boxes: a square frame, a small cross and the dot.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 * On the Z6III's 1024 x 682 layer the area is x 440..585, y 467..612, pixel for pixel the native version's. */
#include "guide_motion.h"

#define AREA  146
#define CX    73
#define CY    73
#define HALF  64                         /* the white line is HALF and HALF + 1 from the centre */

static const uint8_t white[3] = {235, 128, 128}, black[3] = {16, 128, 128}, green[3] = {145, 54, 34}, red[3] = {81, 90, 240};

static void box(SgOverlay *o, int x0, int y0, int x1, int y1, const uint8_t *c)
{
    o->box[o->count++] = (SgBox){(uint16_t)x0, (uint16_t)y0, (uint16_t)(x1 - x0 + 1), (uint16_t)(y1 - y0 + 1), c[0], c[1], c[2], 255u};
}
/* a square outline: lines t thick, the outer edge d from the centre */
static void ring(SgOverlay *o, int d, int t, const uint8_t *c)
{
    box(o, CX - d, CY - d, CX + d, CY - d + t - 1, c);
    box(o, CX - d, CY + d - t + 1, CX + d, CY + d, c);
    box(o, CX - d, CY - d, CX - d + t - 1, CY + d, c);
    box(o, CX + d - t + 1, CY - d, CX + d, CY + d, c);
}
static void dot(SgOverlay *o, int x, int y, const uint8_t *c)      /* a disc of radius 5, in rows of equal width */
{
    static const struct { int8_t y0, y1, h; } row[7] = {{-5, -5, 1}, {-4, -4, 3}, {-3, -3, 4}, {-2, 2, 5}, {3, 3, 4}, {4, 4, 3}, {5, 5, 1}};
    for (uint32_t i = 0; i < 7u; ++i) box(o, CX + x - row[i].h, CY + y + row[i].y0, CX + x + row[i].h, CY + y + row[i].y1, c);
}

int guide_overlay(SgOverlay *o, uint32_t layer_width, uint32_t layer_height, int dot_x, int dot_y, int inside)
{
    uint8_t *p = (uint8_t *)o;
    for (uint32_t i = 0; i < sizeof *o; ++i) p[i] = 0u;
    /* a little right of the middle, near the lower edge: x must be even */
    if (layer_width < 256u || layer_height < 256u || layer_width > 8192u || layer_height > 8192u) return 0;
    o->x = (uint16_t)((layer_width / 2u - 72u) & ~1u); o->y = (uint16_t)(layer_height - 215u);
    o->width = o->height = AREA;
    ring(o, HALF + 2, 4, black);
    ring(o, HALF + 1, 2, white);
    box(o, CX - 4, CY, CX + 4, CY, white);
    box(o, CX, CY - 4, CX, CY + 4, white);
    dot(o, dot_x, dot_y, inside ? green : red);
    return 1;
}
