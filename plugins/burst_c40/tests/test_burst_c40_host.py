"""Host unit tests for the portable burst_c40 plugin."""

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

#define MENU_TOKEN UINT64_C(0x2222)
extern int fenestra_module_entry(const FxModuleServices *);

static void run(int support, int retry) {
    static uint32_t generation;
    FxServiceExchange ex = {0};
    FxServiceModule api = {0};
    api.base.abi = FX_ABI;
    api.base.bytes = sizeof(api);
    api.service_abi = FX_SERVICE_ABI;
    api.owner = 42u;
    api.generation = ++generation;
    api.capabilities = FX_SDK_QUERY | FX_SDK_MENU | FX_SDK_BINDING;
    api.exchange = &ex;
    api.event = FX_EVENT_TICK;
    uint32_t seq = 0, rows = 0, checks = 0;
    int busy = retry;
    for (int i = 0; i < 40; ++i) {
        api.time_ms += 300;
        assert(fenestra_module_entry(&api.base) == 0);
        FxServiceRequest *q = &ex.request;
        if (q->sequence == seq) continue;
        assert(q->sequence == ++seq && q->operation == FX_S_PLATFORM);
        FxServiceReply reply = {.sequence=seq, .result=FX_OK};
        if (q->arg[0] == FX_BIND_OPEN) {
            assert(seq == 1 && !strcmp((char *)q->data, FX_Z63_MENU_BINDING));
            reply.value[0] = MENU_TOKEN;
            reply.value[1] = FX_BIND_DEVICE;
            reply.value[2] = FX_CALL_DEVICE;
        } else {
            assert(q->arg[0] == FX_BIND_CALL && q->arg[1] == MENU_TOKEN);
            if (q->arg[2] == (FX_Z63_MENU2_VERSION << 8 | FX_Z63_MENU2_PLACE_INFO)) {
                ++checks;
                reply.value[0] = (1u << FX_Z63_MENU_PLACE_OWN_PAGE) | (support ? 1u << 21 : 0);
            } else {
                assert(support && checks == 1 && q->arg[2] == (FX_Z63_MENU2_VERSION << 8 | FX_Z63_MENU2_REGISTER));
                FxZ63Menu2Row row;
                assert(q->bytes == sizeof(row));
                memcpy(&row, q->data, sizeof(row));
                assert(row.visible && row.title_zh[0] && row.help_zh[0] && row.help_en[0]);
                if (rows == 0) {
                    assert(row.place == FX_Z63_MENU_PLACE_OWN_PAGE && !strcmp(row.id, "burstc40.mode"));
                    assert(row.control == FX_Z63_MENU2_CONTROL_STATUS && !row.enabled);
                    assert(row.option_count == 1 && row.options[0][0]);
                } else {
                    assert(rows == 1 && row.place == 21u && !strcmp(row.id, "burstc40.page"));
                    assert(row.control == FX_Z63_MENU2_CONTROL_SUBPAGE && row.enabled);
                }
                if (rows && busy) { reply.result = FX_BUSY; busy = 0; }
                else reply.value[0] = ++rows;
            }
        }
        ex.reply = reply;
    }
    assert(checks == 1 && rows == (support ? 2u : 0u));
    assert(seq == 2u + rows + (unsigned)retry);
    api.event = FX_EVENT_STOP;
    assert(fenestra_module_entry(&api.base) == 0 && ex.request.sequence == seq);
}

int main(void) {
    run(0, 0);
    run(1, 1);
    run(1, 0);
    puts("BURST_C40 HOST TESTS PASS");
    return 0;
}
"""


class BurstC40HostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "burst_c40")
        self.assertEqual(manifest["menu"]["place"], "native_release")
        self.assertEqual(manifest["menu"]["id"], "burstc40.page")
        self.assertNotIn("C60", manifest["menu"]["help_zh"])
        self.assertEqual(manifest["switch"]["default"], False)
        self.assertEqual(manifest["menus"]["extensions_switch"]["control"], "toggle")
        self.assertEqual(manifest["menus"]["native_menus"][0]["control"], "status")
        self.assertEqual(manifest["includes"], ["include"])
        for req in manifest["requires"]:
            self.assertTrue(req.startswith("service:"), f"missing service: prefix on {req}")
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/burst_c40/plugin.json",
                "plugins/burst_c40/src/module.c",
                "plugins/burst_c40/README.md",
            ])
        )

    def test_z63_abi_matches_sdk(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir:
            self.skipTest("FENESTRA_SDK_DIR not set")
        abi_h = Path(sdk_dir) / "src/platform/z63_c201/z63_ext_abi.h"
        if not abi_h.is_file():
            self.skipTest("latest z63_ext_abi.h not found")
        abi_text = abi_h.read_text(encoding="utf-8")
        # An older v2 Port can report a mask without this optional placement.
        if "FX_Z63_MENU_PLACE_NATIVE_RELEASE" in abi_text:
            places = abi_text.split("FX_Z63_MENU_PLACE_CAT_PHOTO = 1u,", 1)[1]
            before = places.split("FX_Z63_MENU_PLACE_NATIVE_RELEASE", 1)[0]
            self.assertEqual(before.count("FX_Z63_MENU_PLACE_") + 2, 21)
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
            exe = tdir / "burst_c40_test.exe"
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
            self.assertIn("BURST_C40 HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
