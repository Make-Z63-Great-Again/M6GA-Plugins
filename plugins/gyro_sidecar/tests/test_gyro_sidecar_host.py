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
    assert(strstr(header, "# scale_flags,0x3,uncalibrated\n") != NULL);
    hmeta.gscale_ppb = 1250000u;
    assert(gyro_sidecar_format_header_ex(header, sizeof(header), &hmeta) > 0);
    assert(strstr(header, "# scale_flags,0x7,calibrated\n") != NULL);
    hmeta.tick_hz = hmeta.fps_num = hmeta.fps_den = hmeta.sample_rate_hz = UINT32_MAX;
    hmeta.gscale_ppb = hmeta.scale_flags = hmeta.dropped = UINT32_MAX;
    hmeta.tscale_fs = UINT64_MAX;
    assert(gyro_sidecar_format_header_ex(header, sizeof(header), &hmeta) > 0);
    gyro_packet_stats stats = {.first = 1u, .last = 1001001u, .fresh = 61u};
    hmeta.packets = &stats;
    char extended[FX_Z63_GYRO_WRITE_BYTES];
    assert(gyro_sidecar_format_header_ex(extended, sizeof(extended), &hmeta) > 0);
    assert(strstr(extended, "# matched_packet_hz,59.940\n"));
    assert(gyro_sidecar_format_header_ex(extended, strlen(extended), &hmeta) == -1);
    assert(extended[0] == '\0');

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

static void test_ibis_observer_fail_closed(void) {
    ibis_observer observer;
    ibis_observer_reset(&observer);
    const int16_t quiet[6] = {10, -4, 3, 100, 200, -300};
    for (uint64_t ticks = 0u; ticks < 8u; ++ticks)
        assert(ibis_observer_push(&observer, ticks, quiet) == 0);
    assert(observer.status == IBIS_OBSERVER_HOLD);
    assert(observer.fallback == IBIS_FALLBACK_NEED_WINDOW);
    assert(observer.bias[0] == 0 && observer.bias[1] == 0 && observer.bias[2] == 0);
    assert(ibis_observer_push(&observer, 8u, quiet) == 0);
    assert(observer.status == IBIS_OBSERVER_HOLD);
    assert(observer.bias[0] == 0 && observer.bias[1] == 0 && observer.bias[2] == 0);
    assert(ibis_observer_push(&observer, 9u, quiet) == 1);
    assert(ibis_observer_ready(&observer));
    assert(observer.bias[0] == 10 && observer.bias[1] == -4 && observer.bias[2] == 3);

    const int16_t moving[6] = {40, -4, 3, 100, 200, -300};
    assert(ibis_observer_push(&observer, 10u, moving) == 0);
    assert(observer.status == IBIS_OBSERVER_HOLD);
    assert(!ibis_observer_ready(&observer));
    assert(observer.bias[0] == 0 && observer.bias[1] == 0 && observer.bias[2] == 0);
    assert(ibis_observer_push(&observer, 10u, quiet) == 0);
    assert(observer.status == IBIS_OBSERVER_REJECT);
    assert(observer.bias[0] == 0 && observer.bias[1] == 0 && observer.bias[2] == 0);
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

    /* R3 provides op 14 but not op 17. Keep the original three-axis export. */
    assert(gyro_writer_submit(&w, &c, &api, 42u));
    assert(g_last_op == FX_Z63_GYRO_CLIP_TIMING);
    gyro_writer_reply(&w, &api, &(FxServiceReply){.result = FX_ARGUMENT});
    assert(strstr(w.header, "# dropped_samples,3\n") != NULL);
    /* No pre-delete of a preexisting temporary file. */
    memset(&rep, 0, sizeof(rep));
    /* 3. OPEN */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_FILE_OPEN);
    assert(strcmp(g_last_open_path, "A:\\DCIM\\100NCZ_6\\DSC_0001.tmp") == 0);
    rep.value[0] = 5u; /* fd */
    gyro_writer_reply(&w, &api, &rep);

    /* 4. WRITE HEADER */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_FILE_WRITE);
    rep.value[0] = 0u;
    gyro_writer_reply(&w, &api, &rep);

    /* 5. CLIP_SAMPLES returns 2 samples (with FX_BUSY retry once first) */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_CLIP_SAMPLES);
    rep.result = FX_BUSY;
    gyro_writer_reply(&w, &api, &rep);
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 0); /* waiting retry_at */
    api.time_ms += GYRO_WRITER_BUSY_MS;
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_CLIP_SAMPLES);
    FxZ63GyroSampleWire samples[2] = {
        {500u, {10, -20, 30}},
        {740u, {-32768, 0, 32767}},
    };
    memset(&rep, 0, sizeof(rep));
    rep.bytes = sizeof(samples);
    rep.value[0] = 2u;
    memcpy(rep.data, samples, sizeof(samples));
    for (int i = 0; i < 7; ++i) {
        GyroClipWriter bad = w;
        FxServiceReply malformed = rep;
        if (i == 0) malformed.bytes--;
        if (i == 1) malformed.value[0]++;
        if (i == 2) malformed = (FxServiceReply){0};
        if (i >= 3) {
            FxZ63GyroSampleWire wrong[2] = {samples[0], samples[1]};
            if (i == 3) wrong[1].ticks = 500u;
            if (i == 4) wrong[1].ticks = 499u;
            if (i == 5) wrong[0].ticks = 501u;
            if (i == 6) wrong[1].ticks = UINT64_MAX;
            memcpy(malformed.data, wrong, sizeof(wrong));
        }
        gyro_writer_reply(&bad, &api, &malformed);
        assert(bad.failed && bad.last_error && !bad.rows);
        assert(gyro_writer_submit(&bad, &c, &api, 42u));
        assert(g_last_op == FX_Z63_GYRO_FILE_CLOSE);
        gyro_writer_reply(&bad, &api, &(FxServiceReply){0});
        assert(gyro_writer_submit(&bad, &c, &api, 42u));
        assert(g_last_op == FX_Z63_GYRO_FILE_REMOVE && strstr(g_last_remove_path, ".tmp"));
    }
    gyro_writer_reply(&w, &api, &rep);

    /* A duplicate in the next read must not publish a partial file. */
    GyroClipWriter split = w;
    split.clip_samples = 1u;
    assert(gyro_writer_submit(&split, &c, &api, 42u));
    FxServiceReply duplicate = {.bytes = sizeof(samples[1]), .value = {1u}};
    memcpy(duplicate.data, &samples[1], duplicate.bytes);
    gyro_writer_reply(&split, &api, &duplicate);
    assert(split.failed && split.last_error == FX_INTEGRITY);
    gyro_writer_finish(&split, 0);
    assert(gyro_writer_submit(&split, &c, &api, 42u));
    assert(g_last_op == FX_Z63_GYRO_FILE_CLOSE);

    /* 6. CLIP_SAMPLES returns 0 -> triggers BATCH flush */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_CLIP_SAMPLES);
    memset(&rep, 0, sizeof(rep));
    gyro_writer_reply(&w, &api, &rep);

    /* 7. WRITE BATCH */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_FILE_WRITE);
    memset(&rep, 0, sizeof(rep));
    gyro_writer_reply(&w, &api, &rep);

    /* 8. CLOSE */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_FILE_CLOSE);
    GyroClipWriter refused = w;
    gyro_writer_reply(&refused, &api, &(FxServiceReply){.result=FX_INTERRUPTED});
    assert(gyro_writer_submit(&refused, &c, &api, 42u));
    assert(g_last_op == FX_Z63_GYRO_FILE_REMOVE && strstr(g_last_remove_path, ".tmp"));
    assert(refused.last_error && !refused.clips_done);
    gyro_writer_reply(&w, &api, &rep);

    /* Rename directly so a rejected rename cannot destroy the previous file. */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_FILE_RENAME);
    assert(strcmp(g_last_rename_from, "A:\\DCIM\\100NCZ_6\\DSC_0001.tmp") == 0);
    assert(strcmp(g_last_rename_to, "A:\\DCIM\\100NCZ_6\\DSC_0001.gcsv") == 0);
    gyro_writer_reply(&w, &api, &rep);

    /* 11. Publish the read-only IBIS advisory, then release the clip. */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_IBIS_OBSERVER);
    assert(g_last_bytes == sizeof(FxZ63GyroIbisObserver));
    gyro_writer_reply(&w, &api, &rep);

    /* 12. RELEASE */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_CLIP_RELEASE);
    gyro_writer_reply(&w, &api, &rep);

    /* 13. PUBLISH */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_PUBLISH);
    assert(g_last_bytes == sizeof(FxZ63GyroPublish));
    FxZ63GyroPublish pub;
    memcpy(&pub, g_last_data, sizeof(pub));
    assert(pub.clips_done == 1u);
    assert(pub.rows == 2u);
    assert(pub.last_error == 0u);
    gyro_writer_reply(&w, &api, &rep);

    assert(!gyro_writer_busy(&w));
    assert(w.clips_done == 1u);
    assert(strstr(g_written_buf, "gscale,0.00125\n") != NULL);
    assert(strstr(g_written_buf, "# fps,60000/1001\n") != NULL);
    assert(strstr(g_written_buf, "# sample_rate_hz,400\n") != NULL);
    assert(strstr(g_written_buf, "# scale_flags,0x3,uncalibrated\n") != NULL);
    assert(strstr(g_written_buf, "0,10,-20,30\n") != NULL);
    assert(strstr(g_written_buf, "240,-32768,0,32767\n") != NULL);
}

static void test_clip_writer_meta_fallback_old_port(void) {
    reset_mock();
    GyroClipWriter w;
    FxSdkClient c = {0u, 0u};
    FxServiceModule api;
    memset(&api, 0, sizeof(api));
    api.time_ms = 3000u;
    gyro_writer_reset(&w);

    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    FxZ63GyroClip clip;
    memset(&clip, 0, sizeof(clip));
    clip.id = 11u;
    clip.start_ticks = 100u;
    clip.tick_hz = 24000000u;
    clip.samples = 1u;
    strcpy(clip.path, "A:\\DCIM\\100NCZ_6\\DSC_0003.~OV");
    FxServiceReply rep;
    memset(&rep, 0, sizeof(rep));
    rep.result = FX_OK;
    rep.value[0] = 1u;
    rep.bytes = sizeof(clip);
    memcpy(rep.data, &clip, sizeof(clip));
    gyro_writer_reply(&w, &api, &rep);

    /* Old Port refuses CLIP_META (op 14) with FX_ARGUMENT */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_CLIP_META);
    memset(&rep, 0, sizeof(rep));
    rep.result = FX_ARGUMENT;
    gyro_writer_reply(&w, &api, &rep);

    memset(&rep, 0, sizeof(rep));
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_FILE_OPEN);
    rep.value[0] = 6u;
    gyro_writer_reply(&w, &api, &rep);

    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_FILE_WRITE);
    assert(strstr(g_written_buf, "gscale,0.001\n") != NULL);
    assert(strstr(g_written_buf, "tscale,0.000000041666667\n") != NULL);
    assert(strstr(g_written_buf, "# ibis_observer,") != NULL);
    assert(strstr(g_written_buf, "t,gx,gy,gz\n") != NULL);
    assert(strstr(g_written_buf, "# fps,") == NULL);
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

    /* Finish mid-open with no rows -> closes and removes temp */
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
    rep.result = FX_ARGUMENT; /* simulate old Port fallback */
    gyro_writer_reply(&w, &api, &rep);

    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1); /* OPEN */
    gyro_writer_finish(&w, 1); /* reply lost */
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_FILE_CLOSE);
    memset(&rep, 0, sizeof(rep));
    gyro_writer_reply(&w, &api, &rep);
    assert(gyro_writer_submit(&w, &c, &api, 42u) == 1);
    assert(g_last_op == FX_Z63_GYRO_FILE_REMOVE);
    assert(strcmp(g_last_remove_path, "A:\\DCIM\\100NCZ_6\\DSC_0002.tmp") == 0);
}

int main(void) {
    FxSdkClient client = {0};
    FxServiceModule api = {0};
    assert(fx_sdk_z63_gyro_clip_results(&client, &api, 42u, 55u, 0u) == FX_ARGUMENT);
    assert(fx_sdk_z63_gyro_clip_results(&client, &api, 42u, 55u, 5u) == FX_ARGUMENT);
    assert(!g_call_count);
    assert(fx_sdk_z63_gyro_clip_results(&client, &api, 42u, 55u, 4u) == FX_OK);
    FxZ63GyroClipRequest request;
    assert(g_last_op == 19u && g_last_bytes == sizeof(request));
    memcpy(&request, g_last_data, sizeof(request));
    assert(request.id == 55u && request.max_samples == 4u);
    assert(sizeof(FxZ63GyroResultWire) == 176u && offsetof(FxZ63GyroResultWire, data) == 44u);
    test_policy_paths_and_gcsv_format();
    test_policy_ring_timeline_and_status();
    test_ibis_observer_fail_closed();
    test_clip_writer_full_export();
    test_clip_writer_meta_fallback_old_port();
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
        self.assertEqual(manifest["version"], "0.5.1")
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
                    str(PLUGIN_DIR / "src/ibis_observer.c"),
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
