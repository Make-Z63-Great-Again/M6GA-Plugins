"""Host unit tests for the portable video_color_lut plugin."""

from __future__ import annotations

import os
import shutil
import struct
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
    PLUGIN_DIR / "src/lut_frame.c",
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

    def test_rgb16_video_routes(self) -> None:
        cc = _find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        # Select red only when green and blue are both absent. All neutral nodes
        # and the other seven RGB corners stay unchanged, unlike a matrix swap.
        def pixel(r, g, b):
            return struct.pack("<HHH", r, g, b)

        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            exe = work / "stream.exe"
            subprocess.run([cc, "-std=c11", "-O2", "-Wall", "-Werror", "-I", PLUGIN_DIR / "include",
                            PLUGIN_DIR / "src/lut3d.c", TESTS_DIR / "video_color_lut_stream.c",
                            "-o", exe], check=True)
            with (work / "patch.cube").open("w", encoding="ascii") as fp:
                fp.write("LUT_3D_SIZE 33\n")
                for b in range(33):
                    for g in range(33):
                        for r in range(33):
                            fp.write("1 1 0\n" if (r, g, b) == (32, 0, 0) else
                                     f"{r/32:.6f} {g/32:.6f} {b/32:.6f}\n")
            red = pixel(65535, 0, 0)
            yellow = pixel(65535, 65535, 0)
            patches = [red, pixel(65535, 0, 65535), pixel(32768, 32768, 32768),
                       pixel(0, 65535, 65535)]

            def frames(colors):
                return b"".join(b"".join(p * 16 for p in colors[i:] + colors[:i]) * 64
                                for i in range(4))

            src = frames(patches)
            mapped = frames([yellow, *patches[1:]])
            (work / "in.rgb").write_bytes(src)
            for route in range(4):
                data = subprocess.check_output([exe, str(route), "patch.cube"], cwd=work, input=src)
                row_bytes = 64 * 6
                lines = [data[i:i + row_bytes] for i in range(0, len(data), row_bytes)]
                screen, record = b"".join(lines[::2]), b"".join(lines[1::2])
                self.assertTrue(screen == (mapped if route & 1 else src))
                self.assertTrue(record == (mapped if route & 2 else src))
                if route == 1:
                    (work / "monitor1.rgb").write_bytes(screen)
                if route == 2:
                    (work / "record2.rgb").write_bytes(record)

            ffmpeg = shutil.which("ffmpeg")
            if not ffmpeg or b"libx265" not in subprocess.check_output([ffmpeg, "-hide_banner", "-encoders"]):
                self.skipTest("RGB routes passed, HEVC replay needs FFmpeg with libx265")

            def ff(*args):
                return subprocess.check_output([ffmpeg, "-v", "error", "-nostdin", *args], cwd=work)

            rgb = ["-f", "rawvideo", "-pix_fmt", "rgb48le", "-s", "64x64", "-i"]
            yuv = ["-pix_fmt", "yuv420p10le", "-f", "rawvideo", "-"]
            expected = ff(*rgb, "monitor1.rgb", *yuv)
            self.assertEqual(len(expected), 4 * 64 * 64 * 3)
            self.assertTrue(expected != ff(*rgb, "in.rgb", *yuv))
            ff(*rgb, "record2.rgb", "-pix_fmt", "yuv420p10le", "-c:v", "libx265",
               "-x265-params", "lossless=1:pools=none:frame-threads=1:log-level=error", "burn.mp4")
            self.assertTrue(ff("-i", "burn.mp4", *yuv) == expected)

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
