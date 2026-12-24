/* The Port's side of camera.audio.record for the test Core: a recording from 20 s to 30 s of its clock.
 * WITH_PORT=0 in the environment: not there; 2: the place is taken.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mock_core.h"
#include "port_record_sound.h"
static RecordStatus s;
static uint64_t now;
void mock_tick(uint64_t ms)
{
    now = ms;
    const uint32_t on = s.set.channels || s.set.low_cut_hz || s.set.gain_db, rec = on && ms > 25000u && ms < 35000u;
    if (rec && !s.recording) ++s.takes;
    s.recording = rec;
}
FxResult mock_service(const char *name, uint64_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    const char *e = getenv("WITH_PORT");
    if (strcmp(name, RECORD_NAME) || (e && *e == '0')) return FX_CAPABILITY;
    if (!q) return FX_OK;
    if (e && *e == '2') { s.reason = RECORD_TAKEN; if (op == RECORD_SET) return FX_STATE; }
    if (op == RECORD_SET) {
        RecordSet w; memcpy(&w, q->data, sizeof w);
        if (q->bytes != sizeof w || w.reserved || w.channels > 4u || w.low_cut_hz > 200u || w.gain_db > 18u) { ++mock_failures; return FX_ARGUMENT; }
        s.set = w;
        printf("%8.1f s  PORT channels %u cut %u gain %u\n", (double)now / 1000.0, w.channels, w.low_cut_hz, w.gain_db);
    } else if (op == RECORD_TAKE) {
        uint32_t n; memcpy(&n, q->data, 4);
        if (!n || n > s.takes) return FX_EMPTY;
        RecordTake t = {.number = n, .encoder = 1, .recorder = 1, .portion_bytes = 4096, .portions = 470, .sample_bits = 16, .head = {-1, 2}, .set = s.set};
        memcpy(a->data, &t, sizeof t); a->bytes = sizeof t;
        return FX_OK;
    } else if (op != RECORD_STATUS) { ++mock_failures; return FX_ARGUMENT; }
    memcpy(a->data, &s, sizeof s); a->bytes = sizeof s;
    return FX_OK;
}
