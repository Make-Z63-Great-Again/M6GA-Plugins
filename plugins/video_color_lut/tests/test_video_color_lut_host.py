"""Host unit tests for the portable video_color_lut plugin."""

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

POLICY_SOURCES = [
    PLUGIN_DIR / "src/lut3d.c",
    PLUGIN_DIR / "src/lut_config.c",
    PLUGIN_DIR / "src/log_curves.c",
    PLUGIN_DIR / "src/log_interlock.c",
    PLUGIN_DIR / "src/view_assist_policy.c",
]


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


def _require_sdk_inc(test_case: unittest.TestCase) -> Path:
    sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
    if not sdk_dir:
        test_case.skipTest("FENESTRA_SDK_DIR not set")
    sdk_inc = Path(sdk_dir) / "include"
    if not (sdk_inc / "fenestra_sdk.h").is_file():
        test_case.skipTest(f"missing {sdk_inc / 'fenestra_sdk.h'}")
    return sdk_inc


class VideoColorLutHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "video_color_lut")
        for svc in (
            "service:camera.video.color",
            "service:camera.video.tone",
            "service:camera.video.photo_log",
            "service:camera.video.log_display",
            "service:camera.card.config",
            "service:z63.file",
            "service:z63.menu",
            "service:z63.gate",
        ):
            self.assertIn(svc, manifest["requires"])
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/video_color_lut/plugin.json",
                "plugins/video_color_lut/src/module.c",
                "plugins/video_color_lut/README.md",
            ])
        )

    def test_policy_fixture_on_host(self) -> None:
        cc = _find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        _compile_and_run(
            self,
            cc,
            [*POLICY_SOURCES, TESTS_DIR / "video_color_lut_fixture.c"],
            [PLUGIN_DIR / "include"],
            ["-lm"],
        )

    def test_menu_v2_on_host(self) -> None:
        cc = _find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        sdk_inc = _require_sdk_inc(self)
        _compile_and_run(
            self,
            cc,
            [
                PLUGIN_DIR / "src/menu.c",
                TESTS_DIR / "menu2_registry.c",
                TESTS_DIR / "video_color_lut_menu_v2_test.c",
            ],
            [PLUGIN_DIR / "include", TESTS_DIR, sdk_inc],
            ["-Wno-unused-function"],
        )

    def test_module_contract_on_host(self) -> None:
        cc = _find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        sdk_inc = _require_sdk_inc(self)
        _compile_and_run(
            self,
            cc,
            [
                *POLICY_SOURCES,
                PLUGIN_DIR / "src/menu.c",
                PLUGIN_DIR / "src/module.c",
                TESTS_DIR / "video_color_lut_module_contract_test.c",
            ],
            [PLUGIN_DIR / "include", TESTS_DIR, sdk_inc],
            ["-Wno-unused-function", "-Wno-unused-but-set-global", "-lm"],
        )

    def test_startup_resilience_on_host(self) -> None:
        cc = _find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        sdk_inc = _require_sdk_inc(self)
        _compile_and_run(
            self,
            cc,
            [
                *POLICY_SOURCES,
                PLUGIN_DIR / "src/menu.c",
                PLUGIN_DIR / "src/module.c",
                TESTS_DIR / "video_color_lut_startup_resilience_test.c",
            ],
            [PLUGIN_DIR / "include", TESTS_DIR, sdk_inc],
            ["-Wno-unused-function", "-Wno-unused-but-set-global", "-lm"],
        )


if __name__ == "__main__":
    unittest.main()
