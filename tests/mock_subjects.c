/* The Port's side of camera.af.subjects for the test Core: made-up subjects, one with a face.
 * WITH_PORT=0 in the environment: not there; 2: the camera has no table.
 * SPDX-License-Identifier: CC-BY-NC-SA-4.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mock_core.h"
#include "port_subjects.h"
static uint32_t frame;
void mock_tick(uint64_t ms) { frame = (uint32_t)(ms / 33u); }
FxResult mock_service(const char *name, uint64_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    const char *e = getenv("WITH_PORT");
    if (strcmp(name, SUBJECTS_NAME) || (e && *e == '0')) return FX_CAPABILITY;
    if (!q) return FX_OK;
    SubjectsBuffer b; memcpy(&b, q->data, sizeof b);
    if (q->bytes != sizeof b || b.reserved || !b.address) { ++mock_failures; return FX_ARGUMENT; }
    if (e && *e == '2') return FX_EMPTY;
    if (op == SUBJECTS_LOOK) {
        Subject s = {.number = 3, .id = -1, .role = 4, .kind = 6, .blocked = 1, .parts = 5};
        s.part[0] = (SubjectPart){-20, 30, 40, 50, 1}; s.part[2] = (SubjectPart){1, 2, 3, 4, 2};
        if (b.bytes < sizeof s) return FX_BOUNDS;
        memcpy((void *)(uintptr_t)b.address, &s, sizeof s);
        const SubjectsLook l = {.frame = frame, .total = 2, .written = 1, .af_request = 1, .af_mode = 3, .af_id = 9, .af_ready = 1};
        memcpy(a->data, &l, sizeof l); a->bytes = sizeof l;
        return FX_OK;
    }
    if (op != SUBJECTS_IMAGE) { ++mock_failures; return FX_ARGUMENT; }
    const SubjectsImage i = {.frame = frame, .width = 384, .height = 256, .bytes = 384 * 256 * 3, .words = 104, .raw = {frame}};
    if (b.bytes < i.bytes) return FX_BOUNDS;
    memset((void *)(uintptr_t)b.address, 0x5a, i.bytes);
    memcpy(a->data, &i, sizeof i); a->bytes = sizeof i;
    return FX_OK;
}
