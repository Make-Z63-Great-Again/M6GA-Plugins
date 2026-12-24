/* The Port's side of camera.exposure.highlight for the test Core. WITH_PORT=0 in the environment: not there.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mock_core.h"
#include "port_highlight_metering.h"
static HighlightStatus s = {.extra_max = 12, .total_max = 18, .camera = -6, .total = -6, .updates = 1u, .photo = HIGHLIGHT_YES};
static uint64_t now;
void mock_tick(uint64_t ms) { now = ms; ++s.updates; s.total = s.camera + s.extra; }
FxResult mock_service(const char *name, uint64_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    const char *e = getenv("WITH_PORT");
    if (strcmp(name, HIGHLIGHT_NAME) || (e && *e == '0')) return FX_CAPABILITY;
    if (!q) return FX_OK;
    if (op == HIGHLIGHT_SET) {
        HighlightSet w;
        if (q->bytes != sizeof w) { ++mock_failures; return FX_ARGUMENT; }
        memcpy(&w, q->data, sizeof w);
        if (w.reserved || w.extra > s.extra_max || w.extra < -s.extra_max) { ++mock_failures; return FX_ARGUMENT; }
        s.extra = w.extra;
        printf("%8.1f s  PORT extra %d\n", (double)now / 1000.0, s.extra);
    } else if (op != HIGHLIGHT_STATUS) { ++mock_failures; return FX_ARGUMENT; }
    memcpy(a->data, &s, sizeof s); a->bytes = sizeof s;
    return FX_OK;
}
