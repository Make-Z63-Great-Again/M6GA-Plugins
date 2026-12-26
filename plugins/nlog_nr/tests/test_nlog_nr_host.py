"""Host unit tests for the portable nlog_nr plugin."""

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
#include "nlog_nr_policy.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    assert(nlog_nr_tier_valid(NLOG_NR_TIER_OFF));
    assert(nlog_nr_tier_valid(NLOG_NR_TIER_HIGH));
    assert(!nlog_nr_tier_valid(NLOG_NR_TIER_COUNT));
    assert(nlog_nr_file_type_supported(NLOG_NR_FILE_H265));
    assert(nlog_nr_file_type_supported(NLOG_NR_FILE_PRORES));
    assert(!nlog_nr_file_type_supported(6u));

    nlog_nr_state st = {0};
    assert(!nlog_nr_active(&st));
    st.master = 1u;
    st.allow_nlog_nr = 1u;
    assert(!nlog_nr_active(&st));

    st.allow_log_type = 1u;
    st.log_type_selected = 1u;
    st.log_type = NLOG_NR_LOG_SLOG3;
    assert(!nlog_nr_active(&st));
    st.log_type = NLOG_NR_LOG_NLOG;
    assert(nlog_nr_active(&st));

    assert(!nlog_nr_seed_from_native(&st, 0, NLOG_NR_TIER_LOW));
    assert(!nlog_nr_seed_from_native(&st, 1, NLOG_NR_TIER_COUNT));
    assert(nlog_nr_seed_from_native(&st, 1, NLOG_NR_TIER_NORMAL));
    assert(nlog_nr_selected_tier(&st) == NLOG_NR_TIER_NORMAL);

    assert(nlog_nr_r115_result(&st, NLOG_NR_TONE_H265, NLOG_NR_STOCK_TONE_SHARED) == 0u);
    assert(nlog_nr_r115_result(&st, NLOG_NR_TONE_PRORES, NLOG_NR_STOCK_TONE_SHARED) == 0u);
    assert(nlog_nr_r115_result(&st, NLOG_NR_TONE_OTHER, NLOG_NR_STOCK_TONE_SHARED) == NLOG_NR_STOCK_TONE_SHARED);
    assert(nlog_nr_r115_result(&st, NLOG_NR_TONE_H265, 1u) == 1u);

    assert(nlog_nr_frame_should_apply(&st, 1, 1, NLOG_NR_STOCK_TONE_SHARED, 1, NLOG_NR_FILE_H265));
    assert(!nlog_nr_frame_should_apply(&st, 1, 1, NLOG_NR_STOCK_TONE_SHARED, 1, 6u));
    nlog_nr_frame_result fr = nlog_nr_frame_result_for(NLOG_NR_TIER_HIGH);
    assert(fr.level == NLOG_NR_TIER_HIGH && fr.nr_enabled == 1u);
    fr = nlog_nr_frame_result_for(99u);
    assert(fr.level == NLOG_NR_TIER_OFF && fr.nr_enabled == 0u);

    nlog_nr_apply_plan plan = nlog_nr_plan_apply(&st, NLOG_NR_TIER_COUNT, 0);
    assert(plan.result == NLOG_NR_ERR_LEVEL);
    plan = nlog_nr_plan_apply(&st, NLOG_NR_TIER_LOW, 1);
    assert(plan.result == NLOG_NR_ERR_BUSY);
    plan = nlog_nr_plan_apply(&st, NLOG_NR_TIER_LOW, 0);
    assert(plan.result == NLOG_NR_OK && plan.read_current == 1u && plan.tier == NLOG_NR_TIER_LOW);

    assert(nlog_nr_check_write(1, 1, 1u, 1u) == NLOG_NR_OK);
    assert(nlog_nr_check_write(0, 1, 1u, 1u) == NLOG_NR_ERR_WRITE);
    assert(nlog_nr_check_write(1, 1, 2u, 1u) == NLOG_NR_ERR_READBACK);
    assert(nlog_nr_apply_rollback(NLOG_NR_ERR_READBACK));
    assert(!nlog_nr_apply_rollback(NLOG_NR_OK));

    nlog_nr_commit_apply(&st, NLOG_NR_TIER_NORMAL, NLOG_NR_TIER_LOW);
    nlog_nr_commit_apply(&st, NLOG_NR_TIER_LOW, NLOG_NR_TIER_HIGH);
    assert(st.saved_valid && st.saved_level == NLOG_NR_TIER_NORMAL);
    assert(st.nlog_nr == NLOG_NR_TIER_HIGH);

    nlog_nr_restore_plan rp = nlog_nr_plan_restore(&st);
    assert(rp.result == NLOG_NR_OK && rp.needs_write && rp.level == NLOG_NR_TIER_NORMAL);
    assert(nlog_nr_check_restore_write(&st, 1, 1, NLOG_NR_TIER_NORMAL) == NLOG_NR_OK);
    nlog_nr_commit_restore(&st);
    assert(!st.saved_valid);
    rp = nlog_nr_plan_restore(&st);
    assert(rp.result == NLOG_NR_OK && !rp.needs_write);

    printf("NLOG_NR HOST TESTS PASS\n");
    return 0;
}
"""


class NlogNrHostTests(unittest.TestCase):
    def test_module_on_host(self) -> None:
        sdk = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk or not (Path(sdk) / "include/fenestra_sdk.h").is_file():
            self.skipTest("FENESTRA_SDK_DIR with fenestra_sdk.h not set")
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "module.exe"
            subprocess.run([
                cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                f"-I{PLUGIN_DIR / 'include'}", f"-I{Path(sdk) / 'include'}",
                *sorted((PLUGIN_DIR / "src").glob("*.c")),
                PLUGIN_DIR / "tests/nlog_nr_module_test.c", "-o", exe,
            ], check=True)
            subprocess.run([exe], check=True, timeout=10)

    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "nlog_nr")
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertFalse(manifest["switch"]["default"])
        for req in manifest["requires"]:
            self.assertTrue(req.startswith("service:"), req)
        for inc in manifest.get("includes", []):
            self.assertNotIn("..", Path(inc).parts)
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/nlog_nr/plugin.json",
                "plugins/nlog_nr/src/module.c",
                "plugins/nlog_nr/README.md",
            ])
        )

    def test_policy_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            driver = tdir / "driver.c"
            driver.write_text(POLICY_TEST_C, encoding="utf-8")
            exe = tdir / "nlog_nr_test.exe"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "src/nlog_nr_policy.c"),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("NLOG_NR HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
