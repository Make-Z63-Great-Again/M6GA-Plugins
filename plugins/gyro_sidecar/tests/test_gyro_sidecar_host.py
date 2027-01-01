"""Host unit tests for the portable gyro_sidecar plugin."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

PLUGIN_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = PLUGIN_DIR.parents[1]

MOCK_FENESTRA_SDK_H = r"""
#ifndef FENESTRA_SDK_H
#define FENESTRA_SDK_H
#include <stdint.h>

typedef int32_t FxResult;
#define FX_OK 0
#define FX_ARGUMENT 1
#define FX_STATE 2
#define FX_BUSY 3
#define FX_STALE 5
#define FX_EMPTY 6
#define FX_INTEGRITY 8
#define FX_INTERRUPTED 11
#define FX_CAPABILITY 12

#define FX_ABI 3u
#define FX_SERVICE_ABI 1u
#define FX_BIND_OPEN 1u
#define FX_BIND_CALL 2u
#define FX_BIND_CLOSE 3u
#define FX_BIND_DEVICE 1u
#define FX_CALL_DEVICE 1u
#define FX_EVENT_STOP 1u
#define FX_EVENT_ACTION 2u
#define FX_INPUT_CHANGE 2u
#define FX_FILE_QUERY 0u
#define FX_SDK_QUERY (1u << 0)
#define FX_SDK_MENU (1u << 1)
#define FX_SDK_FILES (1u << 18)
#define FX_SDK_BINDING (1u << 19)

typedef struct {
    void *context;
    void (*log)(void *context, const char *message);
} FxBaseServices;

typedef struct {
    uint32_t sequence;
    uint32_t result;
    uint32_t bytes;
    uint64_t value[4];
    uint8_t data[1024];
} FxServiceReply;

typedef struct {
    FxServiceReply reply;
} FxServiceExchange;

typedef struct {
    uint32_t abi;
    uint32_t bytes;
    FxBaseServices base;
    uint32_t service_abi;
    uint32_t capabilities;
    uint32_t owner;
    uint32_t generation;
    uint32_t event;
    uint32_t event_value;
    uint64_t time_ms;
    FxServiceExchange *exchange;
} FxServiceModule;

typedef struct {
    uint32_t abi;
    uint32_t bytes;
} FxModuleServices;

typedef struct {
    uint32_t sequence;
    uint32_t pending;
} FxSdkClient;

typedef struct {
    uint32_t abi, bytes, operations, max_chunk, max_module_bytes, path_bytes, reserved[2];
} FxFileInfo;

FxResult mock_fx_sdk_platform(FxSdkClient *c, const FxServiceModule *a,
                              uint32_t kind, uint64_t binding, uint32_t op,
                              uint32_t flags, const void *data, uint32_t bytes);

static inline FxResult fx_sdk_platform(FxSdkClient *c, const FxServiceModule *a,
                                       uint32_t kind, uint64_t binding, uint32_t op,
                                       uint32_t flags, const void *data, uint32_t bytes) {
    return mock_fx_sdk_platform(c, a, kind, binding, op, flags, data, bytes);
}

static inline FxResult fx_sdk_open(FxSdkClient *c, const FxServiceModule *a,
                                   const char *name, uint32_t version) {
    (void)name;
    (void)version;
    return mock_fx_sdk_platform(c, a, FX_BIND_OPEN, 0u, version, 0u, name, 0u);
}

static inline FxResult fx_sdk_take(FxSdkClient *c, const FxServiceModule *a,
                                   FxServiceReply *out) {
    (void)c;
    (void)a;
    (void)out;
    return FX_BUSY;
}
#endif
"""

HOST_DRIVER_C = r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gyro_sidecar_policy.h"
#include "gyro_clip_writer.h"

/* Recorded last call from GyroClipWriter */
static uint32_t g_last_op;
static uint32_t g_last_bytes;
static uint8_t g_last_data[1024];
static uint32_t g_call_count;
static uint32_t g_op_history[64];
static char g_written_buf[4096];
static uint32_t g_written_len;
static char g_last_open_path[FX_Z63_GYRO_PATH_BYTES];
static char g_last_rename_from[FX_Z63_GYRO_PATH_BYTES];
static char g_last_rename_to[FX_Z63_GYRO_PATH_BYTES];
static char g_last_remove_path[FX_Z63_GYRO_PATH_BYTES];
static uint32_t g_fail_next_call;

FxResult mock_fx_sdk_platform(FxSdkClient *c, const FxServiceModule *a,
                              uint32_t kind, uint64_t binding, uint32_t op,
                              uint32_t flags, const void *data, uint32_t bytes) {
    (void)a;
    (void)flags;
    assert(kind == FX_BIND_CALL);
    assert(binding == 42u);
    if (g_fail_next_call) {
        g_fail_next_call = 0u;
        return FX_BUSY;
    }
    g_last_op = op;
    g_last_bytes = bytes;
    if (bytes && data) {
        assert(bytes <= sizeof(g_last_data));
        memcpy(g_last_data, data, bytes);
    }
    if (g_call_count < 64u) g_op_history[g_call_count] = op;
    ++g_call_count;
    c->pending = ++c->sequence;

    if (op == FX_Z63_GYRO_FILE_OPEN) {
        FxZ63GyroFileOpen req;
        memcpy(&req, data, sizeof(req));
        memcpy(g_last_open_path, req.path, sizeof(g_last_open_path));
    } else if (op == FX_Z63_GYRO_FILE_WRITE) {
        FxZ63GyroFileWrite req;
        memcpy(&req, data, sizeof(req));
        assert(g_written_len + req.bytes <= sizeof(g_written_buf));
        memcpy(g_written_buf + g_written_len, req.data, req.bytes);
        g_written_len += req.bytes;
    } else if (op == FX_Z63_GYRO_FILE_RENAME) {
        FxZ63GyroFileRename req;
        memcpy(&req, data, sizeof(req));
        memcpy(g_last_rename_from, req.from, sizeof(g_last_rename_from));
        memcpy(g_last_rename_to, req.to, sizeof(g_last_rename_to));
    } else if (op == FX_Z63_GYRO_FILE_REMOVE) {
        FxZ63GyroFilePath req;
        memcpy(&req, data, sizeof(req));
        memcpy(g_last_remove_path, req.path, sizeof(g_last_remove_path));
    }
    return FX_OK;
}

static void reset_mock(void) {
    g_last_op = 0u;
    g_last_bytes = 0u;
    memset(g_last_data, 0, sizeof(g_last_data));
    g_call_count = 0u;
    memset(g_op_history, 0, sizeof(g_op_history));
    memset(g_written_buf, 0, sizeof(g_written_buf));
    g_written_len = 0u;
    memset(g_last_open_path, 0, sizeof(g_last_open_path));
    memset(g_last_rename_from, 0, sizeof(g_last_rename_from));
    memset(g_last_rename_to, 0, sizeof(g_last_rename_to));
    memset(g_last_remove_path, 0, sizeof(g_last_remove_path));
    g_fail_next_call = 0u;
}

static void test_policy_paths_and_gcsv_format(void) {
    assert(gyro_sidecar_movie_file("A:\\DCIM\\153_JXCZ\\DSC_3110.~OV"));
    assert(gyro_sidecar_movie_file("A:\\DCIM\\153_JXCZ\\DSC_3112.MoV"));
    assert(gyro_sidecar_movie_file("A:\\DCIM\\DSC_3110.mP4"));
    assert(!gyro_sidecar_movie_file("A:\\DCIM\\DSC_3110.mp3"));
    assert(!gyro_sidecar_movie_file("A:\\abcd.mov"));
    char unterminated[GYRO_SIDECAR_MOVIE_PATH_MAX] = {0};
    memset(unterminated, 'a', sizeof unterminated);
    assert(!gyro_sidecar_movie_file(unterminated));
    assert(!gyro_sidecar_movie_file("A:\\DCIM\\..\\DSC_0012.MOV"));

    char sidecar[GYRO_SIDECAR_PATH_MAX];
    char temp[GYRO_SIDECAR_PATH_MAX];
    assert(gyro_sidecar_derive_path("A:\\DCIM\\153_JXCZ\\DSC_3110.~OV", sidecar, sizeof(sidecar)));
    assert(strcmp(sidecar, "A:\\DCIM\\153_JXCZ\\DSC_3110.gcsv") == 0);
    assert(gyro_sidecar_make_temp_path(sidecar, temp, sizeof(temp)));
    assert(strcmp(temp, "A:\\DCIM\\153_JXCZ\\DSC_3110.tmp") == 0);

    char header[GYRO_SIDECAR_HEADER_MAX];
    int hlen = gyro_sidecar_format_header(header, sizeof(header), 24000000u);
    assert(hlen > 0);
    assert(strstr(header, "GYROFLOW IMU LOG\nversion,1.3\n") != NULL);
    assert(strstr(header, "id,Nikon_Z6III_Fenestra\n") != NULL);
    assert(strstr(header, "orientation,XYZ\ngscale,0.001\n") != NULL);
    assert(strstr(header, "tscale,0.000000041666667\nt,gx,gy,gz\n") != NULL);
    assert(gyro_sidecar_format_header(header, sizeof(header), 0u) == -1);

    gyro_sidecar_header_meta hmeta;
    memset(&hmeta, 0, sizeof(hmeta));
    hmeta.tick_hz = 24000000u;
    hmeta.tscale_fs = UINT64_C(41666667);
    hmeta.gscale_ppb = 1250000u;
    hmeta.fps_num = 60000u;
    hmeta.fps_den = 1001u;
    hmeta.sample_rate_hz = 400u;
    hmeta.scale_flags = GYRO_SCALE_FPS_SCALED | GYRO_SCALE_MEASURED_RATE;
    hmeta.has_meta = 1u;
    hlen = gyro_sidecar_format_header_ex(header, sizeof(header), &hmeta);
    assert(hlen > 0);
    assert(strstr(header, "gscale,0.00125\n") != NULL);
    assert(strstr(header, "tscale,0.000000041666667\n") != NULL);
    assert(strstr(header, "# fps,60000/1001\n") != NULL);
    assert(strstr(header, "# sample_rate_hz,400\n") != NULL);
    assert(strstr(header, "# scale_flags,0x3,uncalibrated\n") != NULL);
    assert(strstr(header, "t,gx,gy,gz\n") != NULL);

    hmeta.gscale_ppb = 0u; /* fallback to 0.001 */
    hmeta.scale_flags |= GYRO_SCALE_CALIBRATED;
    hlen = gyro_sidecar_format_header_ex(header, sizeof(header), &hmeta);
    assert(hlen > 0);
    assert(strstr(header, "gscale,0.001\n") != NULL);
    assert(strstr(header, "# scale_flags,0x7,calibrated\n") != NULL);

    char row[GYRO_SIDECAR_LINE_MAX];
    const int16_t v[6] = {-32768, 0, 32767, 1, 2, 3};
    int rlen = gyro_sidecar_format_row(row, sizeof(row), 12345u, v);
    assert(rlen > 0);
    assert(strcmp(row, "12345,-32768,0,32767\n") == 0);
    assert(gyro_sidecar_format_row(row, 8u, 12345u, v) == -1);
}

static void test_policy_ring_timeline_and_status(void) {
    gyro_sidecar_ring ring;
    gyro_sidecar_ring_reset(&ring, 4u);
    assert(gyro_sidecar_ring_push(&ring) == 1);
    assert(gyro_sidecar_ring_push(&ring) == 1);
    assert(gyro_sidecar_ring_push(&ring) == 1);
    assert(gyro_sidecar_ring_push(&ring) == 0); /* one slot reserved */
    assert(ring.dropped == 1u);
    assert(gyro_sidecar_ring_count(&ring) == 3u);
    assert(gyro_sidecar_ring_pop(&ring) == 1);
    assert(gyro_sidecar_ring_count(&ring) == 2u);

    gyro_sidecar_capture cap;
    gyro_sidecar_capture_init(&cap);
    assert(gyro_sidecar_capture_accept(&cap, 1000u, 24000000u) == 1);
    assert(cap.start_ticks == 1000u && cap.tick_hz == 24000000u && cap.samples == 1u);
    uint64_t rel = 0u;
    assert(gyro_sidecar_relative_ticks(1250u, cap.start_ticks, &rel) && rel == 250u);
    assert(!gyro_sidecar_relative_ticks(999u, cap.start_ticks, &rel));

    uint32_t clips_done = 0u;
    assert(gyro_sidecar_commit_clip(0, &clips_done) == -1 && clips_done == 0u);
    assert(gyro_sidecar_commit_clip(1, &clips_done) == 0 && clips_done == 1u);

    gyro_sidecar_enable_plan en = gyro_sidecar_plan_enable(1, 0u, 0u, 0u);
    assert(en.enabled == 0u);
    en = gyro_sidecar_plan_enable(1, 1u, 0u, 0u);
    assert(en.enabled == 1u && en.reset_capture == 1u && en.clear_path == 1u);

    /* Branch B +8 instruction: 0x14000002 */
    assert(gyro_sidecar_route_target_ok(0x14000002u, 0x1000u, 0x2000u, 0x1000u, 0x1100u));
    assert(!gyro_sidecar_route_target_ok(0x14000002u, 0x1000u, 0x1008u, 0x1000u, 0x1100u));

    uint8_t raw[16] = {
        2, 0, 0, 0,   /* clips_done = 2 */
        100, 0, 0, 0, /* rows = 100 */
        0, 0, 0, 0,   /* recording = 0 */
        0, 0, 0, 0,   /* last_error = 0 */
    };
    gyro_sidecar_status_reply sr = gyro_sidecar_status_from_reply(1, raw, sizeof(raw));
    assert(sr.available && sr.status.clips_done == 2u && sr.status.rows == 100u);
    char text[96];
    assert(gyro_sidecar_format_status_text(text, sizeof(text), &sr) > 0);
    assert(strstr(text, "2") != NULL && strstr(text, "100") != NULL);

    gyro_sidecar_open_plan op = gyro_sidecar_plan_open_reply(FX_CAPABILITY, 1, 0u, 1000u);
    assert(op.outcome == GYRO_SIDECAR_OPEN_RETRY && op.retry_at_ms == 6000u);
    op = gyro_sidecar_plan_open_reply(0, 0, 0u, 1000u);
    assert(op.outcome == GYRO_SIDECAR_OPEN_ERROR && op.error == GYRO_SIDECAR_OPEN_ERR_NO_BINDING);
}

static void test_clip_writer_full_export(void) {
    reset_mock();
    GyroClipWriter w;
    FxSdkClient c = {0u, 0u};
    FxServiceExchange ex;
    memset(&ex, 0, sizeof(ex));
    FxServiceModule api;
    memset(&api, 0, sizeof(api));
    api.abi = FX_ABI;
    api.bytes = sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.time_ms = 1000u;
    api.exchange = &ex;
    gyro_writer_reset(&w);

    /* The extended poll is optional on an older Port. */
    {
        GyroClipWriter older = w;
        assert(gyro_writer_submit(&older, &c, &api, 42u));
        assert(g_last_bytes == sizeof(FxZ63GyroClipRequest));
        gyro_writer_reply(&older, &api, &(FxServiceReply){.result=FX_ARGUMENT});
        assert(gyro_writer_submit(&older, &c, &api, 42u));
        assert(g_last_op == FX_Z63_GYRO_CLIP_GET && !g_last_bytes);
    }
    /* 1. CLIP_GET */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_CLIP_GET);
    FxZ63GyroClip clip;
    memset(&clip, 0, sizeof(clip));
    clip.id = 7u;
    clip.dropped = 3u;
    clip.start_ticks = 500u;
    clip.tick_hz = 24000000u;
    clip.samples = 2u;
    strcpy(clip.path, "A:\\DCIM\\100NCZ_6\\DSC_0001.~OV");
    FxServiceReply rep;
    memset(&rep, 0, sizeof(rep));
    rep.result = FX_OK;
    rep.value[0] = 1u;
    rep.bytes = sizeof(clip);
    memcpy(rep.data, &clip, sizeof(clip));
    gyro_writer_reply(&w, &api, &rep);

    /* 1b. CLIP_META (op 14) with dynamic gscale/fps/sample_rate_hz */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_CLIP_META);
    FxZ63GyroClipMeta meta;
    memset(&meta, 0, sizeof(meta));
    meta.version = FX_Z63_GYRO_META_VERSION;
    meta.id = 7u;
    meta.dropped = clip.dropped;
    meta.start_ticks = clip.start_ticks;
    meta.tick_hz = 24000000u;
    meta.tscale_fs = UINT64_C(41666667);
    meta.samples = 2u;
    meta.duration_ticks = 240u;
    meta.sample_rate_hz = 400u;
    meta.fps_num = 60000u;
    meta.fps_den = 1001u;
    meta.gscale_ppb = 1250000u;
    meta.scale_flags = FX_Z63_GYRO_SCALE_FPS_SCALED | FX_Z63_GYRO_SCALE_MEASURED_RATE;
    memset(&rep, 0, sizeof(rep));
    rep.result = FX_OK;
    rep.value[0] = 1u;
    rep.bytes = sizeof(meta);
    memcpy(rep.data, &meta, sizeof(meta));
    gyro_writer_reply(&w, &api, &rep);

    assert(gyro_writer_submit(&w, &c, &api, 42u));
    assert(g_last_op == FX_Z63_GYRO_CLIP_TIMING);
    FxZ63GyroClipTiming timing = {400,500,740,900,1,7,24000000,7};
    rep = (FxServiceReply){.value={1,3,2,0},.bytes=sizeof(timing)};
    memcpy(rep.data, &timing, sizeof(timing));
    gyro_writer_reply(&w, &api, &rep);
    assert(gyro_writer_submit(&w, &c, &api, 42u));
    assert(g_last_op == FX_Z63_GYRO_FILE_OPEN);
    assert(!strcmp(g_last_open_path,"A:\\DCIM\\100NCZ_6\\DSC_0001.grt"));
    gyro_writer_reply(&w, &api, &(FxServiceReply){.value={8}});
    assert(gyro_writer_submit(&w, &c, &api, 42u));
    assert(g_last_op == FX_Z63_GYRO_FILE_WRITE && g_written_len == 144);
    assert(!memcmp(g_written_buf,"M6GAGRY2",8));
    assert(!memcmp(g_written_buf+8,&meta,sizeof(meta)));
    assert(!memcmp(g_written_buf+96,&timing,sizeof(timing)));

    GyroClipWriter advertised = w;
    /* Simulate shutdown at the header or during the first transfer, an
     * unconfirmed reply, and a bad cumulative count. Never publish a prefix. */
    for (unsigned test = 0; test < 5; ++test) {
        GyroClipWriter fast = w;
        fast.clip_samples = 65u;
        FxSdkClient client = c;
        if (test == 0) gyro_writer_finish(&fast, 0);
        gyro_writer_reply(&fast, &api, &(FxServiceReply){.value={0,64}});
        if (test != 0) {
            assert(gyro_writer_submit(&fast, &client, &api, 42u));
            assert(g_last_op == FX_Z63_GYRO_WRITE_PACKETS);
            if (test == 1 || test == 2) gyro_writer_finish(&fast, test == 2);
            if (test != 2)
                gyro_writer_reply(&fast, &api, &(FxServiceReply){.value={64,test==3?63:64}});
            if (test == 4) {
                assert(gyro_writer_submit(&fast, &client, &api, 42u));
                assert(g_last_op == FX_Z63_GYRO_WRITE_PACKETS);
                gyro_writer_reply(&fast, &api, &(FxServiceReply){.value={1,65}});
            }
        }
        assert(gyro_writer_submit(&fast, &client, &api, 42u));
        assert(g_last_op == FX_Z63_GYRO_FILE_CLOSE);
        gyro_writer_reply(&fast, &api, &(FxServiceReply){0});
        assert(gyro_writer_submit(&fast, &client, &api, 42u));
        assert(g_last_op == (test == 4 ? FX_Z63_GYRO_FILE_RENAME : FX_Z63_GYRO_FILE_REMOVE));
    }
    gyro_writer_reply(&w, &api, &(FxServiceReply){0});
    assert(gyro_writer_submit(&w, &c, &api, 42u));
    assert(g_last_op == FX_Z63_GYRO_CLIP_PACKETS);
    gyro_writer_reply(&w, &api, &(FxServiceReply){.result=FX_BUSY});
    assert(!gyro_writer_submit(&w, &c, &api, 42u));
    api.time_ms += GYRO_WRITER_BUSY_MS;
    assert(gyro_writer_submit(&w, &c, &api, 42u));
    assert(g_last_op == FX_Z63_GYRO_CLIP_PACKETS);
    rep = (FxServiceReply){.value={2},.bytes=352};
    for (unsigned i=0; i<rep.bytes; ++i) rep.data[i]=(uint8_t)i;
    gyro_writer_reply(&w, &api, &rep);
    assert(gyro_writer_submit(&w, &c, &api, 42u));
    assert(g_last_op == FX_Z63_GYRO_FILE_WRITE && g_written_len == 496);
    assert(!memcmp(g_written_buf+144,rep.data,rep.bytes));
    gyro_writer_reply(&w, &api, &(FxServiceReply){0});
    /* Longer than the old retry budget. A busy close must neither
     * abandon the handle nor publish an unconfirmed release. */
    {
        GyroClipWriter b = w;
        assert(gyro_writer_submit(&b, &c, &api, 42u) && g_last_op == FX_Z63_GYRO_CLIP_PACKETS);
        gyro_writer_reply(&b, &api, &(FxServiceReply){0});
        const unsigned ops[] = {FX_Z63_GYRO_FILE_CLOSE, FX_Z63_GYRO_FILE_RENAME,
                                FX_Z63_GYRO_CLIP_RELEASE, FX_Z63_GYRO_PUBLISH};
        for (unsigned j = 0; j < 4; ++j) {
            if (j < 3) {
                for (unsigned i = 0; i < 70; ++i) {
                    assert(gyro_writer_submit(&b, &c, &api, 42u) && g_last_op == ops[j]);
                    gyro_writer_reply(&b, &api, &(FxServiceReply){.result=i == 69 && j == 2 ? FX_STATE : FX_BUSY});
                    assert(!gyro_writer_submit(&b, &c, &api, 42u));
                    api.time_ms += GYRO_WRITER_RETRY_MS;
                }
            }
            assert(gyro_writer_submit(&b, &c, &api, 42u) && g_last_op == ops[j]);
            gyro_writer_reply(&b, &api, &(FxServiceReply){0});
        }
        assert(!gyro_writer_busy(&b) && b.clips_done == 1);
    }
    const unsigned end[] = {FX_Z63_GYRO_CLIP_PACKETS, FX_Z63_GYRO_FILE_CLOSE,
        FX_Z63_GYRO_FILE_RENAME, FX_Z63_GYRO_CLIP_RELEASE, FX_Z63_GYRO_PUBLISH};
    for (unsigned i=0; i<sizeof(end)/sizeof(*end); ++i) {
        assert(gyro_writer_submit(&w, &c, &api, 42u) && g_last_op == end[i]);
        gyro_writer_reply(&w, &api, &(FxServiceReply){0});
    }
    assert(!strcmp(g_last_open_path,g_last_rename_from));
    assert(!strcmp(g_last_rename_to,"A:\\DCIM\\100NCZ_6\\DSC_0001.graw"));
    assert(w.clips_done==1 && !gyro_writer_busy(&w));
    /* GRAW counts once, even if CSV fails or STOP arrives during a drain. */
    for (unsigned test=0; test<4; ++test) {
        GyroClipWriter run = advertised;
        if (test != 3) run.clip_dropped = 0;
        gyro_writer_reply(&run, &api, &(FxServiceReply){.value={0,64}});
        const char *ends[] = {".grt", ".gct"};
        const char *names[] = {"DSC_0001.graw", "DSC_0001.gcsv"};
        for (unsigned k=0; k<2; ++k) {
            if (k) {
                assert(gyro_writer_submit(&run,&c,&api,42u) && g_last_op==FX_Z63_GYRO_FILE_OPEN);
                assert(strstr(g_last_open_path,ends[k]));
                gyro_writer_reply(&run,&api,&(FxServiceReply){.value={9}});
            }
            assert(gyro_writer_submit(&run,&c,&api,42u) && g_last_op==FX_Z63_GYRO_WRITE_PACKETS);
            int bad = k==1 && test==1;
            int stop = k==1 && test==2;
            if (stop) gyro_writer_finish(&run,1);
            else gyro_writer_reply(&run,&api,&(FxServiceReply){.value={2,bad?1:2}});
            assert(gyro_writer_submit(&run,&c,&api,42u) && g_last_op==FX_Z63_GYRO_FILE_CLOSE);
            gyro_writer_reply(&run,&api,&(FxServiceReply){0});
            assert(gyro_writer_submit(&run,&c,&api,42u));
            if (bad || stop) {
                assert(g_last_op==FX_Z63_GYRO_FILE_REMOVE && strstr(g_last_remove_path,ends[k]));
                if (bad) assert(run.last_error==FX_INTEGRITY);
                gyro_writer_reply(&run,&api,&(FxServiceReply){0});
                break;
            }
            assert(g_last_op==FX_Z63_GYRO_FILE_RENAME && strstr(g_last_rename_from,ends[k]));
            assert(strstr(g_last_rename_to,names[k]));
            gyro_writer_reply(&run,&api,&(FxServiceReply){.value={0,0x47435356u}});
            if (test==3) break;
        }
        assert(run.clips_done==1);
        assert(gyro_writer_submit(&run,&c,&api,42u) && g_last_op==FX_Z63_GYRO_CLIP_RELEASE);
    }
}

static void test_clip_writer_empty_and_finish_cleanup(void) {
    reset_mock();
    GyroClipWriter w;
    FxSdkClient c = {0u, 0u};
    FxServiceModule api;
    memset(&api, 0, sizeof(api));
    api.time_ms = 2000u;
    gyro_writer_reset(&w);

    /* Empty clip (no samples, no dropped) -> directly RELEASE -> PUBLISH */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    FxZ63GyroClip empty;
    memset(&empty, 0, sizeof(empty));
    empty.id = 9u;
    empty.start_ticks = UINT64_MAX;
    FxServiceReply rep;
    memset(&rep, 0, sizeof(rep));
    rep.value[0] = 1u;
    rep.bytes = sizeof(empty);
    memcpy(rep.data, &empty, sizeof(empty));
    gyro_writer_reply(&w, &api, &rep);

    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_CLIP_RELEASE);
    memset(&rep, 0, sizeof(rep));
    gyro_writer_reply(&w, &api, &rep);

    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_PUBLISH);
    gyro_writer_reply(&w, &api, &rep);
    assert(!gyro_writer_busy(&w));
    assert(w.clips_done == 0u);

    /* A legacy provider cannot publish GRAW2 with EVR data. */
    gyro_writer_reset(&w);
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    FxZ63GyroClip clip;
    memset(&clip, 0, sizeof(clip));
    clip.id = 10u;
    clip.start_ticks = 10u;
    clip.tick_hz = 24000000u;
    clip.samples = 1u;
    strcpy(clip.path, "A:\\DCIM\\100NCZ_6\\DSC_0002.~OV");
    memset(&rep, 0, sizeof(rep));
    rep.value[0] = 1u;
    rep.bytes = sizeof(clip);
    memcpy(rep.data, &clip, sizeof(clip));
    gyro_writer_reply(&w, &api, &rep);

    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1); /* CLIP_META */
    assert(g_last_op == FX_Z63_GYRO_CLIP_META);
    memset(&rep, 0, sizeof(rep));
    rep.result = FX_ARGUMENT;
    gyro_writer_reply(&w, &api, &rep);
    assert(gyro_writer_submit(&w, &c, &api, 42u));
    assert(g_last_op == FX_Z63_GYRO_CLIP_RELEASE && !g_last_open_path[0]);
}

int main(void) {
    FxSdkClient client = {0};
    FxServiceModule api = {0};
    assert(fx_sdk_z63_gyro_clip_results(&client, &api, 42u, 55u, 0u) == FX_ARGUMENT);
    assert(fx_sdk_z63_gyro_clip_results(&client, &api, 42u, 55u, 5u) == FX_ARGUMENT);
    assert(fx_sdk_z63_gyro_clip_packets(&client, &api, 42u, 55u, 0u) == FX_ARGUMENT);
    assert(fx_sdk_z63_gyro_clip_packets(&client, &api, 42u, 55u, 5u) == FX_ARGUMENT);
    assert(!g_call_count);
    assert(fx_sdk_z63_gyro_clip_results(&client, &api, 42u, 55u, 4u) == FX_OK);
    FxZ63GyroClipRequest request;
    assert(g_last_op == 19u && g_last_bytes == sizeof(request));
    memcpy(&request, g_last_data, sizeof(request));
    assert(request.id == 55u && request.max_samples == 4u);
    assert(sizeof(FxZ63GyroResultWire) == 176u && offsetof(FxZ63GyroResultWire, data) == 44u);
    test_policy_paths_and_gcsv_format();
    test_policy_ring_timeline_and_status();
    test_clip_writer_full_export();
    test_clip_writer_empty_and_finish_cleanup();
    printf("GYRO_SIDECAR HOST TESTS PASS\n");
    return 0;
}
"""


class GyroSidecarHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR, allow_prerelease=True)
        if not manifest["compat"]["verified_hardware"]:
            with self.assertRaises(SystemExit):
                bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "gyro_sidecar")
        self.assertEqual(manifest["version"], "0.6.3")
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertEqual(manifest["includes"], ["include"])
        self.assertEqual(
            manifest["requires"],
            [
                "service:camera.motion.gyro",
                "service:card.files",
                "service:z63.menu",
                "service:z63.gate",
            ],
        )
        readme = (PLUGIN_DIR / "README.md").read_text(encoding="utf-8")
        self.assertIn("camera.motion.gyro", readme)
        self.assertIn("z63-known-issues-20261224.md", readme)
        self.assertIn("scale", readme)
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/gyro_sidecar/plugin.json",
                "plugins/gyro_sidecar/src/module.c",
                "plugins/gyro_sidecar/include/fenestra_z63_sdk.h",
                "plugins/gyro_sidecar/README.md",
            ])
        )

    def test_abi_header_matches_fenestra_ext_abi(self) -> None:
        local_hdr = (PLUGIN_DIR / "include/fenestra_z63_sdk.h").read_text(encoding="utf-8")
        for token in (
            'FX_Z63_MENU_BINDING "z63.menu"',
            'FX_Z63_GATE_BINDING "z63.gate"',
            'FX_Z63_GYRO_BINDING "camera.motion.gyro"',
            "FX_Z63_MENU_PLACE_CAT_ASSIST",
            "FX_Z63_MENU_PLACE_CAT_DEBUG",
            "FX_Z63_GATE_LOOKUP = 16u",
            "FX_Z63_GYRO_CLIP_GET = 11u",
            "FX_Z63_GYRO_CLIP_SAMPLES = 12u",
            "FX_Z63_GYRO_CLIP_RELEASE = 13u",
            "FX_Z63_GYRO_CLIP_META = 14u",
            "FX_Z63_GYRO_RATE_CONFIG = 15u",
            "FX_Z63_GYRO_CLIP_RAW_SAMPLES = 16u",
            "FX_Z63_GYRO_CLIP_TIMING = 17u",
            "FX_Z63_GYRO_CLIP_MOTION = 18u", "FxZ63GyroMotionWire",
            "FX_Z63_GYRO_CLIP_RESULTS = 19u", "FxZ63GyroResultWire",
            "FX_Z63_GYRO_CLIP_PACKETS = 20u", "fx_sdk_z63_gyro_clip_packets",
            "FX_Z63_GYRO_MAX_RESULTS 4u", "fx_sdk_z63_gyro_clip_results",
            "FxZ63GyroRawWire", "FxZ63GyroClipTiming",
            "FX_Z63_GYRO_BASE_GSCALE_PPB 1000000u",
            "FxZ63GyroClipMeta",
            "FxZ63GyroRateConfig",
        ):
            self.assertIn(token, local_hdr)
        sdk_root = Path(os.environ.get("FENESTRA_SDK_DIR") or (REPO_ROOT.parent / "M6GA-Fenestra"))
        ext_abi = sdk_root / "src/platform/z63_c201/z63_ext_abi.h"
        if ext_abi.is_file():
            ext_text = ext_abi.read_text(encoding="utf-8")
            self.assertIn("Z63_FEATURE_GYRO_GCSV = 5u", ext_text)
            self.assertIn("FX_Z63_MENU2_CONTROL_LIST", ext_text)

    def test_runtime_with_sdk(self) -> None:
        sdk = Path(os.environ.get("FENESTRA_SDK_DIR", "")) / "include"
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc or not (sdk / "fenestra_sdk.h").is_file():
            self.skipTest("host compiler and FENESTRA_SDK_DIR required")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "gyro_runtime.exe"
            subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                            f"-I{PLUGIN_DIR / 'include'}", f"-I{sdk}",
                            *map(str, (PLUGIN_DIR / "src").glob("*.c")),
                            str(PLUGIN_DIR / "tests/runtime.c"), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

    def test_policy_and_clip_writer_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / "fenestra_sdk.h").write_text(MOCK_FENESTRA_SDK_H, encoding="utf-8")
            driver = tdir / "driver.c"
            driver.write_text(HOST_DRIVER_C, encoding="utf-8")
            exe = tdir / ("gyro_test.exe" if sys.platform == "win32" else "gyro_test")
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{tdir}",
                    f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "src/gyro_sidecar_policy.c"),
                    str(PLUGIN_DIR / "src/gyro_clip_writer.c"),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("GYRO_SIDECAR HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
