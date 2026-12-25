"""Host unit tests for the portable grid_unlock plugin."""

from __future__ import annotations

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
#define FX_CAPABILITY 12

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
void fxh_rows2(uint32_t row, const char *a, const char *b);
int fxh_rows_show(void);
uint32_t fxh_presses(uint32_t row);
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
static char g_cfg_data[32];
static uint32_t g_cfg_len;
static int g_save_cfg_count;
static int g_log_saved;
static int g_rows_shown;
static int g_open_ok;
static int g_fail_set;
static uint32_t g_fail_reason;
static GridSet g_calls[32];
static uint32_t g_call_count;
static uint32_t g_status_calls;
static uint32_t g_cur_photo;
static uint32_t g_cur_video;
static uint32_t g_cur_reason;
static uint32_t g_press0_seq[16];
static uint32_t g_press1_seq[16];
static uint32_t g_press_idx;
static uint32_t g_press_total;
static uint32_t g_press0_now;
static uint32_t g_press1_now;
static uint32_t g_sleep_count;
static uint32_t g_sleep_limit;
static char g_rows[3][128];
static char g_log_buf[256];
static FxhConfig g_cfg_seen;
static FxServiceReply g_reply;

static void reset_env(void) {
    memset(g_cfg_data, 0, sizeof(g_cfg_data));
    memset(g_calls, 0, sizeof(g_calls));
    memset(g_press0_seq, 0, sizeof(g_press0_seq));
    memset(g_press1_seq, 0, sizeof(g_press1_seq));
    memset(g_rows, 0, sizeof(g_rows));
    memset(g_log_buf, 0, sizeof(g_log_buf));
    memset(&g_cfg_seen, 0, sizeof(g_cfg_seen));
    memset(&g_reply, 0, sizeof(g_reply));
    port = 0u;
    now.photo = GRID_OFF;
    now.video = GRID_OFF;
    now.reason = GRID_FAILED;
    now.reserved = 0u;
    g_has_cfg = 0;
    g_cfg_len = 0u;
    g_save_cfg_count = 0;
    g_log_saved = 0;
    g_rows_shown = 0;
    g_open_ok = 1;
    g_fail_set = 0;
    g_fail_reason = GRID_READY;
    g_call_count = 0u;
    g_status_calls = 0u;
    g_cur_photo = GRID_OFF;
    g_cur_video = GRID_OFF;
    g_cur_reason = GRID_READY;
    g_press_idx = 0u;
    g_press_total = 0u;
    g_press0_now = 0u;
    g_press1_now = 0u;
    g_sleep_count = 0u;
    g_sleep_limit = 0u;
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
        g_press0_now += g_press0_seq[g_press_idx];
        g_press1_now += g_press1_seq[g_press_idx];
        ++g_press_idx;
    }
    ++g_sleep_count;
}

int fxh_wait_ui(uint32_t max_ms) { (void)max_ms; return 1; }

FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding) {
    assert(strcmp(name, GRID_NAME) == 0);
    assert(version == GRID_VERSION);
    if (!g_open_ok) { *binding = 0u; return FX_CAPABILITY; }
    *binding = 42u;
    return FX_OK;
}

FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data,
                  uint32_t bytes, const FxServiceReply **reply) {
    assert(binding == 42u);
    memset(&g_reply, 0, sizeof(g_reply));
    if (operation == GRID_SET) {
        assert(bytes == sizeof(GridSet));
        GridSet q;
        memcpy(&q, data, sizeof(q));
        if (g_call_count < 32u) g_calls[g_call_count++] = q;
        if (g_fail_set) {
            g_cur_reason = g_fail_reason;
            g_reply.result = FX_STATE;
            if (reply) *reply = &g_reply;
            return FX_STATE;
        }
        g_cur_photo = q.photo;
        g_cur_video = q.video;
        g_cur_reason = GRID_READY;
        GridStatus st = {g_cur_photo, g_cur_video, g_cur_reason, 0u};
        memcpy(g_reply.data, &st, sizeof(st));
        g_reply.bytes = (uint32_t)sizeof(st);
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    if (operation == GRID_STATUS) {
        assert(bytes == 0u);
        ++g_status_calls;
        GridStatus st = {g_cur_photo, g_cur_video, g_cur_reason, 0u};
        memcpy(g_reply.data, &st, sizeof(st));
        g_reply.bytes = (uint32_t)sizeof(st);
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    return FX_ARGUMENT;
}

int fxh_load(const char *path, void *buf, uint32_t cap) {
    assert(strcmp(path, "GRID.CFG") == 0);
    if (!g_has_cfg) return -1;
    uint32_t n = g_cfg_len < cap ? g_cfg_len : cap;
    memcpy(buf, g_cfg_data, n);
    return (int)n;
}

int fxh_save(const char *path, const void *buf, uint32_t len) {
    assert(strcmp(path, "GRID.CFG") == 0);
    assert(len < sizeof(g_cfg_data));
    memcpy(g_cfg_data, buf, len);
    g_cfg_data[len] = '\0';
    g_cfg_len = len;
    g_has_cfg = 1;
    ++g_save_cfg_count;
    return 0;
}

void fxh_row(uint32_t row, const char *utf8) {
    assert(row < 3u);
    snprintf(g_rows[row], sizeof(g_rows[row]), "%s", utf8);
}

void fxh_rows2(uint32_t row, const char *a, const char *b) {
    assert(row < 3u);
    snprintf(g_rows[row], sizeof(g_rows[row]), "%s%s", a, b);
}

int fxh_rows_show(void) { ++g_rows_shown; return 1; }
uint32_t fxh_presses(uint32_t row) { return row == 0u ? g_press0_now : g_press1_now; }

void fxh_log_num(const char *text, uint64_t value) {
    size_t used = strlen(g_log_buf);
    snprintf(g_log_buf + used, sizeof(g_log_buf) - used, "%s%llu\n",
             text, (unsigned long long)value);
}

void fxh_log_save(void) { ++g_log_saved; }

static void test_first_boot_default_off(void) {
    reset_env();
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_cfg_seen.place == FXH_PLACE_ASSIST);
    assert(g_cfg_seen.rows == 3u);
    assert(g_cfg_seen.status_rows == (1u << 2));
    assert(g_log_saved == 1 && g_rows_shown == 1);
    assert(g_call_count == 2u); /* boot apply {OFF, OFF} + stop restore {OFF, OFF} */
    assert(g_calls[0].photo == GRID_OFF && g_calls[0].video == GRID_OFF);
    assert(g_calls[1].photo == GRID_OFF && g_calls[1].video == GRID_OFF);
    assert(g_save_cfg_count == 0);
    assert(strcmp(g_rows[0], "拍照参考线: 机身默认") == 0);
    assert(strcmp(g_rows[1], "视频参考线: 机身默认") == 0);
    assert(strcmp(g_rows[2], "状态: 使用机身默认") == 0);
    assert(strstr(g_log_buf, "port 1\n") != NULL);
    assert(strstr(g_log_buf, "reason 0\n") != NULL);
}

static void test_independent_cycle_wrap_and_stop_restore(void) {
    reset_env();
    g_sleep_limit = 4u;
    g_press_total = 4u;
    /* Step 0: photo -> 1 (3x3, '0') */
    g_press0_seq[0] = 1u; g_press1_seq[0] = 0u;
    /* Step 1: video -> 3 (2.35:1, '2') */
    g_press0_seq[1] = 0u; g_press1_seq[1] = 3u;
    /* Step 2: photo +9 wraps 1+9=10 -> 0 (机身默认, '_') */
    g_press0_seq[2] = 9u; g_press1_seq[2] = 0u;
    /* Step 3: video +7 wraps 3+7=10 -> 0 (机身默认, '_') */
    g_press0_seq[3] = 0u; g_press1_seq[3] = 7u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_save_cfg_count == 4);
    assert(g_call_count == 6u);
    assert(g_calls[1].photo == 0u && g_calls[1].video == GRID_OFF);
    assert(g_calls[2].photo == 0u && g_calls[2].video == 2u);
    assert(g_calls[3].photo == GRID_OFF && g_calls[3].video == 2u);
    assert(g_calls[4].photo == GRID_OFF && g_calls[4].video == GRID_OFF);
    assert(g_calls[5].photo == GRID_OFF && g_calls[5].video == GRID_OFF);
    assert(strcmp(g_cfg_data, "__\r\n") == 0);
}

static void test_boot_recovery_and_stop_keeps_cfg(void) {
    reset_env();
    g_has_cfg = 1;
    memcpy(g_cfg_data, "25\r\n", 4u);
    g_cfg_len = 4u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_call_count == 2u);
    assert(g_calls[0].photo == 2u && g_calls[0].video == 5u);
    assert(g_calls[1].photo == GRID_OFF && g_calls[1].video == GRID_OFF);
    assert(g_save_cfg_count == 0);
    assert(strcmp(g_cfg_data, "25\r\n") == 0);
    assert(strcmp(g_rows[0], "拍照参考线: 2.35:1") == 0);
    assert(strcmp(g_rows[1], "视频参考线: 4:3") == 0);
    assert(strcmp(g_rows[2], "状态: 已生效 (仅内存)") == 0);
}

static void test_malformed_cfg_falls_back_off(void) {
    reset_env();
    g_has_cfg = 1;
    memcpy(g_cfg_data, "9z\r\n", 4u);
    g_cfg_len = 4u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_calls[0].photo == GRID_OFF && g_calls[0].video == GRID_OFF);
    assert(strcmp(g_rows[2], "状态: 使用机身默认") == 0);
}

static void test_set_failure_queries_status_reason(void) {
    reset_env();
    g_fail_set = 1;
    g_fail_reason = GRID_TAKEN;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_status_calls >= 1u);
    assert(strcmp(g_rows[2], "状态: 已被占用, 未安装") == 0);

    reset_env();
    g_fail_set = 1;
    g_fail_reason = GRID_FAILED;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_status_calls >= 1u);
    assert(strcmp(g_rows[2], "状态: 安装失败") == 0);
}

static void test_missing_service_reports_port_required(void) {
    reset_env();
    g_open_ok = 0;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_call_count == 0u);
    assert(strcmp(g_rows[2], "状态: 需要新版 Port") == 0);
}

int main(void) {
    test_first_boot_default_off();
    test_independent_cycle_wrap_and_stop_restore();
    test_boot_recovery_and_stop_keeps_cfg();
    test_malformed_cfg_falls_back_off();
    test_set_failure_queries_status_reason();
    test_missing_service_reports_port_required();
    printf("GRID_UNLOCK HOST TESTS PASS\n");
    return 0;
}
"""


class GridUnlockHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "grid_unlock")
        self.assertIn("service:camera.display.grid", manifest["requires"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/grid_unlock/plugin.json",
                "plugins/grid_unlock/src/module.c",
                "plugins/grid_unlock/README.md",
            ])
        )

    def test_port_grid_abi_matches_fenestra(self) -> None:
        local_hdr = (PLUGIN_DIR / "include/port_grid.h").read_text(encoding="utf-8")
        fenestra_hdr = REPO_ROOT.parent / "M6GA-Fenestra/src/platform/z63_c201/module_services/port_abi/port_grid.h"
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
            exe = tdir / "grid_unlock_test"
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
            self.assertIn("GRID_UNLOCK HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
