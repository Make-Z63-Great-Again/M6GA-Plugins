"""Host unit tests for the portable blacklevel plugin."""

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

POLICY_TEST_C = r"""
#include "blacklevel_policy.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    blacklevel_context_t valid = {BLACKLEVEL_MODE_FIRST, 0u, 0u};
    blacklevel_context_t valid_hi = {BLACKLEVEL_MODE_LAST, 0u, 0u};
    blacklevel_context_t low = {BLACKLEVEL_MODE_FIRST - 1u, 0u, 0u};
    blacklevel_context_t high = {BLACKLEVEL_MODE_LAST + 1u, 0u, 0u};
    blacklevel_context_t inhibited = {BLACKLEVEL_MODE_FIRST, 1u, 0u};
    blacklevel_context_t aux1 = {BLACKLEVEL_MODE_FIRST, 0u, 1u};

    assert(blacklevel_mode_ok(&valid));
    assert(blacklevel_mode_ok(&valid_hi));
    assert(!blacklevel_mode_ok(NULL));
    assert(!blacklevel_mode_ok(&low));
    assert(!blacklevel_mode_ok(&high));
    assert(!blacklevel_mode_ok(&inhibited));

    assert(blacklevel_gain_action(1, 0u) == BLACKLEVEL_SEND_FAST);
    assert(blacklevel_gain_action(0, 0u) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_gain_action(1, 1u) == BLACKLEVEL_SEND_NONE);

    assert(blacklevel_publish_action(1, 0u, 1u, 0u, &valid, 1u, 0u) == BLACKLEVEL_SEND_SLOW);
    assert(blacklevel_publish_action(0, 0u, 1u, 0u, &valid, 1u, 0u) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_publish_action(1, 1u, 1u, 0u, &valid, 1u, 0u) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_publish_action(1, 0u, 0u, 0u, &valid, 1u, 0u) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_publish_action(1, 0u, 1u, 4u, &valid, 1u, 0u) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_publish_action(1, 0u, 1u, 0u, &valid, 2u, 0u) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_publish_action(1, 0u, 1u, 0u, &valid, 1u, 1u) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_publish_action(1, 0u, 1u, 0u, &aux1, 1u, 0u) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_publish_action(1, 0u, 1u, 0u, &inhibited, 1u, 0u) == BLACKLEVEL_SEND_NONE);

    assert(blacklevel_pass_action(1, 0u, 2u, 0u, &valid) == BLACKLEVEL_SEND_SLOW);
    assert(blacklevel_pass_action(1, 0u, 1u, 0u, &valid) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_pass_action(1, 0u, 2u, 1u, &valid) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_pass_action(1, 0u, 2u, 0u, &inhibited) == BLACKLEVEL_SEND_NONE);

    assert(blacklevel_start_action(1, 0u, &valid) == BLACKLEVEL_SEND_SLOW);
    assert(blacklevel_start_action(1, 0u, &low) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_start_action(1, 0u, &inhibited) == BLACKLEVEL_SEND_NONE);

    assert(blacklevel_capture_action(1, 0u, &valid, 1) == BLACKLEVEL_SEND_SLOW);
    assert(blacklevel_capture_action(1, 0u, &valid, 0) == BLACKLEVEL_SEND_NONE);
    assert(blacklevel_capture_action(1, 0u, &inhibited, 1) == BLACKLEVEL_SEND_SLOW);
    assert(blacklevel_capture_action(1, 0u, &high, 1) == BLACKLEVEL_SEND_NONE);

    uint8_t bytes[BLACKLEVEL_FRAME_BYTES] = {0};
    assert(blacklevel_packet_bytes(BLACKLEVEL_SEND_FAST, bytes) == 1);
    assert(bytes[0] == 0x81u && bytes[1] == 0x28u && bytes[2] == 0x30u && bytes[3] == 0x08u);
    assert(blacklevel_packet_bytes(BLACKLEVEL_SEND_SLOW, bytes) == 1);
    assert(bytes[0] == 0x81u && bytes[1] == 0x28u && bytes[2] == 0x30u && bytes[3] == 0x01u);
    assert(blacklevel_packet_bytes(BLACKLEVEL_SEND_NONE, bytes) == 0);
    assert(blacklevel_packet_bytes(BLACKLEVEL_SEND_FAST, NULL) == 0);

    printf("BLACKLEVEL HOST TESTS PASS\n");
    return 0;
}
"""


class BlacklevelHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "blacklevel")
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertFalse(manifest["switch"]["default"])
        self.assertEqual(manifest["switch"]["group"], "photo")
        self.assertEqual(manifest["category"], "photo")
        self.assertEqual(manifest["menus"]["extensions_switch"]["place"], "cat_photo")
        self.assertEqual(manifest["menu"]["place"], "native_monitor_assist")
        for req in manifest["requires"]:
            self.assertTrue(req.startswith("service:"), req)
        for inc in manifest.get("includes", []):
            self.assertNotIn("..", Path(inc).parts)
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/blacklevel/plugin.json",
                "plugins/blacklevel/src/module.c",
                "plugins/blacklevel/README.md",
            ])
        )

    def test_runtime_replies(self) -> None:
        sdk = Path(os.environ.get("FENESTRA_SDK_DIR", "")) / "include"
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc or not (sdk / "fenestra_sdk.h").is_file():
            self.skipTest("host compiler and FENESTRA_SDK_DIR required")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "runtime.exe"
            subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                            f"-I{PLUGIN_DIR / 'include'}", f"-I{sdk}",
                            str(PLUGIN_DIR / "src/blacklevel_policy.c"),
                            str(PLUGIN_DIR / "tests/runtime.c"), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

    def test_policy_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            driver = tdir / "driver.c"
            driver.write_text(POLICY_TEST_C, encoding="utf-8")
            exe = tdir / "blacklevel_test.exe"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "src/blacklevel_policy.c"),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("BLACKLEVEL HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
