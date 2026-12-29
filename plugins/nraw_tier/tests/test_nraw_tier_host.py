"""Host unit tests for the portable nraw_tier plugin."""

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
TESTS_DIR = PLUGIN_DIR / "tests"


def _find_cc() -> str | None:
    llvm_bin = os.environ.get("FENESTRA_LLVM_BIN")
    if llvm_bin:
        for name in ("clang.exe", "clang", "gcc.exe", "gcc"):
            cand = Path(llvm_bin) / name
            if cand.is_file():
                return str(cand)
    return shutil.which("clang") or shutil.which("gcc")


def _compile_and_run(
    test_case: unittest.TestCase,
    cc: str,
    sources: list[Path],
    include_dirs: list[Path],
    extra_flags: list[str] | None = None,
) -> subprocess.CompletedProcess[str]:
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "test.exe"
        cmd = [cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror"]
        if extra_flags:
            cmd.extend(extra_flags)
        for inc in include_dirs:
            cmd.append(f"-I{inc}")
        cmd.extend(str(s) for s in sources)
        cmd.extend(["-o", str(exe)])
        comp = subprocess.run(cmd, capture_output=True, text=True)
        test_case.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
        run = subprocess.run([str(exe)], capture_output=True, text=True)
        test_case.assertEqual(
            run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}"
        )
        return run


class NrawTierHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR, allow_prerelease=True)
        self.assertEqual(manifest["schema"], "m6ga.plugin/v2")
        compat = manifest["compat"]
        self.assertEqual(compat["camera_models"], ["Z6III"])
        self.assertEqual(compat["firmware"], ["C2.01"])
        self.assertEqual(compat["min_port_version"], manifest["min_port_version"])
        if not compat["verified_hardware"]:
            with self.assertRaisesRegex(SystemExit, r"compat\.verified_hardware"):
                bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "nraw_tier")
        self.assertIn("service:camera.video.codec_nraw", manifest["requires"])
        self.assertIn("service:z63.menu", manifest["requires"])
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/nraw_tier/plugin.json",
                "plugins/nraw_tier/src/module.c",
                "plugins/nraw_tier/README.md",
            ])
        )

    def test_policy_on_host(self) -> None:
        cc = _find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        _compile_and_run(
            self,
            cc,
            [
                PLUGIN_DIR / "src/nraw_tier_policy.c",
                TESTS_DIR / "nraw_tier_policy_test.c",
            ],
            [PLUGIN_DIR / "include"],
        )

    def test_module_on_host(self) -> None:
        cc = _find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir:
            self.skipTest("FENESTRA_SDK_DIR not set")
        sdk_inc = Path(sdk_dir) / "include"
        if not (sdk_inc / "fenestra_sdk.h").is_file():
            self.skipTest(f"missing {sdk_inc / 'fenestra_sdk.h'}")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "test.exe"
            cmd = [
                cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                "-Wno-unused-function",
                f"-I{PLUGIN_DIR / 'include'}",
                f"-I{TESTS_DIR}",
                f"-I{sdk_inc}",
                str(PLUGIN_DIR / "src/module.c"),
                str(PLUGIN_DIR / "src/nraw_tier_policy.c"),
                str(TESTS_DIR / "nraw_tier_module_test.c"),
                "-o", str(exe),
            ]
            comp = subprocess.run(cmd, capture_output=True, text=True)
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            for mode in (
                "sync", "sync_boot_busy", "sync_bind_lost", "sync_restore_race", "sync_hot_launch", "sync_reopen_busy",
                "select", "launch", "partial", "stock_busy", "stock_during_ack",
                "refused", "status", "disable", "rebind", "verify", "recover",
                "corrupt", "lateoff", "hot_launch", "first_press", "budget",
                "budget_full", "rebind_saved", "reopen_busy", "menu_loss", "menu_lease",
            ):
                with self.subTest(mode=mode):
                    run = subprocess.run([str(exe), mode], capture_output=True, text=True)
                    self.assertEqual(
                        run.returncode, 0,
                        f"mode {mode} failed:\n{run.stdout}\n{run.stderr}",
                    )
                    self.assertIn(f"PASS module-{mode}:", run.stdout)


if __name__ == "__main__":
    unittest.main()
