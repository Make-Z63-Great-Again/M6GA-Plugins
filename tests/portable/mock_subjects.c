/* The Port's side of camera.af.subjects and camera.af.prefer for the test Core: drawn people (face_draw.h) in front of
 * a camera, by its clock. They come and go, change places and get other numbers; a number is given to somebody else.
 * Counts whom the module asked the autofocus for.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdio.h>
#include <stdlib.h>
#include "mock_core.h"
#include "port_subjects.h"
#include "port_subject_prefer.h"
#include "face_draw.h"
enum { W = 384, H = 256, CROWD = 3, BOX = 128 };
static Person_drawn person[CROWD];
static uint8_t image[W * H];
static struct { int who, id; uint64_t birth; double eyes, turn, at[4]; } there[2];
static uint32_t frame, right, wrong, clears;
static uint64_t now, wish_until;
static int count = -1;
static PreferStatus st = {.id = -1};

/* from 5 s: A alone; 60 s: A and B; 90 s: they change places and numbers, camera held upright; 120 s: A gone, B and C; 150 s: A with B's old number */
static void stage(void)
{
    static const struct { uint32_t from; int n, who[2], id[2]; uint64_t birth[2]; } plan[] = {
        {5, 1, {0, 0}, {3, 0}, {1000, 0}}, {60, 2, {0, 1}, {3, 4}, {1000, 1001}}, {90, 2, {1, 0}, {3, 4}, {1002, 1003}},
        {120, 2, {1, 2}, {3, 4}, {1002, 1004}}, {150, 2, {0, 2}, {3, 4}, {1005, 1004}}};
    unsigned k = 0;
    while (k + 1 < sizeof plan / sizeof *plan && now >= plan[k + 1].from * 1000ull) ++k;
    count = plan[k].n;
    for (int i = 0; i < count; ++i) { there[i].who = plan[k].who[i]; there[i].id = plan[k].id[i]; there[i].birth = plan[k].birth[i]; }
}
static void picture(void)
{
    static uint8_t one[BOX * BOX];
    memset(image, 90, sizeof image);
    for (int i = 0; i < count; ++i) {
        View v = new_view(.7);
        if (now >= 90000u && now < 120000u) v.roll += 1.5708;           /* the camera is held upright */
        there[i].turn = v.roll;
        const double e = 17 + 2 * uni();
        draw(&person[there[i].who], &v, one, BOX, BOX, 64, 50, e, there[i].at);
        const int x0 = 40 + i * 180, y0 = 60;
        for (int y = 0; y < BOX; ++y) memcpy(image + (y0 + y) * W + x0, one + y * BOX, BOX);
        for (int k = 0; k < 4; ++k) there[i].at[k] = floor(there[i].at[k] + .5) + (k & 1 ? y0 : x0);
        there[i].eyes = e;
    }
}
void mock_tick(uint64_t ms)
{
    static uint64_t last;
    if (!person[0].skin) { draw_seed = 20261224; for (int i = 0; i < CROWD; ++i) person[i] = new_person(1); }
    now = ms;
    if (ms - last < 100u) return;
    last = ms; stage(); ++frame;
    if (st.birth && ms >= wish_until) { st.birth = 0; st.id = -1; }
}
FxResult mock_service(const char *name, uint64_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    const char *e = getenv("WITH_PORT");
    if ((strcmp(name, SUBJECTS_NAME) && strcmp(name, PREFER_NAME)) || (e && *e == '0')) return FX_CAPABILITY;
    if (!q) return FX_OK;
    if (!strcmp(name, PREFER_NAME)) {
        if (op == PREFER_SET) {
            PreferSubject p; memcpy(&p, q->data, sizeof p);
            if (q->bytes != sizeof p || !p.lease_ms || p.lease_ms > PREFER_LEASE_MAX) { ++mock_failures; return FX_ARGUMENT; }
            int hit = -1;
            for (int i = 0; i < count; ++i) if (there[i].id == p.id && there[i].birth == p.birth) hit = there[i].who;
            if (hit == 0) ++right; else ++wrong;
            if (st.birth != p.birth) printf("%8.1f s  PORT follow %d (person %c)\n", (double)now / 1000.0, p.id, hit < 0 ? '?' : 'A' + hit);
            st.id = p.id; st.birth = p.birth; st.last = PREFER_DONE; wish_until = now + p.lease_ms;
        } else if (op == PREFER_CLEAR) { ++clears; st.id = -1; st.birth = 0; printf("%8.1f s  PORT clear, right %u wrong %u\n", (double)now / 1000.0, right, wrong); }
        memcpy(a->data, &st, sizeof st); a->bytes = sizeof st;
        return FX_OK;
    }
    if (op == SUBJECTS_LOOK) {
        SubjectsBuffer b; memcpy(&b, q->data, sizeof b);
        SubjectsLook l = {.frame = frame, .total = (uint32_t)count, .af_request = 2, .af_id = there[count - 1].id, .af_ready = 1, .width = W, .height = H};
        picture();
        for (int i = 0; i < count && (l.written + 1u) * sizeof(Subject) <= b.bytes; ++i) {
            if (frame % 11u == 0u) continue;                  /* lost for a moment */
            Subject s = {.birth = there[i].birth, .number = (uint32_t)there[i].id, .id = there[i].id, .role = i ? 2u : 1u, .kind = 1, .parts = 5u};
            const double *p = there[i].at;
            s.part[0] = (SubjectPart){(int16_t)((p[0] + p[2]) / 2 - sin(there[i].turn) * there[i].eyes * .75), (int16_t)((p[1] + p[3]) / 2 + cos(there[i].turn) * there[i].eyes * .75), (int16_t)(there[i].eyes * 2.2), (int16_t)(there[i].eyes * 2.2), 0};
            s.part[2] = (SubjectPart){s.part[0].x, s.part[0].y, 60, 70, 0};
            if (frame % 3u) {                                /* the eyes are not always found */
                s.parts |= 0x30u;
                s.part[5] = (SubjectPart){(int16_t)p[0], (int16_t)p[1], 6, 6, 0}; s.part[4] = (SubjectPart){(int16_t)p[2], (int16_t)p[3], 6, 6, 0};
            }
            if (frame % 7u == 0u) s.parts &= ~1u;            /* turned away */
            memcpy((uint8_t *)(uintptr_t)b.address + l.written++ * sizeof s, &s, sizeof s);
        }
        memcpy(a->data, &l, sizeof l); a->bytes = sizeof l;
        return FX_OK;
    }
    if (op == SUBJECTS_AREA) {
        SubjectsArea r; memcpy(&r, q->data, sizeof r);
        if (r.x < 0 || r.y < 0 || r.x + r.w > W || r.y + r.h > H || !r.step || r.w % (int)r.step || r.h % (int)r.step ||
            (uint32_t)(r.w / (int)r.step * (r.h / (int)r.step)) > r.bytes) { ++mock_failures; return FX_BOUNDS; }
        uint8_t *o = (uint8_t *)(uintptr_t)r.address;
        for (int y = 0; y < r.h; y += (int)r.step) for (int x = 0; x < r.w; x += (int)r.step) *o++ = image[(r.y + y) * W + r.x + x];
        const SubjectsImage i = {.frame = frame, .width = W, .height = H, .bytes = (uint32_t)(o - (uint8_t *)(uintptr_t)r.address)};
        memcpy(a->data, &i, sizeof i); a->bytes = sizeof i;
        return FX_OK;
    }
    if (op == SUBJECTS_ENTRY) { SubjectsEntry n = {.frame = frame, .words = 104}; memcpy(a->data, &n, sizeof n); a->bytes = sizeof n; return FX_OK; }
    ++mock_failures;
    return FX_ARGUMENT;
}
