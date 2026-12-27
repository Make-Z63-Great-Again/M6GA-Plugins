"""Host unit tests for the portable recfx plugin."""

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

MOCK_FXHOST_H = r"""
#ifndef FXHOST_H
#define FXHOST_H
#include <stdint.h>

typedef int32_t FxResult;
#define FX_OK 0
#define FX_ARGUMENT 1
#define FX_STATE 2
#define FX_BUSY 5
#define FX_STALE 6
#define FX_INTERRUPTED 14
#define FX_EMPTY 12
#define FX_INTEGRITY 10
#define FX_CAPABILITY 3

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
#define FXH_PLACE_NATIVE_PAGE_FLAG 0x80000000u
#define FXH_PLACE_NATIVE_PAGE(group, page_id) \
    (FXH_PLACE_NATIVE_PAGE_FLAG | (((uint32_t)(group) & 0xFFu) << 16) | ((uint32_t)(page_id) & 0xFFFFu))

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
    uint32_t no_menu2_page;
} FxhConfig;

int fxh_entry(const FxModuleServices *base, const FxhConfig *config);
int fxh_stopping(void);
void fxh_sleep(uint32_t ms);
int fxh_wait_ui(uint32_t max_ms);
FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding);
FxResult fxh_close_service(uint64_t binding);
FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data,
                  uint32_t bytes, const FxServiceReply **reply);
int fxh_load(const char *path, void *buf, uint32_t cap);
int fxh_save(const char *path, const void *buf, uint32_t len);
void fxh_row(uint32_t row, const char *utf8);
void fxh_rows2(uint32_t row, const char *a, const char *b);
int fxh_rows_show(void);
uint32_t fxh_presses(uint32_t row);
int fxh_gate_enabled(void);
char *fxh_put(char *o, const char *s);
char *fxh_num(char *o, uint64_t v);
char *fxh_hex(char *o, uint64_t v, uint32_t digits);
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
static int g_open_ok;
static int g_filter_open_ok;
static uint32_t g_revoke_at, g_closed, g_close_busy, g_open_busy;
static int g_fail_set;
static uint32_t g_fail_reason;
static RecordSet g_sets[32];
static uint32_t g_set_count;
static uint32_t g_status_calls;
static int g_status_busy, g_clear_busy;
static uint32_t g_take_calls;
static RecordStatus g_cur_status;

static AudioFilterStatus g_filter_status;
static AudioFilterSet g_filter_sets[16];
static uint32_t g_filter_set_count;
static uint32_t g_filter_clear_count;
static uint32_t g_filter_status_calls;
static int g_filter_stale_once;
static uint32_t g_filter_drop_active_at;
static uint32_t g_filter_writable_at;

static uint32_t g_press_now[4];
static uint32_t g_press_step[8][4];
static uint32_t g_press_steps;
static uint32_t g_sleep_count;
static uint32_t g_sleep_limit;
static uint32_t g_inject_rec_at;
static uint32_t g_inject_done_at;
static uint32_t g_inject_refused_at;
static char g_rows[5][128];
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

char *fxh_hex(char *o, uint64_t v, uint32_t digits) {
    while (digits) *o++ = "0123456789abcdef"[(v >> (4u * --digits)) & 15u];
    *o = 0;
    return o;
}

static void reset_env(void) {
    memset(set, 0, sizeof(set));
    port = 0u;
    filter_port = 0u;
    memset(&now, 0, sizeof(now));
    memset(&filter_now, 0, sizeof(filter_now));
    failed = 0u;
    filter_failed = 0u;
    g_has_cfg = 0;
    memset(g_cfg_data, 0, sizeof(g_cfg_data));
    g_cfg_len = 0u;
    g_save_cfg_count = 0;
    memset(g_log_data, 0, sizeof(g_log_data));
    g_log_len = 0u;
    g_save_log_count = 0;
    g_rows_shown = 0;
    g_open_ok = 1;
    g_filter_open_ok = 0;
    g_revoke_at = g_closed = g_close_busy = g_open_busy = 0u;
    g_fail_set = 0;
    g_fail_reason = RECORD_READY;
    memset(g_sets, 0, sizeof(g_sets));
    g_set_count = 0u;
    g_status_calls = 0u;
    g_status_busy = g_clear_busy = 0;
    g_take_calls = 0u;
    memset(&g_cur_status, 0, sizeof(g_cur_status));
    memset(&g_filter_status, 0, sizeof(g_filter_status));
    g_filter_status.revision = 1u;
    g_filter_status.writable = 1u;
    memset(g_filter_sets, 0, sizeof(g_filter_sets));
    g_filter_set_count = 0u;
    g_filter_clear_count = 0u;
    g_filter_status_calls = 0u;
    g_filter_stale_once = 0;
    g_filter_drop_active_at = 0u;
    g_filter_writable_at = 0u;
    memset(g_press_now, 0, sizeof(g_press_now));
    memset(g_press_step, 0, sizeof(g_press_step));
    g_press_steps = 0u;
    g_sleep_count = 0u;
    g_sleep_limit = 0u;
    g_inject_rec_at = 0u;
    g_inject_done_at = 0u;
    g_inject_refused_at = 0u;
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
    assert(ms > 0u);
    if (g_sleep_count < g_press_steps) {
        for (uint32_t i = 0; i < ITEMS; ++i) g_press_now[i] += g_press_step[g_sleep_count][i];
    }
    ++g_sleep_count;
    if (g_revoke_at && g_sleep_count == g_revoke_at) {
        memset(&g_cur_status, 0, sizeof(g_cur_status));
        g_filter_status.active = 0u;
    }
    if (g_inject_rec_at && g_sleep_count == g_inject_rec_at) {
        g_cur_status.recording = 1u;
    }
    if (g_inject_done_at && g_sleep_count == g_inject_done_at) {
        g_cur_status.recording = 0u;
        g_cur_status.takes = 1u;
    }
    if (g_inject_refused_at && g_sleep_count == g_inject_refused_at) {
        g_cur_status.refused = 1u;
    }
    if (g_filter_drop_active_at && g_sleep_count == g_filter_drop_active_at) {
        g_filter_status.active = 0u;
        g_filter_status.revision++;
    }
    if (g_filter_writable_at && g_sleep_count == g_filter_writable_at) {
        g_filter_status.writable = 1u;
    }
}

int fxh_wait_ui(uint32_t max_ms) { (void)max_ms; return 1; }

FxResult fxh_close_service(uint64_t binding) {
    assert(g_revoke_at && g_sleep_count > g_revoke_at);
    assert(binding == 7u || binding == 19u);
    if (g_close_busy) { --g_close_busy; return FX_BUSY; }
    g_closed |= binding == 7u ? 1u : 2u;
    return FX_OK;
}

FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding) {
    if (strcmp(name, RECORD_NAME) == 0) {
        assert(version == RECORD_VERSION);
        if (!g_open_ok) { *binding = 0u; return FX_CAPABILITY; }
        if ((g_closed & 1u) && g_open_busy) { --g_open_busy; *binding = 0u; return FX_BUSY; }
        *binding = (g_closed & 1u) ? 8u : 7u;
        return FX_OK;
    }
    if (strcmp(name, AUDIO_FILTER_NAME) == 0) {
        assert(version == AUDIO_FILTER_VERSION);
        if (!g_filter_open_ok) { *binding = 0u; return FX_CAPABILITY; }
        *binding = (g_closed & 2u) ? 20u : 19u;
        return FX_OK;
    }
    if (strcmp(name, "z63.menu") == 0) {
        assert(version == 1u);
        *binding = 33u;
        return FX_OK;
    }
    assert(0 && "unexpected service open");
    *binding = 0u;
    return FX_CAPABILITY;
}

static FxResult handle_filter_call(uint32_t operation, const void *data,
                                   uint32_t bytes, const FxServiceReply **reply) {
    if (operation == AUDIO_FILTER_STATUS) {
        assert(bytes == 0u);
        ++g_filter_status_calls;
        memcpy(g_reply.data, &g_filter_status, sizeof(g_filter_status));
        g_reply.bytes = (uint32_t)sizeof(g_filter_status);
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    if (operation == AUDIO_FILTER_SET) {
        assert(bytes == sizeof(AudioFilterSet));
        AudioFilterSet req;
        memcpy(&req, data, sizeof(req));
        if (g_filter_stale_once) {
            g_filter_stale_once = 0;
            g_filter_status.revision++;
            g_reply.result = FX_STALE;
            if (reply) *reply = &g_reply;
            return FX_STALE;
        }
        if (req.revision != g_filter_status.revision) {
            g_reply.result = FX_STALE;
            if (reply) *reply = &g_reply;
            return FX_STALE;
        }
        if (g_filter_set_count < 16u) g_filter_sets[g_filter_set_count++] = req;
        g_filter_status.active = req.active;
        g_filter_status.revision++;
        g_filter_status.blocks += 10u;
        g_filter_status.filtered += req.active ? 10u : 0u;
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    if (operation == AUDIO_FILTER_CLEAR) {
        assert(bytes == 0u);
        ++g_filter_clear_count;
        if (g_clear_busy) { --g_clear_busy; return FX_BUSY; }
        g_filter_status.active = 0u;
        g_filter_status.revision++;
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    return FX_ARGUMENT;
}

FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data,
                  uint32_t bytes, const FxServiceReply **reply) {
    memset(&g_reply, 0, sizeof(g_reply));
    if (binding == 33u) {
        if (operation == FX_Z63_M3_CMD(FX_Z63_MENU3_INSERT_ROW)) {
            static uint32_t next_h = 0x50u;
            uint32_t h = next_h++;
            memcpy(g_reply.data, &h, 4u);
            g_reply.bytes = 4u;
            if (reply) *reply = &g_reply;
            return FX_OK;
        }
        if (reply) *reply = &g_reply;
        return operation == FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER) ? FX_OK : FX_EMPTY;
    }
    if (g_revoke_at && g_sleep_count >= g_revoke_at) {
        if (g_sleep_count == g_revoke_at) return FX_INTERRUPTED;
        if (binding == 7u || binding == 19u) return FX_STALE;
    }
    if (binding == 19u || binding == 20u) return handle_filter_call(operation, data, bytes, reply);
    assert(binding == 7u || binding == 8u);
    if (operation == RECORD_SET) {
        assert(bytes == sizeof(RecordSet));
        RecordSet q;
        memcpy(&q, data, sizeof(q));
        if (g_set_count < 32u) g_sets[g_set_count++] = q;
        if (g_fail_set) {
            g_cur_status.reason = g_fail_reason;
            g_reply.result = FX_STATE;
            if (reply) *reply = &g_reply;
            return FX_STATE;
        }
        g_cur_status.set = q;
        g_cur_status.reason = RECORD_READY;
        memcpy(g_reply.data, &g_cur_status, sizeof(g_cur_status));
        g_reply.bytes = (uint32_t)sizeof(g_cur_status);
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    if (operation == RECORD_STATUS) {
        assert(bytes == 0u);
        ++g_status_calls;
        if (g_status_busy) { --g_status_busy; return FX_BUSY; }
        memcpy(g_reply.data, &g_cur_status, sizeof(g_cur_status));
        g_reply.bytes = (uint32_t)sizeof(g_cur_status);
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    if (operation == RECORD_TAKE) {
        assert(bytes == 8u);
        uint32_t q[2];
        memcpy(q, data, sizeof(q));
        ++g_take_calls;
        if (q[0] == 1u && g_cur_status.takes >= 1u) {
            RecordTake t;
            memset(&t, 0, sizeof(t));
            t.number = 1u;
            t.encoder = 2u;
            t.recorder = 1u;
            t.portion_bytes = 4096u;
            t.portions = 50u;
            t.sample_bits = 16u;
            t.slowest_us = 120u;
            t.set = g_cur_status.set;
            t.head[0] = 0x1234;
            t.mean[0] = 55u;
            memcpy(g_reply.data, &t, sizeof(t));
            g_reply.bytes = (uint32_t)sizeof(t);
            if (reply) *reply = &g_reply;
            return FX_OK;
        }
        g_reply.result = FX_EMPTY;
        if (reply) *reply = &g_reply;
        return FX_EMPTY;
    }
    return FX_ARGUMENT;
}

int fxh_load(const char *path, void *buf, uint32_t cap) {
    assert(strcmp(path, "RECFX.CFG") == 0);
    if (!g_has_cfg) return -1;
    uint32_t n = g_cfg_len < cap ? g_cfg_len : cap;
    memcpy(buf, g_cfg_data, n);
    return (int)n;
}

int fxh_save(const char *path, const void *buf, uint32_t len) {
    if (strcmp(path, "RECFX.CFG") == 0) {
        assert(len < sizeof(g_cfg_data));
        memcpy(g_cfg_data, buf, len);
        g_cfg_data[len] = '\0';
        g_cfg_len = len;
        g_has_cfg = 1;
        ++g_save_cfg_count;
        return 0;
    }
    if (strcmp(path, "RECFX.LOG") == 0) {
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
    assert(row < 5u);
    snprintf(g_rows[row], sizeof(g_rows[row]), "%s%s", a ? a : "", b ? b : "");
}

void fxh_row(uint32_t row, const char *utf8) {
    fxh_rows2(row, utf8, 0);
}

int fxh_rows_show(void) { ++g_rows_shown; return 1; }
uint32_t fxh_presses(uint32_t row) { assert(row < ITEMS); return g_press_now[row]; }
int fxh_gate_enabled(void) { return 1; }

static void test_default_off_boot_missing_filter_port(void) {
    reset_env();
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_cfg_seen.place == 0u);
    assert(g_cfg_seen.no_menu2_page == 1u);
    assert(g_cfg_seen.gate_place == FXH_PLACE_VIDEO);
    assert(g_cfg_seen.rows == 5u);
    assert(g_cfg_seen.status_rows == (1u << 4));
    assert(g_rows_shown == 1);
    assert(g_save_log_count == 1);
    assert(g_save_cfg_count == 0);
    assert(g_set_count == 1u);
    assert(g_sets[0].channels == RECORD_AS_IS && g_sets[0].low_cut_hz == 0u && g_sets[0].gain_db == 0u);
    assert(g_filter_status_calls == 0u);
    assert(g_filter_set_count == 0u);
    assert(strcmp(g_rows[0], "声道: 不变") == 0);
    assert(strcmp(g_rows[1], "低切: 关闭") == 0);
    assert(strcmp(g_rows[2], "增益: 关闭") == 0);
    assert(strcmp(g_rows[3], "底噪陷波: 需新版 Port") == 0);
    assert(strcmp(g_rows[4], "状态: 关闭, 录音不变") == 0);
    assert(g_log_len > 0u && strstr(g_log_data, "RECFX 0.3.0") != NULL);
    assert(strstr(g_log_data, "filter_port 0") != NULL);
}

static void test_missing_filter_port_toggle_graceful(void) {
    reset_env();
    g_sleep_limit = 2u;
    g_press_steps = 1u;
    g_press_step[0][3] = 1u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(strcmp(g_cfg_data, "0001\r\n") == 0);
    assert(g_filter_set_count == 0u);
    assert(g_filter_status_calls == 0u);
    assert(strcmp(g_rows[3], "底噪陷波: 需新版 Port") == 0);
    assert(strcmp(g_rows[4], "状态: 底噪需新版 Port") == 0);
}

static void test_press_save_and_recording_log(void) {
    reset_env();
    g_sleep_limit = 4u;
    g_press_steps = 1u;
    g_press_step[0][0] = 1u; /* 仅左声道 */
    g_press_step[0][1] = 2u; /* 120 Hz */
    g_press_step[0][2] = 3u; /* +18 dB */
    g_inject_rec_at = 2u;
    g_inject_done_at = 3u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_set_count == 2u);
    assert(g_sets[1].channels == RECORD_LEFT);
    assert(g_sets[1].low_cut_hz == 120u);
    assert(g_sets[1].gain_db == 18u);
    assert(g_save_cfg_count == 1);
    assert(strcmp(g_cfg_data, "1230\r\n") == 0);
    assert(g_take_calls >= 1u);
    assert(g_save_log_count == 2);
    assert(g_log_len > 0u && strstr(g_log_data, "#1 encoder 2 recorder 1") != NULL);
    assert(strstr(g_log_data, "head 00001234") != NULL);
    assert(strcmp(g_rows[0], "声道: 仅左声道") == 0);
    assert(strcmp(g_rows[1], "低切: 120 Hz") == 0);
    assert(strcmp(g_rows[2], "增益: +18 dB, 带限幅") == 0);
    assert(strcmp(g_rows[3], "底噪陷波: 需新版 Port") == 0);
    assert(strcmp(g_rows[4], "状态: 已处理 1 段录音") == 0);
}

static void test_legacy_3digit_cfg_and_refused_status(void) {
    reset_env();
    g_has_cfg = 1;
    memcpy(g_cfg_data, "419\r\n", 5u);
    g_cfg_len = 5u;
    g_sleep_limit = 2u;
    g_inject_refused_at = 1u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_sets[0].channels == RECORD_SWAPPED);
    assert(g_sets[0].low_cut_hz == 80u);
    assert(g_sets[0].gain_db == 0u);
    assert(set[3] == 0u);
    assert(strcmp(g_rows[4], "状态: 此格式不处理") == 0);
}

static void test_filter_present_enable_republish_and_clear(void) {
    reset_env();
    g_filter_open_ok = 1;
    g_filter_stale_once = 1;
    g_sleep_limit = 4u;
    g_press_steps = 4u;
    g_press_step[0][3] = 1u; /* enable notch filter */
    g_filter_drop_active_at = 2u; /* Port resets active -> plugin republishes */
    g_press_step[2][3] = 1u; /* disable notch filter -> CLEAR */
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_filter_set_count == 2u);
    assert(g_filter_sets[0].active == 1u);
    assert(g_filter_sets[0].stages == RECFX_NOISE_FILTER_STAGES);
    assert(g_filter_sets[0].reserved == 0u);
    assert(g_filter_sets[0].coefficients[0][0] == 1072055197);
    assert(g_filter_sets[0].coefficients[4][4] == 1057829025);
    assert(g_filter_sets[0].coefficients[5][0] == 0);
    assert(g_filter_sets[1].active == 1u);
    assert(g_filter_clear_count == 1u);
    assert(strcmp(g_rows[3], "底噪陷波: 关闭") == 0);
    assert(strcmp(g_rows[4], "状态: 关闭, 录音不变") == 0);
    assert(strstr(g_log_data, "filter_port 1") != NULL);
}

static void test_filter_gate_not_ready_then_ready(void) {
    reset_env();
    g_filter_open_ok = 1;
    g_filter_status.writable = 0u;
    g_has_cfg = 1;
    memcpy(g_cfg_data, "0001\r\n", 6u);
    g_cfg_len = 6u;
    g_sleep_limit = 2u;
    g_filter_writable_at = 2u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_filter_set_count == 1u);
    assert(g_filter_status.active == 1u);
    assert(strcmp(g_rows[3], "底噪陷波: 开启") == 0);
    assert(strcmp(g_rows[4], "状态: 底噪陷波已开启") == 0);
}

static void test_transient_status_and_clear_failures(void) {
    FxModuleServices base = {1u};
    reset_env();
    g_status_busy = 1;
    g_press_step[0][0] = g_press_steps = 1u;
    g_sleep_limit = 3u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_status_calls == 2u && g_set_count == 2u);
    assert(strcmp(g_rows[4], "状态: 等待录像") == 0);

    for (uint32_t ticks = 2u; ticks <= 3u; ++ticks) {
        reset_env();
        g_filter_open_ok = g_clear_busy = 1;
        g_press_steps = 2u;
        g_press_step[0][3] = g_press_step[1][3] = 1u;
        g_sleep_limit = ticks;
        assert(fenestra_module_entry(&base) == 0);
        if (ticks == 2u) {
            assert(g_filter_status.active == 1u);
            assert(strcmp(g_rows[3], "底噪陷波: 关闭失败") == 0);
            assert(strcmp(g_rows[4], "状态: 底噪陷波失败") == 0);
        } else {
            assert(g_filter_clear_count == 2u && !g_filter_status.active);
            assert(strcmp(g_rows[4], "状态: 关闭, 录音不变") == 0);
        }
    }
}

static void test_rebind_after_master_off(void) {
    FxModuleServices base = {1u};
    reset_env();
    g_filter_open_ok = g_has_cfg = 1;
    memcpy(g_cfg_data, "1231", 4u);
    g_cfg_len = 4u;
    g_revoke_at = g_close_busy = g_open_busy = 1u;
    g_sleep_limit = 8u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_closed == 3u && port == 8u && filter_port == 20u);
    assert(g_set_count == 2u && g_filter_set_count == 2u);
    assert(g_cur_status.set.channels == RECORD_LEFT && g_cur_status.set.low_cut_hz == 120u);
    assert(g_cur_status.set.gain_db == 18u && g_filter_status.active);
    assert(!g_save_cfg_count && !failed && !status_failed && !filter_failed);

    /* No polls while bypassed. The first SET discovers the revoked lease. */
    reset_env();
    g_revoke_at = 1u;
    g_press_steps = 2u;
    g_press_step[1][0] = 2u;
    g_sleep_limit = 5u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_closed == 1u && g_cur_status.set.channels == RECORD_RIGHT);
    assert(g_save_cfg_count == 1 && g_cfg_data[0] == '2');
}

static void test_taken_failed_and_missing_port(void) {
    reset_env();
    g_fail_set = 1;
    g_fail_reason = RECORD_TAKEN;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_status_calls == 1u);
    assert(strcmp(g_rows[4], "状态: 已被占用, 未安装") == 0);

    reset_env();
    g_fail_set = 1;
    g_fail_reason = RECORD_FAILED;
    g_press_step[0][2] = g_press_steps = g_sleep_limit = 1u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_save_cfg_count == 0);
    assert(strcmp(g_rows[4], "状态: 安装失败") == 0);

    reset_env();
    g_open_ok = 0;
    assert(fenestra_module_entry(&base) == 0);
    assert(strcmp(g_rows[4], "状态: 需要新版 Port") == 0);
}

int main(void) {
    test_default_off_boot_missing_filter_port();
    test_missing_filter_port_toggle_graceful();
    test_press_save_and_recording_log();
    test_legacy_3digit_cfg_and_refused_status();
    test_filter_present_enable_republish_and_clear();
    test_filter_gate_not_ready_then_ready();
    test_transient_status_and_clear_failures();
    test_rebind_after_master_off();
    test_taken_failed_and_missing_port();
    printf("RECFX HOST TESTS PASS\n");
    return 0;
}
"""


class RecfxHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "recfx")
        self.assertEqual(manifest["version"], "0.3.0")
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertEqual(
            manifest["requires"],
            [
                "service:card.files",
                "service:camera.audio.record",
                "service:z63.menu",
            ],
        )
        self.assertIn("noise_filter", manifest["conflicts"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/recfx/plugin.json",
                "plugins/recfx/src/module.c",
                "plugins/recfx/include/port_audio_capture_filter.h",
                "plugins/recfx/README.md",
            ])
        )

    def test_port_record_sound_abi_matches_fenestra(self) -> None:
        local_hdr = (PLUGIN_DIR / "include/port_record_sound.h").read_text(encoding="utf-8")
        sdk_root = Path(os.environ.get("FENESTRA_SDK_DIR") or (REPO_ROOT.parent / "M6GA-Fenestra"))
        fenestra_hdr = sdk_root / "src/platform/z63_c201/module_services/port_abi/port_record_sound.h"
        if fenestra_hdr.is_file():
            self.assertEqual(local_hdr, fenestra_hdr.read_text(encoding="utf-8"))

    def test_module_behavior_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / "fxhost.h").write_text(MOCK_FXHOST_H, encoding="utf-8")
            driver = tdir / "driver.c"
            driver.write_text(HOST_DRIVER_C, encoding="utf-8")
            exe = tdir / ("recfx_test.exe" if sys.platform == "win32" else "recfx_test")
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{tdir}",
                    f"-I{PLUGIN_DIR / 'include'}",
                    f"-I{PLUGIN_DIR / 'src'}",
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("RECFX HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
