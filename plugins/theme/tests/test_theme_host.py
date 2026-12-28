"""Host unit tests for the merged portable theme (+ zh_font) plugin."""

from __future__ import annotations

import os
import re
import shutil
import struct
import subprocess
import zlib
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
#include "host.h"

typedef int32_t FxResult;
#define FX_OK 0
#define FX_ARGUMENT 1
#define FX_STATE 2
#define FX_BUSY 5
#define FX_IO 8
#define FX_TIMEOUT 7
#define FX_INTERRUPTED 13
#define FX_CAPABILITY 3
#define FX_BUDGET 4

typedef struct {
    uint32_t result;
    uint32_t bytes;
    uint64_t value[4];
    uint8_t data[1024];
} FxServiceReply;

typedef struct {
    uint32_t abi;
} FxModuleServices;

#define FXH_ROWS_MAX 6u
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
int fxh_wait_ui(uint32_t max_ms);
FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding);
FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data,
                  uint32_t bytes, const FxServiceReply **reply);
int fxh_open(const char *path, int mode);
int fxh_read(int fd, void *buf, uint32_t len);
int64_t fxh_seek(int fd, int64_t offset);
int64_t fxh_size(int fd);
int fxh_close(int fd);
int fxh_load(const char *path, void *buf, uint32_t cap);
int fxh_save(const char *path, const void *buf, uint32_t len);
void fxh_row(uint32_t row, const char *utf8);
void fxh_rows2(uint32_t row, const char *a, const char *b);
int fxh_rows_show(void);
uint32_t fxh_presses(uint32_t row);
void fxh_log_clear(void);
void fxh_log(const char *text);
void fxh_log_num(const char *text, uint64_t value);
void fxh_log_hex(const char *text, uint64_t value);
void fxh_log_save(void);
char *fxh_put(char *o, const char *s);
char *fxh_num(char *o, uint64_t v);
#endif
"""

MOCK_FXDIR_H = r"""
#ifndef FXDIR_H
#define FXDIR_H
#include <stdint.h>
#define FXD_NAME_MAX 64u
#define FXD_FILES 1u
#define FXD_FOLDERS 2u
extern int (*fxd_keep)(const char *name);
int32_t fxd_list_from(const char *dir, uint32_t flags, uint32_t skip, char (*names)[FXD_NAME_MAX], uint64_t *sizes, uint32_t cap);
#endif
"""

HOST_DRIVER_C = r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "zh_font_policy.c"
#include "zh_font_send.c"
#include "module.c"
void theme_text_reset(void) {}

/* --- mock platform state --- */
static FxhConfig g_cfg_seen;
static uint32_t g_sleep_count, g_sleep_limit;
static uint32_t g_press_now[FXH_ROWS_MAX];
static uint32_t g_press_plan[16][FXH_ROWS_MAX];
static uint32_t g_press_plan_len;
static uint32_t g_rows_shown;
static char g_rows[FXH_ROWS_MAX][160];
static char g_log_buf[4096];
static uint32_t g_log_saved;

/* config storage */
static int g_cfg_svc_ok;
static int g_has_cfg_rec;
static uint32_t g_cfg_rec_bytes;
static uint32_t g_cfg_rec_words[62];
static int g_has_cfg_file;
static uint8_t g_cfg_file[64];
static uint32_t g_cfg_file_len;
static uint32_t g_cfg_save_count;
static uint32_t g_cfg_saved_words[6];

/* mock theme service & files */
static int g_theme_svc_ok;
static PortThemeInfo g_theme_info;
static uint32_t g_theme_file_count;
static const char *g_theme_file_names[4];
static uint32_t g_theme_keys[4];
static uint32_t g_theme_font_counts[4];
static uint32_t g_theme_font_slot2[4];
static uint32_t g_theme_send_count;
static uint32_t g_theme_revert_count;
static int g_theme_send_rc;
static int g_theme_revert_rc;
static uint32_t g_theme_left_out;

/* event sequence log for ordering checks */
static char g_events[64][32];
static uint32_t g_event_count;
static void rec_event(const char *e) {
    if (g_event_count < 64u) snprintf(g_events[g_event_count++], 32u, "%s", e);
}

/* mock font service & HIF file */
static int g_font_svc_ok;
static uint32_t g_font_active;
static uint32_t g_font_cache_count;
static uint32_t g_font_handle;
static uint32_t g_font_active_size;
static uint32_t g_font_alloc_next;
static uint32_t g_font_fail_op; /* 0xFFFFFFFF = none */
static uint32_t g_font_free_busy;
static uint32_t g_font_bytes_written;
static uint32_t g_font_write_calls;
static uint32_t g_font_free_calls;
static uint32_t g_font_restore_calls;
static uint32_t g_font_publish_calls;
static uint8_t g_font_shadow[4096];

static int g_hif_present;
static uint8_t g_hif_data[4096];
static uint32_t g_hif_size;
static int64_t g_hif_pos;
static int g_hif_open;
static uint32_t g_hif_short_read; /* max bytes per fxh_read when non-zero */

static FxServiceReply g_reply;
int (*fxd_keep)(const char *name);

static void reset_env(void) {
    memset(&g_cfg_seen, 0, sizeof(g_cfg_seen));
    memset(g_press_now, 0, sizeof(g_press_now));
    memset(g_press_plan, 0, sizeof(g_press_plan));
    memset(g_rows, 0, sizeof(g_rows));
    memset(g_log_buf, 0, sizeof(g_log_buf));
    memset(g_cfg_rec_words, 0, sizeof(g_cfg_rec_words));
    memset(g_cfg_file, 0, sizeof(g_cfg_file));
    memset(g_cfg_saved_words, 0, sizeof(g_cfg_saved_words));
    memset(&g_theme_info, 0, sizeof(g_theme_info));
    memset(g_theme_file_names, 0, sizeof(g_theme_file_names));
    memset(g_theme_keys, 0, sizeof(g_theme_keys));
    memset(g_theme_font_counts, 0, sizeof(g_theme_font_counts));
    memset(g_theme_font_slot2, 0, sizeof(g_theme_font_slot2));
    memset(g_events, 0, sizeof(g_events));
    memset(g_font_shadow, 0, sizeof(g_font_shadow));
    memset(g_hif_data, 0, sizeof(g_hif_data));
    memset(&g_reply, 0, sizeof(g_reply));
    memset(themes, 0, sizeof(themes));
    memset(&camera, 0, sizeof(camera));
    memset(&file, 0, sizeof(file));
    memset(&font_info, 0, sizeof(font_info));

    count = 0u;
    font_service = 0u;
    config_service = 0u;
    applied_key = 0u;
    zh_pref = 0u;
    applied_has_fonts = 0u;
    applied_overrides_zh = 0u;
    zh_has_pref = 0u;
    zh_on = 0u;
    zh_published_by_us = 0u;
    zh_note = 0;

    g_sleep_count = 0u;
    g_sleep_limit = 0u;
    g_press_plan_len = 0u;
    g_rows_shown = 0u;
    g_log_saved = 0u;

    g_cfg_svc_ok = 1;
    g_has_cfg_rec = 0;
    g_cfg_rec_bytes = CONFIG_BYTES;
    g_has_cfg_file = 0;
    g_cfg_file_len = 0u;
    g_cfg_save_count = 0u;

    g_theme_svc_ok = 1;
    g_theme_info.abi = 1u;
    g_theme_info.bytes = (uint32_t)sizeof(PortThemeInfo);
    g_theme_info.piece_max = 4096u;
    g_theme_info.parts = 31u;
    g_theme_info.look = PORT_THEME_LOOK_STOCK;
    g_theme_file_count = 0u;
    g_theme_send_count = 0u;
    g_theme_revert_count = 0u;
    g_theme_send_rc = 0;
    g_theme_revert_rc = 0;
    g_theme_left_out = 0u;
    g_event_count = 0u;

    g_font_svc_ok = 1;
    g_font_active = 0u;
    g_font_cache_count = 0u;
    g_font_handle = 0u;
    g_font_active_size = 0u;
    g_font_alloc_next = 1u;
    g_font_fail_op = 0xFFFFFFFFu;
    g_font_free_busy = 0u;
    g_font_bytes_written = 0u;
    g_font_write_calls = 0u;
    g_font_free_calls = 0u;
    g_font_restore_calls = 0u;
    g_font_publish_calls = 0u;

    g_hif_present = 0;
    g_hif_size = 0u;
    g_hif_pos = 0;
    g_hif_open = 0;
    g_hif_short_read = 0u;
    fxd_keep = 0;
}

static void make_valid_hif(uint32_t size, uint16_t flags) {
    assert(size >= 128u && size <= sizeof(g_hif_data));
    memset(g_hif_data, 0xAB, size);
    g_hif_data[0] = 'h';
    g_hif_data[1] = 'i';
    g_hif_data[2] = 'f';
    g_hif_data[3] = 1u;
    g_hif_data[6] = (uint8_t)(flags & 0xffu);
    g_hif_data[7] = (uint8_t)(flags >> 8);
    uint32_t hdr_size = (flags & 2u) ? 64u : 52u;
    uint32_t cmap_off = hdr_size;
    uint32_t loca_off = cmap_off + 20u;
    uint32_t glyf_off = loca_off + 20u;
    memcpy(g_hif_data + 0x28u, &cmap_off, 4u);
    memcpy(g_hif_data + 0x2Cu, &loca_off, 4u);
    memcpy(g_hif_data + 0x30u, &glyf_off, 4u);
    /* cmap */
    if (flags & 4u) {
        g_hif_data[cmap_off] = 1u;
        g_hif_data[cmap_off + 1u] = 0u;
    } else {
        uint16_t ranges = 2u;
        memcpy(g_hif_data + cmap_off, &ranges, 2u);
    }
    /* loca */
    uint16_t chunks = 1u, first = 4u;
    memcpy(g_hif_data + loca_off, &chunks, 2u);
    memcpy(g_hif_data + loca_off + 8u, &first, 2u);
    g_hif_size = size;
    g_hif_present = 1;
}

/* --- mock fxhost / fxdir --- */
int fxh_entry(const FxModuleServices *base, const FxhConfig *config) {
    (void)base;
    g_cfg_seen = *config;
    config->body();
    return 0;
}
int fxh_stopping(void) { return g_sleep_count >= g_sleep_limit; }
void fxh_sleep(uint32_t ms) {
    if (ms < 50u) return;
    if (g_sleep_count < g_press_plan_len) {
        for (uint32_t r = 0u; r < FXH_ROWS_MAX; ++r) g_press_now[r] += g_press_plan[g_sleep_count][r];
    }
    ++g_sleep_count;
}
int fxh_wait_ui(uint32_t max_ms) { (void)max_ms; return 1; }

FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding) {
    if (strcmp(name, PORT_FONT_SERVICE) == 0 && version == PORT_FONT_VERSION) {
        if (!g_font_svc_ok) { *binding = 0u; return FX_CAPABILITY; }
        *binding = 100u;
        return FX_OK;
    }
    if (strcmp(name, "camera.card.config") == 0 && version == 1u) {
        if (!g_cfg_svc_ok) { *binding = 0u; return FX_CAPABILITY; }
        *binding = 200u;
        return FX_OK;
    }
    *binding = 0u;
    return FX_CAPABILITY;
}

FxResult fxh_call(uint64_t binding, uint32_t op, const void *data, uint32_t bytes, const FxServiceReply **reply) {
    memset(&g_reply, 0, sizeof(g_reply));
    if (reply) *reply = &g_reply;
    if (binding == 200u) {
        if (op == CONFIG_READ) {
            if (!g_has_cfg_rec) { g_reply.result = FX_IO; return FX_IO; }
            Config a = {.path = CONFIG_OWN, .bytes = g_cfg_rec_bytes};
            memcpy(a.v, g_cfg_rec_words, sizeof(a.v));
            memcpy(g_reply.data, &a, sizeof(a));
            g_reply.bytes = (uint32_t)sizeof(a);
            return FX_OK;
        }
        if (op == CONFIG_WRITE) {
            const Config *q = (const Config *)data;
            assert(bytes == sizeof(Config));
            memcpy(g_cfg_rec_words, q->v, sizeof(g_cfg_rec_words));
            memcpy(g_cfg_saved_words, q->v, sizeof(g_cfg_saved_words));
            g_has_cfg_rec = 1;
            ++g_cfg_save_count;
            return FX_OK;
        }
        return FX_ARGUMENT;
    }
    if (binding == 100u) {
        if (op == g_font_fail_op) { g_reply.result = FX_IO; return FX_IO; }
        if (op == PORT_FONT_MATCH) {
            const PortFontMatch *m = (const PortFontMatch *)data;
            uint32_t n = bytes - (uint32_t)sizeof(*m);
            assert(n && n <= PORT_FONT_CHUNK_MAX && m->offset + n <= m->file_size);
            if (!g_font_free_busy) return FX_ARGUMENT; /* Older Port. */
            if (g_font_bytes_written == m->file_size &&
                !memcmp(g_font_shadow + m->offset, m + 1, n))
                g_reply.value[0] = 1u << (g_font_alloc_next - 2u);
            return FX_OK;
        }
        if (op == PORT_FONT_STATUS) {
            PortFontStatus st = {g_font_active, g_font_cache_count, g_font_handle, g_font_active_size};
            memcpy(g_reply.data, &st, sizeof(st));
            g_reply.bytes = (uint32_t)sizeof(st);
            return FX_OK;
        }
        if (op == PORT_FONT_ALLOC) {
            const PortFontAlloc *req = (const PortFontAlloc *)data;
            assert(bytes == sizeof(*req));
            assert(req->bytes == g_hif_size);
            if (g_font_free_busy && g_font_alloc_next > 2u) return FX_BUDGET;
            g_reply.value[0] = g_font_alloc_next++;
            g_font_bytes_written = 0u;
            return FX_OK;
        }
        if (op == PORT_FONT_WRITE) {
            const PortFontChunk *hdr = (const PortFontChunk *)data;
            assert(hdr->size > 0u && hdr->size <= PORT_FONT_CHUNK_MAX);
            assert(bytes == sizeof(*hdr) + hdr->size);
            assert(hdr->offset + hdr->size <= sizeof(g_font_shadow));
            memcpy(g_font_shadow + hdr->offset, (const uint8_t *)data + sizeof(*hdr), hdr->size);
            g_font_bytes_written += hdr->size;
            ++g_font_write_calls;
            return FX_OK;
        }
        if (op == PORT_FONT_PREPARE) {
            const PortFontPrepare *req = (const PortFontPrepare *)data;
            assert(bytes == sizeof(*req));
            assert(g_font_bytes_written == req->hif_size);
            return FX_OK;
        }
        if (op == PORT_FONT_CLEAN) {
            assert(bytes == sizeof(PortFontHandle));
            return FX_OK;
        }
        if (op == PORT_FONT_PUBLISH) {
            const PortFontHandle *req = (const PortFontHandle *)data;
            assert(bytes == sizeof(*req));
            g_font_active = 1u;
            g_font_handle = req->handle;
            g_font_active_size = g_font_bytes_written;
            ++g_font_publish_calls;
            rec_event("font_publish");
            return FX_OK;
        }
        if (op == PORT_FONT_RESTORE) {
            assert(bytes == sizeof(PortFontHandle));
            g_font_active = 0u;
            g_font_handle = 0u;
            g_font_active_size = 0u;
            ++g_font_restore_calls;
            rec_event("font_restore");
            return FX_OK;
        }
        if (op == PORT_FONT_FREE) {
            assert(bytes == sizeof(PortFontHandle));
            ++g_font_free_calls;
            if (g_font_free_busy) { g_reply.result = FX_BUSY; return FX_BUSY; }
            return FX_OK;
        }
        return FX_ARGUMENT;
    }
    return FX_CAPABILITY;
}

int fxh_open(const char *path, int mode) {
    assert(mode == HOST_READ);
    if (!g_hif_present || strcmp(path, ZH_FONT_REL_PATH) != 0) return -1;
    g_hif_open = 1;
    g_hif_pos = 0;
    return 7;
}
int fxh_read(int fd, void *buf, uint32_t len) {
    assert(fd == 7 && g_hif_open);
    if (g_hif_pos >= (int64_t)g_hif_size) return 0;
    uint32_t left = g_hif_size - (uint32_t)g_hif_pos;
    uint32_t n = len < left ? len : left;
    if (g_hif_short_read && n > g_hif_short_read) n = g_hif_short_read;
    memcpy(buf, g_hif_data + g_hif_pos, n);
    g_hif_pos += (int64_t)n;
    return (int)n;
}
int64_t fxh_seek(int fd, int64_t offset) {
    assert(fd == 7 && g_hif_open);
    if (offset < 0 || offset > (int64_t)g_hif_size) return -1;
    g_hif_pos = offset;
    return offset;
}
int64_t fxh_size(int fd) {
    assert(fd == 7 && g_hif_open);
    return (int64_t)g_hif_size;
}
int fxh_close(int fd) {
    assert(fd == 7 && g_hif_open);
    g_hif_open = 0;
    return 0;
}
int fxh_load(const char *path, void *buf, uint32_t cap) {
    assert(strcmp(path, "THEME.CFG") == 0);
    if (!g_has_cfg_file) return -1;
    uint32_t n = g_cfg_file_len < cap ? g_cfg_file_len : cap;
    memcpy(buf, g_cfg_file, n);
    return (int)n;
}
int fxh_save(const char *path, const void *buf, uint32_t len) {
    assert(strcmp(path, "THEME.CFG") == 0);
    memcpy(g_cfg_file, buf, len);
    g_cfg_file_len = len;
    g_has_cfg_file = 1;
    memcpy(g_cfg_saved_words, buf, len < sizeof(g_cfg_saved_words) ? len : sizeof(g_cfg_saved_words));
    ++g_cfg_save_count;
    return 0;
}
void fxh_row(uint32_t row, const char *utf8) {
    assert(row < FXH_ROWS_MAX);
    snprintf(g_rows[row], sizeof(g_rows[row]), "%s", utf8);
}
void fxh_rows2(uint32_t row, const char *a, const char *b) {
    assert(row < FXH_ROWS_MAX);
    snprintf(g_rows[row], sizeof(g_rows[row]), "%s%s", a ? a : "", b ? b : "");
}
int fxh_rows_show(void) { ++g_rows_shown; return 1; }
uint32_t fxh_presses(uint32_t row) { assert(row < FXH_ROWS_MAX); return g_press_now[row]; }
void fxh_log_clear(void) { g_log_buf[0] = '\0'; }
void fxh_log(const char *text) { strncat(g_log_buf, text, sizeof(g_log_buf) - strlen(g_log_buf) - 1u); }
void fxh_log_num(const char *text, uint64_t value) {
    size_t u = strlen(g_log_buf);
    snprintf(g_log_buf + u, sizeof(g_log_buf) - u, "%s%llu\r\n", text, (unsigned long long)value);
}
void fxh_log_hex(const char *text, uint64_t value) {
    size_t u = strlen(g_log_buf);
    snprintf(g_log_buf + u, sizeof(g_log_buf) - u, "%s%llx\r\n", text, (unsigned long long)value);
}
void fxh_log_save(void) { ++g_log_saved; }
char *fxh_put(char *o, const char *s) { while (*s) *o++ = *s++; *o = '\0'; return o; }
char *fxh_num(char *o, uint64_t v) {
    char tmp[24];
    int n = snprintf(tmp, sizeof(tmp), "%llu", (unsigned long long)v);
    memcpy(o, tmp, (size_t)n + 1u);
    return o + n;
}
int32_t fxd_list_from(const char *dir, uint32_t flags, uint32_t skip, char (*names)[FXD_NAME_MAX], uint64_t *sizes, uint32_t cap) {
    (void)dir; (void)sizes;
    if (skip) return 0;
    uint32_t out = 0u;
    for (uint32_t i = 0u; i < g_theme_file_count && out < cap; ++i) {
        if ((flags == FXD_FOLDERS) != !strchr(g_theme_file_names[i], '.')) continue;
        if (!fxd_keep || fxd_keep(g_theme_file_names[i])) {
            snprintf(names[out++], FXD_NAME_MAX, "%s", g_theme_file_names[i]);
        }
    }
    return (int32_t)out;
}

/* --- mock theme_file.c / theme_send.c --- */
static int find_theme_by_path(const char *path) {
    for (uint32_t i = 0u; i < g_theme_file_count; ++i) {
        char expect[HOST_PATH_MAX];
        snprintf(expect, sizeof(expect), "THEMES/%s%s", g_theme_file_names[i], strchr(g_theme_file_names[i], '.') ? "" : "/THEME.Z6T");
        if (strcmp(path, expect) == 0) return (int)i;
    }
    return -1;
}
int32_t theme_query(PortThemeInfo *info) {
    if (!g_theme_svc_ok) { memset(info, 0, sizeof(*info)); return TH_NO_SERVICE; }
    *info = g_theme_info;
    return 0;
}
int32_t theme_revert(void) {
    if (!g_theme_svc_ok) return TH_NO_SERVICE;
    if (g_theme_revert_rc) return g_theme_revert_rc;
    ++g_theme_revert_count;
    rec_event("theme_revert");
    g_theme_info.look = PORT_THEME_LOOK_STOCK;
    g_theme_info.key = 0u;
    return 0;
}
int32_t theme_header(const char *path, ThemeHeader *h, const PortThemeInfo *cam) {
    (void)cam;
    int idx = find_theme_by_path(path);
    if (idx < 0) return TH_OPEN;
    memset(h, 0, sizeof(*h));
    snprintf(h->name, sizeof(h->name), "%s", g_theme_file_names[idx]);
    h->dir_crc = g_theme_keys[idx];
    return 0;
}
uint32_t theme_id(const ThemeHeader *h) { return h->dir_crc | 1u; }
int32_t theme_check(ThemeFile *t, const char *path, const PortThemeInfo *cam) {
    (void)cam;
    int idx = find_theme_by_path(path);
    if (idx < 0) return TH_OPEN;
    memset(t, 0, sizeof(*t));
    t->h.dir_crc = g_theme_keys[idx];
    t->fonts.count = g_theme_font_counts[idx];
    for (uint32_t k = 0u; k < t->fonts.count; ++k) {
        t->font[k].slot = (k == 0u && g_theme_font_slot2[idx]) ? THEME_ZH_FONT_SLOT : 5u;
    }
    return 0;
}
int32_t theme_send(const ThemeFile *t, const char *path, const char *name, const PortThemeInfo *cam, uint32_t *left) {
    (void)path; (void)name; (void)cam;
    if (!g_theme_svc_ok) return TH_NO_SERVICE;
    if (g_theme_send_rc) return g_theme_send_rc;
    ++g_theme_send_count;
    rec_event("theme_send");
    *left = g_theme_left_out;
    g_theme_info.look = PORT_THEME_LOOK_THEME;
    g_theme_info.key = theme_id(&t->h);
    return 0;
}

/* --- tests --- */
static void test_hif_policy(void) {
    ZhFontHeader h;
    reset_env();
    make_valid_hif(1024u, 0u);
    assert(zh_hif_parse_header(g_hif_data, g_hif_size, &h) == ZHF_OK);
    assert(h.hdr_size == 52u);
    assert(zh_hif_validate_cmap(&h, g_hif_data + h.cmap_off, 2u) == ZHF_OK);
    assert(zh_hif_validate_loca(&h, g_hif_data + h.loca_off, 10u) == ZHF_OK);

    make_valid_hif(1024u, 2u | 4u);
    assert(zh_hif_parse_header(g_hif_data, g_hif_size, &h) == ZHF_OK);
    assert(h.hdr_size == 64u);
    assert(zh_hif_validate_cmap(&h, g_hif_data + h.cmap_off, 2u) == ZHF_OK);

    g_hif_data[0] = 'X';
    assert(zh_hif_parse_header(g_hif_data, g_hif_size, &h) == ZHF_ERR_FORMAT);
    make_valid_hif(1024u, 0u);
    assert(zh_hif_parse_header(g_hif_data, g_hif_size, &h) == ZHF_OK);
    g_hif_data[h.cmap_off] = 1u; /* ranges < 2 */
    assert(zh_hif_validate_cmap(&h, g_hif_data + h.cmap_off, 2u) == ZHF_ERR_FORMAT);
    g_hif_data[h.loca_off] = 0u; /* chunks == 0 */
    assert(zh_hif_validate_loca(&h, g_hif_data + h.loca_off, 10u) == ZHF_ERR_FORMAT);
}

static void test_zh_font_send_edge_cases(void) {
    reset_env();
    g_sleep_limit = 100u;
    make_valid_hif(1200u, 0u);
    g_hif_short_read = 173u; /* exercise multi-read loop */
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_OK);
    assert(g_font_active == 1u && g_font_write_calls == 3u && g_font_publish_calls == 1u);
    assert(memcmp(g_font_shadow, g_hif_data, g_hif_size) == 0);
    assert(!g_hif_open);

    /* reuse active handle without allocating again */
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_ALREADY_ACTIVE);
    assert(g_font_publish_calls == 1u);

    /* restore with busy free still succeeds */
    g_font_free_busy = 1u;
    assert(zh_font_restore() == ZHF_OK);
    assert(g_font_active == 0u && g_font_restore_calls == 1u && g_font_free_calls == 1u);

    /* failure during PREPARE frees allocated handle */
    g_font_free_busy = 0u;
    g_font_fail_op = PORT_FONT_PREPARE;
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_ERR_FORMAT);
    assert(g_font_free_calls == 2u && !g_hif_open);

    /* cache full, external occupied, missing file, no service */
    g_font_fail_op = 0xFFFFFFFFu;
    g_font_cache_count = ZHF_CACHE_SAFE_LIMIT;
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_ERR_CACHE_FULL);
    g_font_cache_count = 0u;
    g_font_handle = UINT32_MAX;
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_ERR_OTHER);
    assert(zh_font_restore() == ZHF_ERR_OTHER);
    g_font_handle = 0u;
    g_hif_present = 0;
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_ERR_OPEN);
    g_font_svc_ok = 0;
    font_service = 0u;
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_ERR_NO_SERVICE);
}

static void test_retained_font_toggle(void) {
    reset_env();
    make_valid_hif(1100u, 0u);
    g_sleep_limit = 1u;
    g_font_free_busy = 1u;
    g_font_cache_count = 1u;
    for (unsigned i = 0; i < 6; ++i) {
        toggle_zh_font(0u, 1u);
        assert(zh_on && zh_published_by_us && g_font_active);
        assert(!strcmp(g_rows[4], "字体: 已加载"));
        toggle_zh_font(0u, 0u);
        assert(!zh_on && !g_font_active && !g_hif_open);
    }
    assert(g_font_alloc_next == 2u && g_font_write_calls == 3u);
    /* Same header and length, different last byte: the old font must not be reused. */
    g_hif_data[g_hif_size - 1u] ^= 1u;
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_OK);
    assert(g_font_alloc_next == 3u && g_font_write_calls == 6u);
    assert(zh_font_restore() == ZHF_OK);
    g_hif_data[g_hif_size - 1u] ^= 2u;
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_ERR_ALLOC);
    assert(!g_font_active && !g_hif_open);
    g_font_free_busy = 0u;
    g_font_fail_op = PORT_FONT_ALLOC;
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_ERR_INVALID);
    g_font_fail_op = UINT32_MAX;
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_OK);
    assert(zh_font_restore() == ZHF_OK);
}

static void test_legacy_cfg_preserves_autoload(void) {
    reset_env();
    g_sleep_limit = 1u;
    g_cfg_svc_ok = 0;
    g_has_cfg_file = 1;
    uint32_t legacy[3] = {CFG_MAGIC, 0x1235u, ~0x1235u};
    memcpy(g_cfg_file, legacy, sizeof(legacy));
    g_cfg_file_len = (uint32_t)sizeof(legacy);

    g_theme_file_count = 1u;
    g_theme_file_names[0] = "DARK.Z6T";
    g_theme_keys[0] = 0x1235u;
    g_font_active = 1u;
    g_font_handle = 1u;

    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_cfg_seen.rows == 5u);
    assert(g_cfg_seen.status_rows == ((1u << ROW_STATUS) | (1u << ROW_FONT_STATUS)));
    assert(g_rows_shown == 1u && g_log_saved >= 1u);
    assert(g_theme_send_count == 1u);
    assert(g_font_restore_calls == 0u); /* did not clobber Port autoload */
    assert(strcmp(g_rows[1], "中文字体: 开启") == 0);
    assert(strcmp(g_rows[4], "字体: 已加载") == 0);
    assert(g_cfg_file_len == 12u); /* stayed 12 B since user never toggled font */
    assert(g_cfg_save_count == 1u);
}

static void test_boot_order_and_resequencing(void) {
    reset_env();
    make_valid_hif(700u, 0u);
    g_has_cfg_rec = 1;
    g_cfg_rec_words[0] = CFG_MAGIC;
    g_cfg_rec_words[1] = 0x2223u;
    g_cfg_rec_words[2] = ~0x2223u;
    g_cfg_rec_words[3] = ZH_CFG_MAGIC;
    g_cfg_rec_words[4] = 1u;
    g_cfg_rec_words[5] = ~1u;

    g_theme_file_count = 1u;
    g_theme_file_names[0] = "FULLFONT.Z6T";
    g_theme_keys[0] = 0x2223u;
    g_theme_font_counts[0] = 1u;
    g_theme_font_slot2[0] = 1u; /* overrides slot 2 (ZH_CN) */

    /* Press ROW_ZH_FONT at tick 1 to turn OFF while theme with fonts is active */
    g_sleep_limit = 3u;
    g_press_plan_len = 2u;
    g_press_plan[0][ROW_ZH_FONT] = 1u;

    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);

    /* Boot order: font_publish BEFORE theme_send */
    assert(strcmp(g_events[0], "font_publish") == 0);
    assert(strcmp(g_events[1], "theme_send") == 0);
    /* Toggle order: theme_revert -> font_restore -> theme_send */
    assert(strcmp(g_events[2], "theme_revert") == 0);
    assert(strcmp(g_events[3], "font_restore") == 0);
    assert(strcmp(g_events[4], "theme_send") == 0);
    assert(g_cfg_saved_words[3] == ZH_CFG_MAGIC && g_cfg_saved_words[4] == 0u);
    assert(strcmp(g_rows[1], "中文字体: 关闭") == 0);
    assert(strcmp(g_rows[4], "字体: 主题优先") == 0);
}

static void test_stop_rollback_and_degradation(void) {
    reset_env();
    make_valid_hif(600u, 0u);
    g_sleep_limit = 2u;
    g_press_plan_len = 1u;
    g_press_plan[0][ROW_ZH_FONT] = 1u; /* user turns ON */

    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_font_publish_calls == 1u);
    assert(g_font_restore_calls == 1u); /* rolled back on stop */
    assert(g_cfg_save_count == 1u);
    assert(g_cfg_saved_words[4] == 1u); /* config preserved across stop */

    /* With theme fonts active, reveal our HIF handle before restoring it. */
    reset_env();
    make_valid_hif(600u, 0u);
    g_theme_file_count = g_theme_font_counts[0] = 1u;
    g_theme_file_names[0] = "FONT.Z6T";
    g_theme_keys[0] = 33u;
    g_has_cfg_rec = 1;
    g_cfg_rec_words[0] = CFG_MAGIC;
    g_cfg_rec_words[1] = 33u;
    g_cfg_rec_words[2] = ~33u;
    g_cfg_rec_words[3] = ZH_CFG_MAGIC;
    g_cfg_rec_words[4] = 1u;
    g_cfg_rec_words[5] = ~1u;
    g_sleep_limit = 1u;
    body();
    assert(g_event_count == 4u && !strcmp(g_events[2], "theme_revert"));
    assert(!strcmp(g_events[3], "font_restore") && g_cfg_save_count == 1u);

    /* Both services missing: graceful degradation */
    reset_env();
    g_sleep_limit = 1u;
    g_theme_svc_ok = 0;
    g_font_svc_ok = 0;
    assert(fenestra_module_entry(&base) == 0);
    assert(strcmp(g_rows[3], "状态: 需要新版 Port") == 0);
    assert(strcmp(g_rows[4], "字体: 需要新版 Port") == 0);
}

static void test_theme_revert_refreshes_font_status(void) {
    reset_env();
    make_valid_hif(600u, 0u);
    g_has_cfg_rec = 1;
    g_cfg_rec_words[0] = CFG_MAGIC;
    g_cfg_rec_words[1] = 0x3335u;
    g_cfg_rec_words[2] = ~0x3335u;
    g_cfg_rec_words[3] = ZH_CFG_MAGIC;
    g_cfg_rec_words[4] = 1u;
    g_cfg_rec_words[5] = ~1u;

    g_theme_file_count = 1u;
    g_theme_file_names[0] = "FONT2.Z6T";
    g_theme_keys[0] = 0x3335u;
    g_theme_font_counts[0] = 1u;
    g_theme_font_slot2[0] = 1u;

    /* Press ROW_THEME once -> wraps from 0 to count (Nikon 默认), wait >= 12 ticks */
    g_sleep_limit = 15u;
    g_press_plan_len = 1u;
    g_press_plan[0][ROW_THEME] = 1u;

    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_theme_revert_count == 1u);
    assert(strcmp(g_rows[0], "风格: Nikon 默认") == 0);
    assert(strcmp(g_rows[4], "字体: 已加载") == 0);
}

static void test_font_toggle_after_rescan(void) {
    reset_env();
    make_valid_hif(600u, 0u);
    g_sleep_limit = 1u;
    g_theme_file_count = 1u;
    g_theme_file_names[0] = "FULL.Z6T";
    g_theme_keys[0] = 33u;
    g_theme_font_counts[0] = g_theme_font_slot2[0] = 1u;
    list();
    assert(apply(0u) == 0);
    /* A newly discovered theme now precedes the active one. */
    g_theme_file_count = 2u;
    g_theme_file_names[1] = g_theme_file_names[0];
    g_theme_keys[1] = 33u;
    g_theme_font_counts[1] = g_theme_font_slot2[1] = 1u;
    g_theme_file_names[0] = "PLAIN.Z6T";
    g_theme_keys[0] = 55u;
    g_theme_font_counts[0] = 0u;
    list();
    toggle_zh_font(shown(), 1u);
    assert(g_theme_info.key == 33u && g_cfg_saved_words[1] == 33u);
    assert(g_cfg_save_count == 2u);
    g_theme_file_count = 1u;
    list();
    toggle_zh_font(shown(), 0u);
    assert(g_theme_info.key == 33u && g_font_restore_calls == 0u);
    assert(strcmp(g_rows[4], "字体: 请先切回默认") == 0);
    g_theme_file_count = 2u;
    list();
    g_theme_send_rc = TH_MEMORY;
    toggle_zh_font(shown(), 0u);
    assert(strcmp(g_rows[3], "状态: 失败, 内存不足") == 0);
    assert(g_cfg_save_count == 2u);
}

static void test_short_records_and_missing_font(void) {
    reset_env();
    g_has_cfg_rec = 1;
    g_cfg_rec_words[0] = CFG_MAGIC;
    g_cfg_rec_words[1] = 33u;
    g_cfg_rec_words[2] = ~33u;
    g_cfg_rec_words[3] = ZH_CFG_MAGIC;
    g_cfg_rec_words[4] = 1u;
    g_cfg_rec_words[5] = ~1u;
    uint32_t key, has, want;
    g_cfg_rec_bytes = 12u;
    cfg_load(&key, &has, &want);
    assert(key == 33u && !has);
    g_cfg_rec_bytes = 24u;
    g_theme_file_count = 1u;
    g_theme_file_names[0] = "DARK.Z6T";
    g_theme_keys[0] = 33u;
    g_sleep_limit = 1u;
    body();
    assert(g_theme_send_count == 1u && !g_font_publish_calls);
    assert(strcmp(g_rows[4], "字体: 未找到 ZH_CN.HIF") == 0);
    assert(g_cfg_saved_words[3] == ZH_CFG_MAGIC && g_cfg_saved_words[4] == 1u);
}

int main(void) {
    reset_env();
    g_sleep_limit = 1u;
    assert(!folder_name("..") && !folder_name("a/b") && !folder_name("C:foo") && !folder_name("1234567890123456789012345"));
    g_theme_file_count = 3u;
    g_theme_file_names[0] = "OLD.Z6T"; g_theme_keys[0] = 9u;
    g_theme_file_names[1] = "Carbon-1"; g_theme_keys[1] = 7u;
    g_theme_file_names[2] = "ALIAS.Z6T"; g_theme_keys[2] = 7u;
    list();
    assert(count == 2u && !strcmp(themes[0].path, "THEMES/Carbon-1/THEME.Z6T") && !strcmp(themes[1].path,"THEMES/OLD.Z6T"));
    test_hif_policy();
    test_zh_font_send_edge_cases();
    test_retained_font_toggle();
    test_legacy_cfg_preserves_autoload();
    test_boot_order_and_resequencing();
    test_stop_rollback_and_degradation();
    test_theme_revert_refreshes_font_status();
    test_font_toggle_after_rescan();
    test_short_records_and_missing_font();
    printf("THEME HOST TESTS PASS\n");
    return 0;
}
"""


class ThemeHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "theme")
        self.assertIn("service:camera.ui.theme", manifest["requires"])
        self.assertIn("service:camera.assets.font", manifest["requires"])
        self.assertIn("zh_font", manifest["conflicts"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/theme/plugin.json",
                "plugins/theme/src/module.c",
                "plugins/theme/README.md",
            ])
        )

    def test_port_abi_matches_sdk(self) -> None:
        sdk_root = Path(os.environ["FENESTRA_SDK_DIR"]) if os.environ.get("FENESTRA_SDK_DIR") else (REPO_ROOT.parent / "M6GA-Fenestra")
        theme_hdr = sdk_root / "src/platform/z63_c201/module_services/port_abi/port_ui_theme.h"
        if theme_hdr.is_file():
            self.assertEqual(
                (PLUGIN_DIR / "include/port_ui_theme.h").read_text(encoding="utf-8"),
                theme_hdr.read_text(encoding="utf-8"),
            )
        ext_hdr = sdk_root / "src/platform/z63_c201/z63_ext_abi.h"
        if ext_hdr.is_file():
            text = ext_hdr.read_text(encoding="utf-8")
            self.assertIn('#define FX_Z63_FONT_BINDING "camera.assets.font"', text)
            self.assertIsNotNone(re.search(r"sizeof\(FxZ63FontHandle\)\s*==\s*8u", text))
            self.assertIsNotNone(re.search(r"sizeof\(FxZ63FontChunk\)\s*==\s*16u", text))
            self.assertIsNotNone(re.search(r"sizeof\(FxZ63FontStatus\)\s*==\s*16u", text))

    def test_no_parent_traversal_in_plugin(self) -> None:
        for path in PLUGIN_DIR.rglob("*.[ch]"):
            text = path.read_text(encoding="utf-8")
            self.assertNotIn("../", text, f"unexpected parent include in {path}")

    def test_theme_stream_validation(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / "fxhost.h").write_text(MOCK_FXHOST_H, encoding="utf-8")
            exe = tdir / "stream"
            subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror", f"-I{tdir}",
                f"-I{PLUGIN_DIR / 'include'}", f"-I{PLUGIN_DIR / 'include/common'}", f"-I{PLUGIN_DIR / 'src'}",
                str(PLUGIN_DIR / "tests/stream.c"), "-o", str(exe),
            ], check=True)
            # Use Installer's Carbon export when supplied, otherwise a v5 wire fixture.
            sample = os.environ.get("THEME_CARBON_Z6T")
            if not sample:
                sample = tdir / "THEME.Z6T"
                ux = struct.pack("<3I48s48s128x4I", 2, 278, 12729, b"Z", b"E", 39, 0xff, 200, 0)
                palette = struct.pack("<2I", 39 << 16, 0x223344ff)
                sample.write_bytes(struct.pack("<4s6I84x4I", b"Z6T1", 5, 128, 0, 0xaa8c3d5b, 6626, 396,
                                               396, 0, 0, 1) + struct.pack("<4s3I", b"UXT1", 1, 1, zlib.crc32(ux)) + ux +
                                   struct.pack("<4s3I", b"COLR", 1, zlib.crc32(palette), 8) + palette)
            subprocess.run([str(exe), str(sample)], check=True, timeout=10)

    def test_module_and_font_behavior_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / "fxhost.h").write_text(MOCK_FXHOST_H, encoding="utf-8")
            (tdir / "fxdir.h").write_text(MOCK_FXDIR_H, encoding="utf-8")
            driver = tdir / "driver.c"
            driver.write_text(HOST_DRIVER_C, encoding="utf-8")
            exe = tdir / "theme_test"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{tdir}",
                    f"-I{PLUGIN_DIR / 'include'}",
                    f"-I{PLUGIN_DIR / 'include/common'}",
                    f"-I{PLUGIN_DIR / 'src'}",
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("THEME HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
