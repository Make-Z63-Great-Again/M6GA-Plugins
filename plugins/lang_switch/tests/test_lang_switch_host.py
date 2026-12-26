"""Host unit tests for the portable lang_switch plugin."""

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
#define FX_CAPABILITY 3

typedef struct {
    uint32_t result;
    uint32_t bytes;
    uint8_t data[1024];
} FxServiceReply;

typedef struct {
    uint32_t abi;
} FxModuleServices;

#define FXH_PLACE_SYSTEM 4u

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
static int g_save_fail;
static int g_log_saved;
static int g_rows_shown;
static int g_open_ok;
static int g_fail_set;
static int g_reject_custom;
static uint32_t g_fail_set_reason;
static uint32_t g_calls_set[16];
static uint32_t g_set_count;
static uint32_t g_custom_calls;
static uint32_t g_last_custom_prop;
static uint32_t g_last_custom_locale;
static int g_restore_count;
static uint32_t g_status_calls;
static uint32_t g_cur_preset;
static uint32_t g_cur_reason;
static uint32_t g_cur_unlocked;
static uint32_t g_cur_prop;
static uint32_t g_cur_locale;
static uint32_t g_press_seq[16];
static uint32_t g_press_idx;
static uint32_t g_press_total;
static uint32_t g_press_now;
static uint32_t g_sleep_count;
static uint32_t g_sleep_limit;
static uint32_t g_inject_at_sleep;
static int g_inject_unlocked;
static uint32_t g_inject_prop;
static uint32_t g_inject_locale;
static int g_stop_now;
static int g_toggle;
static char g_rows[2][128];
static FxServiceReply g_reply;
static const FxhConfig *g_last_cfg;

static void reset_env(void) {
    port = 0u;
    now = (LanguageStatus){LANG_PRESET_OFF, 0u, LANG_FAILED, 0u, 0u, 0u};
    g_has_cfg = 0;
    memset(g_cfg_data, 0, sizeof(g_cfg_data));
    g_cfg_len = 0u;
    g_save_cfg_count = 0;
    g_save_fail = 0;
    g_log_saved = 0;
    g_rows_shown = 0;
    g_open_ok = 1;
    g_fail_set = 0;
    g_reject_custom = 0;
    g_fail_set_reason = LANG_READY;
    memset(g_calls_set, 0, sizeof(g_calls_set));
    g_set_count = 0u;
    g_custom_calls = 0u;
    g_last_custom_prop = 0u;
    g_last_custom_locale = 0u;
    g_restore_count = 0;
    g_status_calls = 0u;
    g_cur_preset = LANG_PRESET_OFF;
    g_cur_reason = LANG_READY;
    g_cur_unlocked = 0u;
    g_cur_prop = 0x1au;
    g_cur_locale = 8u;
    memset(g_press_seq, 0, sizeof(g_press_seq));
    g_press_idx = 0u;
    g_press_total = 0u;
    g_press_now = 0u;
    g_sleep_count = 0u;
    g_sleep_limit = 0u;
    g_inject_at_sleep = 0u;
    g_inject_unlocked = -1;
    g_inject_prop = 0u;
    g_inject_locale = 0u;
    g_stop_now = 0;
    g_toggle = -1;
    memset(g_rows, 0, sizeof(g_rows));
    memset(&g_reply, 0, sizeof(g_reply));
    g_last_cfg = NULL;
}

int fxh_entry(const FxModuleServices *base, const FxhConfig *config) {
    (void)base;
    g_last_cfg = config;
    config->body();
    return 0;
}
int fxh_stopping(void) { return g_stop_now; }
void fxh_sleep(uint32_t ms) {
    if (ms == 0u) return;
    ++g_sleep_count;
    if (g_inject_at_sleep && g_sleep_count == g_inject_at_sleep) {
        if (g_inject_unlocked >= 0) g_cur_unlocked = (uint32_t)g_inject_unlocked;
        g_cur_prop = g_inject_prop;
        g_cur_locale = g_inject_locale;
    }
    if (g_press_idx < g_press_total) {
        g_press_now = g_press_seq[g_press_idx++];
    } else if (g_sleep_count >= g_sleep_limit) {
        g_stop_now = 1;
    }
}
int fxh_wait_ui(uint32_t max_ms) { (void)max_ms; return 1; }
FxResult fxh_open_service(const char *name, uint32_t version, uint64_t *binding) {
    assert(strcmp(name, LANGUAGE_NAME) == 0);
    assert(version == LANGUAGE_VERSION);
    if (!g_open_ok) { *binding = 0u; return FX_CAPABILITY; }
    *binding = 42u;
    return FX_OK;
}
FxResult fxh_call(uint64_t binding, uint32_t operation, const void *data,
                  uint32_t bytes, const FxServiceReply **reply) {
    assert(binding == 42u);
    memset(&g_reply, 0, sizeof(g_reply));
    if (operation == LANG_SET) {
        assert(bytes == sizeof(LanguageSet));
        LanguageSet set;
        memcpy(&set, data, sizeof(set));
        if (g_set_count < 16u) g_calls_set[g_set_count++] = set.preset;
        if (g_fail_set) {
            g_cur_reason = g_fail_set_reason;
            g_reply.result = FX_STATE;
            g_reply.bytes = 0u;
            if (reply) *reply = &g_reply;
            return FX_STATE;
        }
        g_cur_preset = set.preset;
        g_cur_reason = LANG_READY;
        g_cur_unlocked = set.preset != LANG_PRESET_OFF ? 1u : 0u;
        LanguageStatus st = {g_cur_preset, g_cur_unlocked, g_cur_reason, g_cur_prop, g_cur_locale, 0u};
        memcpy(g_reply.data, &st, sizeof(st));
        g_reply.bytes = (uint32_t)sizeof(st);
        g_reply.result = FX_OK;
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    if (operation == LANG_SET_CUSTOM) {
        assert(bytes == sizeof(LanguageCustom));
        ++g_custom_calls;
        if (g_reject_custom) {
            g_reply.result = FX_ARGUMENT;
            g_reply.bytes = 0u;
            if (reply) *reply = &g_reply;
            return FX_ARGUMENT;
        }
        if (g_fail_set) {
            g_cur_reason = g_fail_set_reason;
            g_reply.result = FX_STATE;
            g_reply.bytes = 0u;
            if (reply) *reply = &g_reply;
            return FX_STATE;
        }
        LanguageCustom c;
        memcpy(&c, data, sizeof(c));
        g_last_custom_prop = c.prop;
        g_last_custom_locale = c.locale;
        g_cur_prop = c.prop;
        g_cur_locale = c.locale;
        g_cur_preset = LANG_PRESET_CUSTOM;
        g_cur_unlocked = 1u;
        g_cur_reason = LANG_READY;
        LanguageStatus st = {g_cur_preset, g_cur_unlocked, g_cur_reason, g_cur_prop, g_cur_locale, 0u};
        memcpy(g_reply.data, &st, sizeof(st));
        g_reply.bytes = (uint32_t)sizeof(st);
        g_reply.result = FX_OK;
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    if (operation == LANG_STATUS) {
        ++g_status_calls;
        LanguageStatus st = {g_cur_preset, g_cur_unlocked, g_cur_reason, g_cur_prop, g_cur_locale, 0u};
        memcpy(g_reply.data, &st, sizeof(st));
        g_reply.bytes = (uint32_t)sizeof(st);
        g_reply.result = FX_OK;
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    if (operation == LANG_RESTORE) {
        ++g_restore_count;
        g_cur_preset = LANG_PRESET_OFF;
        g_cur_unlocked = 0u;
        LanguageStatus st = {LANG_PRESET_OFF, 0u, LANG_READY, g_cur_prop, g_cur_locale, 0u};
        memcpy(g_reply.data, &st, sizeof(st));
        g_reply.bytes = (uint32_t)sizeof(st);
        g_reply.result = FX_OK;
        if (reply) *reply = &g_reply;
        return FX_OK;
    }
    return FX_STATE;
}
int fxh_load(const char *path, void *buf, uint32_t cap) {
    assert(strcmp(path, "LANG.CFG") == 0);
    if (!g_has_cfg) return -1;
    uint32_t n = g_cfg_len < cap ? g_cfg_len : cap;
    memcpy(buf, g_cfg_data, n);
    return (int)n;
}
int fxh_save(const char *path, const void *buf, uint32_t len) {
    assert(strcmp(path, "LANG.CFG") == 0);
    if (g_save_fail) return -1;
    assert(len < sizeof(g_cfg_data));
    memset(g_cfg_data, 0, sizeof(g_cfg_data));
    memcpy(g_cfg_data, buf, len);
    g_cfg_len = len;
    g_has_cfg = 1;
    ++g_save_cfg_count;
    return 0;
}
void fxh_toggle(int enabled) { g_toggle = enabled; }
void fxh_row(uint32_t row, const char *utf8) {
    assert(row < 2u);
    strncpy(g_rows[row], utf8, sizeof(g_rows[row]) - 1u);
    g_rows[row][sizeof(g_rows[row]) - 1u] = '\0';
}
int fxh_rows_show(void) { ++g_rows_shown; return 1; }
uint32_t fxh_presses(uint32_t row) { assert(row == 0u); return g_press_now; }
void fxh_log_num(const char *text, uint64_t value) { (void)text; (void)value; }
void fxh_log_save(void) { ++g_log_saved; }

static void test_default_off_and_restore(void) {
    reset_env();
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(g_last_cfg && strcmp(g_last_cfg->id, "lang_switch") == 0);
    assert(g_last_cfg->rows == 2u && g_last_cfg->status_rows == 2u);
    assert(g_set_count == 0u);
    assert(g_log_saved == 1 && g_rows_shown == 1);
    assert(g_toggle == 0);
    assert(strcmp(g_rows[1], "状态: 已关闭 (机身默认)") == 0);
    assert(g_restore_count == 2);
}

static void test_toggle_on_off_and_unlock_only(void) {
    reset_env();
    g_press_seq[0] = 1u;
    g_press_seq[1] = 2u;
    g_press_total = 2u;
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(g_set_count == 1u && g_calls_set[0] == LANG_PRESET_UNLOCK_ONLY);
    assert(g_save_cfg_count == 2);
    assert(strcmp(g_cfg_data, "0\r\n") == 0);
    assert(g_toggle == 0);
    assert(strcmp(g_rows[1], "状态: 已关闭 (机身默认)") == 0);
    assert(g_restore_count == 3);
}

static void test_saved_legacy_preset_preserved_on_toggle(void) {
    reset_env();
    g_has_cfg = 1;
    strcpy(g_cfg_data, "2\r\n");
    g_cfg_len = 3u;
    g_press_seq[0] = 1u;
    g_press_seq[1] = 2u;
    g_press_total = 2u;
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(g_set_count == 2u);
    assert(g_calls_set[0] == LANG_PRESET_ZHCN);
    assert(g_calls_set[1] == LANG_PRESET_ZHCN);
    assert(g_save_cfg_count == 2);
    assert(strcmp(g_cfg_data, "2\r\n") == 0);
    assert(g_toggle == 1);
    assert(strcmp(g_rows[1], "状态: 36种语言已解锁") == 0);
    assert(g_restore_count == 2);
}

static void test_lang_taken_queries_status_reason(void) {
    reset_env();
    g_has_cfg = 1;
    strcpy(g_cfg_data, "1\r\n");
    g_cfg_len = 3u;
    g_fail_set = 1;
    g_fail_set_reason = LANG_TAKEN;
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(g_status_calls == 1u);
    assert(strcmp(g_rows[1], "状态: 已被占用, 未安装") == 0);
    assert(g_restore_count == 1);
}

static void test_missing_service_message(void) {
    reset_env();
    g_open_ok = 0;
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(g_set_count == 0u);
    assert(strcmp(g_rows[1], "状态: 需要新版 Port") == 0);
    assert(g_restore_count == 0);
}

static void test_manual_selection_detected_and_saved(void) {
    reset_env();
    g_has_cfg = 1;
    strcpy(g_cfg_data, "1\r\n");
    g_cfg_len = 3u;
    g_inject_at_sleep = 3u;
    g_inject_unlocked = 1;
    g_inject_prop = 0x08u;
    g_inject_locale = 3u;
    g_sleep_limit = 6u;
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(g_save_cfg_count == 1);
    assert(strcmp(g_cfg_data, "1 08 3\r\n") == 0);
    assert(g_toggle == 1);
    assert(strcmp(g_rows[1], "状态: 36种语言 (已记忆)") == 0);
    assert(g_restore_count == 1);
}

static void test_restore_custom_from_cfg(void) {
    reset_env();
    g_has_cfg = 1;
    strcpy(g_cfg_data, "1 08 3\r\n");
    g_cfg_len = 8u;
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(g_custom_calls == 1u);
    assert(g_last_custom_prop == 0x08u && g_last_custom_locale == 3u);
    assert(g_toggle == 1);
    assert(strcmp(g_rows[1], "状态: 36种语言 (已记忆)") == 0);
    assert(g_restore_count == 1);
}

static void test_unlocked_zero_does_not_overwrite_cfg(void) {
    reset_env();
    g_has_cfg = 1;
    strcpy(g_cfg_data, "1 08 3\r\n");
    g_cfg_len = 8u;
    g_inject_at_sleep = 2u;
    g_inject_unlocked = 0;
    g_inject_prop = 0x1du;
    g_inject_locale = 0u;
    g_sleep_limit = 6u;
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(g_save_cfg_count == 0);
    assert(strcmp(g_cfg_data, "1 08 3\r\n") == 0);
}

static void test_custom_fallback_on_older_port(void) {
    reset_env();
    g_has_cfg = 1;
    strcpy(g_cfg_data, "1 08 3\r\n");
    g_cfg_len = 8u;
    g_reject_custom = 1;
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(g_custom_calls == 1u);
    assert(g_set_count == 1u && g_calls_set[0] == LANG_PRESET_UNLOCK_ONLY);
    assert(g_toggle == 1);
    assert(strcmp(g_rows[1], "状态: 36种语言已解锁") == 0);
}

static void test_toggle_off_preserves_custom_cfg(void) {
    reset_env();
    g_has_cfg = 1;
    strcpy(g_cfg_data, "1 08 3\r\n");
    g_cfg_len = 8u;
    g_press_seq[0] = 1u;
    g_press_total = 1u;
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(g_custom_calls == 1u);
    assert(g_save_cfg_count == 1);
    assert(strcmp(g_cfg_data, "0 08 3\r\n") == 0);
    assert(g_toggle == 0);
    assert(strcmp(g_rows[1], "状态: 已关闭 (机身默认)") == 0);
    assert(g_restore_count == 2);
}

static void test_failed_apply_preserves_manual_selection(void) {
    reset_env();
    g_has_cfg = 1;
    strcpy(g_cfg_data, "1 08 3\r\n");
    g_cfg_len = 8u;
    g_fail_set = 1;
    g_fail_set_reason = LANG_TAKEN;
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(strcmp(g_rows[1], "状态: 已被占用, 未安装") == 0);
    assert(g_save_cfg_count == 0 && strcmp(g_cfg_data, "1 08 3\r\n") == 0);
}

static void test_manual_selection_save_fails(void) {
    reset_env();
    g_save_fail = 1;
    g_press_seq[0] = g_press_total = 1u;
    g_inject_at_sleep = 2u;
    g_inject_prop = 0x08u;
    g_inject_locale = 3u;
    g_sleep_limit = 7u;
    FxModuleServices svc = {1u};
    assert(fenestra_module_entry(&svc) == 0);
    assert(g_toggle == 1);
    assert(strcmp(g_rows[1], "状态: 已生效, 未保存") == 0);
}

int main(void) {
    test_default_off_and_restore();
    test_toggle_on_off_and_unlock_only();
    test_saved_legacy_preset_preserved_on_toggle();
    test_lang_taken_queries_status_reason();
    test_missing_service_message();
    test_manual_selection_detected_and_saved();
    test_restore_custom_from_cfg();
    test_unlocked_zero_does_not_overwrite_cfg();
    test_custom_fallback_on_older_port();
    test_toggle_off_preserves_custom_cfg();
    test_failed_apply_preserves_manual_selection();
    test_manual_selection_save_fails();
    puts("LANG_SWITCH_HOST_PASS");
    return 0;
}
"""


class LangSwitchHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp  # noqa: E402

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "lang_switch")
        self.assertEqual(manifest["menu"]["id"], "lang_switch.gate")
        self.assertEqual(manifest["menu"]["place"], "cat_system")
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertIn("service:camera.system.language", manifest["requires"])

    def test_port_language_abi_matches_fenestra(self) -> None:
        local_hdr = PLUGIN_DIR / "include" / "port_language.h"
        text = local_hdr.read_text(encoding="utf-8")
        for needle in (
            '#define LANGUAGE_NAME    "camera.system.language"',
            "#define LANGUAGE_VERSION 1u",
            "LANG_STATUS = 1u",
            "LANG_SET = 2u",
            "LANG_RESTORE = 3u",
            "LANG_SET_CUSTOM = 4u",
            "LANG_TAKEN = 1u",
            "LANG_PRESET_CUSTOM = 6u",
            "LANG_PRESET_OFF = 0xffu",
            "LanguageCustom",
        ):
            self.assertIn(needle, text)
        upstream_hdr = (
            Path(os.environ.get("FENESTRA_SDK_DIR") or (REPO_ROOT.parent / "M6GA-Fenestra"))
            / "src/platform/z63_c201/module_services/port_abi/port_language.h"
        )
        if upstream_hdr.is_file():
            self.assertEqual(text, upstream_hdr.read_text(encoding="utf-8"))

    def test_module_behavior_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("cc") or shutil.which("gcc")
        if not cc:
            self.skipTest("host C compiler not found")
        with tempfile.TemporaryDirectory(prefix="m6ga-lang-switch-") as tmp:
            td = Path(tmp)
            mock_inc = td / "mock"
            mock_inc.mkdir()
            (mock_inc / "fxhost.h").write_text(MOCK_FXHOST_H, encoding="utf-8")
            driver = td / "driver.c"
            driver.write_text(HOST_DRIVER_C, encoding="utf-8")
            exe = td / "test_lang_switch"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                    "-I", str(mock_inc),
                    "-I", str(PLUGIN_DIR / "include"),
                    "-I", str(PLUGIN_DIR / "src"),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True,
                text=True,
                timeout=30,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True, timeout=30)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("LANG_SWITCH_HOST_PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
