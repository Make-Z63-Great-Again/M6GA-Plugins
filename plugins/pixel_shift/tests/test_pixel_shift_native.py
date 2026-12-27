"""Exercise the pixel-shift native row against the actual SDK exchange layout."""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from test_pixel_shift_host import PLUGIN_DIR, TESTS_DIR, find_cc, host_env


class NativeMenuTests(unittest.TestCase):
    def test_native_list(self):
        sdk = os.environ.get("FENESTRA_SDK_DIR")
        cc = find_cc()
        if not sdk or not cc:
            self.skipTest("requires FENESTRA_SDK_DIR and a host C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / ("pixel_shift_native.exe" if os.name == "nt" else "pixel_shift_native")
            subprocess.run([
                cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-Wconversion", "-Wshadow",
                f"-I{PLUGIN_DIR / 'include'}", f"-I{Path(sdk) / 'include'}",
                str(PLUGIN_DIR / "src/pixel_shift_policy.c"), str(PLUGIN_DIR / "src/pixel_shift_native.c"),
                str(TESTS_DIR / "pixel_shift_native_test.c"), "-o", str(exe),
            ], check=True, env=host_env(cc))
            subprocess.run([str(exe)], check=True, env=host_env(cc))
