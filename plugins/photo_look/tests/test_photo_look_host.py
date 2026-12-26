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

typedef struct {
    uint32_t result;
    uint32_t bytes;
    uint8_t data[1024];
} FxServiceReply;

typedef struct {
    uint32_t abi;
} FxModuleServices;
#endif
"""

HOST_DRIVER_C = r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "module.c"

/* ---- minimal fxhost/fxphoto mock ---- */
uint32_t fxp_set[FXP_ROWS];
uint32_t fxp_swap;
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
static char g_load_cfg[256];
static int g_load_cfg_len = -1;
static uint8_t g_mock_cube[4096];
static uint32_t g_mock_cube_len;
static uint32_t g_mock_cube_pos;
static int g_has_mock_cube;
static int g_stop_flag;
static FxhConfig g_cfg_seen;
static const FxpModule *g_mod_seen;

int fxh_entry(const FxModuleServices *base, const FxhConfig *config) {
    (void)base;
    g_cfg_seen = *config;
    config->body();
    return 0;
}
int fxh_stopping(void) { return g_stop_flag; }
void fxh_breathe(void) { ++g_breathe_calls; }
void fxh_sleep(uint32_t ms) { (void)ms; }
uint32_t fxh_ms(void) { return 1000u; }
int fxh_wait_ui(uint32_t max_ms) { (void)max_ms; return 1; }
int fxh_open(const char *path, int mode) {
    (void)mode;
    if (g_has_mock_cube && strstr(path, "warm.cube")) {
        g_mock_cube_pos = 0u;
        return 1;
    }
    return -1;
}
int fxh_read(int fd, void *buf, uint32_t len) {
    if (fd != 1) return -1;
    if (g_mock_cube_pos >= g_mock_cube_len) return 0;
    uint32_t n = g_mock_cube_len - g_mock_cube_pos;
    if (n > len) n = len;
    memcpy(buf, g_mock_cube + g_mock_cube_pos, n);
    g_mock_cube_pos += n;
    return (int)n;
}
int fxh_write(int fd, const void *buf, uint32_t len) { (void)fd; (void)buf; (void)len; return -1; }
int fxh_close(int fd) { return fd == 1 ? 0 : -1; }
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
    if (!g_has_mock_cube || !cap) return 0;
    if (strcmp(dir, "A:\\FENESTRA\\LUTS") == 0) {
        if (fxd_keep && !fxd_keep("warm.cube")) return 0;
        strcpy(names[0], "warm.cube");
        return 1;
    }
    return 0;
}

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
    uint32_t room = sizeof g_window / (2u * g_img_w);
    uint32_t most = 4u;
    uint32_t first = b->first + b->rows;
    uint32_t rows = room < most ? room : most;
    if (!rows || first >= g_img_h) return 0;
    if (g_img_h - first < rows) rows = g_img_h - first;
    *b = (FxpBand){g_window, g_window + (uint64_t)rows * g_img_w, g_img_w, first, rows};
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
    memcpy(g_mock_cube, txt, g_mock_cube_len);
    g_has_mock_cube = 1;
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
    memset(&g_pfx_work, 0, sizeof g_pfx_work);
    memset(&g_film_work, 0, sizeof g_film_work);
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
    assert(g_cfg_seen.place == FXH_PLACE_PHOTO);
    assert(g_cfg_seen.rows == 6u);
    assert(g_cfg_seen.status_rows == (1u << 5));
    assert(g_mod_seen->order == FX_PHOTO_ORDER_LUT);
    assert(is_on() == 0);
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

    /* Preset round-trip */
    pl_cfg_defaults(&c);
    c.mini = 1u; c.mist = 2u; c.look = 6u; c.grain = 2u; c.haze = 2u;
    len = pl_cfg_encode(buf, &c, 0, 0);
    assert(pl_cfg_decode(buf, (int)len, &out, &l2, &l3) == 1);
    assert(out.fx_custom == 0u && out.gh_custom == 0u && out.swap == 0u);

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

static void test_3stage_pipeline_ring_equivalence(void) {
    const uint32_t w = 256u, h = 256u;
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
    save_cfg();
    assert(g_saved_cfg_len > 0u && strcmp(g_saved_cfg, cfg) == 0);

    /* Run merged photo_look pipeline */
    g_img_y = src_y; g_img_c = src_c; g_img_w = w; g_img_h = h;
    g_read_cnt = rcnt; g_write_cnt = wcnt;
    FxPhotoPicture pic = {.lease = 1u, .sequence = 1u, .posture = FX_PHOTO_LEVEL, .width = w, .height = h};
    uint32_t note[2] = {0u, 0u};
    assert(work(&pic, note) == 1u);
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
    assert(pfx_begin(&ref_pfx, &pim, &pset, PFX_TOP) == 1);
    pfx_rows(&ref_pfx, h);
    FilmImage fim = {.y = ref_y, .c = ref_c, .y_stride = w, .c_stride = w, .w = w, .h = h, .swap = 0u, .top = 0u};
    film_rows(&fim, &g_film_tables, &g_film_work, 0, FXP_TEST_SEED, 0u, h);

    assert(memcmp(src_y, ref_y, w * h) == 0);
    assert(memcmp(src_c, ref_c, w * h) == 0);

    /* Confirm stage order actually matters (Film -> LUT != LUT -> FX -> Film) */
    FilmImage rim = {.y = rev_y, .c = rev_c, .y_stride = w, .c_stride = w, .w = w, .h = h, .swap = 0u, .top = 0u};
    film_rows(&rim, &g_film_tables, &g_film_work, 0, FXP_TEST_SEED, 0u, h);
    lut_rows(&g_lut_table, rev_y, rev_c, w, w, w, h, 0u);
    assert(memcmp(src_y, rev_y, w * h) != 0);

    free(src_y); free(src_c); free(ref_y); free(ref_c); free(rev_y); free(rev_c); free(rcnt); free(wcnt);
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
    film_rows(&fim, &g_film_tables, &g_film_work, 0, FXP_TEST_SEED, 0u, h);

    assert(memcmp(src_y, ref_y, w * h) == 0);
    assert(memcmp(src_c, ref_c, w * h) == 0);

    free(src_y); free(src_c); free(ref_y); free(ref_c); free(rcnt); free(wcnt);
}

int main(void) {
    test_abi_and_metadata();
    test_cfg_codec_and_corruption();
    test_optional_nlog_downgrade();
    test_3stage_pipeline_ring_equivalence();
    test_band_pipeline_single_pass();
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


if __name__ == "__main__":
    unittest.main()
