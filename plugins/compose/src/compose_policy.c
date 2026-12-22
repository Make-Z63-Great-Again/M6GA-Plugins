#include "compose_policy.h"

static const struct { uint16_t w, h; } shape[COMPOSE_FRAMES] = {{0u, 0u}, {239u, 100u}, {185u, 100u}, {4u, 3u}, {1u, 1u}, {9u, 16u}};
enum { SMALLEST = 128u, WITH_EDGE = COMPOSE_LINE + COMPOSE_EDGE };

int compose_box(uint32_t frame, const ComposeArea *p, ComposeArea *box)
{
    if (!p || !box || !frame || frame >= COMPOSE_FRAMES || p->w < SMALLEST || p->h < SMALLEST ||
        p->w > 8192u || p->h > 8192u) return 0;
    const uint32_t a = shape[frame].w, b = shape[frame].h;
    /* the space beside the box, half of it on each side, whole pairs of pixels */
    uint32_t side = 0u, top = 0u;
    if (p->w * b > p->h * a) side = (p->w - (p->h * a + b / 2u) / b) / 2u & ~1u;
    else top = (p->h - (p->w * b + a / 2u) / a) / 2u;
    *box = (ComposeArea){p->x + side, p->y + top, p->w - 2u * side, p->h - 2u * top};
    return 1;
}
static void add(ComposeRect *out, uint32_t *n, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    if (w && h && *n < COMPOSE_RECTS) out[(*n)++] = (ComposeRect){{x, y, w, h}, rgb};
}
/* the last pixels before `at`, white ones at the box, black ones outside of them as far as there is room */
static void line(ComposeRect *out, uint32_t *n, const ComposeArea *p, const ComposeArea *box, int upright)
{
    const uint32_t room = upright ? box->x - p->x : box->y - p->y;
    const uint32_t width = room < WITH_EDGE ? room : WITH_EDGE, white = width < COMPOSE_LINE ? width : COMPOSE_LINE;
    if (upright) {
        const uint32_t end = box->x + box->w;
        add(out, n, box->x - width, p->y, width - white, p->h, COMPOSE_BLACK);
        add(out, n, end + white, p->y, width - white, p->h, COMPOSE_BLACK);
        add(out, n, box->x - white, p->y, white, p->h, COMPOSE_WHITE);
        add(out, n, end, p->y, white, p->h, COMPOSE_WHITE);
    } else {
        const uint32_t end = box->y + box->h;
        add(out, n, p->x, box->y - width, p->w, width - white, COMPOSE_BLACK);
        add(out, n, p->x, end + white, p->w, width - white, COMPOSE_BLACK);
        add(out, n, p->x, box->y - white, p->w, white, COMPOSE_WHITE);
        add(out, n, p->x, end, p->w, white, COMPOSE_WHITE);
    }
}
uint32_t compose_rects(const ComposeSettings *set, const ComposeArea *p, ComposeRect out[COMPOSE_RECTS])
{
    uint32_t n = 0u;
    ComposeArea box;
    if (!set || !p || !out || p->w < SMALLEST || p->h < SMALLEST) return 0u;
    if (compose_box(set->frame, p, &box)) line(out, &n, p, &box, box.w < p->w);
    if (set->cross) {
        const uint32_t x = p->x + (p->w / 2u & ~1u), y = p->y + p->h / 2u, half = COMPOSE_LINE / 2u;
        add(out, &n, x - COMPOSE_ARM - 2u, y - half - 1u, 2u * COMPOSE_ARM + 4u, COMPOSE_LINE + 2u, COMPOSE_BLACK);
        add(out, &n, x - 2u, y - COMPOSE_ARM - 1u, COMPOSE_LINE + 4u, 2u * COMPOSE_ARM + 2u, COMPOSE_BLACK);
        add(out, &n, x - COMPOSE_ARM, y - half, 2u * COMPOSE_ARM, COMPOSE_LINE, COMPOSE_WHITE);
        add(out, &n, x, y - COMPOSE_ARM, COMPOSE_LINE, 2u * COMPOSE_ARM, COMPOSE_WHITE);
    }
    return n;
}

/* ---- the record: "CMPS", version, frame, cross, 5 free bytes, a check sum over the 12 before it ---- */
void compose_defaults(ComposeSettings *set) { *set = (ComposeSettings){COMPOSE_FRAME_239, 1u}; }
static uint32_t sum(const uint8_t *p)           /* FNV-1a */
{
    uint32_t h = 2166136261u;
    for (uint32_t i = 0u; i < 12u; ++i) h = (h ^ p[i]) * 16777619u;
    return h;
}
void compose_encode(const ComposeSettings *set, uint8_t r[COMPOSE_RECORD])
{
    static const uint8_t head[5] = {'C', 'M', 'P', 'S', 1u};
    for (uint32_t i = 0u; i < COMPOSE_RECORD; ++i) r[i] = i < 5u ? head[i] : 0u;
    r[5] = (uint8_t)set->frame;
    r[6] = set->cross ? 1u : 0u;
    const uint32_t h = sum(r);
    for (uint32_t i = 0u; i < 4u; ++i) r[12u + i] = (uint8_t)(h >> 8u * i);
}
int compose_decode(const uint8_t r[COMPOSE_RECORD], ComposeSettings *set)
{
    const uint32_t h = sum(r);
    if (r[0] != 'C' || r[1] != 'M' || r[2] != 'P' || r[3] != 'S' || r[4] != 1u || r[5] >= COMPOSE_FRAMES || r[6] > 1u) return 0;
    for (uint32_t i = 0u; i < 4u; ++i) if (r[12u + i] != (uint8_t)(h >> 8u * i)) return 0;
    *set = (ComposeSettings){r[5], r[6]};
    return 1;
}
