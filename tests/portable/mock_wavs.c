/* The Port's side of camera.photo.wav_shutter version 2 for the test Core: writes what it was given to MOCK_PCM.
 * WITH_PORT=0 in the environment: not there; 2: the place is taken; 3: no memory.
 * SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0, with the Fenestra commercial photography permission (EXCEPTIONS.md). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mock_core.h"
#include "port_wav_shutter.h"
static uint64_t now;
static WavsStatus s = {.v1 = {1, 1, 0, 0}};
void mock_tick(uint64_t ms) { now = ms; }
FxResult mock_service(const char *name, uint64_t op, const FxServiceRequest *q, FxServiceReply *a)
{
    const char *e = getenv("WITH_PORT"), *out = getenv("MOCK_PCM");
    if (strcmp(name, FX_Z63_WAV_SHUTTER_BINDING) || (e && *e == '0')) return FX_CAPABILITY;
    if (!q) return FX_OK;
    if (op == FX_Z63_WAV_OP_QUERY) {
        if (e && *e == '2') s.reason = WAVS_TAKEN;
        memcpy(a->data, &s, sizeof s); a->bytes = sizeof s;
        return FX_OK;
    }
    if (op == FX_Z63_WAV_OP_CLEAR) { s.v1.active = 0; printf("%8.1f s  PORT clear\n", (double)now / 1000.0); return FX_OK; }
    if (op != FX_Z63_WAV_OP_PUBLISH || q->bytes != sizeof(FxZ63WavPublish)) { ++mock_failures; return FX_ARGUMENT; }
    if (e && *e == '2') return FX_STATE;
    if (e && *e == '3') return FX_BUDGET;
    FxZ63WavPublish w; memcpy(&w, q->data, sizeof w);
    if (w.preset != 1u || w.reserved > WAVS_STOCK_LENGTH || w.pcm_bytes != w.frame_count * w.bytes_per_frame || w.duration_ms_floor > 3000u) { ++mock_failures; return FX_ARGUMENT; }
    s.v1.active = 1; s.play = w.reserved;
    printf("%8.1f s  PORT publish %u bytes, play %u\n", (double)now / 1000.0, w.pcm_bytes, w.reserved);
    if (out) { FILE *f = fopen(out, "wb"); if (f) { fwrite((void *)(uintptr_t)w.module_address, 1, w.pcm_bytes, f); fclose(f); } }
    return FX_OK;
}
