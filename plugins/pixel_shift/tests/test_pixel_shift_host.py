"""Host unit tests for the portable pixel_shift plugin."""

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
TESTS_DIR = Path(__file__).resolve().parent


def find_cc() -> str | None:
    llvm_bin = os.environ.get("FENESTRA_LLVM_BIN")
    if llvm_bin:
        for name in ("clang.exe", "clang"):
            cand = Path(llvm_bin) / name
            if cand.is_file():
                return str(cand)
    return shutil.which("clang") or shutil.which("gcc")


def host_env(cc: str) -> dict[str, str]:
    env = os.environ.copy()
    cc_dir = str(Path(cc).resolve().parent)
    env["PATH"] = cc_dir + os.pathsep + env.get("PATH", "")
    return env


class PixelShiftHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "pixel_shift")
        self.assertEqual(manifest["includes"], ["include"])
        self.assertIn("service:camera.photo.pixel_shift", manifest["requires"])
        self.assertIn("service:z63.gate", manifest["requires"])
        self.assertIn("service:z63.menu", manifest["requires"])
        self.assertFalse(manifest["switch"]["default"])
        self.assertEqual(manifest["lifecycle"], {"mode": "on_demand", "triggers": ["native_menu"]})
        self.assertEqual(manifest["menus"]["extensions_switch"]["control"], "toggle")
        retouch, = manifest["menus"]["native_menus"]
        self.assertEqual(retouch["control"], "list")
        self.assertEqual(retouch["place"], "native_page:2:0x033b")
        self.assertEqual(retouch["i_menu_path_zh"], "回放照片 › i › 润饰 › 像素位移合成")
        self.assertEqual(retouch["i_menu_path_en"], "Photo playback > i > Retouch > Pixel shift")
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/pixel_shift/plugin.json",
                "plugins/pixel_shift/src/module.c",
                "plugins/pixel_shift/README.md",
            ])
        )

    def test_policy_on_host(self) -> None:
        cc = find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ("pixel_shift_policy_test.exe" if os.name == "nt" else "pixel_shift_policy_test")
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    "-Wconversion", "-Wshadow",
                    f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "src/pixel_shift_policy.c"),
                    str(TESTS_DIR / "pixel_shift_policy_test.c"),
                    "-o", str(exe),
                ],
                capture_output=True, text=True, env=host_env(cc),
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True, env=host_env(cc))
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIsNotNone(re.search(r"PASS pixel_shift_policy: \d+/\d+ assertions", run.stdout), run.stdout)

    def test_merge_and_file_transactions(self) -> None:
        cc = find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        for name in ("nefx_merge_core_test", "pixel_shift_flow_test"):
            with self.subTest(name=name), tempfile.TemporaryDirectory() as tmp:
                exe = Path(tmp) / (name + (".exe" if os.name == "nt" else ""))
                subprocess.run([
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                    f"-I{PLUGIN_DIR / 'include'}", str(PLUGIN_DIR / "src/nefx_merge_core.c"),
                    str(PLUGIN_DIR / "src/pixel_shift_policy.c"), str(PLUGIN_DIR / "src/pixel_shift_file.c"),
                    str(TESTS_DIR / (name + ".c")), "-o", str(exe),
                ], check=True, env=host_env(cc))
                subprocess.run([str(exe)], check=True, env=host_env(cc))

    def test_module_contract_on_host(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir:
            self.skipTest("FENESTRA_SDK_DIR not set")
        sdk_inc = Path(sdk_dir) / "include"
        if not (sdk_inc / "fenestra_sdk.h").is_file():
            self.skipTest(f"missing {sdk_inc / 'fenestra_sdk.h'}")
        cc = find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ("pixel_shift_module_test.exe" if os.name == "nt" else "pixel_shift_module_test")
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}",
                    f"-I{TESTS_DIR}",
                    f"-I{sdk_inc}",
                    str(PLUGIN_DIR / "src/pixel_shift_policy.c"),
                    str(PLUGIN_DIR / "src/nefx_merge_core.c"),
                    str(PLUGIN_DIR / "src/pixel_shift_nef.c"),
                    str(PLUGIN_DIR / "src/pixel_shift_he.c"),
                    str(PLUGIN_DIR / "src/pixel_shift_file.c"),
                    str(PLUGIN_DIR / "src/pixel_shift_menu.c"),
                    str(PLUGIN_DIR / "src/pixel_shift_run.c"),
                    str(PLUGIN_DIR / "src/pixel_shift_native.c"),
                    str(PLUGIN_DIR / "src/module.c"),
                    str(TESTS_DIR / "pixel_shift_module_test.c"),
                    "-o", str(exe),
                ],
                capture_output=True, text=True, env=host_env(cc),
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True, env=host_env(cc))
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("PASS pixel_shift module:", run.stdout)

    def test_nef_structure_and_burst(self) -> None:
        cc = find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ("pixel_shift_nef_test.exe" if os.name == "nt" else "pixel_shift_nef_test")
            subprocess.run([
                cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                "-Wconversion", "-Wshadow", f"-I{PLUGIN_DIR / 'include'}",
                str(PLUGIN_DIR / "src/pixel_shift_nef.c"),
                str(PLUGIN_DIR / "src/pixel_shift_he.c"),
                str(PLUGIN_DIR / "src/pixel_shift_policy.c"),
                str(PLUGIN_DIR / "src/nefx_merge_core.c"),
                str(TESTS_DIR / "pixel_shift_nef_test.c"), "-o", str(exe),
            ], check=True, env=host_env(cc))
            subprocess.run([str(exe)], check=True, env=host_env(cc))
            if sample := os.environ.get("PXS_NEF_SAMPLE"):
                subprocess.run([str(exe), sample], check=True, env=host_env(cc))


if __name__ == "__main__":
    unittest.main()
