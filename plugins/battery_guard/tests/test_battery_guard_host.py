"""Host unit tests for the portable battery_guard plugin."""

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

POLICY_TEST_C = r"""
#include "battery_guard_policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int eq16(const uint16_t *a, const uint16_t *b) {
    uint32_t i = 0u;
    while (b[i]) {
        if (a[i] != b[i]) return 0;
        ++i;
    }
    return a[i] == 0u;
}

int main(void) {
    uint8_t record[BG_RECORD_BYTES];
    for (uint32_t i = 0u; i < (uint32_t)BG_CHOICES; ++i) {
        bg_pack(i, record);
        assert(bg_unpack(record) == i);
        assert(bg_floor(i) == 10u * i);
    }
    assert(bg_floor(BG_CHOICES) == 0u);

    /* damaged record falls back to 0 */
    bg_pack(2u, record);
    record[5] ^= 1u;
    assert(bg_unpack(record) == 0u);
    bg_pack(2u, record);
    record[4] = 2u;
    assert(bg_unpack(record) == 0u);
    memset(record, 0xff, sizeof(record));
    assert(bg_unpack(record) == 0u);

    uint16_t text[BG_TEXT];
    bg_status(BG_SUPPLY_BATTERY, 64u, 0, 0, text);
    assert(eq16(text, u"64%"));
    bg_status(BG_SUPPLY_BATTERY, 5u, 1, 0, text);
    assert(eq16(text, u"5% 已停写"));
    bg_status(BG_SUPPLY_BATTERY, 40u, 0, 1, text);
    assert(eq16(text, u"40% 未保存"));
    bg_status(BG_SUPPLY_BATTERY, 100u, 0, 0, text);
    assert(eq16(text, u"100%"));
    bg_status(BG_SUPPLY_EXTERNAL, 0u, 0, 0, text);
    assert(eq16(text, u"外接供电"));
    bg_status(BG_SUPPLY_UNKNOWN, 0u, 0, 0, text);
    assert(eq16(text, u"未知"));

    printf("BATTERY_GUARD HOST TESTS PASS\n");
    return 0;
}
"""


class BatteryGuardHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "battery_guard")
        self.assertEqual(manifest["menu"]["place"], "native_setup")
        self.assertIn("service:camera.power.status", manifest["requires"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/battery_guard/plugin.json",
                "plugins/battery_guard/src/module.c",
                "plugins/battery_guard/README.md",
            ])
        )

    def test_port_power_status_abi_matches_sdk(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir:
            self.skipTest("FENESTRA_SDK_DIR not set")
        sdk_hdr = Path(sdk_dir) / "src/platform/z63_c201/module_services/port_abi/port_power_status.h"
        if not sdk_hdr.is_file():
            self.skipTest(f"missing {sdk_hdr}")
        self.assertEqual(
            (PLUGIN_DIR / "include/port_power_status.h").read_text(encoding="utf-8"),
            sdk_hdr.read_text(encoding="utf-8"),
        )

    def test_runtime_replies(self) -> None:
        sdk = Path(os.environ.get("FENESTRA_SDK_DIR", "")) / "include"
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc or not (sdk / "fenestra_sdk.h").is_file():
            self.skipTest("host compiler and FENESTRA_SDK_DIR required")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "runtime.exe"
            subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                            f"-I{PLUGIN_DIR / 'include'}", f"-I{sdk}",
                            str(PLUGIN_DIR / "src/battery_guard_policy.c"),
                            str(PLUGIN_DIR / "tests/runtime.c"), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

    def test_policy_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            driver = tdir / "driver.c"
            driver.write_text(POLICY_TEST_C, encoding="utf-8")
            exe = tdir / "battery_guard_test.exe"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "src/battery_guard_policy.c"),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("BATTERY_GUARD HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
