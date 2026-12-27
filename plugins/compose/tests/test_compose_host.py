"""Host unit tests for the portable compose plugin."""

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
#include "compose_policy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int box_is(uint32_t frame, ComposeArea p, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    ComposeArea b = {0u, 0u, 0u, 0u};
    return compose_box(frame, &p, &b) && b.x == x && b.y == y && b.w == w && b.h == h;
}

static int inside(const ComposeRect *r, const ComposeArea *p) {
    return r->at.w && r->at.h && r->at.x >= p->x && r->at.y >= p->y &&
           r->at.x + r->at.w <= p->x + p->w && r->at.y + r->at.h <= p->y + p->h;
}

static uint32_t aligned_pixels(const ComposeRect *r, uint32_t n) {
    uint32_t total = 0u;
    for (uint32_t i = 0u; i < n; ++i) {
        const uint32_t x0 = r[i].at.x & ~1u;
        const uint32_t x1 = (r[i].at.x + r[i].at.w + 1u) & ~1u;
        total += (x1 - x0) * r[i].at.h;
    }
    return total;
}

static int has_rgb(const ComposeRect *r, uint32_t n, uint32_t rgb) {
    for (uint32_t i = 0u; i < n; ++i) if (r[i].rgb == rgb) return 1;
    return 0;
}

static void encode_legacy_v1(uint32_t frame, uint32_t cross, uint8_t r[COMPOSE_RECORD]) {
    static const uint8_t head[5] = {'C', 'M', 'P', 'S', COMPOSE_RECORD_V1};
    for (uint32_t i = 0u; i < COMPOSE_RECORD; ++i) r[i] = i < 5u ? head[i] : 0u;
    r[5] = (uint8_t)frame;
    r[6] = cross ? 1u : 0u;
    uint32_t h = 2166136261u;
    for (uint32_t i = 0u; i < 12u; ++i) h = (h ^ r[i]) * 16777619u;
    for (uint32_t i = 0u; i < 4u; ++i) r[12u + i] = (uint8_t)(h >> (8u * i));
}

int main(void) {
    const ComposeArea photo = {0u, 0u, 1024u, 682u};
    const ComposeArea movie = {0u, 54u, 1024u, 576u};
    const ComposeArea square = {172u, 0u, 682u, 682u};
    const ComposeArea fhd = {0u, 0u, 1920u, 1080u};

    assert(box_is(COMPOSE_FRAME_239, photo, 0u, 127u, 1024u, 428u));
    assert(box_is(COMPOSE_FRAME_185, photo, 0u, 64u, 1024u, 554u));
    assert(box_is(COMPOSE_FRAME_4_3, photo, 56u, 0u, 912u, 682u));
    assert(box_is(COMPOSE_FRAME_1_1, photo, 170u, 0u, 684u, 682u));
    assert(box_is(COMPOSE_FRAME_9_16, photo, 320u, 0u, 384u, 682u));
    assert(box_is(COMPOSE_FRAME_239, movie, 0u, 128u, 1024u, 428u));
    assert(box_is(COMPOSE_FRAME_185, movie, 0u, 65u, 1024u, 554u));
    assert(box_is(COMPOSE_FRAME_4_3, movie, 128u, 54u, 768u, 576u));
    assert(box_is(COMPOSE_FRAME_1_1, movie, 224u, 54u, 576u, 576u));
    assert(box_is(COMPOSE_FRAME_9_16, movie, 350u, 54u, 324u, 576u));

    ComposeArea box;
    assert(!compose_box(COMPOSE_FRAME_OFF, &photo, &box));
    assert(!compose_box(COMPOSE_FRAMES, &photo, &box));
    ComposeArea tiny = {0u, 0u, 127u, 600u};
    assert(!compose_box(COMPOSE_FRAME_1_1, &tiny, &box));

    ComposeRect r[COMPOSE_RECTS];
    ComposeSettings set = {COMPOSE_FRAME_239, 1u, 0u};
    assert(compose_rects(&set, &photo, r) == 8u);
    assert(r[0].rgb == COMPOSE_BLACK && r[2].rgb == COMPOSE_WHITE);
    for (uint32_t i = 0u; i < 8u; ++i) assert(inside(&r[i], &photo));

    set.frame = COMPOSE_FRAME_OFF;
    assert(compose_rects(&set, &square, r) == 4u);
    set.cross = 0u;
    assert(compose_rects(&set, &photo, r) == 0u);
    set.frame = COMPOSE_FRAME_1_1;
    assert(compose_rects(&set, &square, r) == 0u);

    /* auto_vertical off ignores CCW90 / CW90 posture */
    ComposeSettings manual = {COMPOSE_FRAME_239, 1u, 0u};
    assert(compose_effective_frame(&manual, POSTURE_NEEDS_CCW90) == COMPOSE_FRAME_239);
    assert(compose_effective_frame(&manual, POSTURE_NEEDS_CW90) == COMPOSE_FRAME_239);
    uint32_t nm = compose_rects_for_posture(&manual, POSTURE_NEEDS_CCW90, &photo, r);
    assert(nm == 8u && !has_rgb(r, nm, COMPOSE_LOCK_COLOR));

    /* auto_vertical on switches to 9:16 + 4:5 inner lines + edge lock bar on CCW90 / CW90 */
    ComposeSettings auto_v = {COMPOSE_FRAME_239, 1u, 1u};
    assert(compose_effective_frame(&auto_v, POSTURE_NEEDS_CCW90) == COMPOSE_FRAME_9_16);
    assert(compose_effective_frame(&auto_v, POSTURE_NEEDS_CW90) == COMPOSE_FRAME_9_16);
    uint32_t n_ccw = compose_rects_for_posture(&auto_v, POSTURE_NEEDS_CCW90, &photo, r);
    assert(n_ccw == 14u && n_ccw + 1u <= COMPOSE_MAX_COMMANDS);
    assert(aligned_pixels(r, n_ccw) <= COMPOSE_MAX_PIXELS);
    assert(has_rgb(r, n_ccw, COMPOSE_LOCK_COLOR));
    int saw_left_lock = 0, saw_inner_4_5 = 0;
    for (uint32_t i = 0u; i < n_ccw; ++i) {
        assert(inside(&r[i], &photo));
        if (r[i].rgb == COMPOSE_LOCK_COLOR && r[i].at.x == photo.x && r[i].at.w == COMPOSE_LOCK_BAR)
            saw_left_lock = 1;
        if (r[i].rgb == COMPOSE_WHITE && r[i].at.x == 320u && r[i].at.w == 384u && r[i].at.h == COMPOSE_INNER_LINE)
            saw_inner_4_5 = 1;
    }
    assert(saw_left_lock && saw_inner_4_5);

    uint32_t n_cw = compose_rects_for_posture(&auto_v, POSTURE_NEEDS_CW90, &movie, r);
    assert(n_cw == 14u && n_cw + 1u <= COMPOSE_MAX_COMMANDS);
    assert(aligned_pixels(r, n_cw) <= COMPOSE_MAX_PIXELS);
    int saw_right_lock = 0, saw_movie_inner = 0;
    for (uint32_t i = 0u; i < n_cw; ++i) {
        assert(inside(&r[i], &movie));
        if (r[i].rgb == COMPOSE_LOCK_COLOR && r[i].at.x + r[i].at.w == movie.x + movie.w)
            saw_right_lock = 1;
        if (r[i].rgb == COMPOSE_WHITE && r[i].at.x == 350u && r[i].at.w == 324u && r[i].at.h == COMPOSE_INNER_LINE)
            saw_movie_inner = 1;
    }
    assert(saw_right_lock && saw_movie_inner);

    /* large 1920x1080 surface stays strictly inside DS_COMMANDS / DS_PIXELS budget */
    uint32_t n_fhd = compose_rects_for_posture(&auto_v, POSTURE_NEEDS_CCW90, &fhd, r);
    assert(n_fhd <= COMPOSE_RECTS && n_fhd + 1u <= COMPOSE_MAX_COMMANDS);
    assert(aligned_pixels(r, n_fhd) <= COMPOSE_MAX_PIXELS);

    /* returning level / upside-down / unknown restores user landscape frame without lock bar */
    const uint32_t non_vert[3] = {POSTURE_LEVEL, POSTURE_UPSIDE_DOWN, POSTURE_UNKNOWN};
    for (uint32_t i = 0u; i < 3u; ++i) {
        assert(compose_effective_frame(&auto_v, non_vert[i]) == COMPOSE_FRAME_239);
        uint32_t n_back = compose_rects_for_posture(&auto_v, non_vert[i], &photo, r);
        assert(n_back == 8u && !has_rgb(r, n_back, COMPOSE_LOCK_COLOR));
        for (uint32_t k = 0u; k < n_back; ++k) assert(inside(&r[k], &photo));
    }

    /* defaults: 2.39:1, cross on, auto_vertical off */
    ComposeSettings def = {99u, 99u, 99u};
    compose_defaults(&def);
    assert(def.frame == COMPOSE_FRAME_239 && def.cross == 1u && def.auto_vertical == 0u);

    /* v2 16-byte round-trip */
    uint8_t record[COMPOSE_RECORD];
    for (uint32_t frame = 0u; frame < COMPOSE_FRAMES; ++frame) {
        for (uint32_t cross = 0u; cross < 2u; ++cross) {
            for (uint32_t av = 0u; av < 2u; ++av) {
                ComposeSettings in_set = {frame, cross, av};
                ComposeSettings out_set = {99u, 99u, 99u};
                compose_encode(&in_set, record);
                assert(record[4] == COMPOSE_RECORD_V2);
                assert(compose_decode(record, &out_set));
                assert(out_set.frame == frame && out_set.cross == cross && out_set.auto_vertical == av);
            }
        }
    }

    /* legacy v1 16-byte backward compatibility */
    for (uint32_t frame = 0u; frame < COMPOSE_FRAMES; ++frame) {
        for (uint32_t cross = 0u; cross < 2u; ++cross) {
            encode_legacy_v1(frame, cross, record);
            ComposeSettings out_set = {99u, 99u, 1u};
            assert(compose_decode(record, &out_set));
            assert(out_set.frame == frame && out_set.cross == cross && out_set.auto_vertical == 0u);
        }
    }

    /* corrupt checksum & invalid auto_vertical rejected without modifying destination */
    ComposeSettings keep = {COMPOSE_FRAME_4_3, 0u, 1u};
    compose_encode(&keep, record);
    record[5] ^= 1u;
    ComposeSettings dst = {COMPOSE_FRAME_1_1, 1u, 0u};
    assert(!compose_decode(record, &dst));
    assert(dst.frame == COMPOSE_FRAME_1_1 && dst.cross == 1u && dst.auto_vertical == 0u);

    record[5] = COMPOSE_FRAME_4_3;
    record[7] = 2u;
    uint32_t h = 2166136261u;
    for (uint32_t i = 0u; i < 12u; ++i) h = (h ^ record[i]) * 16777619u;
    for (uint32_t i = 0u; i < 4u; ++i) record[12u + i] = (uint8_t)(h >> (8u * i));
    assert(!compose_decode(record, &dst));
    assert(dst.frame == COMPOSE_FRAME_1_1 && dst.cross == 1u && dst.auto_vertical == 0u);

    printf("COMPOSE HOST TESTS PASS\n");
    return 0;
}
"""


MODULE_TEST_C = r"""
#include "module.c"
#include <assert.h>
#include <string.h>

int main(void) {
    FxServiceExchange x = {0};
    FxServiceModule api = {.service_abi = FX_SERVICE_ABI, .exchange = &x};
    FxServiceReply r = {.result = FX_OK};
    ComposeSettings saved = {COMPOSE_FRAME_1_1, 0u, 1u};
    FxZ63CardConfigRecord rec = {.path = FX_Z63_CARD_CONFIG_PATH_PLUGIN, .bytes = COMPOSE_RECORD};
    compose_encode(&saved, rec.record);
    compose_defaults(&s.set);
    r.bytes = sizeof rec;
    FxZ63CardConfigRecord broken = rec;
    broken.bytes = COMPOSE_RECORD - 1u;
    memcpy(r.data, &broken, sizeof rec);
    s.op = OP_LOAD; answered(&api, &r);
    assert(s.set.frame == COMPOSE_FRAME_239);
    memcpy(r.data, &rec, sizeof rec);
    s.op = OP_LOAD; answered(&api, &r);
    assert(s.set.frame == COMPOSE_FRAME_1_1 && s.set.auto_vertical);
    rec.bytes = sizeof rec.record;
    compose_defaults(&s.set); memcpy(r.data, &rec, sizeof rec);
    s.op = OP_LOAD; answered(&api, &r);
    assert(s.set.auto_vertical);

    s.press = ROW_ON; s.handle[ROW_ON] = 7u;
    FxZ63Menu2Event bad = {7u, 1u, 2u, 0u};
    r.bytes = sizeof bad; memcpy(r.data, &bad, sizeof bad);
    s.op = OP_PRESS; answered(&api, &r);
    bad.handle++; bad.value = 1u;
    memcpy(r.data, &bad, sizeof bad);
    s.op = OP_PRESS; answered(&api, &r);
    assert(!s.set_gate);
    bad.handle = 7u; memcpy(r.data, &bad, sizeof bad);
    s.op = OP_PRESS; answered(&api, &r);
    assert(s.set_gate && s.want_on);
    s.set_gate = 0u;
    FxSceneView v = {.abi=FX_SCENE_ABI, .bytes=sizeof v, .flags=FX_SCENE_VIEW_LIVE,
                     .width=1024u, .height=682u, .x=1u, .w=1024u, .h=682u};
    s.posture = POSTURE_NEEDS_CW90;
    r.bytes = sizeof v; memcpy(r.data, &v, sizeof v);
    s.op = OP_VIEW; answered(&api, &r);
    assert(!s.live && s.redraw);
    s.redraw = 0u;
    s.posture = POSTURE_NEEDS_CW90; r.bytes = 0u;
    r.result = FX_BUSY; s.op = OP_ORIENT; answered(&api, &r);
    assert(s.posture == POSTURE_NEEDS_CW90);
    r.result = FX_OK; s.op = OP_ORIENT; answered(&api, &r);
    assert(s.posture == POSTURE_UNKNOWN && s.redraw);

    s.menu = s.gate = s.config = s.feature = s.gate_known = s.loaded = s.listed = 1u;
    s.rows = ROWS; s.on = 1u; s.scene = 9u; s.drawn = s.live = 1u;
    r.result = FX_BUSY; s.op = OP_VIEW; answered(&api, &r);
    assert(s.live && s.drawn);
    r.result = FX_OK; r.value[0] = 0u; s.op = OP_GATE_GET; answered(&api, &r);
    assert(!s.on);
    next(&api);
    assert(s.op == OP_HIDE && x.request.arg[1] == 9u);
    r.result = FX_BUSY; s.client.pending = 0u; answered(&api, &r);
    assert(s.drawn == 1u);
    api.time_ms += RETRY_MS; next(&api);
    assert(s.op == OP_HIDE && x.request.arg[1] == 9u);
    s.client.pending = 0u;
    r.result = FX_OK; answered(&api, &r);
    assert(!s.drawn);

    /* Re-register after sending a list. No list bytes may survive in the row. */
    assert(register_row(&api, ROW_FRAME) == FX_OK);
    FxZ63Menu2Row row;
    assert(x.request.bytes == sizeof row);
    memcpy(&row, x.request.data, sizeof row);
    s.client.pending = 0u;
    s.handle[ROW_FRAME] = 42u;
    assert(set_list(&api) == FX_OK);
    FxZ63Menu2ListChunk list;
    assert(x.request.bytes == sizeof list);
    memcpy(&list, x.request.data, sizeof list);
    assert(list.handle == 42u && list.count == COMPOSE_FRAMES && !list.offset && !list.reserved);
    s.client.pending = 0u;
    assert(register_row(&api, ROW_FRAME) == FX_OK);
    assert(!memcmp(&row, x.request.data, sizeof row));

    /* While a menu covers live view, the old wide scene must not survive until re-entry. */
    memset(&s, 0, sizeof s);
    s.menu = s.gate = s.config = s.feature = s.gate_known = s.loaded = s.listed = 1u;
    s.rows = ROWS; s.on = s.able = s.drawn = s.live = 1u; s.scene = 9u;
    compose_defaults(&s.set);
    v.flags = 0u; v.x = 0u; r.bytes = sizeof v; memcpy(r.data, &v, sizeof v);
    s.op = OP_VIEW; answered(&api, &r);
    next(&api);
    assert(s.op == OP_HIDE && x.request.arg[2] == FX_SCENE_HIDE);
    s.client.pending = 0u; answered(&api, &r);
    assert(!s.drawn && s.redraw);

    /* Slow worker: even if every tick is later than VIEW_MS, a queued list pick must run. */
    s.press = ROW_ON; s.handle[ROW_FRAME] = 42u;
    s.press_at = api.time_ms; s.gate_at = api.time_ms + RETRY_MS;
    api.time_ms += VIEW_MS + 25u;
    next(&api);
    assert(s.op == OP_PRESS && s.press == ROW_FRAME);
    FxZ63Menu2Event pick = {42u, 1u, COMPOSE_FRAME_1_1, 0u};
    r.bytes = sizeof pick; memcpy(r.data, &pick, sizeof pick);
    s.client.pending = 0u; answered(&api, &r);
    assert(s.set.frame == COMPOSE_FRAME_1_1 && s.redraw && s.save);

    /* DISP can show the native grid without changing the picture area. */
    compose_defaults(&s.set);
    v.flags = FX_SCENE_VIEW_LIVE;
    r.bytes = sizeof v; memcpy(r.data, &v, sizeof v);
    const unsigned counts[] = {9, 5, 9, 1, 11};
    for (unsigned i = 0; i < sizeof counts / sizeof counts[0]; ++i) {
        if (i == 3) {
            s.set.cross = 0; s.set.auto_vertical = 1;
            s.posture = POSTURE_NEEDS_CW90;
            s.orient = 10; s.orient_at = api.time_ms + ORIENT_MS;
        }
        r.value[0] = i & 1; /* stock grid off, visible, off, visible, off */
        s.op = OP_VIEW; answered(&api, &r);
        next(&api);
        assert(s.op == OP_SUBMIT && x.request.arg[2] == FX_SCENE_SUBMIT);
        FxSceneSubmission sub;
        memcpy(&sub, x.request.data, sizeof sub);
        const FxSceneCommand *cmd = (const FxSceneCommand *)(uintptr_t)sub.commands;
        assert(cmd[0].kind == FX_SCENE_CLEAR && sub.count == counts[i]);
        if (i < 3) assert(cmd[sub.count - 1].x == 512u); /* centre cross */
        if (i == 4) assert(cmd[sub.count - 1].rgb == COMPOSE_LOCK_COLOR);
        assert(s.set.frame == COMPOSE_FRAME_239 && s.set.auto_vertical == (i >= 3));
        s.client.pending = 0u; answered(&api, &r);
    }
    return 0;
}
"""


class ComposeHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "compose")
        self.assertEqual(manifest["menu"]["place"], "native_monitor_assist")
        self.assertIn("service:camera.display.scene", manifest["requires"])
        self.assertNotIn("service:camera.video.orientation", manifest["requires"])
        self.assertNotIn("camera.video.orientation", manifest["requires"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/compose/plugin.json",
                "plugins/compose/src/module.c",
                "plugins/compose/README.md",
            ])
        )

    def test_module_avoids_known_missing_glyphs(self) -> None:
        text = (PLUGIN_DIR / "src/module.c").read_text(encoding="utf-8")
        forbidden = set("靠胶颗粒雾厂十元@")
        import re
        for lit in re.findall(r'u"([^"]*)"', text):
            bad = forbidden.intersection(lit)
            self.assertFalse(bad, f"forbidden glyph(s) {sorted(bad)} in UI literal {lit!r}")

    def test_port_scene_view_abi_matches_sdk(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir:
            self.skipTest("FENESTRA_SDK_DIR not set")
        sdk_hdr = Path(sdk_dir) / "src/platform/z63_c201/module_services/port_abi/port_scene_view.h"
        if not sdk_hdr.is_file():
            self.skipTest(f"missing {sdk_hdr}")
        self.assertEqual(
            (PLUGIN_DIR / "include/port_scene_view.h").read_text(encoding="utf-8"),
            sdk_hdr.read_text(encoding="utf-8"),
        )

    def test_port_orientation_abi_matches_sdk(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir:
            self.skipTest("FENESTRA_SDK_DIR not set")
        sdk_hdr = Path(sdk_dir) / "src/platform/z63_c201/module_services/port_abi/port_orientation.h"
        if not sdk_hdr.is_file():
            self.skipTest(f"missing {sdk_hdr}")
        self.assertEqual(
            (PLUGIN_DIR / "include/port_orientation.h").read_text(encoding="utf-8"),
            sdk_hdr.read_text(encoding="utf-8"),
        )

    def test_policy_on_host(self) -> None:
        self.compile_and_run(POLICY_TEST_C)

    def test_module_replies_and_disable(self) -> None:
        sdk = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk:
            self.skipTest("FENESTRA_SDK_DIR not set")
        self.compile_and_run(MODULE_TEST_C, f"-I{Path(sdk) / 'include'}", f"-I{PLUGIN_DIR / 'src'}")

    def compile_and_run(self, source: str, *flags: str) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            driver = tdir / "driver.c"
            driver.write_text(source, encoding="utf-8")
            exe = tdir / "compose_test.exe"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}", *flags,
                    str(PLUGIN_DIR / "src/compose_policy.c"),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            if source == POLICY_TEST_C:
                self.assertIn("COMPOSE HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
