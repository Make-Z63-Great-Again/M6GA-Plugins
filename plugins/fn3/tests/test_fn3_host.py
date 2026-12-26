"""Host tests for the fn3 plugin (manifest, README, C config policy)."""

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


class Fn3HostTests(unittest.TestCase):
    def test_manifest_and_readme(self) -> None:
        manifest = json.loads((PLUGIN_DIR / "plugin.json").read_text(encoding="utf-8"))
        self.assertEqual(manifest["schema"], "m6ga.plugin/v1")
        self.assertEqual(manifest["id"], "fn3")
        self.assertEqual(manifest["kind"], "portable")
        self.assertEqual(manifest["target"], "portable")
        self.assertIn("@Ran-ying", manifest["maintainers"])
        self.assertIn("service:camera.plugin.callback", manifest["requires"])
        self.assertIn("service:camera.controls.fn3", manifest["requires"])
        self.assertIn("service:z63.menu", manifest["requires"])
        self.assertIn("service:z63.gate", manifest["requires"])
        self.assertIs(manifest["switch"]["default"], False)
        self.assertEqual(manifest["menu"]["id"], "fn3.gate")
        for lang in ("zh", "en"):
            help_text = manifest["menu"][f"help_{lang}"]
            self.assertTrue(help_text)
            self.assertLessEqual(len(help_text.encode("utf-16-le")), 60)
        menus = manifest["menus"]
        self.assertEqual(menus["extensions_switch"]["control"], "toggle")
        self.assertEqual([(r["place"], r["control"]) for r in menus["native_menus"]], [
            ("native_page:2:0x01e5", "status"), ("native_page:2:0x01ee", "status"),
            ("native_page:2:0x0211", "status"),
        ])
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
        self.assertIn("camera.controls.fn3", readme)

    def test_module_callbacks(self) -> None:
        cc = find_cc()
        sdk = Path(os.environ.get("FENESTRA_SDK_DIR", "")) / "include"
        if not cc or not (sdk / "fenestra_sdk.h").is_file():
            self.skipTest("requires host compiler and FENESTRA_SDK_DIR")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "fn3_module_test.exe"
            subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(sdk),
                "-Iinclude", "-Isrc", "src/fn3_policy.c", "tests/fn3_module_test.c",
                "-o", str(exe),
            ], cwd=PLUGIN_DIR, check=True)
            subprocess.run([str(exe)], check=True)

    def test_input_route_lifecycle(self) -> None:
        cc = find_cc()
        sdk = Path(os.environ.get("FENESTRA_SDK_DIR", "")) / "include"
        if not cc or not (sdk / "fenestra_sdk.h").is_file():
            self.skipTest("requires host compiler and FENESTRA_SDK_DIR")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "fn3_input_test.exe"
            subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(sdk),
                "-Iinclude", "-Isrc", "src/fn3_policy.c", "tests/fn3_input_test.c",
                "-o", str(exe),
            ], cwd=PLUGIN_DIR, check=True)
            subprocess.run([str(exe)], check=True)

    def test_c_policy(self) -> None:
        cc = find_cc()
        if not cc:
            self.skipTest("no host C compiler found")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ("fn3_policy_test.exe" if os.name == "nt" else "fn3_policy_test")
            cmd = [
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", str(PLUGIN_DIR / "include"),
                str(PLUGIN_DIR / "src" / "fn3_policy.c"),
                str(PLUGIN_DIR / "tests" / "fn3_policy_test.c"),
                "-o", str(exe),
            ]
            subprocess.run(cmd, check=True)
            out = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
            self.assertIn("PASS fn3 config roundtrip and key routing", out.stdout)


if __name__ == "__main__":
    unittest.main()
