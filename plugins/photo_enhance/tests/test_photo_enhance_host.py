"""Host unit tests for the portable photo_enhance plugin."""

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


class PhotoEnhanceHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "photo_enhance")
        self.assertEqual(manifest["includes"], ["include"])
        self.assertIn("service:camera.photo.enhance", manifest["requires"])
        self.assertIn("service:z63.gate", manifest["requires"])
        self.assertIn("service:z63.menu", manifest["requires"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/photo_enhance/plugin.json",
                "plugins/photo_enhance/src/module.c",
                "plugins/photo_enhance/README.md",
            ])
        )

    def test_policy_on_host(self) -> None:
        cc = find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ("photo_enhance_policy_test.exe" if os.name == "nt" else "photo_enhance_policy_test")
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    "-Wconversion", "-Wshadow",
                    f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "src/photo_enhance_policy.c"),
                    str(TESTS_DIR / "photo_enhance_policy_test.c"),
                    "-o", str(exe),
                ],
                capture_output=True, text=True, env=host_env(cc),
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True, env=host_env(cc))
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")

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
            exe = Path(tmp) / ("photo_enhance_module_test.exe" if os.name == "nt" else "photo_enhance_module_test")
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}",
                    f"-I{TESTS_DIR}",
                    f"-I{sdk_inc}",
                    str(PLUGIN_DIR / "src/photo_enhance_policy.c"),
                    str(PLUGIN_DIR / "src/module.c"),
                    str(TESTS_DIR / "photo_enhance_module_test.c"),
                    "-o", str(exe),
                ],
                capture_output=True, text=True, env=host_env(cc),
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True, env=host_env(cc))
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")


if __name__ == "__main__":
    unittest.main()
