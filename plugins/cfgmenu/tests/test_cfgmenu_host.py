"""Host unit tests for the portable cfgmenu plugin."""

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

MENU_TEST_C = r"""
#include "cfgmenu_menu.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int text_eq(const uint16_t *text, const uint16_t *want, uint32_t cap) {
    for (uint32_t i = 0u; i < cap; ++i) {
        if (text[i] != want[i]) return 0;
        if (want[i] == 0u) return 1;
    }
    return 0;
}

int main(void) {
    FxZ63Menu2Row row;
    FxZ63Menu2Update change;

    cfgmenu_menu_row(&row, 0u);
    assert(row.size == sizeof(row));
    assert(row.version == FX_Z63_MENU2_VERSION);
    assert(strcmp(row.id, "cfgmenu.gate") == 0);
    assert(row.place == FX_Z63_MENU_PLACE_NATIVE_SETUP);
    assert(row.order == 120);
    assert(row.control == FX_Z63_MENU2_CONTROL_TOGGLE);
    assert(row.option_count == 0u && row.value == 0u);
    assert(row.visible == 1u && row.enabled == 1u && row.reserved == 0u);
    assert(text_eq(row.title_zh, u"Z63 配置菜单", FX_Z63_MENU2_TEXT_UTF16));
    assert(text_eq(row.title_en, u"Z63 Config Menu", FX_Z63_MENU2_TEXT_UTF16));
    assert(text_eq(row.help_zh, u"开关扩展配置菜单，并记住此项选择。", FX_Z63_MENU2_HELP_UTF16));
    assert(text_eq(row.help_en, u"Remember config menu setting.", FX_Z63_MENU2_HELP_UTF16));

    cfgmenu_menu_row(&row, 1u);
    assert(row.value == 1u);

    cfgmenu_menu_update(&change, 7u, 1u);
    assert(change.handle == 7u && change.value == 1u);
    assert(change.visible == 1u && change.enabled == 1u);
    assert(change.reserved == 0u && change.options[0][0] == 0u);

    printf("CFGMENU MENU DESCRIPTOR PASS\n");
    return 0;
}
"""


class CfgmenuHostTests(unittest.TestCase):
    def _compile_and_run(self, cc: str, sdk_dir: Path, sources: list[Path], label: str) -> str:
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / f"{label}.exe"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}",
                    f"-I{sdk_dir / 'include'}",
                    *[str(s) for s in sources],
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"{label} compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"{label} run failed:\n{run.stdout}\n{run.stderr}")
            return run.stdout

    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "cfgmenu")
        self.assertEqual(manifest["menu"]["place"], "native_setup")
        self.assertEqual(manifest["switch"]["default"], False)
        self.assertEqual(manifest["always_keep"], True)
        self.assertEqual(manifest["includes"], ["include"])
        for req in manifest["requires"]:
            self.assertTrue(req.startswith("service:"), f"missing service: prefix on {req}")
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/cfgmenu/plugin.json",
                "plugins/cfgmenu/src/module.c",
                "plugins/cfgmenu/README.md",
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
        self.assertRegex(abi_text, r"Z63_FEATURE_CFGMENU\s*=\s*2u")
        self.assertRegex(gate_text, r'\{Z63_FEATURE_CFGMENU,\s*1u,\s*"cfgmenu"\}')
        self.assertRegex(abi_text, r"sizeof\(FxZ63Menu2Row\)\s*==\s*488u")
        self.assertRegex(abi_text, r"sizeof\(FxZ63Menu2Update\)\s*==\s*148u")

    def test_policy_and_fxmc_on_host(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir or not (Path(sdk_dir) / "include/fenestra_sdk.h").is_file():
            self.skipTest("FENESTRA_SDK_DIR with fenestra_sdk.h not set")
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        out = self._compile_and_run(
            cc, Path(sdk_dir),
            [
                PLUGIN_DIR / "src/switch_policy.c",
                PLUGIN_DIR / "src/fxmc_config.c",
                PLUGIN_DIR / "tests/cfgmenu_policy_test.c",
            ],
            "cfgmenu_policy",
        )
        self.assertIn("PASS", out)

    def test_menu_descriptor_on_host(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir or not (Path(sdk_dir) / "include/fenestra_sdk.h").is_file():
            self.skipTest("FENESTRA_SDK_DIR with fenestra_sdk.h not set")
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            driver = Path(tmp) / "menu_test.c"
            driver.write_text(MENU_TEST_C, encoding="utf-8")
            out = self._compile_and_run(
                cc, Path(sdk_dir),
                [PLUGIN_DIR / "src/menu.c", driver],
                "cfgmenu_menu",
            )
            self.assertIn("CFGMENU MENU DESCRIPTOR PASS", out)

    def test_module_contract_on_host(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir or not (Path(sdk_dir) / "include/fenestra_sdk.h").is_file():
            self.skipTest("FENESTRA_SDK_DIR with fenestra_sdk.h not set")
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        out = self._compile_and_run(
            cc, Path(sdk_dir),
            [
                PLUGIN_DIR / "src/module.c",
                PLUGIN_DIR / "src/menu.c",
                PLUGIN_DIR / "tests/cfgmenu_module_contract_test.c",
            ],
            "cfgmenu_contract",
        )
        self.assertIn("PASS cfgmenu module contract", out)


if __name__ == "__main__":
    unittest.main()
