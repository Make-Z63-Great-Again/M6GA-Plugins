#include "compose_policy.h"

static const struct { uint16_t w, h; } shape[COMPOSE_FRAMES] = {{0u, 0u}, {239u, 100u}, {185u, 100u}, {4u, 3u}, {1u, 1u}, {9u, 16u}};
enum { SMALLEST = 128u, WITH_EDGE = COMPOSE_LINE + COMPOSE_EDGE, INNER_TOTAL = COMPOSE_INNER_LINE + COMPOSE_INNER_EDGE };

int compose_is_vertical(uint32_t posture)
{
    return posture == POSTURE_NEEDS_CCW90 || posture == POSTURE_NEEDS_CW90;
}

uint32_t compose_effective_frame(const ComposeSettings *set, uint32_t posture)
{
    if (!set) return COMPOSE_FRAME_OFF;
    if (set->auto_vertical && compose_is_vertical(posture)) return COMPOSE_FRAME_9_16;
    return set->frame;
}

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
static void add(ComposeRect *out, uint32_t *n, uint32_t *pixels,
                uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    if (!w || !h || *n >= COMPOSE_RECTS) return;
    /* display_scene rounds x0 down and x1 up to even pixels before accounting DS_PIXELS */
    const uint32_t x0 = x & ~1u;
    const uint32_t x1 = (x + w + 1u) & ~1u;
    const uint32_t area = (x1 - x0) * h;
    if (area > COMPOSE_MAX_PIXELS - *pixels) return;
    *pixels += area;
    out[(*n)++] = (ComposeRect){{x, y, w, h}, rgb};
}
/* the last pixels before `at`, white ones at the box, black ones outside of them as far as there is room */
static void line(ComposeRect *out, uint32_t *n, uint32_t *pixels,
                 const ComposeArea *p, const ComposeArea *box, int upright)
{
    const uint32_t room = upright ? box->x - p->x : box->y - p->y;
    const uint32_t width = room < WITH_EDGE ? room : WITH_EDGE, white = width < COMPOSE_LINE ? width : COMPOSE_LINE;
    if (upright) {
        const uint32_t end = box->x + box->w;
        add(out, n, pixels, box->x - width, p->y, width - white, p->h, COMPOSE_BLACK);
        add(out, n, pixels, end + white, p->y, width - white, p->h, COMPOSE_BLACK);
        add(out, n, pixels, box->x - white, p->y, white, p->h, COMPOSE_WHITE);
        add(out, n, pixels, end, p->y, white, p->h, COMPOSE_WHITE);
    } else {
        const uint32_t end = box->y + box->h;
        add(out, n, pixels, p->x, box->y - width, p->w, width - white, COMPOSE_BLACK);
        add(out, n, pixels, p->x, end + white, p->w, width - white, COMPOSE_BLACK);
        add(out, n, pixels, p->x, box->y - white, p->w, white, COMPOSE_WHITE);
        add(out, n, pixels, p->x, end, p->w, white, COMPOSE_WHITE);
    }
}
/* 4:5 inner horizontal reference lines inscribed inside the 9:16 vertical safe box */
static void inner_4_5(ComposeRect *out, uint32_t *n, uint32_t *pixels, const ComposeArea *outer)
{
    const uint32_t inner_h = (outer->w * 5u + 2u) / 4u;
    if (!inner_h || outer->h <= inner_h + 2u * INNER_TOTAL) return;
    const uint32_t top = (outer->h - inner_h) / 2u;
    const uint32_t y_top = outer->y + top;
    const uint32_t y_bot = y_top + inner_h;
    add(out, n, pixels, outer->x, y_top - INNER_TOTAL, outer->w, COMPOSE_INNER_EDGE, COMPOSE_BLACK);
    add(out, n, pixels, outer->x, y_bot + COMPOSE_INNER_LINE, outer->w, COMPOSE_INNER_EDGE, COMPOSE_BLACK);
    add(out, n, pixels, outer->x, y_top - COMPOSE_INNER_LINE, outer->w, COMPOSE_INNER_LINE, COMPOSE_WHITE);
    add(out, n, pixels, outer->x, y_bot, outer->w, COMPOSE_INNER_LINE, COMPOSE_WHITE);
}
/* thin orientation lock strip along the picture edge matching the vertical rotation side */
static void lock_bar(ComposeRect *out, uint32_t *n, uint32_t *pixels, const ComposeArea *p, uint32_t posture)
{
    const uint32_t total = COMPOSE_LOCK_BAR + COMPOSE_LOCK_EDGE;
    const uint32_t left = (p->x + 1u) & ~1u;
    const uint32_t right = (p->x + p->w) & ~1u;
    if (right <= left || right - left < total * 2u) return;
    if (posture == POSTURE_NEEDS_CCW90) {
        add(out, n, pixels, left + COMPOSE_LOCK_BAR, p->y, COMPOSE_LOCK_EDGE, p->h, COMPOSE_BLACK);
        add(out, n, pixels, left, p->y, COMPOSE_LOCK_BAR, p->h, COMPOSE_LOCK_COLOR);
    } else if (posture == POSTURE_NEEDS_CW90) {
        add(out, n, pixels, right - total, p->y, COMPOSE_LOCK_EDGE, p->h, COMPOSE_BLACK);
        add(out, n, pixels, right - COMPOSE_LOCK_BAR, p->y, COMPOSE_LOCK_BAR, p->h, COMPOSE_LOCK_COLOR);
    }
}
uint32_t compose_rects_for_posture(const ComposeSettings *set, uint32_t posture,
                                   const ComposeArea *p, ComposeRect out[COMPOSE_RECTS])
{
    uint32_t n = 0u, pixels = 0u;
    ComposeArea box;
    if (!set || !p || !out || p->w < SMALLEST || p->h < SMALLEST || p->w > 8192u || p->h > 8192u) return 0u;
    const int auto_v = set->auto_vertical && compose_is_vertical(posture);
    const uint32_t frame = auto_v ? COMPOSE_FRAME_9_16 : set->frame;
    if (compose_box(frame, p, &box)) {
        line(out, &n, &pixels, p, &box, box.w < p->w);
        if (auto_v) inner_4_5(out, &n, &pixels, &box);
    }
    if (auto_v) lock_bar(out, &n, &pixels, p, posture);
    if (set->cross) {
        const uint32_t x = p->x + (p->w / 2u & ~1u), y = p->y + p->h / 2u, half = COMPOSE_LINE / 2u;
        add(out, &n, &pixels, x - COMPOSE_ARM - 2u, y - half - 1u, 2u * COMPOSE_ARM + 4u, COMPOSE_LINE + 2u, COMPOSE_BLACK);
        add(out, &n, &pixels, x - 2u, y - COMPOSE_ARM - 1u, COMPOSE_LINE + 4u, 2u * COMPOSE_ARM + 2u, COMPOSE_BLACK);
        add(out, &n, &pixels, x - COMPOSE_ARM, y - half, 2u * COMPOSE_ARM, COMPOSE_LINE, COMPOSE_WHITE);
        add(out, &n, &pixels, x, y - COMPOSE_ARM, COMPOSE_LINE, 2u * COMPOSE_ARM, COMPOSE_WHITE);
    }
    return n;
}
uint32_t compose_rects(const ComposeSettings *set, const ComposeArea *p, ComposeRect out[COMPOSE_RECTS])
{
    return compose_rects_for_posture(set, POSTURE_UNKNOWN, p, out);
}

/* ---- the record (16 bytes): "CMPS", version, frame, cross, auto_vertical (v2), 4 free bytes, FNV-1a over 0..11 ----
 * v1 (legacy) records have version=1 and bytes 7..11 reserved as 0; decoding them preserves frame/cross with auto_vertical=0. */
void compose_defaults(ComposeSettings *set) { *set = (ComposeSettings){COMPOSE_FRAME_239, 1u, 0u}; }
static uint32_t sum(const uint8_t *p)           /* FNV-1a */
{
    uint32_t h = 2166136261u;
    for (uint32_t i = 0u; i < 12u; ++i) h = (h ^ p[i]) * 16777619u;
    return h;
}
void compose_encode(const ComposeSettings *set, uint8_t r[COMPOSE_RECORD])
{
    static const uint8_t head[5] = {'C', 'M', 'P', 'S', COMPOSE_RECORD_V2};
    for (uint32_t i = 0u; i < COMPOSE_RECORD; ++i) r[i] = i < 5u ? head[i] : 0u;
    r[5] = (uint8_t)set->frame;
    r[6] = set->cross ? 1u : 0u;
    r[7] = set->auto_vertical ? 1u : 0u;
    const uint32_t h = sum(r);
    for (uint32_t i = 0u; i < 4u; ++i) r[12u + i] = (uint8_t)(h >> 8u * i);
}
int compose_decode(const uint8_t r[COMPOSE_RECORD], ComposeSettings *set)
{
    if (!r || !set) return 0;
    const uint32_t h = sum(r);
    if (r[0] != 'C' || r[1] != 'M' || r[2] != 'P' || r[3] != 'S' || r[5] >= COMPOSE_FRAMES || r[6] > 1u) return 0;
    if (r[4] != COMPOSE_RECORD_V1 && r[4] != COMPOSE_RECORD_V2) return 0;
    if (r[4] == COMPOSE_RECORD_V2 && r[7] > 1u) return 0;
    for (uint32_t i = 0u; i < 4u; ++i) if (r[12u + i] != (uint8_t)(h >> 8u * i)) return 0;
    *set = (ComposeSettings){r[5], r[6], r[4] == COMPOSE_RECORD_V2 ? r[7] : 0u};
    return 1;
}
