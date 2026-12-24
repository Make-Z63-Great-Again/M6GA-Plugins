/* The Port's side of "camera.stabilizer.guide" for the PC test (tests/mock_core.c), with a camera that shoots.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md).
 *
 * GUIDE_MOCK: missing    the name does not exist          firmware   other firmware: nothing can be turned on
 *             silent     the chip does not answer          write      a chip value does not read back
 *             slow       a change takes 3 s                (empty)    all well
 * It checks every request against the contract, and that the chip is changed only after its parameters are in a
 * file. From 12 s on it shoots: six frames, 112.5 ms apart; from 20 s one exposure of 5 s. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "mock_core.h"
#include "port_stabilizer_guide.h"

#define HZ 24000000u
#define CHECK(c) do { if (!(c)) { printf("GUIDE MOCK: line %d: %s\n", __LINE__, #c); ++mock_failures; } } while (0)
static SgStatus st = {.tick_hz = HZ, .layer_width = 1024, .layer_height = 682, .parameter_bytes = 0xb00, .recorder_bytes = 1000};
static SgEvent queue[256];
static uint32_t head, tail, lost, read_upto, target;
static uint64_t now, done_at;
static SgOverlay over;
static const char *mode(void) { const char *m = getenv("GUIDE_MOCK"); return m ? m : ""; }

static void finish_change(void)
{
    const uint32_t chip = SG_PARAMETERS | SG_HOLD_CENTER | SG_SLOW_DRIFT | SG_STEADY_PIXEL_SHIFT;
    if (!strcmp(mode(), "firmware")) target = 0, st.reason = SG_WHY_FIRMWARE, st.detail = -4;
    else if (!strcmp(mode(), "silent") && (target & chip)) target &= ~chip, st.reason = SG_WHY_SILENT;
    else if (!strcmp(mode(), "write") && (target & SG_HOLD_CENTER)) target &= SG_ENABLE | SG_SCREEN_PIXEL_SHIFT | SG_SCREEN_EXPOSURE | SG_PARAMETERS, st.reason = SG_WHY_WRITE;
    else st.reason = SG_FINE;
    if (!(target & SG_PARAMETERS)) read_upto = 0;
    st.active = target; st.state = target ? SG_ON : SG_OFF;
    printf("%8.1f s  PORT   now %#x (state %u, reason %u)\n", (double)now / 1000.0, st.active, st.state, st.reason);
}
static void event(uint64_t ms_x10, uint32_t kind, int a, int b)
{
    if (!(st.active & SG_ENABLE)) return;
    if (tail - head == 256u) { ++head; ++lost; ++st.events_lost; }
    SgEvent *e = &queue[tail++ % 256u];
    *e = (SgEvent){.ticks = ms_x10 * (HZ / 10000u), .kind = (uint16_t)kind, .motion = {(int16_t)a, (int16_t)b, 3}, .position = {100, -200, 5}};
    if (kind == SG_EV_REPORT || kind == SG_EV_EXPOSURE) e->flags = now < 20000 ? SG_F_PIXEL_SHIFT : 0;
    if (kind == SG_EV_BLANK) e->flags = SG_F_KEPT;
    if (kind == SG_EV_EXPOSURE) { st.exposures++; e->exposure_us = 100000; }
    if (kind == SG_EV_REPORT) st.reports++;
}
void mock_tick(uint64_t ms)
{
    static uint64_t t10;                                     /* tenths of a millisecond */
    now = ms;
    if (st.state == SG_CHANGING && now >= done_at) finish_change();
    for (; t10 <= ms * 10u; t10 += 5u) {
        const uint64_t t = t10;
        for (uint32_t k = 0; k < 6u; ++k) {
            if (t == 120000u + 1125u * k) event(t, SG_EV_EXPOSURE, 0, 0);
            if (t == 120180u + 1125u * k - (1125u * k + 180u) % 5u) event(t, SG_EV_REPORT, k ? 100 : 0, k ? -50 : 0);
        }
        if (t == 200000u || t == 250000u) event(t, SG_EV_EXPOSURE, 0, 0);
        if (t == 200190u) event(t, SG_EV_BLANK, 0, 0);
        if (t == 250900u) event(t, SG_EV_SHOW, 0, 0);
        if (t > 200200u && t < 260000u && t % 400u == 0u) event(t, SG_EV_REPORT, 40, -20);
    }
}

FxResult mock_service(const char *name, uint64_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    if (strcmp(name, SG_SERVICE) || !strcmp(mode(), "missing")) return FX_CAPABILITY;
    if (!q) return FX_OK;
    if (op == SG_STATUS) { CHECK(!q->bytes); memcpy(a->data, &st, sizeof st); a->bytes = sizeof st; return FX_OK; }
    if (op == SG_CONFIGURE) {
        SgConfigure c; CHECK(q->bytes == sizeof c); memcpy(&c, q->data, sizeof c);
        const uint32_t s = c.settings;
        CHECK(!c.reserved && !(s & ~SG_SETTINGS) && (!s || (s & SG_ENABLE)));
        CHECK(!(s & (SG_SLOW_DRIFT | SG_STEADY_PIXEL_SHIFT)) || (s & SG_HOLD_CENTER));
        if (st.state == SG_CHANGING) return FX_BUSY;
        if (s & SG_HOLD_CENTER) {
            if (!(st.active & SG_PARAMETERS)) return FX_STATE;
            CHECK(read_upto == st.parameter_bytes);           /* the plugin keeps a copy before it asks for a change */
        }
        if (!(st.active & SG_ENABLE) && (s & SG_ENABLE)) { head = tail = lost = 0; st.exposures = st.reports = 0; }
        st.settings = target = s; st.state = SG_CHANGING; done_at = now + (strcmp(mode(), "slow") ? 150u : 3000u);
        printf("%8.1f s  PORT   asked for %#x\n", (double)now / 1000.0, s);
        return FX_OK;
    }
    if (op == SG_NEXT) {
        SgNext n; CHECK(q->bytes == sizeof n); memcpy(&n, q->data, sizeof n);
        CHECK(!n.reserved && n.wait_ms <= SG_WAIT_MAX);
        if (!(st.active & SG_ENABLE)) return FX_STATE;
        SgEvents e = {.lost = lost};
        lost = 0;
        if (head == tail && n.wait_ms) Sleep(2);
        while (head != tail && e.count < SG_EVENTS_MAX) e.event[e.count++] = queue[head++ % 256u];
        memcpy(a->data, &e, sizeof e); a->bytes = sizeof e;
        return FX_OK;
    }
    if (op == SG_OVERLAY) {
        SgOverlay o; CHECK(q->bytes == sizeof o); memcpy(&o, q->data, sizeof o);
        CHECK(!o.reserved && o.count <= SG_BOXES_MAX && !(o.x & 1u) && !(o.width & 1u) && o.width && o.height && o.width <= 256 && o.height <= 256);
        CHECK(o.x + o.width <= 1024 && o.y + o.height <= 682);
        for (uint32_t i = 0; i < o.count; ++i) CHECK(o.box[i].width && o.box[i].height && o.box[i].x + o.box[i].width <= o.width && o.box[i].y + o.box[i].height <= o.height);
        over = o; st.draws++;
        const SgBox *b = &o.box[o.count - 4u];               /* the dot's widest row */
        printf("%8.1f s  PORT   dot at %d, %d %s\n", (double)now / 1000.0, b->x + 5 - 73, b->y + 2 - 73, b->u == 54 ? "green" : "red");
        return FX_OK;
    }
    if (op == SG_READ) {
        SgRead r; CHECK(q->bytes == sizeof r); memcpy(&r, q->data, sizeof r);
        CHECK(!r.reserved && r.area <= 1u && r.bytes && r.bytes <= SG_READ_MAX);
        const uint32_t size = r.area ? st.recorder_bytes : st.parameter_bytes;
        if (r.offset + r.bytes > size) return FX_BOUNDS;
        if (!r.area && !(st.active & SG_PARAMETERS)) return FX_CAPABILITY;
        for (uint32_t i = 0; i < r.bytes; ++i) a->data[i] = (uint8_t)((r.offset + i) * 7u + r.area);
        if (!r.area) read_upto = r.offset + r.bytes;
        a->bytes = r.bytes; a->value[0] = size;
        return FX_OK;
    }
    CHECK(!"known operation");
    return FX_ARGUMENT;
}
