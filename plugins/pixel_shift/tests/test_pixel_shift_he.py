"""Offline VCGH decoder checks. Real NEF and full-frame LE reference are optional."""

import os
import subprocess
import tempfile
import unittest
from pathlib import Path

from test_pixel_shift_host import PLUGIN_DIR, TESTS_DIR, find_cc, host_env


class PixelShiftHeTests(unittest.TestCase):
    def test_he_decoder(self):
        cc = find_cc()
        if not cc:
            self.skipTest("no host C compiler available")
        env = host_env(cc)
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ("he.exe" if os.name == "nt" else "he")
            subprocess.run([
                cc, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                f"-I{PLUGIN_DIR / 'include'}", str(PLUGIN_DIR / "src/pixel_shift_he.c"),
                str(PLUGIN_DIR / "src/pixel_shift_nef.c"), str(PLUGIN_DIR / "src/pixel_shift_policy.c"),
                str(PLUGIN_DIR / "src/pixel_shift_he_merge.c"), str(PLUGIN_DIR / "src/nefx_merge_core.c"),
                str(TESTS_DIR / "pixel_shift_he_test.c"), "-o", str(exe),
            ], check=True, env=env)
            subprocess.run([str(exe)], check=True, env=env)
            sample = env.get("PXS_NEF_SAMPLE")
            reference = env.get("PXS_HE_REFERENCE")
            if reference and not sample:
                self.fail("PXS_HE_REFERENCE requires PXS_NEF_SAMPLE")
            if sample:
                subprocess.run([str(exe), sample] + ([reference] if reference else []), check=True, env=env)
