"""Host tests for the af_overlay plugin (manifest, README, C policy/menu/text)."""

from __future__ import annotations

import json
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

PLUGIN_DIR = Path(__file__).resolve().parents[1]
REQUIRED_HEADINGS = (
    "## 维护者",
    "## 支持环境与依赖",
    "## 功能与使用",
    "## 测试记录",
    "## 更新日志",
)


def find_cc() -> str | None:
    llvm_bin = os.environ.get("FENESTRA_LLVM_BIN")
    candidates = []
    if llvm_bin:
        candidates.extend([str(Path(llvm_bin) / "clang.exe"), str(Path(llvm_bin) / "clang")])
    candidates.extend(["clang", "gcc", "cc"])
    for cand in candidates:
        found = shutil.which(cand) if not Path(cand).is_absolute() else (cand if Path(cand).is_file() else None)
        if found:
            return found
    return None


class AfOverlayHostTests(unittest.TestCase):
    def test_manifest_and_readme(self) -> None:
        manifest = json.loads((PLUGIN_DIR / "plugin.json").read_text(encoding="utf-8"))
        self.assertEqual(manifest["schema"], "m6ga.plugin/v1")
        self.assertEqual(manifest["id"], "af_overlay")
        self.assertEqual(manifest["kind"], "portable")
        self.assertEqual(manifest["target"], "portable")
        self.assertIn("@Ran-ying", manifest["maintainers"])
        self.assertIn("service:z63.menu", manifest["requires"])
        self.assertIn("service:z63.gate", manifest["requires"])
        self.assertEqual(manifest["menu"]["id"], manifest["feature_id"])
        self.assertIn("service:camera.af.subject_overlay", manifest["requires"])
        self.assertNotIn("service:camera.af.subjects", manifest["requires"])
        self.assertNotIn("service:camera.display.scene", manifest["requires"])
        self.assertFalse(manifest["switch"]["default"])
        for req in manifest["requires"]:
            self.assertTrue(req.startswith("service:"), req)
        for key in ("includes", "sources"):
            for rel in manifest.get(key, []):
                self.assertNotIn("..", Path(rel).parts, rel)
        self.assertNotIn("..", Path(manifest["entry"]).parts)

        readme = (PLUGIN_DIR / "README.md").read_text(encoding="utf-8")
        for heading in REQUIRED_HEADINGS:
            self.assertIn(heading, readme)
        self.assertIn("@Ran-ying", readme)
        self.assertIn("camera.af.subject_overlay", readme)
        self.assertIn("camera.af.subjects", readme)
        self.assertIn("camera.display.scene", readme)

    def test_port_abi_matches_sdk(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir:
            self.skipTest("FENESTRA_SDK_DIR not set")
        abi_dir = Path(sdk_dir) / "src/platform/z63_c201/module_services/port_abi"
        for hdr in ("port_subjects.h", "port_scene_view.h"):
            sdk_hdr = abi_dir / hdr
            if not sdk_hdr.is_file():
                self.skipTest(f"missing {sdk_hdr}")
            self.assertEqual(
                (PLUGIN_DIR / "include" / hdr).read_text(encoding="utf-8"),
                sdk_hdr.read_text(encoding="utf-8"),
            )

    def test_module_optional_services_and_focus(self) -> None:
        cc = find_cc()
        sdk = Path(os.environ.get("FENESTRA_SDK_DIR", "")) / "include"
        if not cc or not (sdk / "fenestra_sdk.h").is_file():
            self.skipTest("requires host compiler and FENESTRA_SDK_DIR")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "af_overlay_module_test.exe"
            subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(sdk),
                "-Iinclude", "-Isrc", "src/af_codec_gate_core.c", "src/af_overlay_policy.c",
                "src/af_overlay_menu.c", "src/af_overlay_scene.c", "src/af_text.c",
                "tests/af_overlay_module_test.c", "-o", str(exe),
            ], cwd=PLUGIN_DIR, check=True)
            subprocess.run([str(exe)], check=True)

    def test_c_policy_and_menu(self) -> None:
        cc = find_cc()
        if not cc:
            self.skipTest("no host C compiler found")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ("af_overlay_policy_test.exe" if os.name == "nt" else "af_overlay_policy_test")
            cmd = [
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", str(PLUGIN_DIR / "include"),
                str(PLUGIN_DIR / "src" / "af_codec_gate_core.c"),
                str(PLUGIN_DIR / "src" / "af_overlay_policy.c"),
                str(PLUGIN_DIR / "src" / "af_overlay_menu.c"),
                str(PLUGIN_DIR / "src" / "af_overlay_scene.c"),
                str(PLUGIN_DIR / "src" / "af_text.c"),
                str(PLUGIN_DIR / "tests" / "af_overlay_policy_test.c"),
                "-o", str(exe),
            ]
            subprocess.run(cmd, check=True)
            out = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
            self.assertIn("ALL AF OVERLAY POLICY TESTS PASSED!", out.stdout)


if __name__ == "__main__":
    unittest.main()
