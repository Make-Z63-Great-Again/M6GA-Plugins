"""Host unit tests for the portable grid_unlock plugin."""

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
    const char *help_zh, *help_en;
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
void fxh_toggle(int enabled);
void fxh_row(uint32_t row, const char *utf8);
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
static int g_reject_unlock;
static int g_fail_unlock;
static uint32_t g_fail_reason;
static GridUnlock g_calls[32];
static uint32_t g_call_count;
static uint32_t g_status_calls;
static uint32_t g_cur_photo;
static uint32_t g_cur_video;
static uint32_t g_cur_reason;
static uint32_t g_cur_unlocked;
static uint32_t g_press_seq[16];
static uint32_t g_press_idx;
static uint32_t g_press_total;
static uint32_t g_press_now;
static uint32_t g_sleep_count;
static uint32_t g_sleep_limit;
static uint32_t g_inject_at_sleep;
static uint32_t g_inject_photo;
static uint32_t g_inject_video;
static int g_toggle;
static char g_rows[2][128];
static char g_log_buf[256];
static FxhConfig g_cfg_seen;
static FxServiceReply g_reply;

static void reset_env(void) {
    memset(g_cfg_data, 0, sizeof(g_cfg_data));
    memset(g_calls, 0, sizeof(g_calls));
    memset(g_press_seq, 0, sizeof(g_press_seq));
    g_toggle = -1;
    memset(g_rows, 0, sizeof(g_rows));
    memset(g_log_buf, 0, sizeof(g_log_buf));
    memset(&g_cfg_seen, 0, sizeof(g_cfg_seen));
    memset(&g_reply, 0, sizeof(g_reply));
    port = 0u;
    now.photo = GRID_OFF;
    now.video = GRID_OFF;
    now.reason = GRID_FAILED;
    now.unlocked = 0u;
    unsupported_port = 0;
    g_has_cfg = 0;
    g_cfg_len = 0u;
    g_save_cfg_count = 0;
    g_log_saved = 0;
    g_rows_shown = 0;
    g_open_ok = 1;
    g_reject_unlock = 0;
    g_fail_unlock = 0;
    g_fail_reason = GRID_READY;
    g_call_count = 0u;
    g_status_calls = 0u;
    g_cur_photo = 0u;
    g_cur_video = 0u;
    g_cur_reason = GRID_READY;
    g_cur_unlocked = 0u;
    g_press_idx = 0u;
    g_press_total = 0u;
    g_press_now = 0u;
    g_sleep_count = 0u;
    g_sleep_limit = 0u;
    g_inject_at_sleep = 0u;
    g_inject_photo = GRID_OFF;
    g_inject_video = GRID_OFF;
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
    if (g_inject_at_sleep && g_sleep_count == g_inject_at_sleep) {
        g_cur_photo = g_inject_photo;
        g_cur_video = g_inject_video;
    }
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
    if (operation == GRID_SET_UNLOCK) {
        assert(bytes == sizeof(GridUnlock));
        GridUnlock q;
        memcpy(&q, data, sizeof(q));
        if (g_call_count < 32u) g_calls[g_call_count++] = q;
        if (g_reject_unlock) {
            g_reply.result = FX_ARGUMENT;
            if (reply) *reply = &g_reply;
            return FX_ARGUMENT;
        }
        if (g_fail_unlock) {
            g_cur_reason = g_fail_reason;
            g_reply.result = FX_STATE;
            if (reply) *reply = &g_reply;
            return FX_STATE;
        }
        g_cur_unlocked = q.enable ? 1u : 0u;
        if (!q.enable) {
            g_cur_photo = GRID_OFF;
            g_cur_video = GRID_OFF;
        } else {
            g_cur_photo = q.photo < GRID_COUNT ? q.photo : 0u;
            g_cur_video = q.video < GRID_COUNT ? q.video : 1u;
        }
        g_cur_reason = GRID_READY;
        GridStatus st = {g_cur_photo, g_cur_video, g_cur_reason, g_cur_unlocked};
        memcpy(g_reply.data, &st, sizeof(st));
        g_reply.bytes = (uint32_t)sizeof(st);
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    if (operation == GRID_STATUS) {
        assert(bytes == 0u);
        ++g_status_calls;
        GridStatus st = {g_cur_photo, g_cur_video, g_cur_reason, g_cur_unlocked};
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

void fxh_toggle(int enabled) { g_toggle = enabled; }
void fxh_row(uint32_t row, const char *utf8) {
    assert(row < 2u);
    snprintf(g_rows[row], sizeof(g_rows[row]), "%s", utf8);
}

int fxh_rows_show(void) { ++g_rows_shown; return 1; }
uint32_t fxh_presses(uint32_t row) { assert(row == 0u); return g_press_now; }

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
    assert(g_cfg_seen.rows == 2u);
    assert(g_cfg_seen.status_rows == (1u << 1));
    assert(g_log_saved == 1 && g_rows_shown == 1);
    assert(g_call_count == 2u); /* boot off + stop off */
    assert(g_calls[0].enable == 0u && g_calls[1].enable == 0u);
    assert(g_save_cfg_count == 0);
    assert(g_toggle == 0);
    assert(strcmp(g_rows[1], "状态: 已关闭 (机身默认)") == 0);
}

static void test_toggle_on_auto_memory_and_stop_restore(void) {
    reset_env();
    g_sleep_limit = 7u;
    g_press_total = 1u;
    g_press_seq[0] = 1u; /* toggle ON */
    g_inject_at_sleep = 3u;
    g_inject_photo = 2u; /* 2.35:1 picked in Nikon d16 */
    g_inject_video = 4u; /* 5:4 picked in Nikon g17 */
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_calls[0].enable == 0u);
    assert(g_calls[1].enable == 1u);
    assert(g_calls[2].enable == 0u); /* stop restore */
    assert(g_status_calls >= 1u);
    assert(g_save_cfg_count == 2); /* once on toggle, once on d16/g17 change */
    assert(strcmp(g_cfg_data, "1 2 4\r\n") == 0);
    assert(g_toggle == 1);
    assert(strcmp(g_rows[1], "状态: d16/g17 已解锁") == 0);
}

static void test_switch_before_poll_then_disable_and_reenable(void) {
    reset_env();
    g_has_cfg = 1;
    memcpy(g_cfg_data, "1 2 2\r\n", 7u);
    g_cfg_len = 7u;
    g_inject_at_sleep = 1u;
    g_inject_photo = 1u; /* 4x4 */
    g_inject_video = 7u; /* 16:9 */
    g_press_total = 3u;
    g_sleep_limit = 4u; /* leave one tick before STOP so the re-enable press is handled while active */
    g_press_seq[1] = g_press_seq[2] = 1u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_call_count == 4u && !g_calls[1].enable && g_calls[2].enable && !g_calls[3].enable);
    assert(g_calls[1].photo == GRID_OFF && g_calls[1].video == GRID_OFF);
    assert(g_calls[2].photo == 1u && g_calls[2].video == 7u);
    assert(strcmp(g_cfg_data, "1 1 7\r\n") == 0 && g_save_cfg_count == 2);
}

static void test_boot_recovery_and_stop_keeps_cfg(void) {
    reset_env();
    g_has_cfg = 1;
    memcpy(g_cfg_data, "1 5 7\r\n", 7u);
    g_cfg_len = 7u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_call_count == 2u);
    assert(g_calls[0].enable == 1u && g_calls[0].photo == 5u && g_calls[0].video == 7u);
    assert(g_calls[1].enable == 0u);
    assert(g_save_cfg_count == 0);
    assert(strcmp(g_cfg_data, "1 5 7\r\n") == 0);
    assert(g_toggle == 1);
    assert(strcmp(g_rows[1], "状态: d16/g17 已解锁") == 0);
}

static void test_legacy_cfg_and_malformed_cfg(void) {
    reset_env();
    g_has_cfg = 1;
    memcpy(g_cfg_data, "2_\r\n", 4u);
    g_cfg_len = 4u;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_calls[0].enable == 1u && g_calls[0].photo == 2u && g_calls[0].video == GRID_OFF);

    reset_env();
    g_has_cfg = 1;
    memcpy(g_cfg_data, "BAD", 3u);
    g_cfg_len = 3u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_calls[0].enable == 0u);
}

static void test_taken_failed_and_old_port_fallback(void) {
    reset_env();
    g_fail_unlock = 1;
    g_fail_reason = GRID_TAKEN;
    FxModuleServices base = {1u};
    assert(fenestra_module_entry(&base) == 0);
    assert(g_status_calls >= 1u);
    assert(strcmp(g_rows[1], "状态: 已被占用, 未安装") == 0);

    reset_env();
    g_fail_unlock = 1;
    g_fail_reason = GRID_FAILED;
    assert(fenestra_module_entry(&base) == 0);
    assert(strcmp(g_rows[1], "状态: 安装失败") == 0);

    reset_env();
    g_reject_unlock = 1;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_call_count == 1u); /* does not retry GRID_SET_UNLOCK on stop */
    assert(strcmp(g_rows[1], "状态: 需要新版 Port") == 0);

    reset_env();
    g_open_ok = 0;
    assert(fenestra_module_entry(&base) == 0);
    assert(strcmp(g_rows[1], "状态: 需要新版 Port") == 0);
}

int main(void) {
    test_first_boot_default_off();
    test_toggle_on_auto_memory_and_stop_restore();
    test_switch_before_poll_then_disable_and_reenable();
    test_boot_recovery_and_stop_keeps_cfg();
    test_legacy_cfg_and_malformed_cfg();
    test_taken_failed_and_old_port_fallback();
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
        self.assertEqual(manifest["menu"]["id"], "grid_unlock.gate")
        self.assertEqual(manifest["menu"]["place"], "cat_assist")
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
        fenestra_hdr = Path(os.environ.get("FENESTRA_SDK_DIR") or REPO_ROOT.parent / "M6GA-Fenestra") / "src/platform/z63_c201/module_services/port_abi/port_grid.h"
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
