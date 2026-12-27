"""Host unit tests for the portable hlrange plugin."""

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
#define FX_EMPTY 12
#define FX_CAPABILITY 12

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
uint32_t fxh_ms(void);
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
char *fxh_put(char *o, const char *s);
char *fxh_num(char *o, uint64_t v);
#endif
"""

HOST_DRIVER_C = r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "module.c"

static int g_has_cfg, g_open_ok, g_fail_set, g_fail_save, g_sleeps, g_sleep_limit;
static uint32_t g_fail_reason, g_press[ROWS], g_now_ms;
static uint32_t g_seq_row, g_seq_count;
static char g_cfg[16], g_rows[ROWS][128];
static int32_t g_last_extra;
static FxhConfig g_cfg_seen;
static FxServiceReply g_reply;

static void reset_env(void) {
    memset(g_cfg, 0, sizeof(g_cfg));
    memset(g_rows, 0, sizeof(g_rows));
    memset(g_press, 0, sizeof(g_press));
    memset(&g_cfg_seen, 0, sizeof(g_cfg_seen));
    memset(&g_reply, 0, sizeof(g_reply));
    port = 0u;
    now = (HighlightStatus){.reason = HIGHLIGHT_FAILED};
    g_has_cfg = 0; g_open_ok = 1; g_fail_set = g_fail_save = 0;
    g_fail_reason = HIGHLIGHT_READY;
    g_sleeps = 0; g_sleep_limit = 0; g_now_ms = 1000u;
    g_seq_row = 0u; g_seq_count = 0u;
    g_last_extra = 0;
}

int fxh_entry(const FxModuleServices *base, const FxhConfig *config) {
    (void)base;
    g_cfg_seen = *config;
    config->body();
    return 0;
}
int fxh_stopping(void) { return g_sleeps >= g_sleep_limit; }
void fxh_sleep(uint32_t ms) {
    g_now_ms += ms;
    if (g_sleeps == 0 && g_seq_count > 0u) g_press[g_seq_row] += g_seq_count;
    ++g_sleeps;
}
uint32_t fxh_ms(void) { return g_now_ms; }
int fxh_wait_ui(uint32_t max_ms) { (void)max_ms; return 1; }
FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding) {
    if (strcmp(name, "z63.menu") == 0 && version == 1u) { *binding = 13u; return FX_OK; }
    assert(strcmp(name, HIGHLIGHT_NAME) == 0 && version == HIGHLIGHT_VERSION);
    if (!g_open_ok) { *binding = 0u; return FX_CAPABILITY; }
    *binding = 7u;
    return FX_OK;
}
FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data,
                  uint32_t bytes, const FxServiceReply **reply) {
    if (binding == 13u) {
        memset(&g_reply, 0, sizeof(g_reply));
        if (operation == FX_Z63_M3_CMD(FX_Z63_MENU3_VALUE_SLIDER)) {
            static uint32_t next_h = 0x50u;
            uint32_t h = next_h++;
            memcpy(g_reply.data, &h, 4u);
            g_reply.bytes = 4u;
            if (reply) *reply = &g_reply;
            return FX_OK;
        }
        if (operation == FX_Z63_M3_CMD(FX_Z63_MENU3_SET_VALUE) ||
            operation == FX_Z63_M3_CMD(FX_Z63_MENU3_UNREGISTER)) {
            if (reply) *reply = &g_reply;
            return FX_OK;
        }
        g_reply.result = FX_EMPTY;
        if (reply) *reply = &g_reply;
        return FX_EMPTY;
    }
    assert(binding == 7u);
    memset(&g_reply, 0, sizeof(g_reply));
    if (operation == HIGHLIGHT_SET) {
        HighlightSet q;
        assert(bytes == sizeof(q));
        memcpy(&q, data, sizeof(q));
        g_last_extra = q.extra;
        if (g_fail_set) { g_reply.result = FX_STATE; *reply = &g_reply; return FX_STATE; }
        HighlightStatus st = {.extra = q.extra, .extra_max = 12, .total_max = 18,
                              .total = q.extra, .updates = 1u,
                              .photo = HIGHLIGHT_YES, .video = HIGHLIGHT_NO, .reason = HIGHLIGHT_READY};
        memcpy(g_reply.data, &st, sizeof(st));
        g_reply.bytes = (uint32_t)sizeof(st);
        *reply = &g_reply;
        return FX_OK;
    }
    if (operation == HIGHLIGHT_STATUS) {
        HighlightStatus st = {.reason = g_fail_reason};
        memcpy(g_reply.data, &st, sizeof(st));
        g_reply.bytes = (uint32_t)sizeof(st);
        *reply = &g_reply;
        return FX_OK;
    }
    return FX_ARGUMENT;
}
int fxh_load(const char *path, void *buf, uint32_t cap) {
    assert(strcmp(path, "HLRANGE.CFG") == 0);
    if (!g_has_cfg) return -1;
    uint32_t n = (uint32_t)strlen(g_cfg);
    if (n > cap) n = cap;
    memcpy(buf, g_cfg, n);
    return (int)n;
}
int fxh_save(const char *path, const void *buf, uint32_t len) {
    assert(strcmp(path, "HLRANGE.CFG") == 0 && len < sizeof(g_cfg));
    if (g_fail_save) return -1;
    memcpy(g_cfg, buf, len);
    g_cfg[len] = '\0';
    g_has_cfg = 1;
    return 0;
}
void fxh_row(uint32_t row, const char *utf8) { snprintf(g_rows[row], sizeof(g_rows[row]), "%s", utf8); }
int fxh_rows_show(void) { return 1; }
uint32_t fxh_presses(uint32_t row) { return g_press[row]; }
int fxh_gate_enabled(void) { return 1; }
void fxh_log_num(const char *text, uint64_t value) { (void)text; (void)value; }
void fxh_log_save(void) {}
char *fxh_put(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }
char *fxh_num(char *o, uint64_t v) {
    char t[24]; uint32_t n = 0;
    do { t[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) *o++ = t[--n];
    *o = 0; return o;
}

int main(void) {
    FxModuleServices base = {1u};

    reset_env();
    assert(fenestra_module_entry(&base) == 0);
    assert(g_cfg_seen.place == 0u);
    assert(g_cfg_seen.no_menu2_page == 1u);
    assert(g_cfg_seen.gate_place == FXH_PLACE_PHOTO);
    assert(g_last_extra == 0);
    assert(strcmp(g_rows[ROW_EXTRA], "状态: 额外 0 (原厂)") == 0);

    reset_env();
    g_has_cfg = 1; strcpy(g_cfg, "-04\r\n");
    assert(fenestra_module_entry(&base) == 0);
    assert(g_last_extra == -4);
    assert(strcmp(g_rows[ROW_EXTRA], "状态: 额外 -2/3 EV") == 0);

    /* clamp to +2 EV (+12 sixths) */
    reset_env();
    g_sleep_limit = 2; g_seq_row = ROW_MORE; g_seq_count = 10u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_last_extra == 12);
    assert(strcmp(g_cfg, "+12\r\n") == 0);
    strcpy(g_cfg, "+02"); assert(load() == 2);
    strcpy(g_cfg, "-12\n"); assert(load() == -12);
    strcpy(g_cfg, "+120"); assert(load() == 0);
    strcpy(g_cfg, "-04\r\nextra"); assert(load() == 0);

    reset_env();
    g_fail_save = 1;
    g_sleep_limit = 2; g_seq_row = ROW_MORE; g_seq_count = 1u;
    assert(fenestra_module_entry(&base) == 0);
    assert(g_last_extra == 2 && !g_has_cfg);
    assert(strstr(g_rows[ROW_STATE], "未保存"));

    /* taken & missing service */
    reset_env();
    g_fail_set = 1; g_fail_reason = HIGHLIGHT_TAKEN;
    g_has_cfg = 1; strcpy(g_cfg, "+04\r\n");
    g_sleep_limit = 2; g_seq_row = ROW_MORE; g_seq_count = 1u;
    assert(fenestra_module_entry(&base) == 0);
    assert(strcmp(g_rows[ROW_STATE], "状态: 已被占用, 未安装") == 0);
    assert(strcmp(g_cfg, "+04\r\n") == 0);
    assert(strcmp(g_rows[ROW_EXTRA], "状态: 额外 0 (原厂)") == 0);

    reset_env();
    g_open_ok = 0;
    g_sleep_limit = 2; g_seq_row = ROW_LESS; g_seq_count = 1u;
    assert(fenestra_module_entry(&base) == 0);
    assert(strcmp(g_rows[ROW_STATE], "状态: 需要新版 Port") == 0);
    assert(!g_has_cfg);

    printf("HLRANGE HOST TESTS PASS\n");
    return 0;
}
"""


class HlrangeHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "hlrange")
        self.assertIn("service:camera.exposure.highlight", manifest["requires"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/hlrange/plugin.json",
                "plugins/hlrange/src/module.c",
                "plugins/hlrange/README.md",
            ])
        )

    def test_port_abi_matches_sdk(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir:
            self.skipTest("FENESTRA_SDK_DIR not set")
        sdk_hdr = Path(sdk_dir) / "src/platform/z63_c201/module_services/port_abi/port_highlight_metering.h"
        if not sdk_hdr.is_file():
            self.skipTest(f"missing {sdk_hdr}")
        self.assertEqual(
            (PLUGIN_DIR / "include/port_highlight_metering.h").read_text(encoding="utf-8"),
            sdk_hdr.read_text(encoding="utf-8"),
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
            exe = tdir / "hlrange_test.exe"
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
            self.assertIn("HLRANGE HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
