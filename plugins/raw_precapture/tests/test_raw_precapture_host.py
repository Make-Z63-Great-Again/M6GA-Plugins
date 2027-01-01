"""Host unit tests for the portable raw_precapture plugin."""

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
#include "raw_pc_policy.h"
#include "raw_pc_ring.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    raw_pc_ring_t ring;
    raw_pc_ring_init(&ring);
    assert(raw_pc_ring_pin(&ring, 0u, 1u) == RAW_PC_RING_INVALID);
    for (uint32_t i = 1u; i <= RAW_PC_RING_SLOTS; ++i)
        assert(raw_pc_ring_pin(&ring, (uintptr_t)i, i * 10u) == RAW_PC_RING_OK);
    assert(ring.used == RAW_PC_RING_SLOTS);
    assert(raw_pc_ring_pin(&ring, (uintptr_t)1u, 99u) == RAW_PC_RING_DUPLICATE);
    assert(raw_pc_ring_pin(&ring, (uintptr_t)99u, 99u) == RAW_PC_RING_FULL);
    assert(ring.rejected == 1u);
    ring.rejected = UINT32_MAX;
    assert(raw_pc_ring_pin(&ring, 100u, 99u) == RAW_PC_RING_FULL);
    assert(ring.rejected == UINT32_MAX);
    assert(raw_pc_ring_holds(&ring, (uintptr_t)4u));
    assert(raw_pc_ring_unpin(&ring, (uintptr_t)4u) == (uintptr_t)4u);
    assert(raw_pc_ring_unpin(&ring, (uintptr_t)4u) == 0u);
    assert(!raw_pc_ring_holds(&ring, (uintptr_t)4u));

    assert(raw_pc_release_in_hsfc(RAW_PC_C30));
    assert(raw_pc_release_in_hsfc(RAW_PC_C15));
    assert(!raw_pc_release_in_hsfc(2u));
    assert(raw_pc_he_release(RAW_PC_C60, RAW_PC_COMP_HE));
    assert(raw_pc_he_release(RAW_PC_C120, RAW_PC_COMP_HE_STAR));
    assert(!raw_pc_he_release(RAW_PC_C60, 1u));

    raw_pc_quality_shadow_t shadow = {RAW_PC_TYPE_RAW, RAW_PC_COMP_HE, 2u, 1u};
    assert(raw_pc_combo_enabled(RAW_PC_C30, &shadow, 1));
    assert(!raw_pc_combo_enabled(RAW_PC_C30, &shadow, 0));
    shadow.type = RAW_PC_TYPE_RAWJPEG;
    assert(raw_pc_combo_enabled(RAW_PC_C120, &shadow, 1));
    shadow.star = 2u;
    assert(!raw_pc_combo_enabled(RAW_PC_C30, &shadow, 1));
    shadow.star = 0u;
    shadow.type = RAW_PC_TYPE_JPEG;
    assert(!raw_pc_combo_enabled(RAW_PC_C30, &shadow, 1));
    raw_pc_id_list_t ids = {.groups = 2u, .counts = {1u, 3u}, .ids = {{2u}}};
    assert(!raw_pc_has_raw(&ids));
    ids.counts[1] = 0u;
    assert(raw_pc_has_raw(&ids));
    uint32_t mode = 99u;
    assert(raw_pc_selection(RAW_PC_C30, RAW_PC_TYPE_RAW, RAW_PC_COMP_HE, &mode));
    assert(mode == RAW_PC_FRAME_MODE_RAW);
    assert(raw_pc_selection(RAW_PC_C30, RAW_PC_TYPE_RAWJPEG, RAW_PC_COMP_HE_STAR, &mode));
    assert(mode == RAW_PC_FRAME_MODE_RAWJPEG);
    assert(!raw_pc_selection(RAW_PC_C30, RAW_PC_TYPE_JPEG, RAW_PC_COMP_HE, &mode));

    assert(raw_pc_stock_hsfc(1u, 0u, RAW_PC_C30) == 1u);
    assert(raw_pc_hsfc(1u, 1, RAW_PC_C30, RAW_PC_COMP_HE) == 1u);
    assert(raw_pc_hsfc(1u, 0, RAW_PC_C30, RAW_PC_COMP_HE) == 1u);
    assert(raw_pc_combo(1u, RAW_PC_FRAME_MODE_RAW) == RAW_PC_COMBO_JPEG);
    assert(raw_pc_combo(0u, RAW_PC_FRAME_MODE_RAW) == RAW_PC_FRAME_MODE_RAW);
    assert(raw_pc_exit_restore_needed(1u, RAW_PC_FRAME_MODE_RAW));
    assert(!raw_pc_exit_restore_needed(RAW_PC_C30, RAW_PC_FRAME_MODE_RAW));

    assert(raw_pc_display_quality(RAW_PC_C30, RAW_PC_TYPE_RAW, RAW_PC_COMP_HE, 0u, 1) == RAW_PC_EFF_RAW);
    assert(raw_pc_display_quality(RAW_PC_C30, RAW_PC_TYPE_RAWJPEG, RAW_PC_COMP_HE, 2u, 1) == 2u);
    assert(raw_pc_display_quality(RAW_PC_C30, RAW_PC_TYPE_JPEG, RAW_PC_COMP_HE, 1u, 1) == 6u);
    assert(raw_pc_display_quality(RAW_PC_C30, RAW_PC_TYPE_RAW, RAW_PC_COMP_HE, 0u, 0) == RAW_PC_DISPLAY_NONE);

    uint32_t keys[2] = {0x1111u, RAW_PC_KEY_EFF_QUALITY};
    int32_t vals[2] = {7, 5};
    assert(raw_pc_quality_batch(0, keys, vals, 2u, RAW_PC_EFF_RAW) == 0);
    assert(vals[0] == 7 && vals[1] == (int32_t)RAW_PC_EFF_RAW);

    raw_pc_strip_t strip = {
        RAW_PC_STRIP_FORMAT0, RAW_PC_STRIP_FORMAT1,
        (6064u | (4040u << 16)), 9186816u, 0x2000u, 1
    };
    uint32_t reason = 99u;
    assert(raw_pc_strip_check(&strip, &reason) == 9186816u && reason == RAW_PC_REFUSE_OK);
    strip.dims = (4032u | (2688u << 16));
    assert(raw_pc_strip_check(&strip, &reason) == 0u && reason == RAW_PC_REFUSE_STRIP_DIMS);
    strip.dims = (6064u | (4040u << 16));
    assert(raw_pc_restore_needed((uintptr_t)0x55u, 0, 0u));
    strip.payload = 0x2001u;
    assert(raw_pc_strip_check(&strip, &reason) == 0u && reason == RAW_PC_REFUSE_STRIP_PAYLOAD);
    strip.payload = 0x2000u;

    raw_pc_ring_init(&ring);
    uintptr_t slot = 0u;
    assert(raw_pc_keep_plan(&ring, 1, 1, 1, 1, (uintptr_t)0x55u, 1u, &slot) == RAW_PC_KEEP_PINNED);
    assert(slot == (uintptr_t)0x55u && ring.kept == 1u);
    assert(raw_pc_restore_needed(slot, 1, 0u));
    assert(raw_pc_fill_ready(1, 1, 1, 1, 1, 1, &strip, &ring, (uintptr_t)0x55u));
    raw_pc_raw_desc_t desc = {0};
    assert(raw_pc_fill_descriptor(&strip, &desc) && desc.bytes == 9186816u);
    assert(raw_pc_fill_complete(&ring, (uintptr_t)0x55u));
    assert(ring.published == 1u && ring.used == 0u);

    assert(raw_pc_preview_ready(1, RAW_PC_PREVIEW_TYPE, (100u | (100u << 16)), 512u, 1024u, 0x1000u, 1));
    assert(!raw_pc_preview_ready(0, RAW_PC_PREVIEW_TYPE, (100u | (100u << 16)), 512u, 1024u, 0x1000u, 1));

    printf("RAW_PRECAPTURE HOST TESTS PASS\n");
    return 0;
}
"""


class RawPrecaptureHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR, allow_prerelease=True)
        if not manifest["compat"]["verified_hardware"]:
            with self.assertRaisesRegex(SystemExit, "verified_hardware"):
                bp.validate_manifest(PLUGIN_DIR)
        self.assertEqual(manifest["menus"]["extensions_switch"]["place"], "cat_photo")
        self.assertEqual(manifest["menus"]["native_menus"][0]["place"], "native_page:2:0x002e")
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "raw_precapture")
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertFalse(manifest["switch"]["default"])
        for req in manifest["requires"]:
            self.assertTrue(req.startswith("service:"), req)
        for inc in manifest.get("includes", []):
            self.assertNotIn("..", Path(inc).parts)
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/raw_precapture/plugin.json",
                "plugins/raw_precapture/src/module.c",
                "plugins/raw_precapture/README.md",
            ])
        )

    def test_runtime_gate_and_menu(self) -> None:
        sdk = Path(os.environ.get("FENESTRA_SDK_DIR", "")) / "include"
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc or not (sdk / "fenestra_sdk.h").is_file():
            self.skipTest("host compiler and FENESTRA_SDK_DIR required")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "raw_runtime.exe"
            subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                            f"-I{PLUGIN_DIR / 'include'}", f"-I{sdk}",
                            *map(str, (PLUGIN_DIR / "src").glob("*.c")),
                            str(PLUGIN_DIR / "tests/runtime.c"), "-o", str(exe)], check=True)
            subprocess.run([str(exe)], check=True)

    def test_policy_and_ring_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            driver = tdir / "driver.c"
            driver.write_text(POLICY_TEST_C, encoding="utf-8")
            exe = tdir / "raw_precapture_test.exe"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "src/raw_pc_ring.c"),
                    str(PLUGIN_DIR / "src/raw_pc_policy.c"),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("RAW_PRECAPTURE HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
