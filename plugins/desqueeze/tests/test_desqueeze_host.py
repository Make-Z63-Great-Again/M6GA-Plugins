"""Host unit tests for the portable desqueeze plugin."""

from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

PLUGIN_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = PLUGIN_DIR.parents[1]

POLICY_TEST_C = r"""
#include "desqueeze_policy.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    assert(fx_z63_desq_ratio_numerator(FX_Z63_DESQ_OFF) == 100u);
    assert(fx_z63_desq_ratio_numerator(FX_Z63_DESQ_125) == 125u);
    assert(fx_z63_desq_ratio_numerator(FX_Z63_DESQ_133) == 133u);
    assert(fx_z63_desq_ratio_numerator(FX_Z63_DESQ_150) == 150u);
    assert(fx_z63_desq_ratio_numerator(FX_Z63_DESQ_200) == 200u);
    assert(fx_z63_desq_ratio_numerator(FX_Z63_DESQ_COUNT) == 0u);

    uint16_t y0 = FX_Z63_DESQ_MOVIE_Y0;
    uint16_t y1 = FX_Z63_DESQ_MOVIE_Y1;
    assert(fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_200));
    assert((y0 & 1u) == 0u && (y1 & 1u) == 0u);
    assert(y1 - y0 == 288u);
    assert(!fx_z63_desq_fit_height(&y0, &y1, FX_Z63_DESQ_OFF));

    uint16_t oy0 = 0u, oy1 = 0u;
    assert(fx_z63_desq_fit_open_rows(FX_Z63_DESQ_200, &oy0, &oy1));
    assert((oy0 & 1u) == 0u && (oy1 & 1u) == 0u);
    assert(oy1 - oy0 == 340u);
    assert(!fx_z63_desq_fit_open_rows(FX_Z63_DESQ_OFF, &oy0, &oy1));

    uint32_t packed = 0u;
    assert(fx_z63_desq_pack_selection(y0, y1, oy0, oy1, &packed));
    assert(((packed & 0x7fu) << 1) == y0);
    assert((((packed >> 7) & 0x1ffu) << 1) == y1);
    assert((((packed >> 16) & 0x7fu) << 1) == oy0);
    assert((((packed >> 23) & 0x1ffu) << 1) == oy1);
    assert(!fx_z63_desq_pack_selection(55u, 630u, 0u, 682u, &packed));

    FxZ63DesqRect rect = {0u, FX_Z63_DESQ_MOVIE_Y0, FX_Z63_DESQ_MOVIE_WIDTH, FX_Z63_DESQ_MOVIE_Y1};
    uint64_t rows = 0u;
    assert(fx_z63_desq_window_in_scope(FX_Z63_DESQ_OUTPUT_LCD, FX_Z63_DESQ_MOVIE_CLASS, &rect));
    assert(fx_z63_desq_window_policy(1u, FX_Z63_DESQ_MOVIE_CLASS, &rect, FX_Z63_DESQ_150, &rows) ==
           FX_Z63_DESQ_WINDOW_IGNORE);
    FxZ63DesqRect bad = {0u, 0u, 1024u, 682u};
    assert(fx_z63_desq_window_policy(FX_Z63_DESQ_OUTPUT_LCD, FX_Z63_DESQ_MOVIE_CLASS, &bad,
                                     FX_Z63_DESQ_150, &rows) == FX_Z63_DESQ_WINDOW_CLEAR);
    assert(fx_z63_desq_window_policy(FX_Z63_DESQ_OUTPUT_LCD, FX_Z63_DESQ_MOVIE_CLASS, &rect,
                                     FX_Z63_DESQ_150, &rows) == FX_Z63_DESQ_WINDOW_APPLY);
    uint16_t ny0 = 0u, ny1 = 0u, sy0 = 0u, sy1 = 0u;
    assert(fx_z63_desq_active_mapping(FX_Z63_DESQ_150, rows, &ny0, &ny1, &sy0, &sy1));
    assert(ny0 == FX_Z63_DESQ_MOVIE_Y0 && ny1 == FX_Z63_DESQ_MOVIE_Y1);
    assert(sy0 == rect.y0 && sy1 == rect.y1 && (sy1 - sy0) < (ny1 - ny0));
    assert(!fx_z63_desq_active_mapping(FX_Z63_DESQ_OFF, rows, &ny0, &ny1, &sy0, &sy1));

    uint16_t mid = fx_z63_desq_map_y((uint16_t)((sy0 + sy1) / 2u), sy0, sy1, ny0, ny1);
    assert(mid >= ny0 && mid < ny1);
    assert(fx_z63_desq_scale_height(10u, (uint16_t)(sy1 - sy0), (uint16_t)(ny1 - ny0)) >= 10u);
    assert(fx_z63_desq_scale_height(0u, 100u, 200u) == 0u);

    FxZ63DesqLitRect lit = {0, 100, 20, 200};
    assert(fx_z63_desq_adjust_lit_points(&lit, 1u, 0, sy0, sy1));
    assert(lit.y1 > lit.y0);
    assert(!fx_z63_desq_adjust_lit_points(&lit, 1u, 0, 54u, 630u));

    uint32_t seen = FX_Z63_DESQ_OFF;
    assert(fx_z63_desq_mask_delta(FX_Z63_DESQ_OFF, &seen) == 0u);
    assert(fx_z63_desq_mask_delta(FX_Z63_DESQ_133, &seen) == FX_Z63_DESQ_MASK_CHANGE_BITS);
    assert(seen == FX_Z63_DESQ_133);
    assert(fx_z63_desq_mask_delta(FX_Z63_DESQ_133, &seen) == 0u);

    printf("DESQUEEZE HOST TESTS PASS\n");
    return 0;
}
"""


class DesqueezeHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "desqueeze")
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertFalse(manifest["switch"]["default"])
        for req in manifest["requires"]:
            self.assertTrue(req.startswith("service:"), req)
        for inc in manifest.get("includes", []):
            self.assertNotIn("..", Path(inc).parts)
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/desqueeze/plugin.json",
                "plugins/desqueeze/src/module.c",
                "plugins/desqueeze/README.md",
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
            exe = tdir / "desqueeze_test.exe"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "src/desqueeze_policy.c"),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("DESQUEEZE HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
