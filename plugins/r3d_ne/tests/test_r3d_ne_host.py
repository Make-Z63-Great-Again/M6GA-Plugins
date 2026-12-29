"""Host unit tests for the portable r3d_ne plugin."""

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
    runs: tuple[tuple[str, ...], ...] = ((),),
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
        for args in runs:
            run = subprocess.run([str(exe), *args], capture_output=True, text=True)
            test_case.assertEqual(
                run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}"
            )
        return run


class R3dNeHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "r3d_ne")
        self.assertIn("service:camera.video.r3d_ne", manifest["requires"])
        self.assertIn("service:camera.card.config", manifest["requires"])
        self.assertIn("service:z63.menu", manifest["requires"])
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/r3d_ne/plugin.json",
                "plugins/r3d_ne/src/module.c",
                "plugins/r3d_ne/README.md",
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
                PLUGIN_DIR / "src/r3d_ne_policy.c",
                TESTS_DIR / "r3d_ne_policy_test.c",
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
        _compile_and_run(
            self,
            cc,
            [
                PLUGIN_DIR / "src/module.c",
                PLUGIN_DIR / "src/r3d_ne_policy.c",
                TESTS_DIR / "r3d_ne_module_test.c",
            ],
            [PLUGIN_DIR / "include", TESTS_DIR, sdk_inc],
            ["-Wno-unused-function", "-Wno-unused-but-set-global"],
            runs=(("early-action",), ("stock-before-load",), ("queued-pick",), ("inflight-pick",), ()),
        )


if __name__ == "__main__":
    unittest.main()
