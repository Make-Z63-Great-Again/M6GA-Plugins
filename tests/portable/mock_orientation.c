/* The Port's side of camera.video.orientation for the test Core. WITH_PORT=0 in the environment: not there.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mock_core.h"
#include "port_orientation.h"
static OrientationStatus s = {0, ORIENTATION_READY, POSTURE_LEVEL, 0};
static uint64_t now;
void mock_tick(uint64_t ms) { now = ms; s.posture = ms > 40000u ? POSTURE_NEEDS_CW90 : POSTURE_LEVEL; }
FxResult mock_service(const char *name, uint64_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    const char *e = getenv("WITH_PORT");
    if (strcmp(name, ORIENTATION_NAME) || (e && *e == '0')) return FX_CAPABILITY;
    if (!q) return FX_OK;
    if (op == ORIENTATION_SET) {
        OrientationSet w;
        if (q->bytes != sizeof w) { ++mock_failures; return FX_ARGUMENT; }
        memcpy(&w, q->data, sizeof w);
        if (w.reserved || w.direction > ORIENTATION_AUTO) { ++mock_failures; return FX_ARGUMENT; }
        s.direction = w.direction;
        printf("%8.1f s  PORT direction %u\n", (double)now / 1000.0, s.direction);
    } else if (op != ORIENTATION_STATUS) { ++mock_failures; return FX_ARGUMENT; }
    memcpy(a->data, &s, sizeof s); a->bytes = sizeof s;
    return FX_OK;
}
