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
    uint64_t value[4];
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
    uint32_t gate_place;
    const char *gate_help_zh, *gate_help_en;
} FxhConfig;

int fxh_entry(const FxModuleServices *base, const FxhConfig *config);
int fxh_stopping(void);
void fxh_sleep(uint32_t ms);
uint32_t fxh_ms(void);
int fxh_wait_ui(uint32_t max_ms);
FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding);
FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data,
                  uint32_t bytes, const FxServiceReply **reply);
enum { FXH_MISSING = -2, FXH_BUSY = -3 };
int fxh_load(const char *path, void *buf, uint32_t cap);
int fxh_save(const char *path, const void *buf, uint32_t len);
void fxh_row(uint32_t row, const char *utf8);
void fxh_rows2(uint32_t row, const char *a, const char *b);
int fxh_rows_show(void);
int fxh_gate_enabled(void);
FxResult fxh_close_service(uint64_t binding);
uint32_t fxh_presses(uint32_t row);
uint32_t fxh_rate_controls(uint32_t mask);
uint32_t fxh_grade(void);
uint32_t fxh_rate(void);
int fxh_confirm_rate(uint32_t rate);
int fxh_confirm_grade(uint32_t grade);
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
static int g_load_error, g_load_count, g_save_error, g_save_attempts, g_ui_unavailable, g_stop;
static uint32_t g_stop_at, g_start_rec_at, g_first_save_at, g_busy_status_at;
static int g_record_after_set, g_busy_status, g_stop_after_set;
static char g_log_data[4096];
static uint32_t g_log_len;
static int g_save_log_count;
static int g_rows_shown, g_no_slot;
static uint32_t g_gate_off, g_gate_on, g_opens, g_closes;
static uint32_t g_lose_status_at, g_confirmed;
static int g_open_h265_ok, g_open_busy;
static int g_open_prores_ok;
static int g_inject_stale_once, g_bad_readback, g_busy_clear;
static int g_h265_set_calls;
static int g_prores_set_calls;
static uint32_t g_last_h265_percent;
static uint32_t g_last_prores_grade;
static RwhqStatus g_h265_st;
static ProresGradeStatus g_prores_st;
static uint32_t g_rate_pick;
static uint32_t g_press_now[2], g_deny_controls, g_controls, g_prores_pick, g_reject_mark;
static uint32_t g_press_step[8][2];
static uint32_t g_press_steps;
static uint32_t g_sleep_count;
static uint32_t g_sleep_limit;
static uint32_t g_now_ms;
static uint32_t g_end_rec_at;
static char g_rows[3][128];
static FxhConfig g_cfg_seen;
static FxServiceReply g_reply;
static RwhqCopies batch;
static uint32_t history_mode, history_calls, log_busy, log_attempts;
static uint32_t g_sync, g_sync_idx[2], g_bind_count, g_bind_fail, g_sync_at, g_sync_choice[2], g_save_busy_count;
static uint32_t g_bind_busy[2], g_set_busy[2], g_peer_live;
static uint32_t g_sync_mask;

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
    memset(sync_capable, 0, sizeof(sync_capable));memset(sync_bound, 0, sizeof(sync_bound));
    memset(sync_index, 0, sizeof(sync_index));memset(sync_dirty, 0, sizeof(sync_dirty));
    g_sync = g_bind_count = g_bind_fail = g_sync_at = g_save_busy_count = 0;memset(g_sync_idx, 0, sizeof(g_sync_idx));
    memset(g_bind_busy, 0, sizeof g_bind_busy); memset(g_set_busy, 0, sizeof g_set_busy); g_peer_live = 0u;
    g_sync_mask = 3u;
    memset(port, 0, sizeof(port));
    memset(&h265, 0, sizeof(h265));
    reset_log();
    batch = (RwhqCopies){0};
    history_mode = history_calls = log_busy = log_attempts = 0u;
    memset(&prores, 0, sizeof(prores));
    memset(text, 0, sizeof(text));
    end = text;
    line_phase = UINT32_MAX;
    line_take = line_result = 0u;

    g_has_cfg = 0;
    g_load_error = g_load_count = g_save_error = g_save_attempts = g_ui_unavailable = g_stop = 0;
    g_stop_at = g_start_rec_at = g_first_save_at = g_busy_status_at = 0u;
    g_record_after_set = g_busy_status = g_stop_after_set = 0;
    memset(g_cfg_data, 0, sizeof(g_cfg_data));
    g_cfg_len = 0u;
    g_save_cfg_count = 0;
    memset(g_log_data, 0, sizeof(g_log_data));
    g_log_len = 0u;
    g_save_log_count = 0;
    g_rows_shown = g_no_slot = 0;
    g_gate_off = g_gate_on = UINT32_MAX;
    g_opens = g_closes = 0u;
    g_lose_status_at = g_confirmed = 0;
    g_open_h265_ok = 1;
    g_open_busy = 0;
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

    g_rate_pick = 0u;
    memset(g_press_now, 0, sizeof(g_press_now));
    g_deny_controls = g_controls = g_reject_mark = 0u;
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

int fxh_stopping(void) { return g_stop; }

void fxh_sleep(uint32_t ms) {
    if (g_sleep_count == g_sleep_limit) { g_stop = 1; return; }
    g_now_ms += ms;
    if (g_sleep_count < g_press_steps) {
        if (g_press_step[g_sleep_count][H265])
            g_rate_pick = (set[H265] + g_press_step[g_sleep_count][H265]) % 5u;
        const uint32_t n = g_press_step[g_sleep_count][PRORES];
        if (n) g_prores_pick = (set[PRORES] + n) % 4u;
        for (uint32_t i = 0; i < 2u; ++i) g_press_now[i] += g_press_step[g_sleep_count][i];
    }
    ++g_sleep_count;
    if (g_sync && g_sleep_count == g_sync_at) {
        if (g_sync_mask & 1u) {
            g_sync_idx[H265] = g_sync_choice[H265] + 1u;
            g_h265_st.percent=percent[g_sync_choice[0]];
            g_h265_st.formats=g_sync_choice[0]?RWHQ_FORMATS_ALL:0;
        }
        if (g_sync_mask & 2u) {
            g_sync_idx[PRORES] = g_sync_choice[PRORES] + 1u;
            g_prores_st.grade=g_sync_choice[1];g_prores_st.active=g_sync_choice[1]!=0;
        }
    }
    if (g_sleep_count == g_stop_at) g_stop = 1;
    if (g_sleep_count == g_start_rec_at) {
        g_prores_st.recording = 1u;
        g_prores_st.recordings = 17u;
    }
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
        if (g_h265_st.blocked_by == RWHQ_REASON_RECORDING) {
            g_h265_st.blocked_by = RWHQ_REASON_NONE;
            g_h265_st.writable = 1u;
        }
    }
}

int fxh_wait_ui(uint32_t max_ms) { (void)max_ms; return !g_ui_unavailable; }

int fxh_gate_enabled(void) {
    return g_sleep_count < g_gate_off || g_sleep_count >= g_gate_on;
}

FxResult fxh_close_service(uint64_t binding) {
    assert(binding == 11u || binding == 22u);
    ++g_closes;
    g_sync_idx[binding == 11u ? H265 : PRORES] = 0u;
    if (binding == 11u) { g_h265_st.percent = 100u; g_h265_st.formats = 0u; }
    else { g_prores_st.grade = 0u; g_prores_st.active = 0u; }
    return FX_OK;
}

FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding) {
    if ((int)++g_opens == g_open_busy) { *binding = 0u; return FX_BUSY; }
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
    if (g_busy_status_at && g_sleep_count == g_busy_status_at && operation == 0u) {
        g_busy_status_at = 0u; /* both STATUS calls share the Port lock */
        return FX_BUSY;
    }
    if (g_sync && operation == VIDEO_MENU_BIND) {
        const uint32_t kind = binding == 11u ? H265 : PRORES;
        assert(!(g_controls & (1u << kind))); ++g_bind_count;
        if (binding == 11u) { assert(bytes == sizeof percent && !memcmp(data, percent, bytes)); }
        else { assert(binding == 22u && bytes == sizeof(RwprPolicyRecord)); assert(rwpr_policy_valid(data)); }
        if (g_bind_fail == binding) return FX_CAPABILITY;
        if (g_bind_busy[kind]) {
            --g_bind_busy[kind]; g_peer_live |= g_controls;
            return FX_BUSY;
        }
        if (reply) *reply=&g_reply; return FX_OK;
    }
    if (binding == 11u) {
        if (operation == RWHQ_OP_COPIES) {
            ++history_calls;
            uint32_t cursor = UINT32_MAX;
            assert(bytes == sizeof cursor && history_mode);
            memcpy(&cursor, data, sizeof cursor);
            if (history_mode == 2u && history_calls == 1u) return FX_BUSY;
            if (history_mode == 3u) {
                assert(cursor == history_calls - 1u);
                batch.next = batch.rows[0].session = history_calls;
            } else assert(!cursor);
            memcpy(g_reply.data, &batch, sizeof batch);
            g_reply.bytes = sizeof batch - (history_mode == 4u);
            *reply = &g_reply;
            return FX_OK;
        }
        if (operation == RWHQ_OP_STATUS) {
            if (g_sync) {g_reply.value[3]=VIDEO_MENU_SYNC_V1;g_reply.value[2]=g_sync_idx[0];}
            if (history_mode) {
                g_reply.value[0] = RWHQ_COPIES_VERSION;
                g_reply.value[1] = history_mode == 3u ? g_sleep_count / 2u : batch.next;
            }
            assert(bytes == 0u);
            if (g_bad_readback == 10 && g_h265_set_calls) { g_bad_readback = 0; return FX_BUSY; }
            if (g_lose_status_at == g_sleep_count && g_lose_status_at) {
                g_lose_status_at = 0u;
                return FX_TIMEOUT;
            }
            if (g_bad_readback == 9 && g_sleep_count) ++g_prores_st.recordings;
            if (g_bad_readback == 7 && g_h265_set_calls && ++g_confirmed == 2u) {
                g_h265_st.available = g_h265_st.writable = 0u;
                g_h265_st.blocked_by = RWHQ_REASON_NO_HOOK;
            }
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
            if (g_sync_idx[H265]) return FX_STALE;
            if (g_set_busy[H265]) { --g_set_busy[H265]; return FX_BUSY; }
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
            if (g_record_after_set) g_prores_st.recording = 1u;
            if (g_stop_after_set) g_stop = 1;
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
            if (g_prores_st.recording) return FX_BUSY;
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
            g_sync_idx[H265] = 0u;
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
            if (g_sync) {g_reply.value[3]=VIDEO_MENU_SYNC_V1;g_reply.value[2]=g_sync_idx[1];}
            assert(bytes == 0u);
            if (g_busy_status && g_h265_set_calls) { g_busy_status = 0; return FX_BUSY; }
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
            if (q.grade && g_sync_idx[PRORES]) return FX_STALE;
            if (g_set_busy[PRORES]) { --g_set_busy[PRORES]; return FX_BUSY; }
            if (g_prores_st.recording) {
                g_reply.result = FX_BUSY;
                if (reply) *reply = &g_reply;
                return FX_BUSY;
            }
            ++g_prores_set_calls;
            g_last_prores_grade = q.grade;
            g_prores_st.grade = q.grade;
            if (!q.grade) g_sync_idx[PRORES] = 0u;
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
    ++g_load_count;
    if (g_load_error) return g_load_error;
    if (!g_has_cfg) return FXH_MISSING;
    uint32_t n = g_cfg_len < cap ? g_cfg_len : cap;
    memcpy(buf, g_cfg_data, n);
    return (int)n;
}

int fxh_save(const char *path, const void *buf, uint32_t len) {
    assert(!g_stop && !g_prores_st.recording && g_h265_st.blocked_by != RWHQ_REASON_RECORDING);
    if (strcmp(path, "VIDRATE.CFG") == 0) {
        if (!g_save_attempts++) g_first_save_at = g_sleep_count;
        if (g_save_busy_count) { --g_save_busy_count; return FXH_BUSY; }
        if (g_save_error) { int e = g_save_error; g_save_error = 0; return e; }
        assert(len < sizeof(g_cfg_data));
        memcpy(g_cfg_data, buf, len);
        g_cfg_data[len] = '\0';
        g_cfg_len = len;
        g_has_cfg = 1;
        ++g_save_cfg_count;
        return 0;
    }
    if (strcmp(path, "VIDRATE.LOG") == 0) {
        ++log_attempts;
        if (log_busy) { --log_busy; return FXH_BUSY; }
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

int fxh_rows_show(void) {
    assert(!strcmp(g_rows[2], "状态: 正在读取"));
    ++g_rows_shown;
    return !g_no_slot;
}
uint32_t fxh_presses(uint32_t row) { assert(row < 2u); return g_press_now[row]; }
uint32_t fxh_rate_controls(uint32_t mask) { return g_controls = mask & ~g_deny_controls; }
uint32_t fxh_grade(void) { return g_prores_pick; }
uint32_t fxh_rate(void) { return g_rate_pick; }
int fxh_confirm_rate(uint32_t rate) { return rate < 5u; }
int fxh_confirm_grade(uint32_t grade) { return grade < 4u && !g_reject_mark; }

static void test_default_stock_boot(void) {
    reset_env();
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(!g_cfg_seen.place && g_cfg_seen.gate_place == FXH_PLACE_VIDEO && g_controls == 3u);
    assert(g_rows_shown == 1);
    assert(!g_save_log_count && !g_log_len && g_load_count == 1);
    assert(g_save_cfg_count == 0);
    assert(strcmp(g_rows[0], "H.265 目标: 100%, 原厂") == 0);
    assert(strcmp(g_rows[1], "ProRes 目标: HQ, 原厂") == 0);
    assert(strcmp(g_rows[2], "状态: 原厂码率") == 0);
    assert(strstr(text, "VIDRATE 0.1.7"));
    assert(strstr(text, "prores 0 ready 1 reason 0\r\n"));
}

static void test_prores_capability_log(void) {
    reset_env();
    g_now_ms = 10687u;
    g_prores_st.ready = 0u;
    g_prores_st.reason = FX_CAPABILITY;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(!g_save_log_count && g_prores_set_calls == 0);
    assert(strcmp(g_rows[2], "状态: 原厂码率") == 0);
    assert(strstr(text, "ms=system counter timestamp"));
    assert(strstr(text, "ready/reason=ProRes 422 non-HQ support"));
    assert(strstr(text, "ms 10687 take 0 phase 0 "));
    assert(strstr(text, "prores 0 ready 0 reason 3 (FX_CAPABILITY, HQ only)\r\n"));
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
    assert(strcmp(g_rows[0], "H.265 目标: 45%") == 0);
    assert(strcmp(g_rows[1], "ProRes 目标: Proxy") == 0);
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
    assert(g_save_log_count == 1 && g_log_len && g_first_save_at >= g_end_rec_at);
    assert(strstr(g_log_data, "take 1 phase 2 ") && strstr(g_log_data, "take 1 phase 0 "));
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
    memcpy(g_cfg_data, "10\r\n", 4u);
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
    assert(strstr(text, "prores 0 ready 0 reason 0\r\n"));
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
    assert(!failed[H265] && !failed[PRORES]);
    assert(!g_controls && !g_load_count && !saved[H265] && !saved[PRORES]);
    assert(strstr(text, "row_applied 0 blocked 1 unverified 10 "));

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

static void config(const char *bytes) {
    g_has_cfg = 1;
    g_cfg_len = (uint32_t)strlen(bytes);
    memcpy(g_cfg_data, bytes, g_cfg_len);
}

static void test_config_is_one_record(void) {
    const char *bad[] = {"19\r\n", "x3", "53\n", "44", "/2", "", "4", "23\r", "23\n\n", "23\r\nx", "23junkjunk"};
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; ++i) {
        reset_env();
        config(bad[i]);
        body();
        assert(!g_h265_set_calls && !g_prores_set_calls && !saved[0] && !saved[1]);
        assert(!g_save_attempts && !g_save_log_count);
    }
    const char *eol[] = {"", "\n", "\r\n"};
    for (unsigned i = 0; i < 3; ++i) for (unsigned h = 0; h < 5; ++h) for (unsigned p = 0; p < 4; ++p) {
        reset_env();
        char record[5] = {(char)('0' + h), (char)('0' + p)};
        strcpy(record + 2, eol[i]);
        config(record);
        body();
        assert(used[H265] == h && saved[H265] == h && used[PRORES] == p && saved[PRORES] == p);
        assert(!g_save_attempts && !g_save_log_count);
    }
    for (int error = 0; error <= 1; ++error) {
        reset_env();
        config(error ? "23" : "x3");
        g_load_error = -error;
        g_sleep_limit = g_press_steps = 1u;
        g_press_step[0][0] = 1u;
        body();
        assert(used[H265] == 1u && !used[PRORES] && !g_save_attempts);
    }
}

static void test_save_failures_and_unavailable_card(void) {
    reset_env();
    g_ui_unavailable = 1;
    body();
    assert(!g_load_count && !g_save_attempts && !g_save_log_count && !g_rows_shown);

    reset_env();
    config("13\n");
    g_prores_st.ready = 0u; /* never replace a locked choice with stock */
    g_sleep_limit = 8u;
    g_press_steps = 1u;
    g_press_step[0][0] = 1u;
    g_save_error = -1;
    body();
    assert(g_save_attempts == 1 && !g_save_cfg_count && !g_save_log_count);
    assert(saved[H265] == 1u && saved[PRORES] == 3u && used[H265] == 2u && !used[PRORES]);

    reset_env();
    config("13");
    g_save_error = -1;
    g_sleep_limit = g_press_steps = 2u;
    g_press_step[0][0] = 1u;
    g_press_step[1][1] = 1u;
    body();
    assert(g_save_attempts == 2 && g_save_cfg_count == 1 && !strcmp(g_cfg_data, "20\r\n"));

    reset_env();
    config("13");
    g_prores_st.ready = 0u;
    g_save_error = FXH_BUSY;
    g_sleep_limit = 6u;
    g_press_steps = 1u;
    g_press_step[0][0] = 4u; /* last active choice back to stock, retry still runs */
    body();
    assert(g_save_attempts == 2 && g_save_cfg_count == 1 && !strcmp(g_cfg_data, "03\r\n"));

    reset_env();
    config("10");
    g_bad_readback = 5; /* permission revoked before the deferred save */
    g_save_error = FXH_BUSY;
    g_sleep_limit = 6u;
    g_press_steps = 1u;
    g_press_step[0][0] = 1u;
    body();
    assert(g_save_attempts == 1 && !used[H265] && !strcmp(g_cfg_data, "10"));

    reset_env();
    config("00");
    g_save_error = -1; /* CLOSE could have failed after the new bytes reached the file */
    g_sleep_limit = g_press_steps = 2u;
    g_press_step[0][0] = 1u;
    g_press_step[1][0] = 4u;
    body();
    assert(g_save_attempts == 2 && g_save_cfg_count == 1 && !strcmp(g_cfg_data, "00\r\n"));

    reset_env();
    config("13");
    g_sleep_limit = g_press_steps = 1u;
    g_press_step[0][0] = 5u;
    g_press_step[0][1] = 4u;
    body();
    assert(!g_save_attempts && !g_save_log_count && !strcmp(g_cfg_data, "13"));
}

static void test_deferred_io_and_stop(void) {
    for (int busy = 0; busy <= 1; ++busy) {
        reset_env();
        g_busy_status = busy;
        g_record_after_set = !busy;
        g_start_rec_at = 2u;
        g_end_rec_at = 5u;
        g_sleep_limit = 8u;
        g_press_steps = 1u;
        g_press_step[0][0] = 2u;
        body();
        assert(g_h265_set_calls == 1 && g_save_attempts == 1 && g_first_save_at >= g_end_rec_at);
        assert(!strcmp(g_cfg_data, "20\r\n") && g_save_log_count == 1);
    }
    for (int during = 0; during <= 1; ++during) {
        reset_env();
        g_stop_after_set = during;
        g_stop_at = during ? 0u : 1u;
        g_sleep_limit = g_press_steps = 1u;
        g_press_step[0][0] = g_press_step[0][1] = 1u;
        body();
        assert(g_h265_set_calls == during && !g_prores_set_calls && !g_save_attempts && !g_save_log_count);
    }
    reset_env();
    config("23");
    g_prores_st.recording = 3u;
    g_sleep_limit = 4u;
    body();
    assert(!g_h265_set_calls && !g_prores_set_calls && !g_save_attempts && !g_save_log_count);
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

    port[H265] = 11u;
    port[PRORES] = 22u;
    h265.available = 1u;
    used[H265] = set[H265] = 1u;
    prores.recording = 2u;
    h265.stock_bps = 400000000u;
    h265.target_bps = 288000000u;
    note();
    show();
    assert(!strcmp(g_rows[2], "状态: 下限288Mb/s"));
    prores.recording = prores.recordings = 0u;
    h265.row_result = h265.applied = h265.target_bps = h265.stock_bps = 0u;
    note();
    show();
    assert(!strcmp(g_rows[2], "状态: 上次下限288Mb/s"));
    prores.recording = 1u;
    prores.recordings = 2u;
    note();
    show();
    assert(!strcmp(g_rows[2], "状态: 准备录像"));
}

static void test_busy_status_on_press(void) {
    reset_env();
    g_bad_readback = 10; /* Encoder accepted the setting but the first STATUS lost the shared lock. */
    g_sleep_limit = 4u;
    g_press_steps = g_press_step[0][H265] = 1u;
    body();
    assert(g_h265_set_calls == 1 && g_h265_st.percent == 60u && !failed[H265]);
    assert(g_save_cfg_count == 1 && !strcmp(g_cfg_data, "10\r\n"));

    for (unsigned k = 0; k < KINDS; ++k) for (unsigned step = 1; step <= 3; ++step) {
        reset_env();
        g_prores_st.recording = 2u;
        g_h265_st.blocked_by = RWHQ_REASON_RECORDING;
        g_h265_st.writable = 0u;
        g_press_steps = g_busy_status_at = step;
        g_press_step[0][k] = 1u;
        if (step > 1u) g_press_step[step - 1u][k] = 1u;
        g_end_rec_at = step == 3u ? 3u : 5u; /* last case supersedes a pending choice at stop */
        g_sleep_limit = 8u;
        body();
        const unsigned n = step == 1u ? 1u : 2u;
        assert(!g_busy_status_at && used[k] == n && !failed[k]);
        assert(g_h265_set_calls + g_prores_set_calls == 1);
        assert(g_save_cfg_count == 1 && g_first_save_at >= g_end_rec_at);
        assert(g_cfg_data[k] == '0' + (int)n && g_cfg_data[1u - k] == '0');
    }

    reset_env();
    g_bad_readback = 2; /* ProRes loses readiness before its next poll */
    g_sleep_limit = g_press_steps = g_busy_status_at = 3u;
    g_press_step[0][PRORES] = g_press_step[2][H265] = 1u;
    body();
    assert(!g_busy_status_at && !g_h265_set_calls && !used[PRORES] && !g_prores_st.grade);
    assert(g_save_cfg_count == 1 && saved[PRORES] == 1u);
}

static void test_press_blocked_without_evidence(void) {
    reset_env();
    g_h265_st.available = g_h265_st.writable = 0u;
    g_h265_st.blocked_by = RWHQ_REASON_UNVERIFIED;
    g_h265_st.unverified = RWHQ_UNVERIFIED_SESSION | RWHQ_UNVERIFIED_RATE_USERS;
    g_prores_st.ready = 0u;
    g_prores_st.reason = FX_CAPABILITY;
    g_sleep_limit = 8u;
    g_press_steps = g_busy_status_at = 6u;
    for (unsigned i = 0; i < g_press_steps; ++i) g_press_step[i][i % KINDS] = 1u;
    body();
    assert(set[H265] == 0u && set[PRORES] == 0u);
    assert(used[H265] == 0u && used[PRORES] == 0u);
    assert(!g_controls && !g_load_count); /* no active control can consume a stale click */
    assert(g_h265_set_calls == 0 && g_prores_set_calls == 0 && g_save_attempts == 0);
    assert(strcmp(g_rows[0], "H.265 目标: 100%, 原厂") == 0);
    assert(strcmp(g_rows[1], "ProRes 目标: HQ, 原厂") == 0);
    assert(strcmp(g_rows[2], "状态: 仅原厂码率") == 0);
}

static void test_stock_target_is_read_only(void) {
    for (unsigned mode = 0; mode < 8u; ++mode) {
        reset_env();
        g_h265_st.available = g_h265_st.writable = 0u;
        g_h265_st.blocked_by = RWHQ_REASON_UNVERIFIED;
        g_h265_st.unverified = RWHQ_UNVERIFIED_SESSION | RWHQ_UNVERIFIED_RATE_USERS;
        g_prores_st.ready = 0u;
        g_prores_st.reason = FX_CAPABILITY;
        g_h265_st.row_result = RWHQ_ROW_FULL_RATE;
        g_h265_st.stock_bps = g_h265_st.target_bps = 225000000u;
        g_start_rec_at = 1u;
        g_sleep_limit = 10u;
        if (mode == 1u) g_end_rec_at = 7u;
        if (mode == 2u) g_h265_st.target_bps = 135000000u;
        if (mode == 3u) g_h265_st.applied = 1u;
        if (mode == 4u) g_bad_readback = 9;
        if (mode == 5u) g_lose_status_at = g_sleep_limit;
        if (mode == 6u) g_h265_st.stock_bps = g_h265_st.target_bps = 1000000000u;
        if (mode == 7u) g_h265_st.row_result = RWHQ_ROW_NONE;
        body();
        assert(!g_h265_set_calls && !g_prores_set_calls && !g_save_attempts && !g_save_log_count);
        const char *expected = !mode ? "状态: 原厂目标225Mb/s" :
            mode == 1u ? "状态: 上次目标225Mb/s" : "状态: 仅原厂码率";
        assert(!strcmp(g_rows[2], expected));
        if (mode < 2u) assert(strstr(text, "take 17 phase 1") && strstr(text, "stock 225000000"));
    }
}

static void test_gate_controls_service_lifetime(void) {
    for (int k = 1; k <= 2; ++k) {
        reset_env();
        config("23");
        g_open_busy = k;
        g_sleep_limit = 3u;
        body();
        assert(g_opens == (uint32_t)k + 2u && g_closes == (uint32_t)k - 1u);
        assert(g_load_count == 1 && used[0] == 2u && used[1] == 3u);
        reset_env();
        config("23");
        g_open_busy = k;
        g_gate_off = 1u;
        g_sleep_limit = 3u;
        body();
        assert(!g_load_count && !g_h265_set_calls && !g_prores_set_calls && g_closes == (uint32_t)k - 1u);
    }

    reset_env();
    config("23");
    g_gate_off = 0u;
    g_sleep_limit = 4u;
    body();
    assert(g_rows_shown && !g_opens && !g_load_count && !g_save_attempts && !g_save_log_count);

    reset_env();
    config("23");
    g_gate_off = g_press_steps = 1u;
    g_press_step[0][0] = 1u;
    g_sleep_limit = 4u;
    body();
    assert(g_opens == 2u && g_closes == 2u && !g_save_attempts && !g_save_log_count);
    assert(!used[0] && !used[1] && !strcmp(g_cfg_data, "23"));
    assert(!strcmp(g_rows[2], "状态: 正在读取"));

    reset_env();
    config("23");
    g_gate_off = 1u;
    g_gate_on = 4u;
    g_press_steps = g_sleep_limit = 6u;
    g_press_step[2][0] = 1u;
    body();
    assert(g_load_count == 2 && g_opens == 4u && g_closes == 2u && !g_save_attempts);
    assert(used[0] == 2u && used[1] == 3u);
}

static void test_revoke_and_recheck(void) {
    reset_env();
    config("23");
    g_deny_controls = 3u;
    body();
    assert(!g_controls && !g_load_count && !g_h265_set_calls && !g_prores_set_calls && !g_save_attempts);

    reset_env();
    config("23");
    g_reject_mark = 1u;
    body();
    assert(g_controls == 1u && used[0] == 2u && !used[1] && !g_prores_st.grade);
    assert(saved[1] == 3u && !g_save_attempts);

    reset_env();
    config("23");
    g_deny_controls = 2u;
    body();
    assert(g_controls == 1u && g_load_count == 1 && used[0] == 2u && !used[1]);
    assert(!g_prores_set_calls && saved[1] == 3u && !g_save_attempts);

    reset_env();
    config("23");
    g_no_slot = 1;
    body();
    assert(g_rows_shown == 1 && !g_load_count && !g_h265_set_calls && !g_prores_set_calls && !g_save_attempts);

    reset_env();
    config("10");
    g_sleep_limit = 6;
    g_lose_status_at = 2;
    g_start_rec_at = 1;
    g_end_rec_at = 4;
    body();
    assert(!g_lose_status_at && !used[H265] && !clearing[H265]);
    assert(g_h265_st.percent == 100u && saved[H265] == 1u && !g_save_attempts);

    reset_env();
    g_sleep_limit = 4;
    g_press_steps = 1;
    g_press_step[0][H265] = 1;
    g_bad_readback = 7; /* capability lost after confirmation, before the file write */
    body();
    assert(g_confirmed >= 2u && !g_save_attempts && !used[H265] && !clearing[H265]);
    assert(g_h265_st.percent == 100u);

    reset_env();
    config("10");
    g_sleep_limit = g_press_steps = 2;
    g_press_step[1][H265] = 1;
    g_bad_readback = 5; /* capability lost as a replacement is requested */
    body();
    assert(!used[H265] && !clearing[H265] && g_h265_st.percent == 100u);
    assert(saved[H265] == 1u && !g_save_attempts);
}

static void short_record(uint32_t choice) {
    reset_env();
    if (choice == 1u) config("10");
    history_mode = 1u;
    g_sleep_limit = 8u;
    batch = (RwhqCopies){.version = RWHQ_COPIES_VERSION, .next = 1u, .count = 1u,
        .rows = {{7u, 1u, percent[choice], 47u, choice ? RWHQ_ROW_SCALED : RWHQ_ROW_FULL_RATE,
                  3840u, 2160u, 10u, 60000u, 1001u, 400000000u, choice ? 240000000u : 400000000u}}};
}

static void test_encoder_history(void) {
    short_record(0u); /* whole clip between polls, both controls at stock */
    body();
    assert(history_calls == 1u && g_save_log_count == 1 && !g_save_cfg_count);
    assert(strstr(g_log_data, "take 7 phase 1 h265 100 row 47 result 2"));
    assert(strstr(g_log_data, "stock 400000000 used 400000000 row_applied 0 bits 10 source copy"));
    assert(!strcmp(g_rows[2], "状态: 上次目标400Mb/s"));

    short_record(1u);
    history_mode = 2u; /* service busy, then busy OPEN, without repeating a confirmed SET */
    log_busy = 1u;
    g_start_rec_at = 1u;
    g_end_rec_at = 6u;
    batch.rows[0].session = 17u;
    body();
    assert(history_calls == 2u && g_save_log_count == 1 && log_attempts == 2u);
    assert(g_h265_set_calls == 1 && !g_save_cfg_count && !failed[H265]);
    assert(strstr(g_log_data, "used 240000000 row_applied 1 bits 10 source copy seq 1 skipped 0"));

    short_record(1u); /* retain the original setting after an edit */
    batch.next = 5u;
    batch.skipped = 3u;
    batch.count = 2u;
    batch.rows[1] = batch.rows[0];
    batch.rows[1].session = 8u;
    batch.rows[1].percent = 45u;
    batch.rows[1].target_bps = 180000000u;
    body();
    assert(history_calls == 1u && g_save_log_count == 1);
    assert(strstr(g_log_data, "take 7 phase 1 h265 60") && strstr(g_log_data, "seq 4 skipped 3"));
    assert(strstr(g_log_data, "take 8 phase 1 h265 45") && strstr(g_log_data, "seq 5 skipped 0"));
    assert(!strstr(g_rows[2], "Mb/s"));

    short_record(1u);
    batch.rows[0].row = 49u;
    batch.rows[0].stock_bps = 187500000u;
    batch.rows[0].target_bps = 112500000u;
    body();
    assert(!strcmp(g_rows[2], "状态: 上次目标112.5Mb/s"));

    short_record(1u);
    history_mode = 3u;
    g_sleep_limit = 160u; /* fill and rotate more than once */
    body();
    assert(history_calls == 80u && g_save_log_count == 80);
    assert(strstr(g_log_data, "VIDRATE 0.1.7\r\n#") == g_log_data);
    assert(!strstr(g_log_data, "take 1 phase") && strstr(g_log_data, "take 71 phase"));
    assert(strstr(g_log_data, "take 80 phase") && g_log_len < sizeof g_log_data);
    for (char *p = g_log_data; *p;) {
        assert(p == g_log_data || *p == '#' || !strncmp(p, "ms ", 3u));
        char *next = strstr(p, "\r\n");
        assert(next);
        p = next + 2;
    }

    for (unsigned i = 0; i < 10u; ++i) {
        short_record(1u);
        if (i == 0u) history_mode = 4u;
        if (i == 1u) ++batch.version;
        if (i == 2u) ++batch.skipped;
        if (i == 3u) batch.next = batch.count = RWHQ_COPIES_MAX + 1u;
        if (i == 4u) batch.rows[0].phase = 3u;
        if (i == 5u) batch.rows[0].bits = 9u;
        if (i == 6u) batch.rows[0].target_bps = 0u;
        if (i == 7u) batch.rows[0].row = 61u;
        if (i == 8u) batch.rows[0].result = RWHQ_ROW_FULL_RATE;
        if (i == 9u) {
            batch.next = batch.count = 2u;
            batch.rows[1] = batch.rows[0];
            batch.rows[1].session = 0u;
        }
        body();
        assert(history_calls && !g_save_log_count && !g_save_cfg_count && !failed[H265]);
        assert(!strstr(text, "source copy") && !strstr(g_rows[2], "Mb/s"));
    }
}

static void test_synchronous_menu(void) {
    reset_env();g_sync=1;g_sleep_limit=10;g_sync_at=1;
    g_sync_choice[0]=4;g_sync_choice[1]=3;
    g_press_steps=1;g_press_step[0][0]=1;g_press_step[0][1]=1; /* stale events */
    body();
    assert(g_bind_count==2 && g_controls==3);
    assert(used[H265]==4 && used[PRORES]==3);
    assert(g_h265_set_calls==0 && g_prores_set_calls==0);
    assert(g_save_cfg_count==1 && !memcmp(g_cfg_data,"43\r\n",4));

    reset_env();g_sync=1;g_sleep_limit=10;g_sync_at=1;
    g_sync_choice[0]=2;g_sync_choice[1]=2;
    g_press_steps=1;g_press_step[0][0]=1;g_press_step[0][1]=1;
    g_start_rec_at=1;g_end_rec_at=4;
    body();
    assert(g_bind_count==2 && used[H265]==2 && used[PRORES]==2);
    assert(!g_h265_set_calls && !g_prores_set_calls);
    assert(g_save_cfg_count==1 && g_first_save_at>=4 && !memcmp(g_cfg_data,"22\r\n",4));

    reset_env();g_sync=1;g_sleep_limit=10;g_sync_at=1;
    memcpy(g_cfg_data,"23",2);g_has_cfg=1;g_cfg_len=2;
    g_sync_choice[0]=0;g_sync_choice[1]=0;
    g_press_steps=1;g_press_step[0][0]=1;g_press_step[0][1]=1;body();
    assert(!used[H265] && !used[PRORES] && g_h265_set_calls==1 && g_prores_set_calls==1);
    assert(g_save_cfg_count==1 && !memcmp(g_cfg_data,"00\r\n",4));

    reset_env();g_sync=1;g_sleep_limit=10;g_sync_at=1;
    g_sync_choice[0]=4;g_sync_choice[1]=3;g_save_busy_count=3;
    body(); /* status polling catches a lost event and retries a busy save */
    assert(used[H265]==4 && used[PRORES]==3 && g_save_cfg_count==1);
    assert(g_save_attempts==4 && !memcmp(g_cfg_data,"43\r\n",4));

    reset_env();g_sync=1;g_bind_fail=11;g_sleep_limit=2;body();
    assert(g_bind_count==2 && !(g_controls&1) && (g_controls&2));

    reset_env();g_sync=1;g_bind_fail=22;g_sleep_limit=2;body();
    assert(g_bind_count==2 && (g_controls&1) && !(g_controls&2));

    reset_env();g_sync=1;g_deny_controls=3;g_sleep_limit=2;
    memcpy(g_cfg_data,"23",2);g_has_cfg=1;g_cfg_len=2;body();
    assert(g_controls==0 && g_h265_st.percent==100 && g_prores_st.grade==0);

    for (uint32_t k = 0; k < KINDS; ++k) {
        reset_env(); g_sync = 1; config("23"); g_sleep_limit = 12;
        g_bind_busy[k] = 3;
        body();
        assert(g_bind_count == 5 && g_controls == 3 && (g_peer_live & (1u << (1u-k))));
        assert(used[H265] == 2 && used[PRORES] == 3 && !g_save_cfg_count);

        reset_env(); g_sync = 1; config("23"); g_sleep_limit = 12;
        g_set_busy[k] = 3;
        body();
        assert(g_controls == 3 && used[H265] == 2 && used[PRORES] == 3 && !g_save_cfg_count);

        reset_env(); g_sync = 1; config("23"); g_sleep_limit = 12;
        g_set_busy[k] = 3; g_sync_at = 1; g_sync_choice[H265] = 4; g_sync_choice[PRORES] = 1;
        body();
        assert(g_controls == 3 && used[H265] == 4 && used[PRORES] == 1);
        assert(g_save_cfg_count == 1 && !memcmp(g_cfg_data, "41\r\n", 4));

        reset_env(); g_sync = 1; config("23"); g_sleep_limit = 12;
        g_bind_busy[k] = 100;
        g_sync_at = 1; g_sync_mask = 1u << (1u-k);
        g_sync_choice[H265] = 4; g_sync_choice[PRORES] = 1;
        body();
        assert(g_controls == (1u << (1u-k)) && g_save_cfg_count == 1);
        assert(!memcmp(g_cfg_data, k == H265 ? "21\r\n" : "43\r\n", 4));
    }

    reset_env(); g_sync = 1; config("23"); g_sleep_limit = 12;
    g_sync_at = 1; g_sync_choice[H265] = 4; g_sync_choice[PRORES] = 1;
    g_gate_off = 5; g_gate_on = 7;
    body();
    assert(g_bind_count == 4 && g_closes == 2 && g_load_count == 2);
    assert(!g_sync_idx[H265] && !g_sync_idx[PRORES] && used[H265] == 4 && used[PRORES] == 1);
    assert(g_save_cfg_count == 1 && !memcmp(g_cfg_data, "41\r\n", 4));
}

int main(void) {
    test_synchronous_menu();
    test_encoder_history();
    test_gate_controls_service_lifetime();
    test_revoke_and_recheck();
    test_config_is_one_record();
    test_save_failures_and_unavailable_card();
    test_deferred_io_and_stop();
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
    test_busy_status_on_press();
    test_press_blocked_without_evidence();
    test_stock_target_is_read_only();
    printf("VIDRATE HOST TESTS PASS\n");
    return 0;
}
"""


class VidrateHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR, allow_prerelease=True)
        if not manifest["compat"]["verified_hardware"]:
            with self.assertRaises(SystemExit):
                bp.validate_manifest(PLUGIN_DIR)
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

    def test_file_adapter_on_sdk(self) -> None:
        if not (SDK_ROOT / "include/fenestra_sdk.h").is_file():
            self.skipTest("Fenestra SDK not available")
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "vidrate_files.exe"
            subprocess.run([
                cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                f"-I{PLUGIN_DIR / 'include'}", f"-I{PLUGIN_DIR / 'include/common'}", f"-I{PLUGIN_DIR / 'src/common'}",
                f"-I{SDK_ROOT / 'include'}", str(PLUGIN_DIR / "tests/vidrate_files.c"),
                str(PLUGIN_DIR / "src/prores_policy_build.c"), "-o", str(exe),
            ], check=True, timeout=60)
            subprocess.run([exe], check=True, timeout=10)
            for fault in ("unregister", "hide", "locked", "percent", "no-slot", "poll-off", "poll-on"):
                with self.subTest(fault=fault):
                    subprocess.run([exe, fault], check=True, timeout=10)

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
