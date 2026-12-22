/* compose: the lines for every shape of picture, and the record on the card. */
#include "compose_policy.h"

#include <stdio.h>
#include <string.h>

static int total, failed;
#define CHECK(e) do { ++total; if (!(e)) { ++failed; printf("FAIL line %d: %s\n", __LINE__, #e); } } while (0)

static int box_is(uint32_t frame, ComposeArea p, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    ComposeArea b = {0u, 0u, 0u, 0u};
    if (!compose_box(frame, &p, &b)) return 0;
    if (b.x == x && b.y == y && b.w == w && b.h == h) return 1;
    printf("got %u %u %u %u\n", b.x, b.y, b.w, b.h);
    return 0;
}
static int inside(const ComposeRect *r, const ComposeArea *p)
{
    return r->at.w && r->at.h && r->at.x >= p->x && r->at.y >= p->y && r->at.x + r->at.w <= p->x + p->w && r->at.y + r->at.h <= p->y + p->h;
}

int main(void)
{
    static const uint32_t ratio[COMPOSE_FRAMES][2] = {{0u, 0u}, {239u, 100u}, {185u, 100u}, {4u, 3u}, {1u, 1u}, {9u, 16u}};
    const ComposeArea photo = {0u, 0u, 1024u, 682u}, movie = {0u, 54u, 1024u, 576u}, square = {172u, 0u, 682u, 682u};

    /* 3:2 photo and 16:9 movie on the 1024 x 682 screen */
    CHECK(box_is(COMPOSE_FRAME_239, photo, 0u, 127u, 1024u, 428u));
    CHECK(box_is(COMPOSE_FRAME_185, photo, 0u, 64u, 1024u, 554u));
    CHECK(box_is(COMPOSE_FRAME_4_3, photo, 56u, 0u, 912u, 682u));
    CHECK(box_is(COMPOSE_FRAME_1_1, photo, 170u, 0u, 684u, 682u));
    CHECK(box_is(COMPOSE_FRAME_9_16, photo, 320u, 0u, 384u, 682u));
    CHECK(box_is(COMPOSE_FRAME_239, movie, 0u, 128u, 1024u, 428u));
    CHECK(box_is(COMPOSE_FRAME_185, movie, 0u, 65u, 1024u, 554u));
    CHECK(box_is(COMPOSE_FRAME_4_3, movie, 128u, 54u, 768u, 576u));
    CHECK(box_is(COMPOSE_FRAME_1_1, movie, 224u, 54u, 576u, 576u));
    CHECK(box_is(COMPOSE_FRAME_9_16, movie, 350u, 54u, 324u, 576u));

    ComposeArea box;
    CHECK(!compose_box(COMPOSE_FRAME_OFF, &photo, &box) && !compose_box(COMPOSE_FRAMES, &photo, &box));
    CHECK(!compose_box(COMPOSE_FRAME_1_1, &(ComposeArea){0u, 0u, 127u, 600u}, &box));

    /* any picture: the box is centred, as large as it can be, of the right shape; the lines are outside of it and inside the picture */
    int shapes = 1, lines = 1, centred = 1;
    for (uint32_t w = 128u; w <= 1024u; w += 14u)
        for (uint32_t h = 128u; h <= 682u; h += 11u)
            for (uint32_t frame = 1u; frame < COMPOSE_FRAMES; ++frame) {
                const ComposeArea p = {(1024u - w) / 2u & ~1u, (682u - h) / 2u, w, h};
                const ComposeSettings set = {frame, 0u};
                ComposeRect r[COMPOSE_RECTS];
                compose_box(frame, &p, &box);
                const uint32_t a = box.w * ratio[frame][1], b = box.h * ratio[frame][0];
                if ((box.w != p.w && box.h != p.h) || (a > b ? a - b : b - a) > 3u * (ratio[frame][0] + ratio[frame][1])) shapes = 0;
                const uint32_t right = p.w - box.w - (box.x - p.x), bottom = p.h - box.h - (box.y - p.y);
                if (right != box.x - p.x || bottom != box.y - p.y) centred = 0;
                const uint32_t n = compose_rects(&set, &p, r);
                if (n > 4u) lines = 0;
                for (uint32_t i = 0u; i < n; ++i) {
                    const int apart = r[i].at.x + r[i].at.w <= box.x || r[i].at.x >= box.x + box.w ||
                                      r[i].at.y + r[i].at.h <= box.y || r[i].at.y >= box.y + box.h;
                    if (!inside(&r[i], &p) || !apart) lines = 0;
                }
            }
    CHECK(shapes); CHECK(centred); CHECK(lines);

    /* what is sent: black first, white above it; the cross in the middle of the picture */
    ComposeRect r[COMPOSE_RECTS];
    ComposeSettings set = {COMPOSE_FRAME_239, 1u};
    CHECK(compose_rects(&set, &photo, r) == COMPOSE_RECTS);
    CHECK(r[0].rgb == COMPOSE_BLACK && r[2].rgb == COMPOSE_WHITE && r[2].at.y == 125u && r[2].at.h == 2u && r[0].at.y == 123u && r[0].at.h == 2u);
    CHECK(r[3].at.y == 555u && r[3].at.w == 1024u && r[1].at.y == 557u);
    CHECK(r[6].rgb == COMPOSE_WHITE && r[6].at.x == 492u && r[6].at.y == 340u && r[6].at.w == 40u && r[6].at.h == 2u);
    CHECK(r[7].at.x == 512u && r[7].at.y == 321u && r[7].at.w == 2u && r[7].at.h == 40u);
    int in = 1;
    for (uint32_t i = 0u; i < COMPOSE_RECTS; ++i) in = in && inside(&r[i], &photo);
    CHECK(in);
    set.frame = COMPOSE_FRAME_OFF;
    CHECK(compose_rects(&set, &square, r) == 4u && r[3].at.x == 172u + 340u);
    set.cross = 0u;
    CHECK(compose_rects(&set, &photo, r) == 0u);
    set.frame = COMPOSE_FRAME_1_1;
    CHECK(compose_rects(&set, &square, r) == 0u);                 /* the picture is the box */

    /* the record */
    uint8_t record[COMPOSE_RECORD];
    int kept = 1, damaged = 1;
    for (uint32_t frame = 0u; frame < COMPOSE_FRAMES; ++frame)
        for (uint32_t cross = 0u; cross < 2u; ++cross) {
            const ComposeSettings in_set = {frame, cross};
            ComposeSettings out = {99u, 99u};
            compose_encode(&in_set, record);
            if (!compose_decode(record, &out) || out.frame != frame || out.cross != cross) kept = 0;
            for (uint32_t bit = 0u; bit < COMPOSE_RECORD * 8u; ++bit) {
                uint8_t bad[COMPOSE_RECORD];
                memcpy(bad, record, sizeof bad);
                bad[bit / 8u] = (uint8_t)(bad[bit / 8u] ^ 1u << bit % 8u);
                out = (ComposeSettings){99u, 99u};
                if (compose_decode(bad, &out) || out.frame != 99u || out.cross != 99u) damaged = 0;
            }
        }
    CHECK(kept); CHECK(damaged);
    memset(record, 0, sizeof record);
    CHECK(!compose_decode(record, &set));
    compose_defaults(&set);
    CHECK(set.frame == COMPOSE_FRAME_239 && set.cross == 1u);
    printf("%s compose_policy: %d/%d assertions\n", failed ? "FAIL" : "PASS", total - failed, total);
    return failed ? 1 : 0;
}
