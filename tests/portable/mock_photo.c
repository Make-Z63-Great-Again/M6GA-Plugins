/* "camera.photo.finish" and "camera.photo.log" for the test Core (mock_core.c): hands out made-up pictures and compares
 * each result with the old whole-picture code (mock_expect.c). The same file in photolut, photofx and filmlook.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * MOCK_PHOTO: ok; none (no service); nolog (no camera.photo.log); late (the Port gives up in the middle of picture 2);
 * slow (picture 2 is never answered in time); stop (the module is stopped in the middle of picture 2) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "mock_core.h"
#include "mock_expect.h"
#include "port_photo_finish.h"
#include "pattern.h"
#define CHECK(c) do { if (!(c)) { printf("PHOTO: line %d: %s\n", __LINE__, #c); ++mock_failures; } } while (0)

static const struct { uint32_t w, h, posture, flags, refused; } list[] = {
    {1500, 996, 0, 0, 0}, {6048, 4032, 1, 0, 0}, {0, 0, 0, 0, FX_PHOTO_FORMAT}, {640, 400, 2, 0, 0}, {642, 401, 3, 0, 0},
    {1498, 997, 255, 0, 0}, {646, 1333, 1, 0, 0}, {3022, 1007, 0, FX_PHOTO_LOG, 0}, {4032, 6048, 2, 0, 0}, {638, 400, 0, 0, 0},
    {8256, 5504, 3, 0, 0}, {8256, 640, 0, FX_PHOTO_LOG, 0}, {640, 8256, 1, 0, 0}, {2110, 513, 0, 0, 0}};
#define PICTURES (sizeof list / sizeof *list)
static uint8_t *y, *c, *y0, *c0, *y1, *c1;                   /* the picture, as the camera made it, as it should become */
static uint32_t stride, w, h, turn, lease, leased, offered, registered, order, log_on, writes, calls, stopped, reported;
static uint64_t now, since;
static unsigned good, changed, cut, dropped, bytes_read, bytes_written, reads;
static int mode(const char *s) { const char *m = getenv("MOCK_PHOTO"); return !strcmp(m ? m : "ok", s); }

static void put_picture(void)
{
    w = list[turn].w; h = list[turn].h; stride = w + 32u * (1u + turn % 3u);
    const size_t n = (size_t)stride * h;
    y = malloc(n); c = malloc(n); y0 = malloc(n); c0 = malloc(n); y1 = malloc(n); c1 = malloc(n);
    memset(y0, 0xa5, n); memset(c0, 0xa5, n);
    pattern(y0, c0, stride, w, h);
    memcpy(y, y0, n); memcpy(c, c0, n); memcpy(y1, y0, n); memcpy(c1, c0, n);
}
/* whole = 0: each row may be as before or finished */
static void end_picture(int whole, uint32_t said)
{
    const int expect = mock_expect(y1, c1, stride, w, h, list[turn].flags, list[turn].posture);
    unsigned bad = 0, done = 0;
    for (uint32_t r = 0; r < h; ++r) {
        const size_t at = (size_t)r * stride;
        const int fresh = !memcmp(y + at, y1 + at, stride) && !memcmp(c + at, c1 + at, stride);
        const int old = !memcmp(y + at, y0 + at, stride) && !memcmp(c + at, c0 + at, stride);
        done += fresh != 0;
        if (!fresh && (whole || !old)) ++bad;
    }
    printf("photo %2u %ux%u: %s, changed %u, rows finished %u, wrong %u, writes %u\n", turn + 1u, w, h, whole ? "done" : "cut", said, done, bad, writes);
    CHECK(!bad);
    if (whole) { CHECK((int)said == expect); ++good; changed += said; } else ++cut;
    free(y); free(c); free(y0); free(c0); free(y1); free(c1);
    offered = leased = writes = 0u; since = now; ++turn;
}
static void drop(void) { end_picture(0, 0); registered = 0u; ++dropped; }

void mock_tick(uint64_t ms)
{
    now = ms;
    if (offered && !leased && now - since > FX_PHOTO_TAKE_MS) drop();
    if (offered || reported || !registered || turn >= PICTURES || now - since < 100u) return;
    if (list[turn].refused) { reported = 1u; return; }
    put_picture();
    offered = 1u; since = now;
}

static void finish(void)
{
    printf("photos %u of %u, whole %u, changed %u, cut %u, registration dropped %u, READ %u (%u MB), WRITE %u MB\n", turn, (unsigned)PICTURES, good,
           changed, cut, dropped, reads, bytes_read >> 20, bytes_written >> 20);
    if (registered || log_on) printf("PHOTO: left registered %u, N-Log %u\n", registered, log_on);
    if ((registered || log_on || (mode("ok") && getenv("MOCK_ALL") && (turn != PICTURES || cut))) ) { fflush(stdout); _exit(1); }
}

static FxResult rows(uint64_t op, const FxServiceRequest *q)
{
    FxPhotoRows r;
    CHECK(q->bytes == sizeof r); memcpy(&r, q->data, sizeof r);
    if (!leased || r.lease != lease) return FX_STALE;
    CHECK(r.rows && r.rows <= FX_PHOTO_ROWS_MAX && r.every && r.stride >= w && !r.reserved && (r.y || r.c));
    CHECK(op == FX_PHOTO_READ || r.every == 1u);
    CHECK((uint64_t)r.first + (uint64_t)(r.rows - 1u) * r.every < h);
    if (op == FX_PHOTO_WRITE && ++writes == 5u && turn == 1u) {
        if (mode("late")) { drop(); return FX_STALE; }
        if (mode("stop")) { stopped = 1u; calls = 0u; Sleep(8000); }
    }
    if (stopped && ++calls > 16u) { drop(); return FX_STALE; }      /* what the Core gives a stopping module */
    for (uint32_t i = 0; i < r.rows; ++i) {
        const size_t at = (size_t)(r.first + i * r.every) * stride, m = (size_t)i * r.stride;
        for (int p = 0; p < 2; ++p) {
            uint8_t *mine = (uint8_t *)(uintptr_t)(p ? r.c : r.y), *cam = (p ? c : y) + at;
            if (!mine) continue;
            if (op == FX_PHOTO_READ) memcpy(mine + m, cam, w), bytes_read += w; else memcpy(cam, mine + m, w), bytes_written += w;
        }
    }
    reads += op == FX_PHOTO_READ;
    return FX_OK;
}

FxResult mock_service(const char *name, uint64_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    static int once;
    if (!once) { once = 1; atexit(finish); (void)checksum; }
    if (!strcmp(name, FX_PHOTO_LOG_BINDING)) {
        FxPhotoLog l;
        if (mode("none") || mode("nolog")) return FX_CAPABILITY;
        if (!q) return FX_OK;
        CHECK(op == FX_PHOTO_LOG_SET && q->bytes == sizeof l); memcpy(&l, q->data, sizeof l);
        CHECK(l.on <= 1u && !l.reserved);
        log_on = l.on; printf("N-Log %u\n", log_on);
        return FX_OK;
    }
    if (strcmp(name, FX_PHOTO_FINISH_BINDING) || mode("none")) return FX_CAPABILITY;
    if (!q) return FX_OK;
    if (op == FX_PHOTO_REGISTER) {
        FxPhotoRegister r; CHECK(q->bytes == sizeof r); memcpy(&r, q->data, sizeof r);
        CHECK(!r.reserved[0] && !r.reserved[1] && r.limit_ms >= FX_PHOTO_LIMIT_MIN_MS && r.limit_ms <= FX_PHOTO_LIMIT_MAX_MS);
        if (offered) return FX_BUSY;
        registered = 1u; order = r.order; a->value[0] = r.limit_ms;
        printf("registered, order %u\n", order);
        return FX_OK;
    }
    if (op == FX_PHOTO_UNREGISTER) {
        CHECK(!q->bytes);
        if (offered) end_picture(0, 0);
        if (registered) printf("unregistered\n");
        registered = 0u;
        return FX_OK;
    }
    if (op == FX_PHOTO_TAKE) {
        CHECK(!q->bytes);
        if (!registered) return FX_STATE;
        if (!offered && !reported) return FX_EMPTY;
        if (offered && turn == 1u && mode("slow") && !dropped) return FX_EMPTY;
        FxPhotoPicture p = {.sequence = turn + 1u, .step = 2, .flags = list[turn].flags, .refused = list[turn].refused, .posture = list[turn].posture};
        if (reported) { p.format = 3; reported = 0u; ++turn; since = now; }
        else { if (!leased) { ++lease; leased = 1u; } p.lease = lease; p.width = w; p.height = h; }
        memcpy(a->data, &p, sizeof p); a->bytes = sizeof p;
        return FX_OK;
    }
    if (op == FX_PHOTO_READ || op == FX_PHOTO_WRITE) return rows(op, q);
    if (op == FX_PHOTO_DONE) {
        FxPhotoDone d; CHECK(q->bytes == sizeof d); memcpy(&d, q->data, sizeof d);
        if (!leased || d.lease != lease) return FX_STALE;
        CHECK(d.changed <= 1u);
        end_picture(1, d.changed);
        return FX_OK;
    }
    CHECK(!"known photo operation");
    return FX_ARGUMENT;
}
