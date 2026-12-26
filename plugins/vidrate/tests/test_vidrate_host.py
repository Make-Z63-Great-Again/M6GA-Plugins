"""Host unit tests for the portable vidrate plugin."""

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
SDK_ROOT = Path(os.environ.get("FENESTRA_SDK_DIR") or (REPO_ROOT.parent / "M6GA-Fenestra"))

MOCK_FXHOST_H = r"""
#ifndef FXHOST_H
#define FXHOST_H
#include <stdint.h>

#if __has_include("fenestra.h")
#include "fenestra.h"
#else
typedef int32_t FxResult;
#define FX_OK 0
#define FX_ARGUMENT 1
#define FX_STATE 2
#define FX_CAPABILITY 3
#define FX_BUSY 5
#define FX_STALE 6
#define FX_TIMEOUT 7
#define FX_IO 8
#define FX_INTEGRITY 10
#endif

typedef struct {
    uint32_t result;
    uint32_t bytes;
    uint8_t data[1024];
} FxServiceReply;

typedef struct {
    uint32_t abi;
} FxModuleServices;

enum {
    FXH_PLACE_PHOTO = 1u,
    FXH_PLACE_VIDEO,
    FXH_PLACE_FOCUS,
    FXH_PLACE_SYSTEM,
    FXH_PLACE_NATIVE_SETUP = 6u,
    FXH_PLACE_NATIVE_VIDEO_NRAW,
    FXH_PLACE_NATIVE_VIDEO_EXTRA,
    FXH_PLACE_NATIVE_VIDEO_FILE,
    FXH_PLACE_NATIVE_VIDEO_TONE,
    FXH_PLACE_NATIVE_MONITOR_ASSIST,
    FXH_PLACE_NATIVE_MONITOR_ROW,
    FXH_PLACE_NATIVE_SOUND_ROW,
    FXH_PLACE_NATIVE_PHOTO_IMAGE,
    FXH_PLACE_NATIVE_PHOTO_AREA,
    FXH_PLACE_NATIVE_PHOTO_TONE,
    FXH_PLACE_NATIVE_AF_ROW,
    FXH_PLACE_ASSIST = 18u,
    FXH_PLACE_DEBUG = 19u
};

typedef struct {
    const char *id;
    void (*body)(void);
    uint32_t rows;
    uint32_t status_rows;
    uint32_t place;
    const char *title, *title_en;
    const char *help_zh, *help_en;
    const char *const *row_help_zh;
    const char *const *row_help_en;
    const char *const *row_titles;
} FxhConfig;

int fxh_entry(const FxModuleServices *base, const FxhConfig *config);
int fxh_stopping(void);
void fxh_sleep(uint32_t ms);
uint32_t fxh_ms(void);
int fxh_wait_ui(uint32_t max_ms);
FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding);
FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data,
                  uint32_t bytes, const FxServiceReply **reply);
int fxh_load(const char *path, void *buf, uint32_t cap);
int fxh_save(const char *path, const void *buf, uint32_t len);
void fxh_row(uint32_t row, const char *utf8);
void fxh_rows2(uint32_t row, const char *a, const char *b);
int fxh_rows_show(void);
uint32_t fxh_presses(uint32_t row);
char *fxh_put(char *o, const char *s);
char *fxh_num(char *o, uint64_t v);
#endif
"""

HOST_DRIVER_C = r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "module.c"

static int g_has_cfg;
static char g_cfg_data[32];
static uint32_t g_cfg_len;
static int g_save_cfg_count;
static char g_log_data[4096];
static uint32_t g_log_len;
static int g_save_log_count;
static int g_rows_shown;
static int g_open_h265_ok;
static int g_open_prores_ok;
static int g_inject_stale_once, g_bad_readback, g_busy_clear;
static int g_h265_set_calls;
static int g_prores_set_calls;
static uint32_t g_last_h265_percent;
static uint32_t g_last_prores_grade;
static RwhqStatus g_h265_st;
static ProresGradeStatus g_prores_st;
static uint32_t g_press_now[2];
static uint32_t g_press_step[8][2];
static uint32_t g_press_steps;
static uint32_t g_sleep_count;
static uint32_t g_sleep_limit;
static uint32_t g_now_ms;
static uint32_t g_end_rec_at;
static char g_rows[3][128];
static FxhConfig g_cfg_seen;
static FxServiceReply g_reply;

char *fxh_put(char *o, const char *s) {
    while (*s) *o++ = *s++;
    *o = 0;
    return o;
}

char *fxh_num(char *o, uint64_t v) {
    char t[24];
    uint32_t n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) *o++ = t[--n];
    *o = 0;
    return o;
}

uint32_t fxh_ms(void) { return g_now_ms; }

static void reset_env(void) {
    memset(set, 0, sizeof(set));
    memset(used, 0, sizeof(used));
    memset(saved, 0, sizeof(saved));
    memset(failed, 0, sizeof(failed));
    memset(clearing, 0, sizeof(clearing));
    memset(port, 0, sizeof(port));
    memset(&h265, 0, sizeof(h265));
    memset(&prores, 0, sizeof(prores));
    memset(text, 0, sizeof(text));
    end = text;
    line_phase = UINT32_MAX;
    line_take = line_result = 0u;

    g_has_cfg = 0;
    memset(g_cfg_data, 0, sizeof(g_cfg_data));
    g_cfg_len = 0u;
    g_save_cfg_count = 0;
    memset(g_log_data, 0, sizeof(g_log_data));
    g_log_len = 0u;
    g_save_log_count = 0;
    g_rows_shown = 0;
    g_open_h265_ok = 1;
    g_open_prores_ok = 1;
    g_inject_stale_once = g_bad_readback = g_busy_clear = 0;
    g_h265_set_calls = 0;
    g_prores_set_calls = 0;
    g_last_h265_percent = 0u;
    g_last_prores_grade = 0u;

    memset(&g_h265_st, 0, sizeof(g_h265_st));
    g_h265_st.size = sizeof(g_h265_st);
    g_h265_st.version = RWHQ_VERSION;
    g_h265_st.revision = 1u;
    g_h265_st.available = 1u;
    g_h265_st.writable = 1u;
    g_h265_st.percent = 100u;

    memset(&g_prores_st, 0, sizeof(g_prores_st));
    g_prores_st.ready = 1u;

    memset(g_press_now, 0, sizeof(g_press_now));
    memset(g_press_step, 0, sizeof(g_press_step));
    g_press_steps = 0u;
    g_sleep_count = 0u;
    g_sleep_limit = 0u;
    g_now_ms = 1000u;
    g_end_rec_at = 0u;
    memset(g_rows, 0, sizeof(g_rows));
    memset(&g_cfg_seen, 0, sizeof(g_cfg_seen));
    memset(&g_reply, 0, sizeof(g_reply));
}

int fxh_entry(const FxModuleServices *base, const FxhConfig *config) {
    (void)base;
    g_cfg_seen = *config;
    config->body();
    return 0;
}

int fxh_stopping(void) { return g_sleep_count >= g_sleep_limit; }

void fxh_sleep(uint32_t ms) {
    g_now_ms += ms;
    if (g_sleep_count < g_press_steps) {
        for (uint32_t i = 0; i < 2u; ++i) g_press_now[i] += g_press_step[g_sleep_count][i];
    }
    ++g_sleep_count;
    if (g_bad_readback == 2 && g_sleep_count == 2u) g_prores_st.ready = 0u;
    if (g_bad_readback == 4 && g_sleep_count == 2u) {
        g_prores_st.recording = 2u;
        g_prores_st.ready = 0u;
    }
    if (g_bad_readback == 5 && g_sleep_count == 2u) {
        g_h265_st.available = g_h265_st.writable = 0u;
        g_h265_st.blocked_by = RWHQ_REASON_NO_HOOK;
    }
    if (g_bad_readback == 5 && g_sleep_count == 4u) {
        g_h265_st.available = g_h265_st.writable = 1u;
        g_h265_st.blocked_by = RWHQ_REASON_NONE;
    }
    if (g_end_rec_at && g_sleep_count == g_end_rec_at) {
        g_prores_st.recording = 0u;
    }
}

int fxh_wait_ui(uint32_t max_ms) { (void)max_ms; return 1; }

FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding) {
    if (strcmp(name, H265_RATE_NAME) == 0) {
        assert(version == H265_RATE_VERSION);
        if (!g_open_h265_ok) { *binding = 0u; return FX_CAPABILITY; }
        *binding = 11u;
        return FX_OK;
    }
    if (strcmp(name, PRORES_GRADE_NAME) == 0) {
        assert(version == PRORES_GRADE_VERSION);
        if (!g_open_prores_ok) { *binding = 0u; return FX_CAPABILITY; }
        *binding = 22u;
        return FX_OK;
    }
    assert(0 && "unexpected service");
    return FX_ARGUMENT;
}

FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data,
                  uint32_t bytes, const FxServiceReply **reply) {
    memset(&g_reply, 0, sizeof(g_reply));
    if (binding == 11u) {
        if (operation == RWHQ_OP_STATUS) {
            assert(bytes == 0u);
            if (g_bad_readback == 1 && g_h265_set_calls) g_h265_st.formats = 0u;
            memcpy(g_reply.data, &g_h265_st, sizeof(g_h265_st));
            g_reply.bytes = (uint32_t)sizeof(g_h265_st);
            if (reply) *reply = &g_reply;
            return FX_OK;
        }
        if (operation == RWHQ_OP_SET) {
            RwhqRequest q;
            assert(bytes == sizeof(q));
            memcpy(&q, data, sizeof(q));
            assert(rwhq_request_validate(&q, bytes) == RWHQ_REASON_NONE);
            if (g_inject_stale_once) {
                g_inject_stale_once = 0;
                g_h265_st.revision++;
                memcpy(g_reply.data, &g_h265_st, sizeof(g_h265_st));
                g_reply.bytes = (uint32_t)sizeof(g_h265_st);
                g_reply.result = FX_STALE;
                if (reply) *reply = &g_reply;
                return FX_STALE;
            }
            assert(q.expected_revision == g_h265_st.revision);
            if (g_prores_st.recording) {
                g_reply.result = FX_BUSY;
                if (reply) *reply = &g_reply;
                return FX_BUSY;
            }
            ++g_h265_set_calls;
            g_last_h265_percent = q.percent;
            g_h265_st.percent = q.percent;
            g_h265_st.formats = q.formats;
            if (g_bad_readback != 3) g_h265_st.revision++;
            memcpy(g_reply.data, &g_h265_st, sizeof(g_h265_st));
            g_reply.bytes = (uint32_t)sizeof(g_h265_st);
            if (reply) *reply = &g_reply;
            return FX_OK;
        }
        if (operation == RWHQ_OP_CLEAR) {
            if (g_busy_clear) { g_busy_clear = 0; return FX_BUSY; }
            if (g_bad_readback == 6 && g_h265_st.percent != 100u) {
                RwhqStatus ack = g_h265_st;
                ack.percent = 100u;
                ack.formats = 0u;
                ++ack.revision;
                memcpy(g_reply.data, &ack, sizeof ack);
                g_reply.bytes = sizeof ack;
                *reply = &g_reply;
                return FX_OK; /* the status read will disagree */
            }
            g_h265_st.percent = 100u;
            g_h265_st.formats = 0u;
            g_h265_st.revision++;
            memcpy(g_reply.data, &g_h265_st, sizeof(g_h265_st));
            g_reply.bytes = (uint32_t)sizeof(g_h265_st);
            if (reply) *reply = &g_reply;
            return FX_OK;
        }
    }
    if (binding == 22u) {
        if (operation == PRORES_GRADE_STATUS) {
            assert(bytes == 0u);
            if (g_bad_readback == 1 && g_prores_set_calls) g_prores_st.active = 0u;
            memcpy(g_reply.data, &g_prores_st, sizeof(g_prores_st));
            g_reply.bytes = (uint32_t)sizeof(g_prores_st);
            if (reply) *reply = &g_reply;
            return FX_OK;
        }
        if (operation == PRORES_GRADE_SET) {
            ProresGradeSet q;
            assert(bytes == sizeof(q));
            memcpy(&q, data, sizeof(q));
            RwprPolicyRecord rec;
            memcpy(&rec, q.policy, sizeof(rec));
            assert(rwpr_policy_valid(&rec));
            assert(rec.grades == 0xFu);
            if (g_prores_st.recording) {
                g_reply.result = FX_BUSY;
                if (reply) *reply = &g_reply;
                return FX_BUSY;
            }
            ++g_prores_set_calls;
            g_last_prores_grade = q.grade;
            g_prores_st.grade = q.grade;
            g_prores_st.active = q.grade != 0u;
            memcpy(g_reply.data, &g_prores_st, sizeof(g_prores_st));
            g_reply.bytes = (g_bad_readback == 3 && q.grade) ? 0u : (uint32_t)sizeof(g_prores_st);
            if (reply) *reply = &g_reply;
            return FX_OK;
        }
    }
    return FX_ARGUMENT;
}

int fxh_load(const char *path, void *buf, uint32_t cap) {
    assert(strcmp(path, "VIDRATE.CFG") == 0);
    if (!g_has_cfg) return -1;
    uint32_t n = g_cfg_len < cap ? g_cfg_len : cap;
    memcpy(buf, g_cfg_data, n);
    return (int)n;
}

int fxh_save(const char *path, const void *buf, uint32_t len) {
    if (strcmp(path, "VIDRATE.CFG") == 0) {
        assert(len < sizeof(g_cfg_data));
        memcpy(g_cfg_data, buf, len);
        g_cfg_data[len] = '\0';
        g_cfg_len = len;
        g_has_cfg = 1;
        ++g_save_cfg_count;
        return 0;
    }
    if (strcmp(path, "VIDRATE.LOG") == 0) {
        assert(len < sizeof(g_log_data));
        memcpy(g_log_data, buf, len);
        g_log_data[len] = '\0';
        g_log_len = len;
        ++g_save_log_count;
        return 0;
    }
    assert(0 && "unexpected file path");
    return -1;
}

void fxh_rows2(uint32_t row, const char *a, const char *b) {
    assert(row < 3u);
    snprintf(g_rows[row], sizeof(g_rows[row]), "%s%s", a ? a : "", b ? b : "");
}

void fxh_row(uint32_t row, const char *utf8) {
    fxh_rows2(row, utf8, 0);
}

int fxh_rows_show(void) { ++g_rows_shown; return 1; }
uint32_t fxh_presses(uint32_t row) { assert(row < 2u); return g_press_now[row]; }

static void test_default_stock_boot(void) {
    reset_env();
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_cfg_seen.place == FXH_PLACE_NATIVE_VIDEO_FILE);
    assert(g_cfg_seen.rows == 3u);
    assert(g_cfg_seen.status_rows == (1u << 2));
    assert(g_rows_shown == 1);
    assert(g_save_log_count == 1);
    assert(g_save_cfg_count == 0);
    assert(strcmp(g_rows[0], "H.265 码率: 100%, 原厂") == 0);
    assert(strcmp(g_rows[1], "ProRes 422: HQ, 原厂") == 0);
    assert(strcmp(g_rows[2], "状态: 关闭, 原厂码率") == 0);
    assert(g_log_len > 0u && strstr(g_log_data, "VIDRATE 0.1.2") != NULL);
    assert(strstr(g_log_data, "prores 0 ready 1 reason 0\r\n"));
}

static void test_prores_capability_log(void) {
    reset_env();
    g_now_ms = 10687u;
    g_prores_st.ready = 0u;
    g_prores_st.reason = FX_CAPABILITY;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_save_log_count == 1 && g_prores_set_calls == 0);
    assert(strcmp(g_rows[2], "状态: 关闭, 原厂码率") == 0);
    assert(strstr(g_log_data, "ms=system counter timestamp"));
    assert(strstr(g_log_data, "ready/reason=ProRes 422 non-HQ support"));
    assert(strstr(g_log_data, "ms 10687 take 0 phase 0 "));
    assert(strstr(g_log_data, "prores 0 ready 0 reason 3 (FX_CAPABILITY, HQ only)\r\n"));
}

static void test_press_stale_retry_and_save(void) {
    reset_env();
    g_sleep_limit = 1u;
    g_press_steps = 1u;
    g_press_step[0][0] = 2u; /* 45% */
    g_press_step[0][1] = 3u; /* Proxy */
    g_inject_stale_once = 1;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_h265_set_calls == 1 && g_last_h265_percent == 45u);
    assert(g_prores_set_calls == 1 && g_last_prores_grade == 3u);
    assert(g_save_cfg_count == 1);
    assert(strcmp(g_cfg_data, "23\r\n") == 0);
    assert(strcmp(g_rows[0], "H.265 码率: 45%") == 0);
    assert(strcmp(g_rows[1], "ProRes 422: Proxy") == 0);
    assert(strcmp(g_rows[2], "状态: 等待录像") == 0);
}

static void test_busy_defers_until_recording_ends(void) {
    reset_env();
    g_prores_st.recording = 2u;
    g_prores_st.recordings = 1u;
    g_sleep_limit = 4u;
    g_press_steps = 1u;
    g_press_step[0][1] = 2u; /* LT */
    g_end_rec_at = 2u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_prores_set_calls == 1 && g_last_prores_grade == 2u);
    assert(strcmp(g_cfg_data, "02\r\n") == 0);
    assert(g_save_log_count == 2);
}

static void test_rollback_after_lost_confirmation(void) {
    FxModuleServices base = {1u};
    reset_env();
    g_bad_readback = 1;
    g_busy_clear = 1;
    g_sleep_limit = 5u;
    g_press_steps = 1u;
    g_press_step[0][0] = 2u;
    assert(fenestra_module_entry(&base) == 0);
    assert(!g_save_cfg_count && g_h265_set_calls == 1 && g_h265_st.percent == 100u);
    assert(failed[H265] == FX_INTEGRITY && !used[H265]);

    reset_env();
    g_bad_readback = 4;
    g_sleep_limit = 6u;
    g_press_steps = 1u;
    g_press_step[0][1] = 3u;
    g_end_rec_at = 4u;
    assert(fenestra_module_entry(&base) == 0);
    assert(!used[PRORES] && !g_prores_st.grade && g_prores_set_calls == 2);
    assert(g_save_cfg_count == 1 && saved[PRORES] == 3u);

    reset_env();
    g_prores_st.reason = FX_CAPABILITY;
    g_prores_st.ready = 0u;
    g_h265_st.blocked_by = RWHQ_REASON_RECORDING;
    g_h265_st.writable = 0u;
    g_sleep_limit = g_press_steps = 1u;
    g_press_step[0][0] = g_press_step[0][1] = 1u;
    assert(fenestra_module_entry(&base) == 0);
    assert(!g_h265_set_calls && !g_prores_set_calls && !g_save_cfg_count);
}

static void test_busy_with_missing_peer(void) {
    reset_env();
    g_open_h265_ok = 0;
    g_prores_st.recording = 2u;
    g_sleep_limit = 4u;
    g_press_steps = 1u;
    g_press_step[0][1] = 2u;
    g_end_rec_at = 2u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_prores_set_calls == 1 && used[PRORES] == 2u);
    assert(g_save_cfg_count == 1 && !strcmp(g_cfg_data, "02\r\n"));

    reset_env();
    g_open_prores_ok = 0;
    g_bad_readback = 5;
    g_sleep_limit = 6u;
    g_press_steps = 1u;
    g_press_step[0][0] = 2u;
    assert(fenestra_module_entry(&base) == 0);
    assert(!clearing[H265] && !used[H265] && g_h265_st.percent == 100u);
    assert(g_save_cfg_count == 1 && saved[H265] == 2u);

    reset_env();
    set[H265] = 1u;
    port[H265] = 11u;
    apply(H265);
    assert(used[H265] == 1u);
    g_bad_readback = 6;
    withdraw(H265);
    assert(clearing[H265] && failed[H265] == FX_INTEGRITY && used[H265] == 1u);
    g_bad_readback = 0;
    withdraw(H265);
    assert(!clearing[H265] && !used[H265] && g_h265_st.percent == 100u);
}

static void test_bad_length_and_refused_changes(void) {
    FxModuleServices base = {1u};
    reset_env();
    g_has_cfg = 1;
    memcpy(g_cfg_data, "4", 1u);
    g_cfg_len = 1u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_h265_set_calls == 0 && g_prores_set_calls == 0);
    reset_env();
    g_open_h265_ok = 0;
    g_sleep_limit = g_press_steps = 1u;
    g_press_step[0][0] = 4u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_save_cfg_count == 0 && set[H265] == 0u);
    reset_env();
    g_prores_st.recording = 2u;
    g_sleep_limit = g_press_steps = 1u;
    g_press_step[0][1] = 1u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_save_cfg_count == 0 && set[PRORES] == 1u);
}

static void test_cfg_restore_keeps_class_and_missing_port(void) {
    reset_env();
    g_has_cfg = 1;
    memcpy(g_cfg_data, "19\r\n", 4u); /* '9' invalid -> ProRes stays 0 */
    g_cfg_len = 4u;
    g_h265_st.row_result = RWHQ_ROW_KEEPS_CLASS;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_last_h265_percent == 60u);
    assert(strcmp(g_rows[2], "状态: 此格式仍为原厂") == 0);

    reset_env();
    g_open_prores_ok = 0;
    assert(fenestra_module_entry(&base) == 0);
    assert(strcmp(g_rows[2], "状态: 需要新版 Port") == 0);
    assert(strstr(g_log_data, "prores 0 ready 0 reason 0\r\n"));
}

static void test_locked_or_unconfirmed_settings(void) {
    FxModuleServices base = {1u};
    reset_env();
    g_has_cfg = 1;
    memcpy(g_cfg_data, "23", 2u);
    g_cfg_len = 2u;
    g_h265_st.available = g_h265_st.writable = 0u;
    g_h265_st.blocked_by = RWHQ_REASON_UNVERIFIED;
    g_h265_st.unverified = RWHQ_UNVERIFIED_RATE_USERS | RWHQ_UNVERIFIED_SESSION;
    g_prores_st.ready = 0u;
    g_prores_st.reason = FX_CAPABILITY;
    assert(fenestra_module_entry(&base) == 0);
    assert(!g_h265_set_calls && !g_prores_set_calls && !g_save_cfg_count);
    assert(!set[H265] && !set[PRORES] && !used[H265] && !used[PRORES]);
    assert(failed[H265] == FX_CAPABILITY && failed[PRORES] == FX_CAPABILITY);
    assert(saved[H265] == 2u && saved[PRORES] == 3u);
    assert(strstr(g_log_data, "row_applied 0 blocked 1 unverified 10 "));

    reset_env();
    g_h265_st.unverified = 1u << 31;
    g_prores_st.reason = FX_CAPABILITY; /* conflicting with ready */
    g_sleep_limit = g_press_steps = 1u;
    g_press_step[0][0] = g_press_step[0][1] = 1u;
    assert(fenestra_module_entry(&base) == 0);
    assert(!g_h265_set_calls && !g_prores_set_calls && !g_save_cfg_count);

    reset_env();
    g_bad_readback = 1;
    g_sleep_limit = g_press_steps = 1u;
    g_press_step[0][0] = g_press_step[0][1] = 1u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_h265_set_calls == 1 && g_prores_set_calls == 2 && !g_save_cfg_count);
    assert(g_h265_st.percent == 100u && !g_prores_st.grade);
    assert(!set[H265] && !set[PRORES] && !used[H265] && !used[PRORES]);
    assert(failed[H265] == FX_INTEGRITY && failed[PRORES] == FX_INTEGRITY);

    reset_env();
    g_bad_readback = 2;
    g_sleep_limit = 3u;
    g_press_steps = 1u;
    g_press_step[0][1] = 1u;
    assert(fenestra_module_entry(&base) == 0);
    assert(!used[PRORES] && !set[PRORES] && failed[PRORES] == FX_INTEGRITY);
    assert(g_save_cfg_count == 1 && saved[PRORES] == 1u);
    assert(g_prores_set_calls == 2 && !g_prores_st.grade);

    reset_env();
    g_bad_readback = 3; /* unchanged H.265 revision and a truncated ProRes SET reply */
    g_sleep_limit = g_press_steps = 1u;
    g_press_step[0][0] = g_press_step[0][1] = 1u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_h265_st.percent == 100u && !g_prores_st.grade && !g_save_cfg_count);
    assert(!used[H265] && !used[PRORES]);
    assert(failed[H265] == FX_INTEGRITY && failed[PRORES] == FX_INTEGRITY);

    reset_env();
    g_h265_st.version++;
    g_sleep_limit = g_press_steps = 1u;
    g_press_step[0][0] = 2u;
    g_press_step[0][1] = 3u;
    assert(fenestra_module_entry(&base) == 0);
    assert(!g_h265_set_calls && failed[H265] == FX_INTEGRITY && !used[H265]);
    assert(g_save_cfg_count == 1 && !strcmp(g_cfg_data, "03\r\n"));

    reset_env();
    g_h265_st.unverified = RWHQ_UNVERIFIED_IDLE_ROWS | RWHQ_UNVERIFIED_RATE_CLASS;
    g_sleep_limit = g_press_steps = 2u;
    g_press_step[0][0] = g_press_step[0][1] = 1u;
    g_press_step[1][0] = 4u; g_press_step[1][1] = 3u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_save_cfg_count == 2 && !strcmp(g_cfg_data, "00\r\n"));
    assert(!used[H265] && !used[PRORES]);
}

static void test_row_after_preparation(void) {
    reset_env();
    prores.recording = prores.recordings = 1u;
    h265.percent = 60u;
    note();
    assert(strstr(text, "row_applied 0 "));
    h265.row_result = RWHQ_ROW_SCALED;
    h265.applied = 1u;
    h265.stock_bps = 225000000u;
    h265.target_bps = 135000000u;
    note();
    assert(strstr(text, "stock 225000000 used 135000000 row_applied 1 "));
    char *last = end;
    note();
    assert(end == last);
}

int main(void) {
    test_row_after_preparation();
    test_rollback_after_lost_confirmation();
    test_busy_with_missing_peer();
    test_locked_or_unconfirmed_settings();
    test_bad_length_and_refused_changes();
    test_default_stock_boot();
    test_prores_capability_log();
    test_press_stale_retry_and_save();
    test_busy_defers_until_recording_ends();
    test_cfg_restore_keeps_class_and_missing_port();
    printf("VIDRATE HOST TESTS PASS\n");
    return 0;
}
"""


class VidrateHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "vidrate")
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertIn("service:card.files", manifest["requires"])
        self.assertIn("service:camera.video.quality", manifest["requires"])
        self.assertIn("service:camera.video.prores", manifest["requires"])
        self.assertIn("service:z63.menu", manifest["requires"])
        self.assertIn("h265_quality", manifest["conflicts"])
        self.assertIn("prores_ctrl", manifest["conflicts"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/vidrate/plugin.json",
                "plugins/vidrate/src/module.c",
                "plugins/vidrate/README.md",
            ])
        )

    def test_port_headers_match_fenestra(self) -> None:
        pairs = [
            ("include/port_video_rates.h", "src/platform/z63_c201/module_services/port_abi/port_video_rates.h"),
            ("include/h265_quality_record.h", "src/platform/z63_c201/module_services/rewrite/h265_quality/h265_quality_record.h"),
            ("include/record.h", "src/platform/z63_c201/module_services/rewrite/prores_grades/record.h"),
        ]
        for rel_local, rel_sdk in pairs:
            fenestra_hdr = SDK_ROOT / rel_sdk
            if fenestra_hdr.is_file():
                self.assertEqual(
                    (PLUGIN_DIR / rel_local).read_text(encoding="utf-8"),
                    fenestra_hdr.read_text(encoding="utf-8"),
                    f"header mismatch: {rel_local}",
                )

    def test_module_behavior_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / "fxhost.h").write_text(MOCK_FXHOST_H, encoding="utf-8")
            driver = tdir / "driver.c"
            driver.write_text(HOST_DRIVER_C, encoding="utf-8")
            exe = tdir / ("vidrate_test.exe" if sys.platform == "win32" else "vidrate_test")
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{tdir}",
                    f"-I{PLUGIN_DIR / 'include'}",
                    f"-I{PLUGIN_DIR / 'src'}",
                    f"-I{SDK_ROOT / 'include'}",
                    str(driver),
                    str(PLUGIN_DIR / "src/prores_policy_build.c"),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("VIDRATE HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
