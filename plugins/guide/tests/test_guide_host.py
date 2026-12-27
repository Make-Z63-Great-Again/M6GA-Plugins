"""Host unit tests for the portable guide plugin."""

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

GUIDE_TEST_C = r"""
#include "guide_motion.h"
#include "guide_record.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    struct motion m;
    motion_init(&m, 1000u);
    assert(motion_inside(&m));
    assert(!motion_long(&m));

    SgEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.ticks = 1000u;
    ev.kind = SG_EV_EXPOSURE;
    ev.exposure_us = 100000u;
    motion_event(&m, &ev);
    assert(m.exposures == 1u);

    ev.ticks = 1100u;
    ev.kind = SG_EV_REPORT;
    ev.motion[0] = 100;
    ev.motion[1] = -50;
    motion_event(&m, &ev);
    assert(m.reports == 1u);

    /* A menu or standby blank after the last shot is not a long exposure. */
    ev.kind = SG_EV_BLANK;
    ev.ticks = 3200u;
    motion_event(&m, &ev);
    assert(!motion_long(&m));
    ev.kind = SG_EV_EXPOSURE;
    motion_event(&m, &ev);
    ev.kind = SG_EV_BLANK;
    ev.flags = SG_F_KEPT;
    motion_event(&m, &ev);
    assert(motion_long(&m));
    ev.kind = SG_EV_SHOW;
    motion_event(&m, &ev);
    assert(!motion_long(&m));

    SgOverlay ov;
    memset(&ov, 0, sizeof(ov));
    assert(guide_overlay(&ov, 1024u, 682u, 0, 0, 1));
    assert(ov.count > 0u && ov.count <= SG_BOXES_MAX);
    assert(!guide_overlay(&ov, 0u, 0u, 0, 0, 1));

    SgStatus st;
    memset(&st, 0, sizeof(st));
    st.state = SG_ON;
    st.active = SG_ENABLE | SG_PARAMETERS;
    uint8_t front[GR_FRONT];
    memset(front, 0, sizeof(front));
    record_front(front, &st, &m);
    assert(front[0] != 0u);

    extern uint8_t saved[];
    extern uint32_t written;
    st.recorder_bytes = SG_READ_MAX + 7u;
    record_front(front, &st, &m);
    assert(record_save(1u, &st, &m) == 0);
    assert(written == GR_FRONT + st.recorder_bytes && !memcmp(front, saved, GR_FRONT));
    for (uint32_t i = 0; i < st.recorder_bytes; ++i) assert(saved[GR_FRONT + i] == (uint8_t)i);
    st.parameter_bytes = st.recorder_bytes;
    assert(record_parameters(1u, &st) == 0 && written == st.parameter_bytes);
    for (uint32_t i = 0; i < written; ++i) assert(saved[i] == (uint8_t)i);

    printf("GUIDE HOST TESTS PASS\n");
    return 0;
}
"""


class GuideHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "guide")
        self.assertIn("service:camera.stabilizer.guide", manifest["requires"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/guide/plugin.json",
                "plugins/guide/src/module.c",
                "plugins/guide/README.md",
            ])
        )
        mod_src = (PLUGIN_DIR / "src/module.c").read_text(encoding="utf-8")
        self.assertIn(".place = FXH_PLACE_NATIVE_MONITOR_ASSIST", mod_src)

    def test_port_abi_matches_sdk(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir:
            self.skipTest("FENESTRA_SDK_DIR not set")
        sdk_hdr = Path(sdk_dir) / "src/platform/z63_c201/module_services/port_abi/port_stabilizer_guide.h"
        if not sdk_hdr.is_file():
            self.skipTest(f"missing {sdk_hdr}")
        self.assertEqual(
            (PLUGIN_DIR / "include/port_stabilizer_guide.h").read_text(encoding="utf-8"),
            sdk_hdr.read_text(encoding="utf-8"),
        )

    def test_motion_and_draw_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            mock_fxhost = tdir / "fxhost.h"
            mock_fxhost.write_text(
                "#ifndef FXHOST_H\n#define FXHOST_H\n#include <stdint.h>\n"
                "typedef int32_t FxResult;\n#define FX_OK 0\n"
                "#define HOST_READ 0\n#define HOST_WRITE 1\n"
                "typedef struct { uint32_t result, bytes; uint8_t data[1024]; } FxServiceReply;\n"
                "FxResult fxh_call(uint64_t b, uint32_t op, const void *d, uint32_t n, const FxServiceReply **r);\n"
                "int fxh_open(const char *p, int m);\nint fxh_write(int fd, const void *b, uint32_t n);\n"
                "int fxh_close(int fd);\nint fxh_load(const char *p, void *b, uint32_t c);\n"
                "int fxh_can_write(void);\nchar *fxh_put(char *o, const char *s);\n"
                "char *fxh_num(char *o, uint64_t v);\n#endif\n",
                encoding="utf-8",
            )
            stubs = tdir / "stubs.c"
            stubs.write_text(
                '#include "fxhost.h"\n'
                r"""
#include "guide_record.h"
#include <string.h>
uint8_t saved[GR_FRONT + SG_READ_MAX + 7u];
uint32_t written;
FxResult fxh_call(uint64_t b, uint32_t op, const void *d, uint32_t n, const FxServiceReply **r) {
    static FxServiceReply reply;
    const SgRead *q = d;
    if (!b || op != SG_READ || n != sizeof *q || q->bytes > SG_READ_MAX) return -1;
    for (uint32_t i = 0; i < q->bytes; ++i) reply.data[i] = (uint8_t)(q->offset + i);
    reply.bytes = q->bytes;
    *r = &reply;
    return FX_OK;
}
int fxh_open(const char *p, int mode) { written = 0; return p && mode == HOST_WRITE ? 1 : -1; }
int fxh_write(int fd, const void *b, uint32_t n) {
    if (fd != 1 || n > sizeof saved - written) return -1;
    memcpy(saved + written, b, n);
    written += n;
    return (int)n;
}
"""
                "int fxh_close(int fd){(void)fd;return 0;}\n"
                "int fxh_load(const char *p, void *b, uint32_t c){(void)p;(void)b;(void)c;return -1;}\n"
                "int fxh_can_write(void){return 1;}\n"
                "char *fxh_put(char *o, const char *s){while(*s)*o++=*s++;*o=0;return o;}\n"
                "char *fxh_num(char *o, uint64_t v){char t[24];uint32_t n=0;do{t[n++]=(char)('0'+v%10u);v/=10u;}while(v);while(n)*o++=t[--n];*o=0;return o;}\n",
                encoding="utf-8",
            )
            driver = tdir / "driver.c"
            driver.write_text(GUIDE_TEST_C, encoding="utf-8")
            exe = tdir / "guide_test.exe"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{tdir}",
                    f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "src/guide_motion.c"),
                    str(PLUGIN_DIR / "src/guide_draw.c"),
                    str(PLUGIN_DIR / "src/guide_record.c"),
                    str(stubs),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("GUIDE HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
