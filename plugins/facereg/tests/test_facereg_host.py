"""Host unit tests for the portable facereg plugin."""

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

FACEREG_TEST_C = r"""
#include "people.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void fill_print(FacePrint *f, int8_t val) {
    for (uint32_t i = 0u; i < (uint32_t)FACE_BYTES; ++i) {
        f->v[i] = (int8_t)((i & 1u) ? val : -val);
    }
}

static void test_face_scratch_reuse(void) {
    uint8_t pixels[80 * 80];
    FacePicture p = {pixels, 80, 80, 32 * 16, 32 * 16, 48 * 16, 32 * 16};
    FacePrint first, again;
    for (size_t i = 0; i < sizeof pixels; ++i) pixels[i] = (uint8_t)(i * 29u + i / 83u);
    assert(face_print(&p, &first) == FACE_GOOD);
    p.right_y += 32;
    assert(face_print(&p, &again) == FACE_GOOD && memcmp(&first, &again, sizeof first));
    p.right_y = p.left_y;
    p.right_x = p.left_x + FACE_EYES_MIN - 1;
    assert(face_print(&p, &again) == FACE_SMALL);
    p.right_x = 48 * 16;
    assert(face_print(&p, &again) == FACE_GOOD && !memcmp(&first, &again, sizeof first));
    memset(pixels, 128, sizeof pixels);
    assert(face_print(&p, &again) == FACE_FLAT);
    p.left_y = p.right_y = 0;
    assert(face_print(&p, &again) == FACE_CUT);
}

static void set_track_score(Track *t, uint32_t person, int16_t score, uint32_t looks) {
    t->looks = looks;
    for (uint32_t i = 0u; i < LOOKS_KEPT; ++i) t->score[person][i] = score;
}

static void test_faces_dat_and_basic(void) {
    People p;
    memset(&p, 0, sizeof(p));
    assert(people_count(&p) == 0u);

    FacePrint a, b;
    fill_print(&a, 40);
    fill_print(&b, 40);
    assert(face_score(&a, &b) >= FACE_SAME);

    assert(person_add(&p.person[0], &a) == 1);
    assert(people_count(&p) == 1u);

    people_seal(&p);
    assert(people_valid(&p, (uint32_t)sizeof(p)));
    assert(!people_valid(&p, (uint32_t)sizeof(p) - 4u));
    p.person[0].print[0].v[0] ^= 1;
    assert(!people_valid(&p, (uint32_t)sizeof(p)));
    p.person[0].print[0].v[0] ^= 1;
    assert(people_valid(&p, (uint32_t)sizeof(p)));

    Track tracks[TRACKS_MAX];
    memset(tracks, 0, sizeof(tracks));
    Track *t = track_find(tracks, 7, 12345u);
    assert(t != NULL);
    for (uint32_t i = 0u; i < LOOKS_NEEDED; ++i) track_add(t, &p, &a);
    assert(track_mean(t, 0u) >= FACE_SAME);
    tracks_judge(tracks, &p);
    assert(t->who == 1u);
    assert(track_state(t, &p) == TRACK_KNOWN);
}

static void test_cfg_checksum_and_legacy(void) {
    FaceregConfig in = {1u, 2u, 17u, FACEREG_DBG_BOTH, 0u};
    char buf[FACEREG_CFG_BYTES];
    assert(facereg_cfg_encode(&in, buf) == FACEREG_CFG_BYTES);
    assert(buf[5] == 'C');

    FaceregConfig out = {0};
    assert(facereg_cfg_decode(buf, FACEREG_CFG_BYTES, 24u, &out));
    assert(out.priority == 1u && out.who == 2u && out.samples == 17u);
    assert(out.debug_mode == FACEREG_DBG_BOTH && out.is_legacy == 0u);

    /* Corrupt checksum */
    buf[6] = (buf[6] == '0') ? '1' : '0';
    memset(&out, 0x55, sizeof(out));
    assert(!facereg_cfg_decode(buf, FACEREG_CFG_BYTES, 24u, &out));

    /* Corrupt payload without updating checksum */
    assert(facereg_cfg_encode(&in, buf) == FACEREG_CFG_BYTES);
    buf[0] = '0';
    assert(!facereg_cfg_decode(buf, FACEREG_CFG_BYTES, 24u, &out));

    /* Legacy 4-byte, 5-byte, 6-byte records */
    assert(facereg_cfg_decode("1305", 4u, 24u, &out));
    assert(out.priority == 1u && out.who == 3u && out.samples == 5u && out.debug_mode == FACEREG_DBG_OFF && out.is_legacy == 1u);
    assert(facereg_cfg_decode("0112\n", 5u, 24u, &out));
    assert(out.priority == 0u && out.who == 1u && out.samples == 12u && out.is_legacy == 1u);
    assert(facereg_cfg_decode("1224\r\n", 6u, 24u, &out));
    assert(out.priority == 1u && out.who == 2u && out.samples == 24u && out.is_legacy == 1u);

    /* Invalid legacy values rejected */
    assert(!facereg_cfg_decode("2100", 4u, 24u, &out));
    assert(!facereg_cfg_decode("1500", 4u, 24u, &out));
    assert(!facereg_cfg_decode("1199", 4u, 24u, &out));
    assert(!facereg_cfg_decode("1100XX", 6u, 24u, &out));
}

static void test_hysteresis_and_occlusion_reconnect(void) {
    People p;
    memset(&p, 0, sizeof(p));
    p.person[0].prints = 1u;
    p.person[1].prints = 1u;

    Track tracks[TRACKS_MAX];
    memset(tracks, 0, sizeof(tracks));
    TargetLock lock;
    target_lock_reset(&lock);

    /* Initial lock onto track A (person 1, score 840) before B appears. */
    Track *a = track_find(tracks, 1, 100u);
    Track *b = track_find(tracks, 2, 200u);
    assert(a && b);
    a->seen = 1u; a->seen_ms = 1000u; a->who = 1u;
    set_track_score(a, 0u, 840, LOOKS_KEPT);
    set_track_score(a, 1u, 600, LOOKS_KEPT);

    const Track *pick = target_lock_update(&lock, tracks, &p, 0u, 1000u);
    assert(pick == a);

    /* Now B appears leading by only 10 (850 vs 840, < SWITCH_MARGIN=50): must hold A! */
    b->seen = 1u; b->seen_ms = 1200u; b->who = 2u;
    set_track_score(b, 0u, 600, LOOKS_KEPT);
    set_track_score(b, 1u, 850, LOOKS_KEPT);
    for (uint32_t i = 0u; i < 5u; ++i) {
        pick = target_lock_update(&lock, tracks, &p, 0u, 1200u + i * 200u);
        assert(pick == a);
    }

    /* A dips to HOLD_SCORE_MIN (750) while B jumps above A + SWITCH_MARGIN (920): needs SWITCH_STREAK_NEEDED frames. */
    set_track_score(a, 0u, HOLD_SCORE_MIN, LOOKS_KEPT);
    set_track_score(b, 1u, 920, LOOKS_KEPT);
    pick = target_lock_update(&lock, tracks, &p, 0u, 2400u);
    assert(pick == a);
    pick = target_lock_update(&lock, tracks, &p, 0u, 2600u);
    assert(pick == a);
    pick = target_lock_update(&lock, tracks, &p, 0u, 2800u);
    assert(pick == b);

    /* Brief occlusion of B (person 2): not seen for 600ms, then returns with a NEW birth=999. */
    b->seen = 0u;
    a->seen = 0u;
    pick = target_lock_update(&lock, tracks, &p, 0u, 3200u);
    assert(pick == NULL && lock.lock_occluded == 1u && lock.lock_who == 2u);

    Track *b2 = track_find(tracks, 8, 999u);
    assert(b2 != NULL);
    b2->seen = 1u; b2->seen_ms = 3600u; b2->who = 2u;
    set_track_score(b2, 1u, 830, LOOKS_KEPT);
    pick = target_lock_update(&lock, tracks, &p, 0u, 3600u);
    assert(pick == b2 && lock.lock_birth == 999u && lock.lock_occluded == 0u);

    /* ID reuse guard: track id 8 disappears and a DIFFERENT birth=1000 reuses id 8. */
    b2->seen = 0u;
    Track *stranger = track_find(tracks, 9, 1000u);
    assert(stranger != NULL);
    stranger->id = 8; /* simulate camera reusing id 8 for another birth */
    stranger->seen = 1u; stranger->seen_ms = 3900u; stranger->who = 0u;
    pick = target_lock_update(&lock, tracks, &p, 0u, 3900u);
    assert(pick == NULL && lock.id_reused == 1u && lock.lock_birth == 0u);
    assert(track_clear_reused(tracks, 8, 1000u) == 1u);
}

static void test_corner_brackets(void) {
    FaceregRect r[FACEREG_CORNER_RECTS];
    uint32_t n = facereg_corner_brackets(160, 120, 80, 100, 320, 240, 0, 54, 1024, 576, r);
    assert(n == FACEREG_CORNER_RECTS);
    uint32_t pixels = 0u;
    for (uint32_t i = 0u; i < n; ++i) {
        assert(r[i].w > 0u && r[i].h > 0u);
        assert(r[i].x < 1024u && r[i].x + r[i].w <= 1024u);
        assert(r[i].y >= 54u && r[i].y + r[i].h <= 54u + 576u);
        pixels += (uint32_t)r[i].w * r[i].h;
    }
    assert(pixels < 2048u);
    assert(facereg_corner_brackets(10, 10, 1, 1, 320, 240, 0, 0, 1024, 682, r) == 0u);
}

int main(void) {
    test_face_scratch_reuse();
    test_faces_dat_and_basic();
    test_cfg_checksum_and_legacy();
    test_hysteresis_and_occlusion_reconnect();
    test_corner_brackets();
    printf("FACEREG HOST TESTS PASS\n");
    return 0;
}
"""


class FaceregHostTests(unittest.TestCase):
    def test_manifest_and_readme_valid(self) -> None:
        sys.path.insert(0, str(REPO_ROOT / "scripts"))
        import build_plugin as bp

        manifest = bp.validate_manifest(PLUGIN_DIR)
        bp.validate_readme(PLUGIN_DIR, manifest)
        self.assertEqual(manifest["id"], "facereg")
        self.assertFalse(manifest["switch"]["default"])
        menus = manifest["menus"]
        self.assertEqual(menus["extensions_switch"]["control"], "toggle")
        self.assertEqual(manifest["menu"]["place"], menus["native_menus"][0]["place"])
        self.assertEqual([m["place"] for m in menus["native_menus"]],
                         ["native_page:2:0x0092", "native_page:2:0x016A"])
        self.assertIn("service:camera.af.subjects", manifest["requires"])
        self.assertIn("service:camera.af.prefer", manifest["requires"])
        self.assertNotIn("service:camera.display.scene", manifest["requires"])
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/facereg/plugin.json",
                "plugins/facereg/src/module.c",
                "plugins/facereg/README.md",
            ])
        )

    def test_port_abi_matches_sdk(self) -> None:
        sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
        if not sdk_dir:
            self.skipTest("FENESTRA_SDK_DIR not set")
        abi_dir = Path(sdk_dir) / "src/platform/z63_c201/module_services/port_abi"
        for hdr in ("port_subjects.h", "port_subject_prefer.h", "port_scene_view.h"):
            sdk_hdr = abi_dir / hdr
            if not sdk_hdr.is_file():
                self.skipTest(f"missing {sdk_hdr}")
            self.assertEqual(
                (PLUGIN_DIR / "include" / hdr).read_text(encoding="utf-8"),
                sdk_hdr.read_text(encoding="utf-8"),
            )

    def test_registration_feedback_and_sample_confirmation(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        sdk = Path(os.environ.get("FENESTRA_SDK_DIR", "")) / "include"
        if not cc or not (sdk / "fenestra_sdk.h").is_file():
            self.skipTest("requires host compiler and FENESTRA_SDK_DIR")
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / "facereg_module_test.exe"
            subprocess.run([
                cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror", "-I", str(sdk),
                "-Iinclude", "-Iinclude/common", "-Isrc", "src/people.c", "src/face_model.c",
                "tests/facereg_module_test.c", "-o", str(exe),
            ], cwd=PLUGIN_DIR, check=True)
            subprocess.run([str(exe)], check=True)

    def test_people_and_model_on_host(self) -> None:
        cc = shutil.which("clang") or shutil.which("gcc")
        if not cc:
            self.skipTest("no host C compiler available")
        with tempfile.TemporaryDirectory() as tmp:
            tdir = Path(tmp)
            driver = tdir / "driver.c"
            driver.write_text(FACEREG_TEST_C, encoding="utf-8")
            exe = tdir / "facereg_test.exe"
            comp = subprocess.run(
                [
                    cc, "-std=c11", "-O1", "-Wall", "-Wextra", "-Werror",
                    f"-I{PLUGIN_DIR / 'include'}",
                    str(PLUGIN_DIR / "src/people.c"),
                    str(PLUGIN_DIR / "src/face_model.c"),
                    str(driver),
                    "-o", str(exe),
                ],
                capture_output=True, text=True,
            )
            self.assertEqual(comp.returncode, 0, f"compile failed:\n{comp.stderr}")
            run = subprocess.run([str(exe)], capture_output=True, text=True)
            self.assertEqual(run.returncode, 0, f"run failed:\n{run.stdout}\n{run.stderr}")
            self.assertIn("FACEREG HOST TESTS PASS", run.stdout)


if __name__ == "__main__":
    unittest.main()
