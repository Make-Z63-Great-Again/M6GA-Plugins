"""Check the category rows on the SDK wire, below the plugins' mocked fxh_row tests."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]

DRIVER = r'''
#include <assert.h>
#include <string.h>
#include "fxhost.c"
#include "module.c"

static uint32_t expected_place, registered, updated, next_value = 1;
static int reject_assist;

/* Reply at the point where the module normally yields to the Core. */
void fxh_switch(void **save, void *load)
{
    (void)save; (void)load;
    if (!client.pending) return;
    const FxServiceRequest *q = &api->exchange->request;
    client.pending = 0;
    answer = (FxServiceReply){.result = FX_OK};
    if (q->operation == FX_S_UI) {
        assert(!expected_place);
        if (q->arg[0] == FX_UI_PUT) {
            FxUiControl c;
            memcpy(&c, q->data, sizeof c);
            assert(c.kind == FX_UI_SWITCH && !c.parent && c.value == registered);
            ++registered;
        } else {
            assert(q->arg[0] == FX_UI_POLL);
            FxUiEvent ev = {.control = 2, .event = FX_INPUT_CHANGE, .value = next_value};
            memcpy(answer.data, &ev, sizeof ev);
            answer.bytes = sizeof ev;
        }
        return;
    }
    assert(q->operation == FX_S_PLATFORM);
    if (q->arg[0] == FX_BIND_OPEN) {
        assert(!strcmp((const char *)q->data, "z63.menu"));
        answer.value[0] = 7;
        return;
    }
    assert(q->arg[0] == FX_BIND_CALL && q->arg[1] == 7);
    if (q->arg[2] == MENU2_OP(MENU2_PLACES)) {
        if (expected_place) answer.value[0] = 1u << expected_place;
        else answer.result = FX_ARGUMENT;
    } else if (q->arg[2] == MENU2_OP(MENU2_REGISTER)) {
        Menu2Row row;
        assert(q->bytes == sizeof row);
        memcpy(&row, q->data, sizeof row);
        assert(row.control == MENU2_TOGGLE || row.control == MENU2_STATUS);
        assert(row.place == expected_place && row.visible && row.help_zh[0] && row.help_en[0]);
        if (reject_assist) {
            assert(!registered && row.control == MENU2_TOGGLE);
            reject_assist = 0;
            expected_place = FXH_PLACE_PHOTO;
            answer.result = FX_ARGUMENT;
            return;
        }
        if (row.control == MENU2_TOGGLE) {
            assert(row.enabled && !row.option_count && !row.value && strstr(row.id, ".gate"));
            answer.value[0] = 11;
        } else {
            assert(row.control == MENU2_STATUS && !row.enabled && row.option_count == 1 && row.options[0][0]);
            answer.value[0] = 12;
        }
        ++registered;
    } else if (q->arg[2] == MENU2_OP(MENU2_UPDATE)) {
        Menu2Update u;
        memcpy(&u, q->data, sizeof u);
        assert(u.visible && ((u.handle == 11 && u.enabled && u.value == 1) ||
                             (u.handle == 12 && !u.enabled && u.options[0][0])));
        ++updated;
    } else {
        uint32_t handle;
        memcpy(&handle, q->data, sizeof handle);
        assert(q->arg[2] == MENU2_OP(MENU2_EVENT) && handle == 11);
        uint32_t ev[] = {handle, MENU2_TOGGLE, next_value, 0};
        memcpy(answer.data, ev, sizeof ev);
        answer.bytes = sizeof ev;
    }
}

static void display(int on)
{
#ifdef GRID_NAME
    show(on, 1);
#else
    show(on, 1, 0);
#endif
}

int main(int argc, char **argv)
{
    FxServiceExchange ex = {0};
    FxServiceModule svc = {.base = {.abi = FX_ABI, .bytes = sizeof svc}, .exchange = &ex, .service_abi = FX_SERVICE_ABI};
    assert(fenestra_module_entry(&svc.base) == 0);
    reject_assist = argc > 1 && argv[1][0] == 'r';
    expected_place = argc == 1 || reject_assist ? cfg->place : (argv[1][0] == 'p' ? FXH_PLACE_PHOTO : 0u);
#ifdef GRID_NAME
    assert(cfg->place == FXH_PLACE_ASSIST);
#else
    assert(cfg->place == FXH_PLACE_SYSTEM);
#endif
    port = 1;
    display(0);
    assert(fxh_rows_show() && registered == (expected_place ? 2u : 1u));
    now_ms += 100;
    assert(menu_step() && fxh_presses(0) == 1);
    display(1);
    menu_step();
    assert(expected_place ? updated == 2 : registered == 2);
    now_ms += 100;
    assert(!menu_step() && fxh_presses(0) == 1); /* duplicate ON */
    next_value = 2;
    now_ms += 100;
    assert(!menu_step() && fxh_presses(0) == 1); /* malformed value */
    next_value = 0;
    now_ms += 100;
    assert(menu_step() && fxh_presses(0) == 2);
}
'''


class CategoryControls(unittest.TestCase):
    def test_unlock_controls(self):
        sdk = Path(os.environ.get('FENESTRA_SDK_DIR', '')) / 'include'
        cc = shutil.which('clang') or shutil.which('gcc')
        if not cc or not (sdk / 'fenestra_sdk.h').is_file():
            self.skipTest('requires host compiler and FENESTRA_SDK_DIR')
        with tempfile.TemporaryDirectory() as td:
            driver = Path(td) / 'driver.c'
            driver.write_text(DRIVER, encoding='utf-8')
            for pid in ('grid_unlock', 'lang_switch'):
                plugin = ROOT / 'plugins' / pid
                exe = Path(td) / (pid + '.exe')
                with self.subTest(plugin=pid):
                    includes = ['-I' + str(plugin / d) for d in ('include/common', 'include', 'src/common', 'src')]
                    subprocess.run([cc, '-std=c11', '-Wall', '-Wextra', '-Werror', *includes,
                                    '-I' + str(sdk), str(driver), '-o', str(exe)], check=True)
                    subprocess.run([str(exe)], check=True)
                    subprocess.run([str(exe), 'legacy'], check=True)
                    if pid == 'grid_unlock':
                        subprocess.run([str(exe), 'photo'], check=True)
                        subprocess.run([str(exe), 'reject'], check=True)
