"""Host unit tests for the portable opengate plugin."""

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
#include "fenestra_opengate_service.h"
#include "opengate_config.h"
#include "opengate_policy.h"
#include <assert.h>
#include <stdio.h>

_Static_assert(sizeof(og_policy_config_t) == sizeof(FxZ63OpenGatePolicy),
               "config and wire policy sizes must match");
_Static_assert(sizeof(og_policy_config_t) + sizeof(uint32_t) ==
               sizeof(FxZ63OpenGatePolicySet),
               "policy set layout must match");

int main(void) {
    og_policy_config_t cfg;
    assert(!og_policy_config(NULL));
    assert(og_policy_config(&cfg));
    assert(cfg.file_nraw == 6u);
    assert(cfg.file_h265_8 == 2u && cfg.file_h265_10 == 3u);
    assert(cfg.frame_map_count == 14u);
    assert((cfg.rate_praw_6k_mask & (1u << 6)) == 0u);
    assert((cfg.rate_nraw_6k_mask & (1u << 6)) != 0u);
    assert(cfg.prores_geom[2][0] == 6060u && cfg.prores_geom[2][2] == 4040u);

    assert(fx_z63_opengate_running_movie(2u, 6u));
    assert(!fx_z63_opengate_running_movie(1u, 6u));
    assert(fx_z63_opengate_kind_rule(OG_KIND_6K, 0u, 1u, 0u, 0u) == OG_KIND_6K);
    assert(fx_z63_opengate_kind_rule(OG_KIND_4K, 1u, 0u, 2u, 8u) == OG_KIND_4K);
    assert(fx_z63_opengate_kind_rule(OG_KIND_4K, 0u, 0u, 0u, 0u) == OG_KIND_OFF);

    assert(fx_z63_opengate_slots_allow(OG_KIND_6K, 6u, OG_KIND_6K, OG_NRAW_RATE_30));
    assert(!fx_z63_opengate_slots_allow(OG_KIND_6K, 6u, OG_KIND_4K, OG_NRAW_RATE_30));
    assert(fx_z63_opengate_slots_allow(OG_KIND_6K, 5u, 3u, 5u));
    assert(!fx_z63_opengate_slots_allow(OG_KIND_6K, 5u, 3u, 6u));
    assert(fx_z63_opengate_slots_allow(OG_KIND_4K, 4u, 1u, 3u));
    assert(!fx_z63_opengate_slots_allow(OG_KIND_4K, 4u, 4u, 1u));

    uint16_t vals[OG_SYNC_WORD_COUNT];
    for (uint32_t i = 0u; i < OG_SYNC_WORD_COUNT; ++i)
        vals[i] = og_sync_words[i].stock;
    assert(fx_z63_opengate_sync(OG_KIND_6K, vals, OG_SYNC_WORD_COUNT));
    assert(vals[0] == og_sync_words[0].open);
    assert(vals[6] == og_sync_words[6].open);
    assert(vals[8] == og_sync_words[8].stock);

    vals[0] = 0xbeefu;
    assert(!fx_z63_opengate_sync(OG_KIND_6K, vals, OG_SYNC_WORD_COUNT));
    assert(vals[0] == 0xbeefu);
    assert(vals[6] == og_sync_words[6].stock);

    /* N-RAW header: le32 IFD count and box >= 0x400. */
    uint8_t nh[0x400];
    for (uint32_t i = 0; i < sizeof(nh); ++i) nh[i] = 0u;
    const uint32_t be_box = 0x00461000u;
    nh[0] = (uint8_t)(be_box >> 24); nh[1] = (uint8_t)(be_box >> 16);
    nh[2] = (uint8_t)(be_box >> 8); nh[3] = (uint8_t)be_box;
    nh[4] = 'N'; nh[5] = 'R'; nh[6] = 'A'; nh[7] = 'W';
    nh[11] = 12u;
    nh[12] = 'N'; nh[13] = 'R'; nh[14] = 'F'; nh[15] = 'M';
    uint32_t p = 0x1cu;
    nh[p+3] = 17u; nh[p+4] = 'N'; nh[p+5] = 'R'; nh[p+6] = 'M'; nh[p+7] = 'T';
    nh[p+8] = 1u; nh[p+9] = 0x10u; nh[p+10] = 1u; nh[p+11] = 1u;
    uint16_t h6 = 3410u;
    nh[p+15] = (uint8_t)(h6 >> 8); nh[p+16] = (uint8_t)h6;
    p += 17u;
    nh[p+3] = 17u; nh[p+4] = 'N'; nh[p+5] = 'R'; nh[p+6] = 'M'; nh[p+7] = 'T';
    nh[p+8] = 1u; nh[p+9] = 0x90u; nh[p+11] = 0x0bu;
    nh[p+12] = 0u; nh[p+13] = 6u; nh[p+14] = 6u; nh[p+15] = 4u; nh[p+16] = 4u;
    p += 17u;
    nh[p+3] = 31u; nh[p+4] = 'N'; nh[p+5] = 'R'; nh[p+6] = 'M'; nh[p+7] = 'T';
    nh[p+8] = 2u; nh[p+11] = 1u;
    nh[p+13] = 'I'; nh[p+14] = 'I';
    nh[p+15] = 0x45u; nh[p+17] = 3u;
    nh[p+19] = 4u; /* little-endian count=4; big-endian reader saw 0x04000000 */
    nh[p+23] = 6u; nh[p+25] = 4u;
    uint16_t w6 = 6048u, r6 = 3402u;
    nh[p+27] = (uint8_t)w6; nh[p+28] = (uint8_t)(w6 >> 8);
    nh[p+29] = (uint8_t)r6; nh[p+30] = (uint8_t)(r6 >> 8);
    p += 31u;
    uint32_t fh = p - 0x14u;
    nh[0x17] = (uint8_t)fh; nh[0x16] = (uint8_t)(fh >> 8);
    nh[0x18] = 'N'; nh[0x19] = 'R'; nh[0x1a] = 'F'; nh[0x1b] = 'H';
    assert(fx_z63_opengate_fix_nraw_header(nh, sizeof(nh), OG_KIND_6K));
    assert(nh[0x1c + 15] == (4040u >> 8) && nh[0x1c + 16] == (4040u & 0xffu));
    nh[0] = 0u; nh[1] = 0u; nh[2] = 3u; nh[3] = 0xffu; /* box = 0x3ff < 0x400 */
    assert(!fx_z63_opengate_fix_nraw_header(nh, sizeof(nh), OG_KIND_6K));

    printf("OPENGATE HOST TESTS PASS\n");
    return 0;
}
"""


class OpengateHostTests(unittest.TestCase):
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
                PLUGIN_DIR / "tests/opengate_module_test.c", "-o", exe,
            ], check=True)
            subprocess.run([exe], check=True, timeout=10)

    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "opengate")
        self.assertEqual(manifest["maintainers"], ["@Ran-ying"])
        self.assertFalse(manifest["switch"]["default"])
        for req in manifest["requires"]:
            self.assertTrue(req.startswith("service:"), req)
        for inc in manifest.get("includes", []):
            self.assertNotIn("..", Path(inc).parts)
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/opengate/plugin.json",
                "plugins/opengate/src/module.c",
                "plugins/opengate/README.md",
            ])
        )

    def test_policy_and_config_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            driver = tdir / "driver.c"
            driver.write_text(POLICY_TEST_C, encoding="utf-8")
            exe = tdir / "opengate_test.exe"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "src/opengate_config.c"),
                    str(PLUGIN_DIR / "src/opengate_policy.c"),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("OPENGATE HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
