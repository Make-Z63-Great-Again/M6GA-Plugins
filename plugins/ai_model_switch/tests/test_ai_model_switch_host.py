"""Host tests for the ai_model_switch plugin (manifest, README, C policy)."""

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


class AiModelSwitchHostTests(unittest.TestCase):
    def test_manifest_and_readme(self) -> None:
        manifest = json.loads((PLUGIN_DIR / "plugin.json").read_text(encoding="utf-8"))
        self.assertEqual(manifest["schema"], "m6ga.plugin/v1")
        self.assertEqual(manifest["id"], "ai_model_switch")
        self.assertEqual(manifest["kind"], "portable")
        self.assertEqual(manifest["target"], "portable")
        self.assertIn("@Ran-ying", manifest["maintainers"])
        self.assertIn("service:camera.ai.model", manifest["requires"])
        self.assertIn("service:camera.plugin.callback", manifest["requires"])
        self.assertIn("service:z63.menu", manifest["requires"])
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
        self.assertIn("camera.ai.model", readme)

    def test_module_callbacks_and_ui(self) -> None:
        cc = find_cc()
        sdk = Path(os.environ.get("FENESTRA_SDK_DIR", "")) / "include"
        if not cc or not (sdk / "fenestra_sdk.h").is_file():
            self.skipTest("requires host compiler and FENESTRA_SDK_DIR")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "ai_module_test.exe"
            for layout in ("legacy", "birdfind", None):
                with self.subTest(layout=layout):
                    subprocess.run([
                        cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", str(sdk),
                        *(["-DTEST_BIRDFIND"] if layout == "birdfind" else []),
                        *(["-Itests"] if layout else []), "-Iinclude", "-Isrc",
                        "src/ai_models_policy.c", "tests/ai_module_test.c", "-o", str(exe),
                    ], cwd=PLUGIN_DIR, check=True)
                    subprocess.run([str(exe)], check=True)

    def test_c_policy_with_synthetic_layout(self) -> None:
        cc = find_cc()
        if not cc:
            self.skipTest("no host C compiler found")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ("ai_models_policy_test.exe" if os.name == "nt" else "ai_models_policy_test")
            cmd = [
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", str(PLUGIN_DIR / "tests"),
                "-I", str(PLUGIN_DIR / "include"),
                str(PLUGIN_DIR / "src" / "ai_models_policy.c"),
                str(PLUGIN_DIR / "tests" / "ai_models_policy_test.c"),
                "-o", str(exe),
            ]
            subprocess.run(cmd, check=True)
            out = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
            self.assertIn("PASS ai model policy", out.stdout)

    def test_c_policy_fail_closed_without_layout(self) -> None:
        cc = find_cc()
        if not cc:
            self.skipTest("no host C compiler found")
        with tempfile.TemporaryDirectory() as tmp:
            driver = Path(tmp) / "fail_closed.c"
            driver.write_text(
                '#include "ai_models_policy.h"\n'
                '#include <assert.h>\n'
                '#include <stdio.h>\n'
                '#include <string.h>\n'
                'int main(void) {\n'
                '    FxZ63AiApply req;\n'
                '    assert(ai_models_layout_present() == 0);\n'
                '    assert(strstr(ai_slot_unavailable_hint(FX_Z63_AI_SLOT_AIRPLANE), "\\xe5\\xb8\\x83\\xe5\\xb1\\x80\\xe8\\xa1\\xa8") != NULL);\n'
                '    assert(!ai_build_apply(&req, FX_Z63_AI_SLOT_BIRD, FX_Z63_AI_VARIANT_BIRD_V4, 0));\n'
                '    assert(!ai_build_apply_on_drive(&req, FX_Z63_AI_SLOT_AIRPLANE, FX_Z63_AI_VARIANT_OPT, 0, \'B\'));\n'
                '    assert(ai_spec(FX_Z63_AI_SLOT_BIRD)->stock_va == 0u);\n'
                '    puts("PASS ai model fail-closed");\n'
                '    return 0;\n'
                '}\n',
                encoding="utf-8",
            )
            exe = Path(tmp) / ("fail_closed.exe" if os.name == "nt" else "fail_closed")
            cmd = [
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", str(PLUGIN_DIR / "include"),
                str(PLUGIN_DIR / "src" / "ai_models_policy.c"),
                str(driver),
                "-o", str(exe),
            ]
            subprocess.run(cmd, check=True)
            out = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
            self.assertIn("PASS ai model fail-closed", out.stdout)


if __name__ == "__main__":
    unittest.main()
