"""Host unit tests for the portable 3-in-1 photo_look plugin."""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

PLUGIN_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = PLUGIN_DIR.parents[1]

MISSING_GLYPHS = ("靠", "胶", "颗", "粒", "雾")

MOCK_SDK_H = r"""
#ifndef FENESTRA_SDK_H
#define FENESTRA_SDK_H
#include <stdint.h>

typedef int32_t FxResult;
#define FX_OK 0
#define FX_ARGUMENT 1
#define FX_STATE 2
#define FX_BUSY 4
#define FX_CAPABILITY 12
#define FX_TIMEOUT 13
#define FX_INTERRUPTED 14
#define FX_STALE 15
#define FX_BUDGET 16

typedef struct {
    uint32_t result;
    uint32_t bytes;
    uint64_t value[4];
    uint8_t data[1024];
} FxServiceReply;

typedef struct {
    uint32_t abi;
} FxModuleServices;
#endif
"""

HOST_MOCK_C = r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "module.c"

/* ---- minimal fxhost/fxphoto mock ---- */
int (*fxd_keep)(const char *name);

static uint8_t *g_img_y, *g_img_c;
static uint32_t g_img_w, g_img_h;
static uint32_t *g_read_cnt, *g_write_cnt;
static uint32_t g_pause_calls;
static uint32_t g_breathe_calls;
static FxResult g_log_open_result = FX_CAPABILITY;
static uint32_t g_log_calls;
static uint32_t g_last_log_on;
static char g_saved_cfg[256];
static uint32_t g_saved_cfg_len;
static int g_save_fail;
static char g_load_cfg[256];
static int g_load_cfg_len = -1;
static uint8_t g_small_cube[4096];
static const uint8_t *g_mock_cube;
static uint32_t g_mock_cube_len;
static uint32_t g_mock_cube_pos;
static char g_mock_cube_name[32];
static int g_mock_cube_open_fail;
static int g_cube_file_open;
static uint32_t g_cube_open_count;
static uint32_t g_cube_read_count;
static uint32_t g_cube_rewinds;
static int g_seek_fail;
static int g_stop_flag;
static int g_stop_after_breathe;
static FxhConfig g_cfg_seen;
static const FxpModule *g_mod_seen;

int fxh_entry(const FxModuleServices *base, const FxhConfig *config) {
    (void)base;
    g_cfg_seen = *config;
    config->body();
    return 0;
}
int fxh_stopping(void) { return g_stop_flag; }
void fxh_breathe(void) {
    ++g_breathe_calls;
    if (g_stop_after_breathe) g_stop_flag = 1;
}
void fxh_sleep(uint32_t ms) { (void)ms; }
uint32_t fxh_ms(void) { return 1000u; }
int fxh_wait_ui(uint32_t max_ms) { (void)max_ms; return !g_stop_flag; }
int fxh_open(const char *path, int mode) {
    (void)mode;
    if (g_mock_cube_name[0] && strstr(path, g_mock_cube_name)) {
        assert(g_pause_calls > 0u);
        assert(!g_cube_file_open);
        ++g_cube_open_count;
        if (g_mock_cube_open_fail || !g_mock_cube) return -1;
        g_mock_cube_pos = 0u;
        g_cube_file_open = 1;
        return 1;
    }
    return -1;
}
int fxh_read(int fd, void *buf, uint32_t len) {
    if (fd != 1) return -1;
    assert(g_cube_file_open);
    if (g_mock_cube_pos >= g_mock_cube_len) return 0;
    uint32_t n = g_mock_cube_len - g_mock_cube_pos;
    if (n > len) n = len;
    memcpy(buf, g_mock_cube + g_mock_cube_pos, n);
    g_mock_cube_pos += n;
    ++g_cube_read_count;
    return (int)n;
}
int fxh_write(int fd, const void *buf, uint32_t len) { (void)fd; (void)buf; (void)len; return -1; }
int64_t fxh_seek(int fd, int64_t offset) {
    assert(fd == 1 && g_cube_file_open && offset == 0);
    ++g_cube_rewinds;
    if (g_seek_fail) return -1;
    g_mock_cube_pos = 0;
    return 0;
}
int fxh_close(int fd) {
    if (fd != 1 || !g_cube_file_open) return -1;
    g_cube_file_open = 0;
    return 0;
}
int fxh_load(const char *path, void *buf, uint32_t cap) {
    assert(strcmp(path, "PHOTOLOOK.CFG") == 0);
    if (g_load_cfg_len < 0) return -1;
    uint32_t n = (uint32_t)g_load_cfg_len < cap ? (uint32_t)g_load_cfg_len : cap;
    memcpy(buf, g_load_cfg, n);
    return (int)n;
}
int fxh_save(const char *path, const void *buf, uint32_t len) {
    assert(strcmp(path, "PHOTOLOOK.CFG") == 0);
    assert(len < sizeof g_saved_cfg);
    if (g_save_fail) return -1;
    memcpy(g_saved_cfg, buf, len);
    g_saved_cfg[len] = 0;
    g_saved_cfg_len = len;
    return 0;
}
void fxh_row(uint32_t row, const char *utf8) { (void)row; (void)utf8; }
void fxh_rows2(uint32_t row, const char *a, const char *b) { (void)row; (void)a; (void)b; }
int fxh_rows_show(void) { return 1; }
uint32_t fxh_presses(uint32_t row) { (void)row; return 0u; }
void fxh_log_clear(void) {}
void fxh_log(const char *text) { (void)text; }
void fxh_log_num(const char *text, uint64_t value) { (void)text; (void)value; }
void fxh_log_hex(const char *text, uint64_t value) { (void)text; (void)value; }
void fxh_log_save(void) {}
char *fxh_put(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }
char *fxh_num(char *o, uint64_t v) {
    char t[24]; uint32_t n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) *o++ = t[--n];
    *o = 0; return o;
}
char *fxh_hex(char *o, uint64_t v, uint32_t digits) {
    while (digits) *o++ = "0123456789abcdef"[v >> (4u * --digits) & 15u];
    *o = 0; return o;
}

int32_t fxd_list(const char *dir, uint32_t want, char (*names)[FXD_NAME_MAX], uint64_t *sizes, uint32_t cap) {
    (void)want; (void)sizes;
    if (!g_mock_cube_name[0] || !cap) return 0;
    if (strcmp(dir, "A:\\FENESTRA\\LUTS") == 0) {
        if (fxd_keep && !fxd_keep(g_mock_cube_name)) return 0;
        strcpy(names[0], g_mock_cube_name);
        return 1;
    }
    return 0;
}

"""

HOST_DRIVER_C = HOST_MOCK_C + r"""
uint32_t fxp_set[FXP_ROWS];
uint32_t fxp_swap;

void fxp_main(const FxpModule *module) {
    g_mod_seen = module;
    if (module->load) module->load();
    (void)module->apply();
}
void fxp_pause(void) { ++g_pause_calls; }
uint32_t fxp_seen(void) { return 0u; }
FxResult fxp_log(uint32_t on) {
    ++g_log_calls;
    g_last_log_on = on;
    return g_log_open_result;
}
int fxp_log_available(void) { return g_log_open_result == FX_OK; }

int fxp_read(uint32_t first, uint32_t rows, uint32_t every, uint8_t *y, uint8_t *c, uint32_t stride) {
    assert(rows && rows <= FX_PHOTO_ROWS_MAX);
    assert(!g_cube_file_open);
    for (uint32_t r = 0; r < rows; ++r) {
        uint32_t sr = first + r * every;
        if (sr >= g_img_h) return 0;
        if (every == 1u) g_read_cnt[sr]++;
        memcpy(y + (uint64_t)r * stride, g_img_y + (uint64_t)sr * g_img_w, g_img_w);
        memcpy(c + (uint64_t)r * stride, g_img_c + (uint64_t)sr * g_img_w, g_img_w);
    }
    return 1;
}
int fxp_write(uint32_t first, uint32_t rows, const uint8_t *y, const uint8_t *c, uint32_t stride) {
    assert(!g_cube_file_open);
    for (uint32_t r = 0; r < rows; ++r) {
        uint32_t dr = first + r;
        if (dr >= g_img_h) return 0;
        g_write_cnt[dr]++;
        memcpy(g_img_y + (uint64_t)dr * g_img_w, y + (uint64_t)r * stride, g_img_w);
        memcpy(g_img_c + (uint64_t)dr * g_img_w, c + (uint64_t)r * stride, g_img_w);
    }
    return 1;
}
int fxp_next(FxpBand *b) {
    if (b->rows && !fxp_write(b->first, b->rows, b->y, b->c, b->stride)) return 0;
    uint32_t room = sizeof(PL_WINDOW) / (2u * g_img_w);
    uint32_t most = g_mod_seen->band;
    uint32_t first = b->first + b->rows;
    uint32_t rows = room < most ? room : most;
    if (!rows || first >= g_img_h) return 0;
    if (g_img_h - first < rows) rows = g_img_h - first;
    *b = (FxpBand){PL_WINDOW, PL_WINDOW + (uint64_t)rows * g_img_w, g_img_w, first, rows};
    return fxp_read(b->first, b->rows, 1u, b->y, b->c, b->stride);
}

/* ---- helpers ---- */
static void make_warm_cube(void) {
    /* 2x2x2 3D LUT that shifts red up, blue down, and adds slight green contrast */
    const char *txt =
        "TITLE \"warm\"\n"
        "LUT_3D_SIZE 2\n"
        "0.05 0.00 0.00\n"  /* 000 */
        "1.00 0.05 0.00\n"  /* 100 */
        "0.05 0.90 0.00\n"  /* 010 */
        "1.00 0.95 0.00\n"  /* 110 */
        "0.05 0.00 0.80\n"  /* 001 */
        "1.00 0.05 0.80\n"  /* 101 */
        "0.05 0.90 0.80\n"  /* 011 */
        "1.00 0.95 0.80\n"; /* 111 */
    g_mock_cube_len = (uint32_t)strlen(txt);
    assert(g_mock_cube_len <= sizeof g_small_cube);
    memcpy(g_small_cube, txt, g_mock_cube_len);
    g_mock_cube = g_small_cube;
    strcpy(g_mock_cube_name, "warm.cube");
    g_mock_cube_open_fail = 0;
    g_cube_file_open = 0;
}

static double clamp01(double v) { return v < 0.0 ? 0.0 : v > 1.0 ? 1.0 : v; }

static uint8_t *make_cube_text(uint32_t n, uint32_t variant, size_t *out_len) {
    size_t lines = (size_t)n * n * n;
    size_t cap = 96u + lines * 40u;
    char *buf = malloc(cap);
    assert(buf);
    int len = snprintf(buf, cap, "TITLE \"test\"\nLUT_3D_SIZE %u\n", n);
    assert(len > 0);
    for (uint32_t b = 0u; b < n; ++b)
        for (uint32_t g = 0u; g < n; ++g)
            for (uint32_t r = 0u; r < n; ++r) {
                double rr = (double)r / (double)(n - 1u);
                double gg = (double)g / (double)(n - 1u);
                double bb = (double)b / (double)(n - 1u);
                double ro = rr, go = gg, bo = bb;
                if (variant == 1u) {
                    ro = clamp01(0.04 + 0.82 * rr + 0.08 * gg);
                    go = clamp01(0.02 + 0.88 * gg + 0.05 * bb);
                    bo = clamp01(0.08 + 0.80 * bb + 0.06 * rr);
                } else {
                    ro = clamp01(0.01 + 0.72 * rr + 0.12 * gg);
                    go = clamp01(0.06 + 0.78 * gg + 0.09 * bb);
                    bo = clamp01(0.03 + 0.86 * bb + 0.04 * rr);
                }
                int written = snprintf(buf + len, cap - (size_t)len, "%.6f %.6f %.6f\n", ro, go, bo);
                assert(written > 0);
                len += written;
                assert((size_t)len < cap);
            }
    *out_len = (size_t)len;
    return (uint8_t *)buf;
}

static void set_mock_cube(const uint8_t *data, size_t len, const char *name) {
    assert(len <= UINT32_MAX);
    g_mock_cube = data;
    g_mock_cube_len = (uint32_t)len;
    g_mock_cube_pos = 0u;
    assert(strlen(name) < sizeof g_mock_cube_name);
    strcpy(g_mock_cube_name, name);
    g_mock_cube_open_fail = 0;
    g_cube_file_open = 0;
}

static LutTable *reference_lut_table(const uint8_t *cube, uint32_t len, uint32_t percent) {
    const uint32_t nodes = LUT_NODES(LUT_SIZE_MAX);
    uint16_t *rgb = malloc((size_t)nodes * 3u * sizeof(*rgb));
    LutFile f;
    assert(rgb);
    lut_begin(&f, rgb, nodes);
    for (uint32_t pos = 0u; pos < len;) {
        uint32_t n = len - pos < 4096u ? len - pos : 4096u;
        assert(lut_feed(&f, cube + pos, n) == LUT_OK);
        pos += n;
    }
    assert(lut_end(&f) == LUT_OK);
    LutTable *table = malloc(sizeof *table);
    assert(table);
    for (uint32_t cb = 0u; cb < LUT_GRID; ++cb) lut_bake(table, &f, percent, cb);
    free(rgb);
    return table;
}

static void fill_pattern(uint8_t *y, uint8_t *c, uint32_t w, uint32_t h) {
    for (uint32_t r = 0; r < h; ++r) {
        for (uint32_t x = 0; x < w; ++x) {
            y[(uint64_t)r * w + x] = (uint8_t)((r * 3u + x * 5u) & 255u);
        }
        for (uint32_t x = 0; x < w; x += 2u) {
            c[(uint64_t)r * w + x] = (uint8_t)(64u + ((r + x) & 127u));
            c[(uint64_t)r * w + x + 1u] = (uint8_t)(192u - ((r * 2u + x) & 127u));
        }
    }
}

static void reset_state(void) {
    pl_cfg_defaults(&g_cfg);
    memset(fxp_set, 0, sizeof fxp_set);
    fxp_swap = 0u;
    g_lut_chosen[0] = g_lut_chosen[1] = 0u;
    g_lut_ready = 0u;
    g_lut_error = 0u;
    g_lut_held.kind = g_lut_held.name = g_lut_held.strength = 0u;
    g_nlog_want = 0u;
    g_nlog_active = 0u;
    g_nlog_answer = FX_OK;
    g_pfx_live = 0u;
    g_film_live = 0u;
    g_grain_made = 0u;
    g_pause_calls = 0u;
    g_breathe_calls = 0u;
    g_log_calls = 0u;
    g_last_log_on = 99u;
    g_log_open_result = FX_CAPABILITY;
    g_saved_cfg_len = 0u;
    g_load_cfg_len = -1;
    g_stop_flag = 0;
    g_stop_after_breathe = 0;
    g_mock_cube = 0;
    g_mock_cube_len = 0u;
    g_mock_cube_pos = 0u;
    g_mock_cube_name[0] = 0;
    g_mock_cube_open_fail = 0;
    g_cube_file_open = 0;
    g_cube_open_count = 0u;
    g_cube_read_count = 0u;
    g_cube_rewinds = 0u;
    g_seek_fail = 0;
    memset(&g_scratch, 0, sizeof g_scratch);
    g_lut_file.rgb = 0;
}

static void test_abi_and_metadata(void) {
    assert(sizeof(FxPhotoRegister) == 16u);
    assert(sizeof(FxPhotoPicture) == 48u);
    assert(sizeof(FxPhotoRows) == 40u);
    assert(sizeof(FxPhotoDone) == 8u);
    assert(sizeof(FxPhotoLog) == 8u);
    assert(FXP_ROWS == 5u);

    reset_state();
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(strcmp(g_cfg_seen.id, "photo_look") == 0);
    assert(g_cfg_seen.place == 0u);
    assert(g_cfg_seen.no_menu2_page == 1u);
    assert(g_cfg_seen.gate_place == FXH_PLACE_PHOTO);
    assert(g_cfg_seen.rows == 6u);
    assert(g_cfg_seen.status_rows == (1u << 5));
    assert(g_mod_seen->order == FX_PHOTO_ORDER_LUT);
    assert(g_mod_seen->band == 32u && g_mod_seen->band <= FX_PHOTO_ROWS_MAX);
    assert(is_on() == 0);
}

static void test_mono_setting_reload(void) {
    reset_state();
    fxp_set[ROW_LOOK] = 7u;
    on_pressed(ROW_LOOK);
    assert(apply() && is_on());
    save_cfg();
    assert(!g_save_failed && g_saved_cfg_len);
    memcpy(g_load_cfg, g_saved_cfg, g_saved_cfg_len);
    int len = (int)g_saved_cfg_len;
    reset_state();
    g_load_cfg_len = len;
    load_cfg();
    assert(fxp_set[ROW_LOOK] == 7u && !strcmp(row_choice(ROW_LOOK, fxp_set[ROW_LOOK]), "黑白"));
    assert(apply() && is_on() && g_film_tables.look == 7u);
}

static void test_cfg_codec_and_corruption(void) {
    PlCfg c, out;
    char buf[256];
    const char *l2 = 0, *l3 = 0;

    pl_cfg_defaults(&c);
    c.strength = 2u; c.nlog = 1u; c.mini = 1u; c.mist = 2u; c.keep = 3u;
    c.look = 5u; c.grain = 4u; c.haze = 2u; c.swap = 1u;
    uint32_t len = pl_cfg_encode(buf, &c, "warm.cube", "nlog.cube");
    assert(strcmp(buf, "P1S2L1M1T2K3F5G4H2C\r\nwarm.cube\r\nnlog.cube\r\n") == 0);

    assert(pl_cfg_decode(buf, (int)len, &out, &l2, &l3) == 1);
    assert(out.strength == 2u && out.nlog == 1u && out.mini == 1u && out.mist == 2u && out.keep == 3u);
    assert(out.look == 5u && out.grain == 4u && out.haze == 2u && out.swap == 1u);
    assert(out.fx_custom == 1u);
    assert(out.gh_custom == 1u);
    assert(l2 && strncmp(l2, "warm.cube", 9) == 0);
    assert(l3 && strncmp(l3, "nlog.cube", 9) == 0);
    assert(!pl_cfg_decode(buf, (int)len - 1, &out, &l2, &l3)); /* torn CRLF */
    buf[24] = '\0';
    assert(!pl_cfg_decode(buf, (int)len, &out, &l2, &l3));

    /* Preset round-trip */
    pl_cfg_defaults(&c);
    c.mini = 1u; c.mist = 2u; c.look = 6u; c.grain = 2u; c.haze = 2u;
    len = pl_cfg_encode(buf, &c, 0, 0);
    assert(pl_cfg_decode(buf, (int)len, &out, &l2, &l3) == 1);
    assert(out.fx_custom == 0u && out.gh_custom == 0u && out.swap == 0u);
    buf[len] = 'X';
    assert(!pl_cfg_decode(buf, (int)len + 1, &out, &l2, &l3));
    reset_state();
    memset(g_load_cfg, 'a', sizeof g_load_cfg);
    memcpy(g_load_cfg, buf, 20u);
    g_load_cfg_len = (int)sizeof g_load_cfg;
    load_cfg();
    assert(apply() && !is_on());
    g_save_fail = 1;
    save_cfg();
    assert(trouble() && strstr(trouble(), "未保存"));
    g_save_fail = 0;
    save_cfg();
    assert(!trouble());

    /* Corrupted configs must return 0 */
    assert(pl_cfg_decode("", 0, &out, &l2, &l3) == 0);
    assert(pl_cfg_decode("BAD", 3, &out, &l2, &l3) == 0);
    assert(pl_cfg_decode("P1S0L0M0T0K0F0G0", 16, &out, &l2, &l3) == 0);          /* truncated */
    assert(pl_cfg_decode("P2S0L0M0T0K0F0G0H0\r\n", 20, &out, &l2, &l3) == 0);    /* bad version */
    assert(pl_cfg_decode("P1S4L0M0T0K0F0G0H0\r\n", 20, &out, &l2, &l3) == 0);    /* strength out of range */
    assert(pl_cfg_decode("P1S0L0M0T0K9F0G0H0\r\n", 20, &out, &l2, &l3) == 0);    /* keep out of range */
    assert(pl_cfg_decode("P1S0L0M0T0K0F8G0H0\r\n", 20, &out, &l2, &l3) == 0);    /* look out of range */
    assert(pl_cfg_decode("P1S0L0M0T0K0F0G7H0\r\n", 20, &out, &l2, &l3) == 0);    /* grain out of range */
    assert(pl_cfg_decode("P1S0L0M0T0K0F0G0H4\r\n", 20, &out, &l2, &l3) == 0);    /* haze out of range */
    assert(pl_cfg_decode("P1S0L0M0T0K0F0G0H0X\r\n", 21, &out, &l2, &l3) == 0);   /* trailing garbage */
}

static void test_cube_domain_and_haze_reads(void) {
    reset_state();
    static const uint8_t bad[] = "DOMAIN_MIN -1e60 0 0\n";
    LutFile f;
    uint16_t rgb[24];
    lut_begin(&f, rgb, 8u);
    assert(lut_feed(&f, bad, sizeof bad - 1u) == LUT_TEXT);

    /* 257 samples fit in the window, but only 256 fit in one Port READ. */
    static uint8_t y[128u * 2056u], c[sizeof y];
    const FilmImage im = {.w = 128u, .h = 2056u};
    FilmAir air;
    memset(y, 160, sizeof y); memset(c, 128, sizeof c);
    g_img_y = y; g_img_c = c; g_img_w = im.w; g_img_h = im.h;
    film_tables(&g_film_tables, 0u, 0u, 2u);
    assert(measure_haze(&im, 0, &air));
    assert(air.y == 160);

    /* A night scene needs the haze samples but no full-frame pass or changed flag. */
    static uint32_t reads[2056], writes[2056];
    g_read_cnt = reads; g_write_cnt = writes;
    memset(y, 109, sizeof y);
    g_cfg.haze = 2u;
    assert(apply() && is_on());
    FxPhotoPicture pic = {.lease = 1u, .width = im.w, .height = im.h};
    uint32_t note[2] = {0};
    assert(work(&pic, note) == 0u && note[0] == 0u);
    for (uint32_t i = 0; i < im.h; ++i) assert(!reads[i] && !writes[i]);

    /* Same configuration, next picture exactly at the air-light threshold. */
    memset(y, 110, sizeof y);
    ++pic.sequence;
    assert(work(&pic, note) && note[0] == (STAGE_FILM | STAGE_HAZE));
    for (uint32_t i = 0; i < im.h; ++i) assert(reads[i] == 1u && writes[i] == 1u);

    /* A dark frame still needs the selected look. */
    memset(y, 32, sizeof y);
    g_cfg.look = 5u;
    ++pic.sequence;
    assert(apply() && work(&pic, note) && note[0] == STAGE_FILM);
    for (uint32_t i = 0; i < im.h; ++i) assert(reads[i] == 2u && writes[i] == 2u);
}

static void test_optional_nlog_downgrade(void) {
    reset_state();
    make_warm_cube();
    g_log_open_result = FX_CAPABILITY;
    const char *cfg = "P1S0L1M0T0K0F1G0H0\r\nwarm.cube\r\n\r\n";
    g_load_cfg_len = (int)strlen(cfg);
    memcpy(g_load_cfg, cfg, (size_t)g_load_cfg_len);

    load_cfg();
    assert(g_nlog_want == 1u);
    assert(apply() == 1);
    assert(g_log_calls == 1u);
    assert(g_nlog_active == 0u);          /* safely downgraded */
    assert(g_lut_ready == 1u);            /* SDR LUT still loaded & ready! */
    assert(g_film_live == 1u);            /* Film look still active! */
    assert(trouble() == 0);               /* no false error banner for missing optional service */

    /* When Port DOES support camera.photo.log, stop turns it off */
    reset_state();
    make_warm_cube();
    g_log_open_result = FX_OK;
    g_load_cfg_len = (int)strlen("P1S0L1M0T0K0F0G0H0\r\n\r\n\r\n");
    memcpy(g_load_cfg, "P1S0L1M0T0K0F0G0H0\r\n\r\n\r\n", (size_t)g_load_cfg_len);
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_last_log_on == 0u);          /* restored to 0 on exit */
}

static void test_3stage_pipeline_ring_equivalence(uint32_t w, uint32_t h, int portrait) {
    uint8_t *src_y = malloc(w * h), *src_c = malloc(w * h);
    uint8_t *ref_y = malloc(w * h), *ref_c = malloc(w * h);
    uint8_t *rev_y = malloc(w * h), *rev_c = malloc(w * h);
    uint32_t *rcnt = calloc(h, sizeof(uint32_t));
    uint32_t *wcnt = calloc(h, sizeof(uint32_t));
    assert(src_y && src_c && ref_y && ref_c && rev_y && rev_c && rcnt && wcnt);

    fill_pattern(src_y, src_c, w, h);
    memcpy(ref_y, src_y, w * h);
    memcpy(ref_c, src_c, w * h);
    memcpy(rev_y, src_y, w * h);
    memcpy(rev_c, src_c, w * h);

    reset_state();
    make_warm_cube();
    const char *cfg = "P1S1L0M1T2K0F5G2H0\r\nwarm.cube\r\n\r\n"; /* 75% LUT + mini+mist + cinema + grain */
    g_load_cfg_len = (int)strlen(cfg);
    memcpy(g_load_cfg, cfg, (size_t)g_load_cfg_len);
    load_cfg();
    assert(apply() == 1);
    assert(g_pause_calls > 0u);
    assert(g_breathe_calls > 0u);
    assert(g_lut_ready == 1u && g_pfx_live != 0u && g_film_live == 1u);
    assert(g_cube_open_count == 1u && !g_cube_file_open);
    const uint32_t reads = g_cube_read_count;
    save_cfg();
    assert(g_saved_cfg_len > 0u && strcmp(g_saved_cfg, cfg) == 0);

    /* Run merged photo_look pipeline */
    g_img_y = src_y; g_img_c = src_c; g_img_w = w; g_img_h = h;
    g_read_cnt = rcnt; g_write_cnt = wcnt;
    const uint32_t posture = portrait ? FX_PHOTO_TURN_LEFT : FX_PHOTO_LEVEL;
    FxPhotoPicture pic = {.lease = 1u, .sequence = 1u, .posture = posture, .width = w, .height = h};
    uint32_t note[2] = {0u, 0u};
    assert(work(&pic, note) == 1u);
    assert(g_cube_open_count == 1u && g_cube_read_count == reads);
    assert(note[0] == (STAGE_LUT | STAGE_FX | STAGE_FILM));
    for (uint32_t r = 0; r < h; ++r) {
        assert(rcnt[r] == 1u);            /* every row read EXACTLY once */
        assert(wcnt[r] == 1u);            /* every row written EXACTLY once */
    }

    /* Reference full-frame sequential execution: 1) LUT -> 2) FX -> 3) Film */
    lut_rows(&g_lut_table, ref_y, ref_c, w, w, w, h, 0u);
    static PfxWork ref_pfx;
    memset(&ref_pfx, 0, sizeof ref_pfx);
    PfxImage pim = {.y = ref_y, .c = ref_c, .y_stride = w, .c_stride = w, .w = w, .h = h, .swap = 0u};
    PfxSet pset = {1u, 2u, 0u};
    assert(pfx_begin(&ref_pfx, &pim, &pset, portrait ? PFX_RIGHT : PFX_TOP) == 1);
    pfx_rows(&ref_pfx, h);
    FilmImage fim = {.y = ref_y, .c = ref_c, .y_stride = w, .c_stride = w, .w = w, .h = h, .swap = 0u, .top = 0u};
    film_rows(&fim, &g_film_tables, &PL_FILM, 0, FXP_TEST_SEED, 0u, h);

    assert(memcmp(src_y, ref_y, w * h) == 0);
    assert(memcmp(src_c, ref_c, w * h) == 0);

    /* Confirm stage order actually matters (Film -> LUT != LUT -> FX -> Film) */
    FilmImage rim = {.y = rev_y, .c = rev_c, .y_stride = w, .c_stride = w, .w = w, .h = h, .swap = 0u, .top = 0u};
    film_rows(&rim, &g_film_tables, &PL_FILM, 0, FXP_TEST_SEED, 0u, h);
    lut_rows(&g_lut_table, rev_y, rev_c, w, w, w, h, 0u);
    assert(memcmp(src_y, rev_y, w * h) != 0);

    free(src_y); free(src_c); free(ref_y); free(ref_c); free(rev_y); free(rev_c); free(rcnt); free(wcnt);
}

static void test_lut_edges(void) {
    /* 75% warm.cube on the original four-lane table, including the last grid corner. */
    uint8_t y[] = {0,0,255,255,0,255,5,42,128,126,254,63,240,40,7,19};
    uint8_t c[] = {0,0,255,255,0,255,255,0,128,128,231,204,171,189,243,239};
    const uint8_t want_y[] = {51,51,197,197,36,215,37,63,124,123,214,68,218,44,50,57};
    const uint8_t want_c[] = {61,57,177,210,45,214,219,62,119,134,184,194,151,183,202,212};
    reset_state();
    make_warm_cube();
    load_cfg();
    g_lut_chosen[0] = 1u;
    g_cfg.strength = 1u;
    assert(apply() && g_lut_ready);
    lut_rows(&g_lut_table, y, c, sizeof y, sizeof c, sizeof y, 1u, 0u);
    assert(!memcmp(y, want_y, sizeof y) && !memcmp(c, want_c, sizeof c));

    /* The haze pre-scan must transform exactly the same pixel pairs, including a short tail. */
    for (uint32_t swap = 0; swap <= 1u; ++swap) {
        uint8_t a[2*18], b[2*18], full_y[2*18], full_c[2*18];
        fill_pattern(a, b, 18u, 2u);
        memcpy(full_y, a, sizeof a); memcpy(full_c, b, sizeof b);
        lut_rows(&g_lut_table, full_y, full_c, 18u, 18u, 18u, 2u, swap);
        lut_haze_rows(&g_lut_table, a, b, 18u, 2u, swap);
        for (uint32_t r = 0; r < 2; ++r) for (uint32_t x = 0; x < 18; x += 8) {
            uint32_t i = 18u * r + x;
            assert(!memcmp(a + i, full_y + i, 2) && !memcmp(b + i, full_c + i, 2));
        }
    }
}

static void test_band_pipeline_single_pass(void) {
    const uint32_t w = 128u, h = 64u;
    uint8_t *src_y = malloc(w * h), *src_c = malloc(w * h);
    uint8_t *ref_y = malloc(w * h), *ref_c = malloc(w * h);
    uint32_t *rcnt = calloc(h, sizeof(uint32_t));
    uint32_t *wcnt = calloc(h, sizeof(uint32_t));
    assert(src_y && src_c && ref_y && ref_c && rcnt && wcnt);

    fill_pattern(src_y, src_c, w, h);
    memcpy(ref_y, src_y, w * h);
    memcpy(ref_c, src_c, w * h);

    reset_state();
    make_warm_cube();
    const char *cfg = "P1S0L0M0T0K0F2G1H0\r\nwarm.cube\r\n\r\n"; /* 100% LUT + vivid + fine weak grain */
    g_load_cfg_len = (int)strlen(cfg);
    memcpy(g_load_cfg, cfg, (size_t)g_load_cfg_len);
    load_cfg();
    assert(apply() == 1);

    g_img_y = src_y; g_img_c = src_c; g_img_w = w; g_img_h = h;
    g_read_cnt = rcnt; g_write_cnt = wcnt;
    FxPhotoPicture pic = {.lease = 2u, .sequence = 2u, .posture = FX_PHOTO_LEVEL, .width = w, .height = h};
    uint32_t note[2] = {0u, 0u};
    assert(work(&pic, note) == 1u);
    assert(note[0] == (STAGE_LUT | STAGE_FILM));
    for (uint32_t r = 0; r < h; ++r) {
        assert(rcnt[r] == 1u);
        assert(wcnt[r] == 1u);
    }

    lut_rows(&g_lut_table, ref_y, ref_c, w, w, w, h, 0u);
    FilmImage fim = {.y = ref_y, .c = ref_c, .y_stride = w, .c_stride = w, .w = w, .h = h, .swap = 0u, .top = 0u};
    film_rows(&fim, &g_film_tables, &PL_FILM, 0, FXP_TEST_SEED, 0u, h);

    assert(memcmp(src_y, ref_y, w * h) == 0);
    assert(memcmp(src_c, ref_c, w * h) == 0);

    free(src_y); free(src_c); free(ref_y); free(ref_c); free(rcnt); free(wcnt);
}

static void test_lut_last_node(void) {
    _Static_assert(sizeof(LutTable) == (3u * LUT_NODES(33u) + 1u) * sizeof(int16_t), "one SIMD guard");
    memset(&g_lut_table, 0, sizeof g_lut_table);
    int16_t *last = g_lut_table.at + LUT_VALUES - 3u;
    last[0] = 256; last[1] = -32000; last[2] = 32000;
    for (unsigned swap = 0; swap < 2; ++swap) {
        last[3] = swap ? INT16_MIN : INT16_MAX; /* ignored SIMD lane */
        uint8_t y[] = {255, 255}, c[] = {255, 255};
        lut_rows(&g_lut_table, y, c, 2, 2, 2, 1, swap);
        assert(y[0] == 4 && y[1] == 4); /* 7/8 * 256 Q6 rounds up from 3.5 */
        assert(c[swap] == 0 && c[1 - swap] == 255);
    }
}

static void test_scratch_union_and_65_lut_reload(void) {
    _Static_assert(LUT_SIZE_MAX == 65u && LUT_GRID == 33u, "retain input and output grids");
    _Static_assert(sizeof(PlScratch) + sizeof(LutTable) <= 1445u * 1024u, "scratch and baked LUT budget");
    _Static_assert(sizeof PL_WINDOW == 48u * 6048u * 2u && sizeof g_scratch.load <= sizeof PL_WINDOW,
                   "LUT must fit the full row window");
    _Static_assert(sizeof(PlScratch) == sizeof PL_WINDOW + sizeof(PfxWork) + sizeof(FilmWork),
                   "loading and look-ahead must not reserve separate buffers");
    _Static_assert(sizeof PL_FILM.tile == FILM_TILE * FILM_TILE, "one full grain tile at a time");
    assert((const void *)&g_scratch.load == (const void *)PL_WINDOW);
    assert((const void *)PL_AHEAD == (const void *)PL_PFX.e);

    size_t len1 = 0u, len2 = 0u;
    uint8_t *cube1 = make_cube_text(LUT_SIZE_MAX, 1u, &len1);
    uint8_t *cube2 = make_cube_text(LUT_SIZE_MAX, 2u, &len2);
    assert(len1 <= UINT32_MAX && len2 <= UINT32_MAX);

    const uint32_t w = 256u, h = 96u;
    uint8_t *src_y = malloc((size_t)w * h), *src_c = malloc((size_t)w * h);
    uint8_t *ref_y = malloc((size_t)w * h), *ref_c = malloc((size_t)w * h);
    uint32_t *rcnt = calloc(h, sizeof(uint32_t)), *wcnt = calloc(h, sizeof(uint32_t));
    assert(src_y && src_c && ref_y && ref_c && rcnt && wcnt);

    reset_state();
    set_mock_cube(cube1, len1, "big.cube");
    const char *cfg = "P1S0L0M0T0K0F0G0H0\r\nbig.cube\r\n\r\n";
    g_load_cfg_len = (int)strlen(cfg);
    memcpy(g_load_cfg, cfg, (size_t)g_load_cfg_len);
    load_cfg();
    assert(g_lut_chosen[0] == 1u);

    /* Prime both persistent caches before loading the largest allowed cube. */
    g_lut_chosen[0] = 0u;
    g_cfg.keep = 2u;
    g_cfg.grain = 4u;
    assert(apply() == 1);
    uint8_t *keep = malloc(sizeof PL_PFX.keep);
    int8_t *tile = malloc(sizeof PL_FILM.tile);
    assert(keep && tile);
    memcpy(keep, PL_PFX.keep, sizeof PL_PFX.keep);
    memcpy(tile, PL_FILM.tile, sizeof PL_FILM.tile);
    g_lut_chosen[0] = 1u;
    g_pause_calls = g_cube_open_count = g_cube_read_count = 0u;
    assert(apply() == 1);
    assert(!memcmp(keep, PL_PFX.keep, sizeof PL_PFX.keep));
    assert(!memcmp(tile, PL_FILM.tile, sizeof PL_FILM.tile));
    g_cfg.grain = 3u;
    assert(apply() && memcmp(tile, PL_FILM.tile, sizeof PL_FILM.tile));
    g_cfg.grain = 6u;
    assert(apply() && !memcmp(tile, PL_FILM.tile, sizeof PL_FILM.tile));
    free(keep); free(tile);
    g_cfg.keep = g_cfg.grain = 0u;
    assert(apply() == 1);
    assert(g_pause_calls > 0u);
    assert(g_cube_open_count == 1u && g_cube_read_count > 0u);
    assert(g_lut_ready == 1u && g_lut_error == 0u);
    assert(g_lut_file.n == LUT_SIZE_MAX && g_lut_file.have == LUT_NODES(LUT_SIZE_MAX));
    assert(g_lut_file.rgb == 0);

    fill_pattern(src_y, src_c, w, h);
    memcpy(ref_y, src_y, (size_t)w * h);
    memcpy(ref_c, src_c, (size_t)w * h);
    g_img_y = src_y; g_img_c = src_c; g_img_w = w; g_img_h = h;
    g_read_cnt = rcnt; g_write_cnt = wcnt;
    FxPhotoPicture pic = {.lease = 1u, .sequence = 1u, .posture = FX_PHOTO_LEVEL, .width = w, .height = h};
    uint32_t note[2] = {0u, 0u};
    assert(work(&pic, note) == 1u);
    assert(note[0] == STAGE_LUT);
    for (uint32_t r = 0u; r < h; ++r) {
        assert(rcnt[r] == 1u && wcnt[r] == 1u);
    }
    LutTable *table1 = reference_lut_table(cube1, (uint32_t)len1, 100u);
    assert(!memcmp(table1, &g_lut_table, sizeof *table1));
    lut_rows(table1, ref_y, ref_c, w, w, w, h, 0u);
    assert(memcmp(src_y, ref_y, (size_t)w * h) == 0);
    assert(memcmp(src_c, ref_c, (size_t)w * h) == 0);

    /* Work overwrote the shared arm. A strength/file rebuild must reread and re-bake. */
    set_mock_cube(cube2, len2, "big.cube");
    fxp_set[ROW_STRENGTH] = 3u;
    on_pressed(ROW_STRENGTH);
    g_pause_calls = g_cube_open_count = g_cube_read_count = 0u;
    assert(apply() == 1);
    assert(g_pause_calls > 0u);
    assert(g_cube_open_count == 1u && g_cube_read_count > 0u);
    assert(g_lut_ready == 1u && g_lut_error == 0u);
    assert(g_lut_held.strength == 3u && g_lut_file.rgb == 0);

    fill_pattern(src_y, src_c, w, h);
    memcpy(ref_y, src_y, (size_t)w * h);
    memcpy(ref_c, src_c, (size_t)w * h);
    memset(rcnt, 0, (size_t)h * sizeof(*rcnt));
    memset(wcnt, 0, (size_t)h * sizeof(*wcnt));
    note[0] = note[1] = 0u;
    assert(work(&pic, note) == 1u);
    assert(note[0] == STAGE_LUT);
    LutTable *table2 = reference_lut_table(cube2, (uint32_t)len2, 25u);
    assert(!memcmp(table2, &g_lut_table, sizeof *table2));
    assert(g_cube_rewinds == 0u);
    lut_rows(table2, ref_y, ref_c, w, w, w, h, 0u);
    assert(memcmp(src_y, ref_y, (size_t)w * h) == 0);
    assert(memcmp(src_c, ref_c, (size_t)w * h) == 0);

    /* Once a window is baked, a short file must not publish the partial result. */
    g_cfg.strength = 1u;
    set_mock_cube(cube2, len2 - 32u, "big.cube");
    assert(apply() && g_lut_file.first && g_lut_error == LUT_TEXT && !g_lut_ready);
    assert(!g_cube_file_open && !g_lut_file.rgb);

    /* A late domain overrides the first window. A failed rewind must be recoverable. */
    const char tail[] = "LUT_3D_INPUT_RANGE -0.25 1.4";
    memcpy(cube2 + len2, tail, sizeof tail - 1u);
    len2 += sizeof tail - 1u;
    set_mock_cube(cube2, len2, "big.cube");
    g_seek_fail = 1;
    assert(apply() && !g_lut_ready && g_lut_error == 100u && !g_cube_file_open);
    g_seek_fail = 0;
    assert(apply() && g_lut_ready && !g_lut_error && g_cube_rewinds == 2u);
    LutTable *late = reference_lut_table(cube2, (uint32_t)len2, 75u);
    assert(!memcmp(late, &g_lut_table, sizeof *late));
    free(late); free(table1); free(table2); free(cube1); free(cube2);
    free(src_y); free(src_c); free(ref_y); free(ref_c); free(rcnt); free(wcnt);
}

static void test_lut_failure_and_recovery(void) {
    reset_state();
    make_warm_cube();
    g_mock_cube = 0; /* listed on the card, open fails */
    const char *cfg = "P1S0L0M0T0K0F0G0H0\r\nwarm.cube\r\n\r\n";
    g_load_cfg_len = (int)strlen(cfg);
    memcpy(g_load_cfg, cfg, (size_t)g_load_cfg_len);
    load_cfg();
    assert(g_lut_chosen[0] == 1u);

    g_pause_calls = g_cube_open_count = g_cube_read_count = 0u;
    assert(apply() == 1);
    assert(g_pause_calls > 0u && g_cube_open_count == 1u && g_cube_read_count == 0u);
    assert(g_lut_ready == 0u && g_lut_error == 100u);
    assert(g_lut_held.kind == 0u && g_lut_held.name == 0u && g_lut_held.strength == 0u);
    assert(g_lut_file.rgb == 0 && is_on() == 0);
    const char *t = trouble();
    assert(t && strstr(t, "读取失败"));

    const uint32_t w = 64u, h = 64u;
    uint8_t *src_y = malloc((size_t)w * h), *src_c = malloc((size_t)w * h);
    uint8_t *ref_y = malloc((size_t)w * h), *ref_c = malloc((size_t)w * h);
    uint32_t *rcnt = calloc(h, sizeof(uint32_t)), *wcnt = calloc(h, sizeof(uint32_t));
    assert(src_y && src_c && ref_y && ref_c && rcnt && wcnt);
    fill_pattern(src_y, src_c, w, h);
    memcpy(ref_y, src_y, (size_t)w * h);
    memcpy(ref_c, src_c, (size_t)w * h);
    g_img_y = src_y; g_img_c = src_c; g_img_w = w; g_img_h = h;
    g_read_cnt = rcnt; g_write_cnt = wcnt;
    FxPhotoPicture pic = {.lease = 2u, .sequence = 2u, .posture = FX_PHOTO_LEVEL, .width = w, .height = h};
    uint32_t note[2] = {7u, 8u};
    assert(work(&pic, note) == 0u);
    assert(note[0] == 0u && note[1] == 0u);
    assert(memcmp(src_y, ref_y, (size_t)w * h) == 0 && memcmp(src_c, ref_c, (size_t)w * h) == 0);
    assert(rcnt[0] == 0u && wcnt[0] == 0u);

    /* Restored file recovers without restarting the module. */
    make_warm_cube();
    g_pause_calls = g_cube_open_count = g_cube_read_count = 0u;
    assert(apply() == 1);
    assert(g_cube_open_count == 1u && g_cube_read_count > 0u);
    assert(g_lut_ready == 1u && g_lut_error == 0u && is_on() == 1);

    /* Corrupt replacement invalidates the old table and status. */
    const char *bad = "LUT_3D_SIZE 2\n0 0 0\n";
    set_mock_cube((const uint8_t *)bad, strlen(bad), "warm.cube");
    fxp_set[ROW_STRENGTH] = 1u;
    on_pressed(ROW_STRENGTH);
    g_pause_calls = g_cube_open_count = g_cube_read_count = 0u;
    assert(apply() == 1);
    assert(g_pause_calls > 0u && g_cube_open_count == 1u && g_cube_read_count > 0u);
    assert(g_lut_ready == 0u && g_lut_error != 0u && g_lut_file.rgb == 0 && is_on() == 0);
    t = trouble();
    assert(t && strstr(t, "不可用"));

    make_warm_cube();
    fxp_set[ROW_STRENGTH] = 2u;
    on_pressed(ROW_STRENGTH);
    assert(apply() == 1);
    assert(g_lut_ready == 1u && g_lut_error == 0u && is_on() == 1);

    /* Stopping during bake exits with no stale pointer into the shared work arm. */
    fxp_set[ROW_STRENGTH] = 0u;
    on_pressed(ROW_STRENGTH);
    g_stop_flag = 0;
    g_stop_after_breathe = 1;
    assert(apply() == 1);
    assert(g_lut_ready == 0u && g_lut_held.kind == 0u && g_lut_file.rgb == 0);
    g_stop_after_breathe = 0;
    g_stop_flag = 0;
    free(src_y); free(src_c); free(ref_y); free(ref_c); free(rcnt); free(wcnt);
}

static void test_lut_disabled_equivalence(void) {
    reset_state();
    make_warm_cube(); /* must never be opened while the LUT row is off */
    const char *off_cfg = "P1S0L0M0T0K0F0G0H0\r\n\r\n\r\n";
    g_load_cfg_len = (int)strlen(off_cfg);
    memcpy(g_load_cfg, off_cfg, (size_t)g_load_cfg_len);
    load_cfg();
    assert(g_lut_chosen[0] == 0u);
    g_pause_calls = g_cube_open_count = g_cube_read_count = 0u;
    assert(apply() == 1);
    assert(g_pause_calls == 0u && g_cube_open_count == 0u && g_cube_read_count == 0u);
    assert(g_lut_ready == 0u && g_pfx_live == 0u && g_film_live == 0u && is_on() == 0);

    const uint32_t w = 256u, h = 256u;
    uint8_t *src_y = malloc((size_t)w * h), *src_c = malloc((size_t)w * h);
    uint8_t *ref_y = malloc((size_t)w * h), *ref_c = malloc((size_t)w * h);
    uint32_t *rcnt = calloc(h, sizeof(uint32_t)), *wcnt = calloc(h, sizeof(uint32_t));
    assert(src_y && src_c && ref_y && ref_c && rcnt && wcnt);
    fill_pattern(src_y, src_c, w, h);
    memcpy(ref_y, src_y, (size_t)w * h);
    memcpy(ref_c, src_c, (size_t)w * h);
    g_img_y = src_y; g_img_c = src_c; g_img_w = w; g_img_h = h;
    g_read_cnt = rcnt; g_write_cnt = wcnt;
    FxPhotoPicture pic = {.lease = 3u, .sequence = 3u, .posture = FX_PHOTO_LEVEL, .width = w, .height = h};
    uint32_t note[2] = {9u, 10u};
    assert(work(&pic, note) == 0u);
    assert(note[0] == 0u && note[1] == 0u);
    assert(memcmp(src_y, ref_y, (size_t)w * h) == 0 && memcmp(src_c, ref_c, (size_t)w * h) == 0);
    assert(rcnt[0] == 0u && wcnt[0] == 0u);

    /* FX + film with the LUT off stays pixel-exact and never touches LUT scratch. */
    const char *fx_cfg = "P1S0L0M1T2K0F5G2H0\r\n\r\n\r\n";
    g_load_cfg_len = (int)strlen(fx_cfg);
    memcpy(g_load_cfg, fx_cfg, (size_t)g_load_cfg_len);
    load_cfg();
    g_pause_calls = g_cube_open_count = g_cube_read_count = 0u;
    assert(apply() == 1);
    assert(g_pause_calls > 0u && g_cube_open_count == 0u && g_cube_read_count == 0u);
    assert(g_lut_ready == 0u && g_pfx_live != 0u && g_film_live == 1u);

    fill_pattern(src_y, src_c, w, h);
    memcpy(ref_y, src_y, (size_t)w * h);
    memcpy(ref_c, src_c, (size_t)w * h);
    memset(rcnt, 0, (size_t)h * sizeof(*rcnt));
    memset(wcnt, 0, (size_t)h * sizeof(*wcnt));
    note[0] = note[1] = 0u;
    assert(work(&pic, note) == 1u);
    assert(note[0] == (STAGE_FX | STAGE_FILM));
    for (uint32_t r = 0u; r < h; ++r) assert(rcnt[r] == 1u && wcnt[r] == 1u);

    PfxWork *ref_pfx = calloc(1u, sizeof *ref_pfx);
    FilmWork *ref_film = calloc(1u, sizeof *ref_film);
    FilmTables ref_tables;
    assert(ref_pfx && ref_film);
    PfxImage pim = {.y = ref_y, .c = ref_c, .y_stride = w, .c_stride = w, .w = w, .h = h, .swap = 0u};
    PfxSet pset = {1u, 2u, 0u};
    assert(pfx_begin(ref_pfx, &pim, &pset, PFX_TOP) == 1);
    pfx_rows(ref_pfx, h);
    film_work_init(ref_film, 2u);
    film_tables(&ref_tables, 5u, 2u, 0u);
    FilmImage fim = {.y = ref_y, .c = ref_c, .y_stride = w, .c_stride = w, .w = w, .h = h, .swap = 0u, .top = 0u};
    film_rows(&fim, &ref_tables, ref_film, 0, FXP_TEST_SEED, 0u, h);
    assert(memcmp(src_y, ref_y, (size_t)w * h) == 0);
    assert(memcmp(src_c, ref_c, (size_t)w * h) == 0);

    free(ref_pfx); free(ref_film);
    free(src_y); free(src_c); free(ref_y); free(ref_c); free(rcnt); free(wcnt);
}

static void test_blur_capacity_and_weights(void) {
    static PfxWork k;
    PfxImage im = {.h = PFX_MIN};
    PfxSet mist = {.mist = 1u};
    for (im.w = PFX_MIN; im.w <= PFX_MAX; im.w += 2u) {
        assert(pfx_begin(&k, &im, &mist, PFX_TOP));
        assert(k.level[PFX_LEVELS - 1u].line[1][2] + k.level[PFX_LEVELS - 1u].cap ==
               k.cells + sizeof k.cells / sizeof k.cells[0]);
    }
    im.w = PFX_MAX;
    PfxSet mini = {.mini = 1u};
    assert(pfx_begin(&k, &im, &mini, PFX_RIGHT));
    for (uint32_t i = 0; i < im.w; ++i) {
        float d = ((float)i + 0.5f) / (float)im.w - 0.5f;
        d = ((d < 0 ? -d : d) - 0.08f) / 0.24f;
        d = d < 0 ? 0 : d > 1 ? 1 : d;
        uint32_t t = (uint32_t)(d * 768.0f + 0.5f);
        uint32_t step = t == 768u ? 2u : t >> 8;
        assert((k.blur[i] >> 9) == step);
        assert((k.blur[i] & 511u) == t - 256u * step);
    }
}

int main(void) {
    test_blur_capacity_and_weights();
    test_abi_and_metadata();
    test_mono_setting_reload();
    test_cfg_codec_and_corruption();
    test_cube_domain_and_haze_reads();
    test_optional_nlog_downgrade();
    test_lut_edges();
    test_3stage_pipeline_ring_equivalence(256u, 256u, 0);
    test_3stage_pipeline_ring_equivalence(2266u, 267u, 1);
    test_3stage_pipeline_ring_equivalence(PL_MAX_W, 259u, 0);
    test_3stage_pipeline_ring_equivalence(PFX_MAX, 271u, 0);
    test_3stage_pipeline_ring_equivalence(PFX_MAX, 271u, 1);
    test_band_pipeline_single_pass();
    test_lut_last_node();
    test_scratch_union_and_65_lut_reload();
    test_lut_failure_and_recovery();
    test_lut_disabled_equivalence();
    printf("PHOTO_LOOK HOST TESTS PASS\n");
    return 0;
}
"""


class PhotoLookHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "photo_look")
        self.assertEqual(manifest["required"], "0x770000")
        self.assertTrue(manifest["simd"])
        self.assertEqual(manifest["optimize"], "2")
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertIn("service:card.files", manifest["requires"])
        self.assertIn("service:camera.photo.finish", manifest["requires"])
        self.assertIn("service:z63.menu", manifest["requires"])
        self.assertNotIn("service:camera.photo.log", manifest["requires"])
        self.assertNotIn("camera.photo.log", manifest["requires"])
        for old_id in ("photolut", "photofx", "filmlook", "dehaze"):
            self.assertIn(old_id, manifest["conflicts"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/photo_look/plugin.json",
                "plugins/photo_look/src/module.c",
                "plugins/photo_look/README.md",
            ])
        )

    def test_port_photo_finish_abi_matches_sdk(self) -> None:
        local_hdr = (PLUGIN_DIR / "include/port_photo_finish.h").read_text(encoding="utf-8").replace("\r\n", "\n")
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        candidates = []
        if sdk_dir:
            candidates.append(Path(sdk_dir) / "src/platform/z63_c201/module_services/port_abi/port_photo_finish.h")
        candidates.append(REPO_ROOT.parent / "M6GA-Fenestra/src/platform/z63_c201/module_services/port_abi/port_photo_finish.h")
        for sdk_hdr in candidates:
            if sdk_hdr.is_file():
                expected = sdk_hdr.read_text(encoding="utf-8").replace("\r\n", "\n")
                self.assertEqual(local_hdr, expected)
                break
        for needle in (
            "_Static_assert(sizeof(FxPhotoRegister) == 16u",
            "_Static_assert(sizeof(FxPhotoPicture) == 48u",
            "_Static_assert(sizeof(FxPhotoRows) == 40u",
            "_Static_assert(sizeof(FxPhotoDone) == 8u",
            "_Static_assert(sizeof(FxPhotoLog) == 8u",
        ):
            self.assertIn(needle, local_hdr)

    def test_menu_strings_glyph_safe_and_fit_limits(self) -> None:
        src = (PLUGIN_DIR / "src/module.c").read_text(encoding="utf-8")
        # Extract all C string literals from preset tables & menu callbacks (skip comments)
        code = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
        code = re.sub(r"//.*", "", code)
        quoted = re.findall(r'"([^"]*)"', code)
        zh_strings = [s for s in quoted if any("\u4e00" <= ch <= "\u9fff" for ch in s)]
        self.assertGreater(len(zh_strings), 20)
        for s in zh_strings:
            for bad in MISSING_GLYPHS:
                self.assertNotIn(bad, s, f"missing glyph {bad!r} found in {s!r}")

    def test_module_behavior_and_3stage_pipeline_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            llvm_bin = os.environ.get("FENESTRA_LLVM_BIN")
            if llvm_bin:
                for name in ("clang.exe", "clang", "gcc.exe", "gcc"):
                    cand = Path(llvm_bin) / name
                    if cand.is_file():
                        cc = str(cand)
                        break
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / "fenestra_sdk.h").write_text(MOCK_SDK_H, encoding="utf-8")
            driver = tdir / "driver.c"
            driver.write_text(HOST_DRIVER_C, encoding="utf-8")
            exe = tdir / ("photo_look_test.exe" if os.name == "nt" else "photo_look_test")
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-DFXP_TEST_SEED=0x12345679u",
                    f"-I{tdir}",
                    f"-I{PLUGIN_DIR / 'include/common'}",
                    f"-I{PLUGIN_DIR / 'include'}",
                    f"-I{PLUGIN_DIR / 'src/core'}",
                    f"-I{PLUGIN_DIR / 'src'}",
                    str(driver),
                    str(PLUGIN_DIR / "src/core/lut.c"),
                    str(PLUGIN_DIR / "src/core/photofx.c"),
                    str(PLUGIN_DIR / "src/core/film.c"),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("PHOTO_LOOK HOST TESTS PASS", run.stdout)
            subprocess.run([cc, "-std=c11", "-O2",
                            f"-I{tdir}", f"-I{PLUGIN_DIR / 'include/common'}", f"-I{PLUGIN_DIR / 'include'}",
                            str(PLUGIN_DIR / "tests/finish.c"), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

    def test_menu3_unregister_retries_busy(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / "fenestra_sdk.h").write_text(MOCK_SDK_H, encoding="utf-8")
            exe = tdir / ("menu_cleanup.exe" if os.name == "nt" else "menu_cleanup")
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                    f"-I{tdir}", f"-I{PLUGIN_DIR / 'include/common'}", f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "tests/menu_cleanup.c"), "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")


if __name__ == "__main__":
    unittest.main()
