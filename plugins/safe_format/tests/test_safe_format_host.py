"""Host unit tests for the portable safe_format plugin."""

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

CONTRACT_TEST_C = r"""
#include "fenestra_sdk.h"
#include "fenestra_z63_sdk.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define GATE_TOKEN UINT64_C(0x1111)
#define MENU_TOKEN UINT64_C(0x2222)
#define ROW_HANDLE 5u
#define FEATURE_ID 32u

extern int fenestra_module_entry(const FxModuleServices *);

static FxServiceModule api;
static FxServiceExchange exchange;
static uint32_t last_seq;
/* Match latest M6GA-Fenestra Z63_GATE_DEFAULT_MASK: safe_format starts ON. */
static uint32_t gate_on = 1u;
static uint32_t lookup_calls;
static uint32_t get_seen;
static uint32_t set_before_get;
static uint32_t set_calls;
static uint32_t persist_calls;
static uint32_t menu_registered;
static uint32_t update_value = UINT32_MAX;
static uint32_t pending_event;
static FxZ63Menu2Event injected_event;
static FxZ63Menu2Row registered_row;

static int str_eq(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

static void respond(const FxServiceRequest *req) {
    FxServiceReply rep;
    memset(&rep, 0, sizeof(rep));
    rep.sequence = req->sequence;
    if (req->operation == FX_S_PLATFORM && req->arg[0] == FX_BIND_OPEN) {
        const char *name = (const char *)req->data;
        if (str_eq(name, FX_Z63_GATE_BINDING)) {
            rep.result = FX_OK;
            rep.value[0] = GATE_TOKEN;
            rep.value[1] = FX_BIND_DEVICE;
            rep.value[2] = FX_CALL_DEVICE;
        } else if (str_eq(name, FX_Z63_MENU_BINDING)) {
            rep.result = FX_OK;
            rep.value[0] = MENU_TOKEN;
            rep.value[1] = FX_BIND_DEVICE;
            rep.value[2] = FX_CALL_DEVICE;
        } else {
            rep.result = FX_ARGUMENT;
        }
        exchange.reply = rep;
        return;
    }
    if (req->operation == FX_S_PLATFORM && req->arg[0] == FX_BIND_CALL &&
        req->arg[1] == GATE_TOKEN) {
        uint32_t op = (uint32_t)req->arg[2];
        if (op == FX_Z63_GATE_LOOKUP && req->bytes == FX_Z63_MENU2_ID_BYTES) {
            ++lookup_calls;
            assert(str_eq((const char *)req->data, "safe_format"));
            rep.result = FX_OK;
            rep.value[0] = FEATURE_ID;
        } else if (op == FX_Z63_GATE_GET && req->bytes == sizeof(FxZ63GateRequest)) {
            FxZ63GateRequest g;
            memcpy(&g, req->data, sizeof(g));
            assert(g.id_code == FEATURE_ID);
            get_seen = 1u;
            rep.result = FX_OK;
            rep.value[0] = gate_on;
        } else if (op == FX_Z63_GATE_SET && req->bytes == sizeof(FxZ63GateRequest)) {
            FxZ63GateRequest g;
            memcpy(&g, req->data, sizeof(g));
            ++set_calls;
            if (!get_seen) ++set_before_get;
            assert(g.id_code == FEATURE_ID && g.value <= 1u);
            gate_on = g.value;
            rep.result = FX_OK;
        } else if (op == FX_Z63_GATE_PERSIST && req->bytes == 0u) {
            ++persist_calls;
            rep.result = FX_OK;
        } else {
            rep.result = FX_ARGUMENT;
        }
        exchange.reply = rep;
        return;
    }
    if (req->operation == FX_S_PLATFORM && req->arg[0] == FX_BIND_CALL &&
        req->arg[1] == MENU_TOKEN) {
        uint32_t op = (uint32_t)req->arg[2];
        if (op == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_REGISTER &&
            req->bytes == sizeof(FxZ63Menu2Row)) {
            memcpy(&registered_row, req->data, sizeof(registered_row));
            ++menu_registered;
            rep.result = FX_OK;
            rep.value[0] = ROW_HANDLE;
        } else if (op == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_EVENT &&
                   req->bytes == 8u) {
            if (pending_event) {
                pending_event = 0u;
                rep.result = FX_OK;
                rep.bytes = (uint32_t)sizeof(injected_event);
                memcpy(rep.data, &injected_event, sizeof(injected_event));
            } else {
                rep.result = FX_EMPTY;
            }
        } else if (op == FX_Z63_MENU2_VERSION * 256u + FX_Z63_MENU2_UPDATE &&
                   req->bytes == sizeof(FxZ63Menu2Update)) {
            FxZ63Menu2Update u;
            memcpy(&u, req->data, sizeof(u));
            assert(u.handle == ROW_HANDLE);
            if (menu_registered == 1u) {
                rep.result = FX_STALE;
            } else {
                update_value = u.value;
                rep.result = FX_OK;
            }
        } else {
            rep.result = FX_ARGUMENT;
        }
        exchange.reply = rep;
        return;
    }
    rep.result = FX_ARGUMENT;
    exchange.reply = rep;
}

static void pump(void) {
    api.time_ms += 300u;
    api.event = FX_EVENT_TICK;
    assert(fenestra_module_entry(&api.base) == 0);
    if (exchange.request.sequence != last_seq) {
        last_seq = exchange.request.sequence;
        respond(&exchange.request);
    }
}

int main(void) {
    memset(&api, 0, sizeof(api));
    memset(&exchange, 0, sizeof(exchange));
    api.base.abi = FX_ABI;
    api.base.bytes = (uint32_t)sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 55u;
    api.generation = 1u;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    api.exchange = &exchange;

    for (uint32_t i = 0u; i < 40u && !menu_registered; ++i) pump();
    assert(menu_registered == 1u);
    assert(lookup_calls == 1u && set_before_get == 0u);
    assert(str_eq(registered_row.id, "safefmt.gate"));
    assert(registered_row.place == FX_Z63_MENU_PLACE_CAT_SYSTEM);
    assert(registered_row.order == 30);
    assert(registered_row.control == FX_Z63_MENU2_CONTROL_TOGGLE);
    assert(registered_row.value == 1u);

    injected_event = (FxZ63Menu2Event){ROW_HANDLE, FX_Z63_MENU2_CONTROL_TOGGLE, 0u, 1u};
    pending_event = 1u;
    for (uint32_t i = 0u; i < 12u; ++i) pump();
    assert(!pending_event && gate_on == 1u && !set_calls && !persist_calls);
    injected_event.reserved = 0u;
    pending_event = 1u;
    for (uint32_t i = 0u; i < 40u && !(gate_on == 0u && menu_registered == 2u && persist_calls == 1u); ++i)
        pump();
    assert(gate_on == 0u && menu_registered == 2u && persist_calls == 1u && set_calls == 1u);

    assert(registered_row.value == 0u && update_value == UINT32_MAX);
    injected_event.value = 1u;
    pending_event = 1u;
    for (uint32_t i = 0u; i < 40u && !(gate_on == 1u && update_value == 1u && persist_calls == 2u); ++i)
        pump();
    assert(gate_on == 1u && update_value == 1u && persist_calls == 2u && set_calls == 2u);

    uint32_t saved_persist = persist_calls;
    api.event = FX_EVENT_STOP;
    assert(fenestra_module_entry(&api.base) == 0);
    assert(persist_calls == saved_persist);

    printf("SAFE_FORMAT HOST TESTS PASS\n");
    return 0;
}
"""


class SafeFormatHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "safe_format")
        self.assertEqual(manifest["menu"]["place"], "cat_system")
        self.assertEqual(manifest["switch"]["default"], False)
        self.assertEqual(manifest["includes"], ["include"])
        for req in manifest["requires"]:
            self.assertTrue(req.startswith("service:"), f"missing service: prefix on {req}")
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/safe_format/plugin.json",
                "plugins/safe_format/src/module.c",
                "plugins/safe_format/README.md",
            ])
        )

    def test_z63_abi_matches_sdk(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir:
            self.skipTest("FENESTRA_SDK_DIR not set")
        abi_h = Path(sdk_dir) / "src/platform/z63_c201/z63_ext_abi.h"
        gate_c = Path(sdk_dir) / "src/platform/z63_c201/z63_ext_gate.c"
        if not abi_h.is_file() or not gate_c.is_file():
            self.skipTest("latest z63_ext_abi.h / z63_ext_gate.c not found")
        abi_text = abi_h.read_text(encoding="utf-8")
        gate_text = gate_c.read_text(encoding="utf-8")
        self.assertRegex(abi_text, r"Z63_FEATURE_SAFE_FORMAT\s*=\s*32u")
        self.assertRegex(gate_text, r'\{Z63_FEATURE_SAFE_FORMAT,\s*31u,\s*"safe_format"\}')
        self.assertRegex(abi_text, r"Z63_GATE_DEFAULT_MASK\s*\(.*Z63_GATE_BIT_SAFE_FORMAT.*\)")
        self.assertRegex(abi_text, r"sizeof\(FxZ63Menu2Row\)\s*==\s*488u")
        self.assertRegex(abi_text, r"sizeof\(FxZ63Menu2Update\)\s*==\s*148u")

    def test_module_contract_on_host(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir or not (Path(sdk_dir) / "include/fenestra_sdk.h").is_file():
            self.skipTest("FENESTRA_SDK_DIR with fenestra_sdk.h not set")
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            driver = tdir / "driver.c"
            driver.write_text(CONTRACT_TEST_C, encoding="utf-8")
            exe = tdir / "safe_format_test.exe"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}",
                    f"-I{Path(sdk_dir) / 'include'}",
                    str(PLUGIN_DIR / "src/module.c"),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("SAFE_FORMAT HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
