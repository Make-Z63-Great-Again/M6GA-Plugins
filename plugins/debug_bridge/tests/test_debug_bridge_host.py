"""Host tests for the debug_bridge plugin (manifest, README, wire ABI sizes)."""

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


class DebugBridgeHostTests(unittest.TestCase):
    def test_manifest_and_readme(self) -> None:
        manifest = json.loads((PLUGIN_DIR / "plugin.json").read_text(encoding="utf-8"))
        self.assertEqual(manifest["schema"], "m6ga.plugin/v1")
        self.assertEqual(manifest["id"], "debug_bridge")
        self.assertEqual(manifest["kind"], "portable")
        self.assertEqual(manifest["target"], "portable")
        self.assertIn("@Ran-ying", manifest["maintainers"])
        self.assertEqual(manifest["requires"], ["service:camera.debug.control"])
        self.assertEqual(manifest.get("period_ms"), 8)
        self.assertEqual(manifest.get("optimize"), "2")
        for key in ("includes", "sources"):
            for rel in manifest.get(key, []):
                self.assertNotIn("..", Path(rel).parts, rel)
        self.assertNotIn("..", Path(manifest["entry"]).parts)

        readme = (PLUGIN_DIR / "README.md").read_text(encoding="utf-8")
        for heading in REQUIRED_HEADINGS:
            self.assertIn(heading, readme)
        self.assertIn("@Ran-ying", readme)
        self.assertIn("camera.debug.control", readme)

    def test_runtime_rejects_incompatible_service(self) -> None:
        sdk = Path(os.environ.get("FENESTRA_SDK_DIR", ""))
        cc = find_cc()
        if not cc or not (sdk / "src/memory.c").is_file():
            self.skipTest("host compiler and SDK checkout required")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "bridge_test.exe"
            subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                            f"-I{sdk / 'include'}", f"-I{PLUGIN_DIR / 'include'}",
                            str(PLUGIN_DIR / "tests/runtime.c"), str(sdk / "src/memory.c"),
                            str(PLUGIN_DIR / "src/dbg_sha256.c"), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

    def test_debug_control_abi_static_asserts(self) -> None:
        cc = find_cc()
        if not cc:
            self.skipTest("no host C compiler found")
        with tempfile.TemporaryDirectory() as tmp:
            stub_svc = Path(tmp) / "fenestra_services.h"
            stub_svc.write_text("#define FX_SERVICE_BYTES 768u\n", encoding="utf-8")
            driver = Path(tmp) / "abi_check.c"
            driver.write_text(
                '#include "fenestra_debug_control.h"\n'
                '#include <assert.h>\n'
                '#include <stdio.h>\n'
                'int main(void) {\n'
                '    assert(sizeof(FxZ63DebugControlCall) == 536u);\n'
                '    assert(sizeof(FxZ63DebugControlPtpDrop) == 24u);\n'
                '    assert(sizeof(FxZ63DebugControlPtpRequest) <= FX_SERVICE_BYTES);\n'
                '    assert(sizeof(FxZ63DebugControlPtpCommit) <= FX_SERVICE_BYTES);\n'
                '    assert(sizeof(FxZ63DebugBulkFd) == 56u);\n'
                '    assert(sizeof(FxZ63DebugPortFacts) == 56u);\n'
                '    assert(sizeof(FxZ63DebugRawDirPage) <= FX_SERVICE_BYTES);\n'
                '    assert(FX_Z63_DEBUG_CONTROL_VERSION == 2u);\n'
                '    assert(FX_Z63_DEBUG_CONTROL_ABI == 2u);\n'
                '    assert(FX_Z63_DEBUG_PROTOCOL_VERSION == 2u);\n'
                '    assert(FX_Z63_DEBUG_SCREENSHOT == 38u);\n'
                '    assert(FX_Z63_DBG_IO_SCREEN_CAPTURE == 64u);\n'
                '    assert(FX_Z63_DBG_IO_SCREEN_READ_COMMIT == 65u);\n'
                '    assert(sizeof(FxZ63DebugStatus) == 56u);\n'
                '    assert(sizeof(FxZ63DebugFsBegin) == 104u);\n'
                '    assert(sizeof(FxZ63DebugFsListEntry) == 64u);\n'
                '    assert(sizeof(FxZ63DebugBackupRecord) == 64u);\n'
                '    puts("PASS debug_bridge ABI");\n'
                '    return 0;\n'
                '}\n',
                encoding="utf-8",
            )
            exe = Path(tmp) / ("abi_check.exe" if os.name == "nt" else "abi_check")
            cmd = [
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", tmp,
                "-I", str(PLUGIN_DIR / "include"),
                str(driver),
                "-o", str(exe),
            ]
            subprocess.run(cmd, check=True)
            out = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
            self.assertIn("PASS debug_bridge ABI", out.stdout)


if __name__ == "__main__":
    unittest.main()
