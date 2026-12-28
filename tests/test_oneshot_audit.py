"""Phase D: exercise the current rollback contract before changing residency."""
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CC = shutil.which('clang') or shutil.which('gcc')


@unittest.skipUnless(CC, 'needs a host C compiler')
class OneshotAudit(unittest.TestCase):
    def build(self, directory, includes, sources):
        exe = directory / 'audit.exe'
        subprocess.run([CC, '-std=c11', '-O1', '-Wall', '-Wextra', '-Werror',
                        *(f'-I{p}' for p in includes), *sources, '-o', exe], check=True)
        return exe

    @unittest.skipUnless(os.getenv('FENESTRA_SDK_DIR'), 'set FENESTRA_SDK_DIR to the C2.01 source tree')
    def test_port_stop(self):
        sdk = Path(os.environ['FENESTRA_SDK_DIR'])
        ms = sdk / 'src/platform/z63_c201/module_services'
        services = ['grid.c', 'language.c', 'highlight_metering.c', 'ui_theme.c']
        with tempfile.TemporaryDirectory() as tmp:
            exe = self.build(Path(tmp), [sdk / 'include', ms, ms / 'core', ms / 'port_abi'],
                             [ROOT / 'tests/oneshot_services.c', sdk / 'src/memory.c', ms / 'core/ui_theme_assets.c',
                              *(directory / name for directory in (ms, ms / 'core') for name in services)])
            for plugin in ('grid_unlock', 'lang_switch', 'hlrange', 'theme'):
                if not (ROOT / 'plugins' / plugin).is_dir():
                    continue
                with self.subTest(plugin=plugin):
                    subprocess.run([exe, plugin], check=True, timeout=10)

    @unittest.skipUnless(os.getenv('FENESTRA_SDK_DIR'), 'set FENESTRA_SDK_DIR to the C2.01 source tree')
    def test_hlrange_native_events(self):
        plugin = ROOT / 'plugins/hlrange'
        if not plugin.is_dir():
            self.skipTest('hlrange not present on this branch')
        sdk = Path(os.environ['FENESTRA_SDK_DIR'])
        native = sdk / 'src/platform/z63_c201/native_menus'
        with tempfile.TemporaryDirectory() as tmp:
            exe = self.build(Path(tmp), [sdk / 'include', native, plugin / 'include',
                                         plugin / 'include/common', plugin / 'src'],
                             [ROOT / 'tests/oneshot_hlrange.c', sdk / 'src/memory.c',
                              *(native / f'menu3_{part}.c' for part in ('registry', 'ops', 'query'))])
            subprocess.run([exe], check=True, timeout=10)

    def run_plugin(self, name, scenario):
        plugin = ROOT / 'plugins' / name
        fixture = runpy.run_path(str(plugin / 'tests' / f'test_{name}_host.py'))
        with tempfile.TemporaryDirectory() as tmp:
            td = Path(tmp)
            for header in ('fxhost', 'fxdir'):
                mock = fixture.get(f'MOCK_{header.upper()}_H')
                if mock:
                    (td / f'{header}.h').write_text(mock, encoding='utf-8')
            driver = td / 'driver.c'
            driver.write_text('#define main original_main\n' + fixture['HOST_DRIVER_C'] +
                              '\n#undef main\n' + scenario, encoding='utf-8')
            exe = self.build(td, [td, plugin / 'include', plugin / 'include/common', plugin / 'src'], [driver])
            subprocess.run([exe], check=True, timeout=10)

    def _require_plugin_version(self, name, min_ver):
        manifest_path = ROOT / 'plugins' / name / 'plugin.json'
        if not manifest_path.is_file():
            self.skipTest(f'{name} not present on this branch')
        ver = str(json.loads(manifest_path.read_text(encoding='utf-8')).get('version', ''))
        parts = ver.split('-', 1)[0].split('.')
        parsed = (
            tuple(int(p) for p in parts[:3])
            if len(parts) >= 3 and all(p.isdigit() for p in parts[:3])
            else (0, 0, 0)
        )
        if parsed < min_ver:
            self.skipTest(f'{name} {ver} < {".".join(map(str, min_ver))} on this branch')

    def test_grid_last_choice_before_disable(self):
        self._require_plugin_version('grid_unlock', (0, 1, 1))
        self.run_plugin('grid_unlock', r'''
int main(void) {
    reset_env();
    g_has_cfg = 1; strcpy(g_cfg_data, "1 2 4\r\n"); g_cfg_len = 7;
    g_inject_at_sleep = 1; g_inject_photo = 5; g_inject_video = 7;
    g_press_total = 2; g_press_seq[1] = 1; g_sleep_limit = 4;
    body();
    assert(g_save_cfg_count == 1 && !strcmp(g_cfg_data, "0 5 7\r\n"));
    assert(!g_cur_unlocked);
    reset_env();
    g_fail_unlock = 1; g_fail_reason = GRID_TAKEN;
    g_press_total = g_press_seq[0] = 1; g_sleep_limit = 2;
    body();
    assert(!g_save_cfg_count);
}
''')

    def test_language_last_choice_before_disable(self):
        self._require_plugin_version('lang_switch', (0, 1, 2))
        self.run_plugin('lang_switch', r'''
int main(void) {
    reset_env();
    g_has_cfg = 1; strcpy(g_cfg_data, "1\r\n"); g_cfg_len = 3;
    g_inject_at_sleep = 1; g_inject_prop = 0x1d; g_inject_locale = 0;
    g_press_total = 2; g_press_seq[1] = 1; g_sleep_limit = 4;
    body();
    assert(g_save_cfg_count == 1 && !strcmp(g_cfg_data, "0 1D 0\r\n"));
    assert(!g_cur_unlocked);
}
''')

    def test_theme_stop_cancels_pending_change(self):
        if not (ROOT / 'plugins/theme').is_dir():
            self.skipTest('theme not present on this branch')
        self.run_plugin('theme', r'''
int main(void) {
    reset_env();
    g_theme_file_count = 1; g_theme_file_names[0] = "DARK.Z6T"; g_theme_keys[0] = 33;
    g_press_plan_len = 1; g_press_plan[0][ROW_THEME] = 1;
    g_sleep_limit = 13; /* STOP on the tick that would apply the pending selection */
    body();
    assert(!g_theme_send_count && !g_cfg_save_count);

    reset_env();
    make_valid_hif(600, 0);
    g_sleep_limit = 1;
    assert(zh_font_apply(ZH_FONT_REL_PATH) == ZHF_OK);
    ++g_font_handle;  /* another publisher owns the current font */
    g_sleep_count = g_sleep_limit;
    assert(zh_font_restore() == ZHF_ERR_OTHER);
    assert(g_font_active && !g_font_restore_calls && !g_font_free_calls);
}
''')
