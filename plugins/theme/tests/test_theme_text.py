"""Run the text loader against the companion Port's actual v3 registry."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class ThemeTextTests(unittest.TestCase):
    def test_text_transactions(self):
        plugin = Path(__file__).resolve().parents[1]
        port = Path(os.environ.get("FENESTRA_SDK_DIR", plugin.parents[2] / "M6GA-Fenestra"))
        menu = port / "src/platform/z63_c201/native_menus"
        if not (menu / "menu3_registry.c").is_file():
            self.skipTest("set FENESTRA_SDK_DIR to the Port source tree")
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "theme_text.exe"
            subprocess.run([
                cc, "-std=c11", "-Wall", "-Wextra", "-Werror",
                f"-I{plugin / 'include'}", f"-I{plugin / 'include/common'}",
                f"-I{port / 'include'}", f"-I{menu}",
                plugin / "src/theme_text.c", plugin / "tests/theme_text_fixture.c",
                port / "src/memory.c", menu / "menu3_registry.c", menu / "menu3_ops.c",
                menu / "menu3_query.c", "-o", exe,
            ], check=True)
            subprocess.run([exe], check=True, timeout=10)


if __name__ == "__main__":
    unittest.main()
