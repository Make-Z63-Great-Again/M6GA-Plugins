"""Host unit tests for the portable vorient plugin."""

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

typedef int32_t FxResult;
#define FX_OK 0
#define FX_ARGUMENT 1
#define FX_STATE 2
#define FX_BUSY 5
#define FX_INTEGRITY 10
#define FX_CAPABILITY 3
#define FXH_FILE_MISSING (-2)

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
int fxh_load(const char *path, void *buf, uint32_t cap);
int fxh_save(const char *path, const void *buf, uint32_t len);
void fxh_row(uint32_t row, const char *utf8);
int fxh_rows_show(void);
uint32_t fxh_presses(uint32_t row);
int fxh_gate_enabled(void);
void fxh_log_num(const char *text, uint64_t value);
void fxh_log_save(void);
#endif
"""

HOST_DRIVER_C = r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "module.c"

static int g_has_cfg;
static int g_gate;
static char g_cfg_data[16];
static uint32_t g_cfg_len;
static int g_save_count;
static int g_no_write;
static int g_log_saved;
static int g_rows_shown;
static int g_open_ok;
static int g_fail_set;
static uint32_t g_fail_reason;
static uint32_t g_cur_dir;
static uint32_t g_cur_posture;
static uint32_t g_status_calls;
static uint32_t g_set_calls[16];
static uint32_t g_set_count;
static uint32_t g_press_seq[16];
static uint32_t g_press_idx;
static uint32_t g_press_total;
static uint32_t g_press_now;
static uint32_t g_sleep_count;
static uint32_t g_sleep_limit;
static uint32_t g_posture_at_sleep;
static uint32_t g_posture_next;
static char g_rows[2][128];
static FxhConfig g_cfg_seen;
static FxServiceReply g_reply;

static void reset_env(void) {
    memset(g_cfg_data, 0, sizeof(g_cfg_data));
    memset(g_set_calls, 0, sizeof(g_set_calls));
    memset(g_press_seq, 0, sizeof(g_press_seq));
    memset(g_rows, 0, sizeof(g_rows));
    memset(&g_cfg_seen, 0, sizeof(g_cfg_seen));
    memset(&g_reply, 0, sizeof(g_reply));
    port = 0u;
    now = (OrientationStatus){0u, ORIENTATION_FAILED, POSTURE_UNKNOWN, 0u};
    g_has_cfg = 0;
    g_gate = 1;
    g_cfg_len = 0u;
    g_save_count = 0;
    g_no_write = 0;
    g_log_saved = 0;
    g_rows_shown = 0;
    g_open_ok = 1;
    g_fail_set = 0;
    g_fail_reason = ORIENTATION_READY;
    g_cur_dir = ORIENTATION_OFF;
    g_cur_posture = POSTURE_LEVEL;
    g_status_calls = 0u;
    g_set_count = 0u;
    g_press_idx = 0u;
    g_press_total = 0u;
    g_press_now = 0u;
    g_sleep_count = 0u;
    g_sleep_limit = 0u;
    g_posture_at_sleep = 0u;
    g_posture_next = POSTURE_LEVEL;
}

int fxh_entry(const FxModuleServices *base, const FxhConfig *config) {
    (void)base;
    g_cfg_seen = *config;
    config->body();
    return 0;
}

int fxh_stopping(void) { return g_sleep_count >= g_sleep_limit; }

void fxh_sleep(uint32_t ms) {
    if (ms == 0u) return;
    if (g_press_idx < g_press_total) {
        g_press_now += g_press_seq[g_press_idx++];
    }
    ++g_sleep_count;
    if (g_posture_at_sleep && g_sleep_count == g_posture_at_sleep) {
        g_cur_posture = g_posture_next;
    }
}

int fxh_wait_ui(uint32_t max_ms) { (void)max_ms; return 1; }

FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding) {
    assert(strcmp(name, ORIENTATION_NAME) == 0);
    assert(version == ORIENTATION_VERSION);
    if (!g_open_ok) { *binding = 0u; return FX_CAPABILITY; }
    *binding = 1u;
    return FX_OK;
}

FxResult fxh_call(uint64_t binding, uint32_t op, const void *data,
                  uint32_t bytes, const FxServiceReply **reply) {
    assert(binding == 1u);
    OrientationStatus st;
    if (op == ORIENTATION_STATUS) {
        assert(bytes == 0u);
        ++g_status_calls;
        st = (OrientationStatus){g_cur_dir, g_fail_set ? g_fail_reason : ORIENTATION_READY, g_cur_posture, 0u};
        memcpy(g_reply.data, &st, sizeof(st));
        g_reply.bytes = (uint32_t)sizeof(st);
        *reply = &g_reply;
        return FX_OK;
    }
    if (op == ORIENTATION_SET) {
        assert(bytes == sizeof(OrientationSet));
        OrientationSet req;
        memcpy(&req, data, sizeof(req));
        if (g_set_count < 16u) g_set_calls[g_set_count++] = req.direction;
        if (g_fail_set) {
            g_reply.bytes = 0u; /* Port returns before writing OrientationStatus. */
            *reply = &g_reply;
            return g_fail_set;
        }
        g_cur_dir = req.direction;
        st = (OrientationStatus){g_cur_dir, ORIENTATION_READY, g_cur_posture, 0u};
        memcpy(g_reply.data, &st, sizeof(st));
        g_reply.bytes = (uint32_t)sizeof(st);
        *reply = &g_reply;
        return FX_OK;
    }
    return FX_ARGUMENT;
}

int fxh_load(const char *path, void *buf, uint32_t cap) {
    assert(strcmp(path, "VORIENT.CFG") == 0);
    if (!g_has_cfg) return FXH_FILE_MISSING;
    if (cap < g_cfg_len) return -1;
    memcpy(buf, g_cfg_data, g_cfg_len);
    return (int)g_cfg_len;
}

int fxh_save(const char *path, const void *buf, uint32_t len) {
    assert(strcmp(path, "VORIENT.CFG") == 0);
    assert(len <= sizeof(g_cfg_data));
    if (g_no_write) return -1;
    memcpy(g_cfg_data, buf, len);
    g_cfg_len = len;
    g_has_cfg = 1;
    ++g_save_count;
    return 0;
}

void fxh_row(uint32_t row, const char *utf8) {
    assert(row < 2u);
    strncpy(g_rows[row], utf8, sizeof(g_rows[row]) - 1u);
    g_rows[row][sizeof(g_rows[row]) - 1u] = '\0';
}

int fxh_rows_show(void) { g_rows_shown = 1; return 1; }
uint32_t fxh_presses(uint32_t row) { assert(row == 0u); return g_press_now; }
int fxh_gate_enabled(void) { return g_gate; }
void fxh_log_num(const char *text, uint64_t value) { (void)text; (void)value; }
void fxh_log_save(void) { g_log_saved = 1; }

int main(void) {
    FxModuleServices base = {1u};

    /* A fresh install needs only the extension switch. Never persist an implicit default. */
    reset_env();
    g_cur_posture = POSTURE_NEEDS_CW90;
    fenestra_module_entry(&base);
    assert(g_set_count == 1u && g_cur_dir == ORIENTATION_AUTO && !g_save_count);
    assert(strcmp(g_rows[1], "状态: 竖拍, 顺时针 90") == 0);
    reset_env();
    g_gate = 0;
    fenestra_module_entry(&base);
    assert(g_cur_dir == ORIENTATION_OFF && !g_save_count);

    /* Empty, invalid and unreadable files do not imply a fresh install. */
    reset_env();
    g_has_cfg = 1;
    assert(saved_mode() == ORIENTATION_OFF);
    g_cfg_data[0] = '9';
    g_cfg_len = 1u;
    assert(saved_mode() == ORIENTATION_OFF);
    g_cfg_len = sizeof g_cfg_data;
    assert(saved_mode() == ORIENTATION_OFF);

    /* 1. Startup restore from VORIENT.CFG ('4' = ORIENTATION_AUTO) + live posture update */
    reset_env();
    g_has_cfg = 1;
    memcpy(g_cfg_data, "4\r\n", 3u);
    g_cfg_len = 3u;
    g_cur_posture = POSTURE_LEVEL;
    g_posture_at_sleep = 1u;
    g_posture_next = POSTURE_NEEDS_CCW90;
    g_sleep_limit = 1u;
    fenestra_module_entry(&base);
    assert(g_cfg_seen.place == FXH_PLACE_NATIVE_VIDEO_EXTRA);
    assert(g_rows_shown == 1 && g_log_saved == 1);
    assert(g_set_count == 1u && g_set_calls[0] == ORIENTATION_AUTO);
    assert(g_status_calls >= 1u);
    assert(strcmp(g_rows[0], "方向: 自动按机身方向") == 0);
    assert(strcmp(g_rows[1], "状态: 竖拍, 逆时针 90") == 0);

    /* 2. Full mode cycle OFF -> AUTO -> CW90 -> CCW90 -> 180 -> OFF + persistence */
    reset_env();
    g_has_cfg = 1;
    g_cfg_data[0] = '0';
    g_cfg_len = 1u;
    g_press_seq[0] = 1u;
    g_press_seq[1] = 1u;
    g_press_seq[2] = 1u;
    g_press_seq[3] = 1u;
    g_press_seq[4] = 1u;
    g_press_total = 5u;
    g_sleep_limit = 5u;
    fenestra_module_entry(&base);
    assert(g_set_count == 6u);
    assert(g_set_calls[0] == ORIENTATION_OFF);
    assert(g_set_calls[1] == ORIENTATION_AUTO);
    assert(g_set_calls[2] == ORIENTATION_CW90);
    assert(g_set_calls[3] == ORIENTATION_CCW90);
    assert(g_set_calls[4] == ORIENTATION_180);
    assert(g_set_calls[5] == ORIENTATION_OFF);
    assert(g_save_count == 5);
    assert(g_cfg_len == 3u && g_cfg_data[0] == '0');

    /* 3. ORIENTATION_TAKEN error handling */
    reset_env();
    g_fail_set = FX_STATE;
    g_fail_reason = ORIENTATION_TAKEN;
    fenestra_module_entry(&base);
    assert(g_status_calls == 1u);
    assert(strcmp(g_rows[1], "状态: 已被占用, 未安装") == 0);

    /* A different writer owns SET even while STATUS is READY. */
    reset_env();
    g_fail_set = FX_BUSY;
    g_press_seq[0] = g_press_total = g_sleep_limit = 1u;
    fenestra_module_entry(&base);
    assert(g_save_count == 0);
    assert(strcmp(g_rows[1], "状态: 已被占用, 未安装") == 0);

    reset_env();
    g_no_write = 1;
    g_press_seq[0] = g_press_total = g_sleep_limit = 1u;
    fenestra_module_entry(&base);
    assert(g_cur_dir == ORIENTATION_CW90 && g_save_count == 0);
    assert(strcmp(g_rows[1], "状态: 已生效, 未保存") == 0);

    /* 4. Missing Port service */
    reset_env();
    g_open_ok = 0;
    fenestra_module_entry(&base);
    assert(strcmp(g_rows[1], "状态: 需要新版 Port") == 0);

    printf("VORIENT HOST PASS\n");
    return 0;
}
"""


class VorientHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        proc = subprocess.run(
            [sys.executable, "-B", str(REPO_ROOT / "scripts" / "build_plugin.py"), "vorient"],
            cwd=REPO_ROOT,
            capture_output=True,
            text=True,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr + proc.stdout)

    def test_port_orientation_abi_matches_fenestra(self) -> None:
        fenestra_hdr = (
            SDK_ROOT
            / "src"
            / "platform"
            / "z63_c201"
            / "module_services"
            / "port_abi"
            / "port_orientation.h"
        )
        if not fenestra_hdr.is_file():
            self.skipTest("M6GA-Fenestra orientation header not present")
        local_hdr = PLUGIN_DIR / "include" / "port_orientation.h"
        self.assertEqual(
            local_hdr.read_text(encoding="utf-8"),
            fenestra_hdr.read_text(encoding="utf-8"),
        )

    def test_fxhost_read_only_service(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc") or shutil.which("cc")
        if not cc or not (SDK_ROOT / "include/fenestra_sdk.h").is_file():
            self.skipTest("requires a C compiler and Fenestra SDK headers")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "fxhost_read"
            subprocess.run([
                cc, "-std=c11", f"-I{SDK_ROOT / 'include'}", f"-I{PLUGIN_DIR / 'include/common'}",
                f"-I{PLUGIN_DIR / 'src'}", str(PLUGIN_DIR / "tests/fxhost_read.c"), "-o", str(exe),
            ], check=True)
            subprocess.run([str(exe)], check=True, timeout=10)

    def test_module_behavior_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc") or shutil.which("cc")
        if not cc:
            self.skipTest("no C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            (tdir / "fxhost.h").write_text(MOCK_FXHOST_H, encoding="utf-8")
            driver = tdir / "driver.c"
            exe = tdir / "driver"
            driver.write_text(HOST_DRIVER_C, encoding="utf-8")
            cmd = [
                cc, "-std=c11", "-O1", "-Wall", "-Wextra",
                f"-I{tdir}",
                f"-I{PLUGIN_DIR / 'include'}",
                f"-I{PLUGIN_DIR / 'src'}",
                str(driver),
                "-o", str(exe),
            ]
            res = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(res.returncode, 0, f"compile failed:\n{res.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"test failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("VORIENT HOST PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
