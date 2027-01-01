"""Unit tests for M6GA-Plugins v1 repository specification and validator."""

from __future__ import annotations

import json
import os
from unittest.mock import patch
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import build_plugin as bp  # noqa: E402


VALID_README = """# Demo Plugin

## 维护者

- @Ran-ying

## 支持环境与依赖

- Nikon Z6III C2.01

## 功能与使用

- 测试用途

## 测试记录

- 宿主机通过

## 更新日志

### v0.1.0 (2026-12-25)

- 初始版本
"""


def write_demo_plugin(base: Path, pid: str = "demo", **overrides) -> Path:
    pdir = base / pid
    (pdir / "src").mkdir(parents=True)
    (pdir / "include").mkdir(parents=True)
    (pdir / "src" / "module.c").write_text("int ok;\n", encoding="utf-8")
    manifest = {
        "schema": "m6ga.plugin/v1",
        "id": pid,
        "version": "0.1.0",
        "kind": "portable",
        "target": "portable",
        "maintainers": ["@Ran-ying"],
        "entry": "src/module.c",
        "sources": [],
        "includes": ["include"],
        "required": "0x370000",
        "optional": "0x0",
    }
    manifest.update(overrides)
    (pdir / "plugin.json").write_text(json.dumps(manifest), encoding="utf-8")
    (pdir / "README.md").write_text(VALID_README, encoding="utf-8")
    return pdir


class RepoSpecTests(unittest.TestCase):
    def test_reject_invalid_fields_before_build_or_release(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cases = [
                {"switch": {"default": "false"}}, {"switch": {"default": True}},
                {"menu": {"help_zh": "", "help_en": "Help"}},
                {"menu": {"help_zh": "好", "help_en": "x" * 29 + "📷"}},
                {"requires": "service:z63.menu"}, {"sources": None}, {"simd": "false"},
                {"card_stem": "not_short"}, {"card_stem": "con"}, {"card_stem": "../name"},
                {"version": "bad"}, {"required": "0x100000000"}, {"optional": 1},
                {"min_port_version": None}, {"min_port_version": "v0.4.0-alpha.64"},
            ]
            for i, fields in enumerate(cases):
                with self.subTest(fields=fields), self.assertRaises(SystemExit):
                    bp.validate_manifest(write_demo_plugin(Path(tmp), f"bad{i}", **fields))
            good = write_demo_plugin(Path(tmp), min_port_version="v0.4.0-beta.9",
                                     menu={"help_zh": "好", "help_en": "x" * 28 + "📷"})
            bp.validate_manifest(good)

    def test_stage_only_selected_short_names_and_preserve_existing_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, patch.object(bp, "ROOT", Path(tmp)):
            root = Path(tmp)
            pid = "demo_plugin"
            with self.assertRaises(SystemExit):
                bp.validate_manifest(write_demo_plugin(root / "missing", pid))
            write_demo_plugin(root / "plugins", pid, card_stem="demo")
            payload = bp.generate_release_json(root / "plugins", root / "release.json")
            self.assertEqual(payload["plugins"][0]["card_file"], "demo.wlm")
            for name in (pid, "other"):
                path = root / "build" / name / f"{name}.wlm"
                path.parent.mkdir(parents=True)
                path.write_bytes(name.encode())
            dest = root / "build" / "out"
            selected = {pid: {"card_stem": "demo"}}
            bp.stage_plugins(dest, selected)
            target = dest / "PLUGINS"
            self.assertEqual([p.name for p in target.iterdir()], ["demo.wlm"])
            self.assertEqual((target / "demo.wlm").read_bytes(), pid.encode())
            (target / "notes.txt").touch()
            bp.stage_plugins(dest, selected)
            self.assertTrue((target / "notes.txt").exists())
            (target / "old.WLM").write_bytes(b"keep")
            with self.assertRaises(SystemExit):
                bp.stage_plugins(dest, selected)
            self.assertEqual((target / "old.WLM").read_bytes(), b"keep")

    def test_card_names_must_be_unique(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, patch.object(bp, "ROOT", Path(tmp)):
            root = Path(tmp)
            for pid in ("one", "two"):
                write_demo_plugin(root / "plugins", pid, card_stem="dup")
                path = root / "build" / pid / f"{pid}.wlm"
                path.parent.mkdir(parents=True)
                path.touch()
            with self.assertRaisesRegex(SystemExit, "duplicate"):
                bp.generate_release_json(root / "plugins", root / "release.json")
            with self.assertRaisesRegex(SystemExit, "unique"):
                bp.stage_plugins(root / "out", {pid: {"card_stem": "dup"} for pid in ("one", "two")})

    def test_lifecycle_allowlist_and_build_manifest(self) -> None:
        schema = bp.load_json(ROOT / "schemas/plugin.schema.json")
        rules = schema["dependentSchemas"]["lifecycle"]["oneOf"]
        scene = {"mode": "on_demand", "triggers": ["scene"]}
        scene_ids = [pid for rule in rules if rule["properties"]["lifecycle"]["const"] == scene
                     for pid in rule["properties"]["id"]["enum"]]
        self.assertEqual(len(set(scene_ids)), 20)
        triggers = dict.fromkeys(scene_ids, "scene")
        triggers.update(pixel_shift="native_menu", debug_bridge="dev_usb")
        self.assertEqual(bp.LIFECYCLE_TRIGGERS, triggers)
        for pid, trigger in triggers.items():
            plugin = ROOT / "plugins" / pid
            if not plugin.is_dir():
                continue
            manifest = bp.validate_manifest(plugin)
            if manifest["schema"] == bp.PLUGIN_SCHEMA and "lifecycle" not in manifest:
                continue
            bp.validate_readme(plugin, manifest)
            expected = {"mode": "on_demand", "triggers": [trigger]}
            self.assertEqual(manifest["lifecycle"], expected)
            with tempfile.TemporaryDirectory() as tmp:
                path = Path(tmp) / "built.json"
                bp.write_json(path, {})
                bp.add_menu_fields(path, manifest)
                self.assertEqual(bp.load_json(path)["lifecycle"], expected)
        for pid in ("grid_unlock", "lang_switch", "hlrange", "theme"):
            plugin = ROOT / "plugins" / pid
            if not plugin.is_dir():
                continue
            self.assertNotIn("lifecycle", bp.validate_manifest(plugin))

    def test_reject_unreviewed_or_mismatched_lifecycle(self) -> None:
        usb = {"mode": "on_demand", "triggers": ["dev_usb"]}
        scene = {"mode": "on_demand", "triggers": ["scene"]}
        for name, value in (("demo", usb), ("pixel_shift", usb), ("debug_bridge", None),
                            ("debug_bridge", dict(usb, idle=0)), ("debug_bridge", dict(usb, triggers=[])),
                            ("debug_bridge", dict(usb, mode="once")), ("pixel_shift", scene),
                            ("theme", scene), ("demo", scene), ("photo_look", usb),
                            ("guide", dict(scene, mode="boot_oneshot")), ("shutter", dict(scene, idle=0)),
                            ("af_overlay", dict(scene, triggers=["scene", "native_menu"]))):
            with self.subTest(name=name, value=value), tempfile.TemporaryDirectory() as tmp:
                plugin = write_demo_plugin(Path(tmp), name, card_stem="demo", lifecycle=value)
                with self.assertRaisesRegex(SystemExit, "lifecycle"):
                    bp.validate_manifest(plugin)

    def test_static_stage_pairs_short_names_with_matching_build_manifests(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, patch.object(bp, "ROOT", Path(tmp)):
            root = Path(tmp)
            pid = "demo_plugin"
            fields = dict(feature_id="org.demo.feature", switch={"id": "demo_gate", "default": False},
                          menu={"help_zh": "说明", "help_en": "Help"},
                          menus={"extensions_switch": {"control": "toggle", "place": "cat_photo",
                                                       "path_zh": "照片", "path_en": "Photo"}, "native_menus": []})
            plugin = write_demo_plugin(root / "plugins", pid, card_stem="demo", **fields)
            write_demo_plugin(root / "plugins", "burst_c40", card_stem="burstc40",
                              menus={"extensions_switch": None, "native_menus": []})
            wlm = root / "build" / pid / f"{pid}.wlm"
            wlm.parent.mkdir(parents=True)
            wlm.write_bytes(b"module")
            digest, size = bp.sha256_and_size(wlm)
            source = wlm.with_suffix(".manifest.json")
            built = dict(schema="fenestra.module-manifest/v1", package_id=pid, file=wlm.name,
                         version="0.1.0", portable=True, target="portable", entry_abi=1,
                         sha256=digest, bytes=size, **fields)
            dest = root / "out"
            selected = {pid: bp.validate_manifest(plugin)}
            with self.assertRaisesRegex(SystemExit, "manifest"):
                bp.stage_plugins(dest, selected, static_gates=True)
            for bad in ({"package_id": "other"}, {"card_stem": "old"}, {"file": "old.wlm"},
                        {"lifecycle": {}}, {"version": "0.0.1"}, {"feature_id": "other"}, {"sha256": "0" * 64},
                        {"switch": {"id": "stale", "default": False}}, {"menus": {}}):
                bp.write_json(source, {**built, **bad})
                with self.subTest(bad=bad), self.assertRaises(SystemExit):
                    bp.stage_plugins(dest, selected, static_gates=True)
            self.assertFalse(dest.exists())
            bp.write_json(source, built)
            with patch.object(sys, "argv", ["build_plugin.py", "--stage", str(dest), "--static-gates"]):
                self.assertEqual(bp.main(), 0)
            target = dest / "PLUGINS"
            self.assertEqual(sorted(p.name for p in target.iterdir()), ["demo.manifest.json", "demo.wlm"])
            self.assertEqual(bp.load_json(source), built)
            self.assertEqual(bp.load_json(target / "demo.manifest.json"), dict(built, card_stem="demo"))
            self.assertEqual((target / "demo.wlm").read_bytes(), wlm.read_bytes())
            (target / "old.manifest.json").touch()
            with self.assertRaisesRegex(SystemExit, "unrelated manifests"):
                bp.stage_plugins(dest, selected, static_gates=True)

    def test_explicit_compile_requires_builder(self) -> None:
        with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, {}, clear=True):
            with self.assertRaises(SystemExit):
                bp.validate_sdk_dir()
            os.environ["FENESTRA_SDK_DIR"] = tmp
            (Path(tmp) / "fenestra_sdk.h").touch()
            with self.assertRaises(SystemExit):
                bp.validate_sdk_dir()

    def test_readme_rejects_extra_documents_and_similar_headings(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            pdir = write_demo_plugin(Path(tmp))
            manifest = bp.validate_manifest(pdir)
            extra = pdir / "src" / "other.md"
            extra.touch()
            with self.assertRaises(SystemExit):
                bp.validate_readme(pdir, manifest)
            extra.unlink()
            for wrong in (VALID_README.replace("## 维护者", "### 维护者"),
                          VALID_README.replace("@Ran-ying", "@Ran-ying-other")):
                (pdir / "README.md").write_text(wrong, encoding="utf-8")
                with self.assertRaises(SystemExit):
                    bp.validate_readme(pdir, manifest)

    def test_valid_plugin_passes_manifest_and_readme(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            pdir = write_demo_plugin(Path(tmp))
            manifest = bp.validate_manifest(pdir)
            bp.validate_readme(pdir, manifest)

    def test_missing_or_invalid_maintainer_fails(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            pdir = write_demo_plugin(Path(tmp), maintainers=[])
            with self.assertRaises(SystemExit):
                bp.validate_manifest(pdir)
        with tempfile.TemporaryDirectory() as tmp:
            pdir = write_demo_plugin(Path(tmp), maintainers=["Ran-ying"])
            with self.assertRaises(SystemExit):
                bp.validate_manifest(pdir)
        with tempfile.TemporaryDirectory() as tmp:
            pdir = write_demo_plugin(Path(tmp), maintainers=["@J·X·C·Z"])
            (pdir / "README.md").write_text(
                VALID_README.replace("@Ran-ying", "@J·X·C·Z"),
                encoding="utf-8",
            )
            manifest = bp.validate_manifest(pdir)
            self.assertEqual(manifest["maintainers"], ["@J·X·C·Z"])
            bp.validate_readme(pdir, manifest)

    def test_path_escape_fails(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            pdir = write_demo_plugin(Path(tmp), sources=["../outside.c"])
            with self.assertRaises(SystemExit):
                bp.validate_manifest(pdir)
        with tempfile.TemporaryDirectory() as tmp:
            pdir = write_demo_plugin(Path(tmp), includes=["../other/include"])
            with self.assertRaises(SystemExit):
                bp.validate_manifest(pdir)

    def test_readme_requires_headings_and_maintainer_handle(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            pdir = write_demo_plugin(Path(tmp))
            manifest = bp.validate_manifest(pdir)
            (pdir / "README.md").write_text(
                VALID_README.replace("## 更新日志", "## Changelog"),
                encoding="utf-8",
            )
            with self.assertRaises(SystemExit):
                bp.validate_readme(pdir, manifest)
            (pdir / "README.md").write_text(
                VALID_README.replace("@Ran-ying", "@someone-else"),
                encoding="utf-8",
            )
            with self.assertRaises(SystemExit):
                bp.validate_readme(pdir, manifest)

    def test_check_pr_paths_enforces_single_plugin_dir(self) -> None:
        self.assertIsNone(
            bp.check_pr_paths([
                "plugins/lang_switch/src/module.c",
                "plugins/lang_switch/README.md",
            ])
        )
        self.assertIsNotNone(
            bp.check_pr_paths([
                "plugins/lang_switch/src/module.c",
                "release.json",
            ])
        )
        self.assertIsNotNone(
            bp.check_pr_paths([
                "plugins/lang_switch/src/module.c",
                "plugins/grid_unlock/src/module.c",
            ])
        )

    def test_generate_release_json_on_empty_plugins_dir(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "plugins").mkdir()
            out = root / "release.json"
            payload = bp.generate_release_json(root / "plugins", out)
            self.assertEqual(payload["schema"], "m6ga.release/v2")
            self.assertEqual(payload["plugins"], [])
            self.assertTrue(out.is_file())

    def test_wlm_v3_stack_and_schedule_validation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            pdir = write_demo_plugin(
                Path(tmp),
                pid="stack_ok",
                native_stack_bytes=32768,
                user_stack_bytes=16384,
                period_ms=100,
                budget_ms=50,
                optimize="z",
            )
            m = bp.validate_manifest(pdir)
            self.assertEqual(m["native_stack_bytes"], 32768)
            self.assertEqual(m["user_stack_bytes"], 16384)
            self.assertEqual(m["period_ms"], 100)
            self.assertEqual(m["budget_ms"], 50)
            self.assertEqual(m["optimize"], "z")

            bad_cases = [
                {"native_stack_bytes": 16384},
                {"native_stack_bytes": 32769},
                {"user_stack_bytes": 2048},
                {"user_stack_bytes": 10000},
                {"period_ms": 5},
                {"period_ms": 6000},
                {"budget_ms": 5},
                {"optimize": "3"},
            ]
            for idx, bad in enumerate(bad_cases):
                bpdir = write_demo_plugin(Path(tmp), pid=f"bad_{idx}", **bad)
                with self.assertRaises(SystemExit, msg=f"case {bad} should fail"):
                    bp.validate_manifest(bpdir)

    def test_release_includes_min_port_version(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            write_demo_plugin(root / "plugins", min_port_version="v0.4.0-alpha.4")
            payload = bp.generate_release_json(root / "plugins", root / "release.json")
            self.assertEqual(payload["plugins"][0]["min_port_version"], "v0.4.0-alpha.4")

    def test_min_port_version_validation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            for idx, good in enumerate(("v0.4.0-alpha.4", "0.4.0-beta.1", "v1.0.0-rc.2", "1.2.3")):
                pdir = write_demo_plugin(Path(tmp), pid=f"mpv_ok_{idx}", min_port_version=good)
                self.assertEqual(bp.validate_manifest(pdir)["min_port_version"], good)
            for idx, bad in enumerate(("", "0.0.0", "v0.0.0", "v0.4", "0.4.0-dev.1", "0.4.0-alpha.0", "256.0.0", 42)):
                pdir = write_demo_plugin(Path(tmp), pid=f"mpv_bad_{idx}", min_port_version=bad)
                with self.assertRaises(SystemExit, msg=f"min_port_version={bad!r} should fail"):
                    bp.validate_manifest(pdir)


class ReleaseAndV2SpecTests(unittest.TestCase):
    def _v2_overrides(self, pdir: Path | None = None, **extra) -> dict:
        if pdir is not None:
            (pdir / "assets").mkdir(exist_ok=True)
            (pdir / "assets" / "sample.dat").write_bytes(b"hello-m6ga")
        data = {
            "schema": "m6ga.plugin/v2",
            "version": "1.0.0",
            "name_zh": "示例插件",
            "name_en": "Demo Plugin",
            "description_zh": "用于测试 v2 清单与下载器目录。",
            "description_en": "Demo plugin for v2 manifest and catalog tests.",
            "category": "photo",
            "menus": {
                "extensions_switch": {
                    "place": "cat_photo",
                    "path_zh": "设定 › 扩展功能 › 照片 › 示例插件",
                    "path_en": "Setup > Extensions > Photo > Demo",
                    "control": "toggle",
                },
                "native_menus": [
                    {
                        "place": "native_photo_image",
                        "path_zh": "照片拍摄菜单 › 图像品质",
                        "path_en": "Photo Shooting Menu > Image Quality",
                        "i_menu_path_zh": "i 菜单 › 图像品质",
                        "i_menu_path_en": "i menu > Image Quality",
                        "control": "choice",
                    }
                ],
            },
            "compat": {
                "camera_models": ["Nikon Z6III"],
                "firmware": ["C2.01"],
                "min_port_version": "v0.4.0-alpha.4",
                "verified_hardware": [
                    {
                        "model": "Nikon Z6III",
                        "firmware": "C2.01",
                        "port_version": "v0.4.0-alpha.4",
                        "date": "2026-12-26",
                    }
                ],
            },
        }
        data.update(extra)
        return data

    def _write_readme(self, pdir: Path, changelog: str) -> None:
        (pdir / "README.md").write_text(
            VALID_README.split("## 更新日志", 1)[0] + "## 更新日志\n\n" + changelog,
            encoding="utf-8",
        )

    def test_v2_manifest_valid_and_menu_boundary_enforced(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            pdir = write_demo_plugin(root, "v2ok", **self._v2_overrides())
            (pdir / "assets").mkdir()
            (pdir / "assets" / "sample.dat").write_bytes(b"hello-m6ga")
            m = bp.validate_manifest(pdir)
            self.assertEqual(m["schema"], "m6ga.plugin/v2")
            self._write_readme(
                pdir,
                "### v1.0.0 (2026-12-26)\n\n- [added] 首个稳定版本\n",
            )
            cl = bp.validate_readme(pdir, m)
            self.assertEqual(cl["versions"][0]["changes"][0]["type"], "added")

            for idx, bad_ctrl in enumerate(("choice", "list", "radio", "subpage")):
                menus = {
                    "extensions_switch": {
                        "place": "cat_photo",
                        "path_zh": "扩展",
                        "path_en": "Ext",
                        "control": bad_ctrl,
                    },
                    "native_menus": [],
                }
                bad = write_demo_plugin(root, f"bc{idx}", **self._v2_overrides(menus=menus))
                with self.assertRaisesRegex(SystemExit, "AGENTS.md"):
                    bp.validate_manifest(bad)

            bad_native = {
                "extensions_switch": {
                    "place": "cat_video",
                    "path_zh": "扩展",
                    "path_en": "Ext",
                    "control": "toggle",
                },
                "native_menus": [
                    {
                        "place": "cat_video",
                        "path_zh": "误填分类",
                        "path_en": "Wrong cat",
                        "control": "choice",
                    }
                ],
            }
            bad_n = write_demo_plugin(root, "badnat", **self._v2_overrides(menus=bad_native))
            with self.assertRaisesRegex(SystemExit, "cat_"):
                bp.validate_manifest(bad_n)

    def test_v2_stable_requires_verified_hardware_and_final_version(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            compat_empty = {
                "camera_models": ["Nikon Z6III"],
                "firmware": ["C2.01"],
                "min_port_version": "v0.4.0-alpha.4",
                "verified_hardware": [],
            }
            with self.assertRaisesRegex(SystemExit, "verified_hardware"):
                bp.validate_manifest(write_demo_plugin(root, "st1", **self._v2_overrides(compat=compat_empty)))
            with self.assertRaisesRegex(SystemExit, "prerelease"):
                bp.validate_manifest(write_demo_plugin(root, "st2", **self._v2_overrides(version="1.0.0-beta.1")))

    def test_v2_assets_validation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            pdir = write_demo_plugin(
                root,
                "asok",
                **self._v2_overrides(
                    assets=[
                        {
                            "source": "assets/sample.dat",
                            "card_path": "FENESTRA/DEMO/SAMPLE.DAT",
                            "required": True,
                            "description_zh": "示例资源",
                        }
                    ]
                ),
            )
            (pdir / "assets").mkdir()
            (pdir / "assets" / "sample.dat").write_bytes(b"abc")
            bp.validate_manifest(pdir)

            bad_card = write_demo_plugin(
                root,
                "asbad",
                **self._v2_overrides(
                    assets=[
                        {
                            "source": "assets/sample.dat",
                            "card_path": "/FENESTRA/../BAD.DAT",
                            "required": True,
                        }
                    ]
                ),
            )
            (bad_card / "assets").mkdir()
            (bad_card / "assets" / "sample.dat").write_bytes(b"abc")
            with self.assertRaisesRegex(SystemExit, "card_path"):
                bp.validate_manifest(bad_card)

    def test_changelog_parsing_and_order_checks(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            pdir = write_demo_plugin(Path(tmp), "cldemo", version="0.2.0")
            self._write_readme(
                pdir,
                "### 未发布（草稿）\n\n- 忽略的草稿\n\n"
                "### v0.2.0 (2026-12-26)\n\n"
                "- [added] 新功能\n"
                "- [fixed] 修复问题\n"
                "- 普通说明\n\n"
                "### v0.2.0-beta.1 (2026-12-20)\n\n"
                "- [compat] 预发布\n",
            )
            cl = bp.validate_readme(pdir, bp.validate_manifest(pdir))
            self.assertEqual(cl["schema"], "m6ga.changelog/v1")
            self.assertEqual([v["version"] for v in cl["versions"]], ["0.2.0", "0.2.0-beta.1"])
            self.assertEqual([c["type"] for c in cl["versions"][0]["changes"]], ["added", "fixed", "other"])
            self.assertTrue(cl["versions"][1]["prerelease"])

            # Mismatch with plugin.json version
            self._write_readme(pdir, "### v0.1.0 (2026-12-25)\n\n- 旧版本\n")
            with self.assertRaisesRegex(SystemExit, "latest changelog version"):
                bp.validate_readme(pdir, bp.validate_manifest(pdir))

            # Ascending order rejected
            self._write_readme(
                pdir,
                "### v0.2.0 (2026-12-26)\n- a\n### v0.3.0 (2026-12-27)\n- b\n",
            )
            with self.assertRaisesRegex(SystemExit, "descending"):
                bp.validate_readme(pdir, bp.validate_manifest(pdir))

            # Bad heading rejected
            self._write_readme(pdir, "### 0.2.0\n- missing v and date\n")
            with self.assertRaisesRegex(SystemExit, "invalid changelog heading"):
                bp.validate_readme(pdir, bp.validate_manifest(pdir))

    def test_incremental_release_update_and_changelogs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            p_a = write_demo_plugin(root / "plugins", "alpha", **self._v2_overrides())
            self._write_readme(p_a, "### v1.0.0 (2026-12-26)\n- [added] 稳定版\n")
            p_b = write_demo_plugin(root / "plugins", "bravo", version="0.1.0")

            # Generate full initial catalog + changelogs
            rel_path = root / "release.json"
            bp.generate_release_json(root / "plugins", rel_path)
            cl_dir = root / "changelogs"
            items = bp.generate_changelogs(root / "plugins", cl_dir)
            self.assertEqual(len(items), 2)
            self.assertTrue((cl_dir / "alpha.json").is_file())

            # Build artifact for alpha stable 1.0.0
            art = root / "alpha.wlm"
            art.write_bytes(b"WLM-DATA-100")
            bp.update_release_json(
                rel_path,
                rel_path,
                p_a,
                artifact_path=art,
                release_url_base="https://example.org/releases/download",
                changelog_url_base="https://example.org/changelogs",
            )
            data = json.loads(rel_path.read_text(encoding="utf-8"))
            by_id = {e["id"]: e for e in data["plugins"]}
            self.assertIn("bravo", by_id)
            self.assertNotIn("channels", by_id["alpha"])
            self.assertEqual(by_id["alpha"]["version"], "1.0.0")
            self.assertEqual(by_id["alpha"]["size_bytes"], len(b"WLM-DATA-100"))
            self.assertEqual(len(by_id["alpha"]["sha256"]), 64)
            self.assertEqual(by_id["alpha"]["download_url"], "https://example.org/releases/download/alpha@v1.0.0/alpha.wlm")
            self.assertEqual(by_id["alpha"]["changelog_url"], "https://example.org/changelogs/alpha.json")
            self.assertEqual(by_id["alpha"]["card_path"], "FENESTRA/PLUGINS/alpha.wlm")
            self.assertFalse(by_id["alpha"]["yanked"])

            # Publish a newer stable version and test yank flag; bravo must remain untouched.
            m_next = json.loads((p_a / "plugin.json").read_text(encoding="utf-8"))
            m_next["version"] = "1.1.0"
            (p_a / "plugin.json").write_text(json.dumps(m_next), encoding="utf-8")
            self._write_readme(
                p_a,
                "### v1.1.0 (2026-12-27)\n- [fixed] 回归修复\n\n### v1.0.0 (2026-12-26)\n- [added] 稳定版\n",
            )
            art_b = root / "alpha-110.wlm"
            art_b.write_bytes(b"WLM-DATA-110")
            bp.update_release_json(rel_path, rel_path, p_a, artifact_path=art_b, yanked=True, yanked_reason="回归测试")
            data2 = json.loads(rel_path.read_text(encoding="utf-8"))
            by_id2 = {e["id"]: e for e in data2["plugins"]}
            self.assertIn("bravo", by_id2)
            self.assertEqual(by_id2["alpha"]["version"], "1.1.0")
            self.assertTrue(by_id2["alpha"]["yanked"])
            self.assertEqual(by_id2["alpha"]["yanked_reason"], "回归测试")

            info = bp.plugin_info(p_a)
            self.assertEqual(info["tag"], "alpha@v1.1.0")
            self.assertEqual(info["channel"], "stable")

    def test_legacy_v1_readme_fallback_without_subheadings(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            pdir = write_demo_plugin(Path(tmp), "legv1", version="0.3.0")
            self._write_readme(pdir, "- **0.3.0**（2026-12-26）：存量 v1 列表条目\n")
            cl = bp.validate_readme(pdir, bp.validate_manifest(pdir))
            self.assertEqual(cl["versions"][0]["version"], "0.3.0")
            self.assertIsNone(cl["versions"][0]["date"])
            self.assertEqual(len(cl["versions"][0]["changes"]), 1)

            self._write_readme(pdir, "### 0.3.0\n- malformed heading still rejected\n")
            with self.assertRaisesRegex(SystemExit, "invalid changelog heading"):
                bp.validate_readme(pdir, bp.validate_manifest(pdir))

    def test_beta_channel_allows_prerelease_and_merges_stable_base(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            p_s = write_demo_plugin(root / "plugins", "alpha", **self._v2_overrides())
            self._write_readme(p_s, "### v1.0.0 (2026-12-26)\n- [added] 稳定版\n")
            compat_empty = {
                "camera_models": ["Nikon Z6III"],
                "firmware": ["C2.01"],
                "min_port_version": "v0.4.0-alpha.4",
                "verified_hardware": [],
            }
            p_b = write_demo_plugin(
                root / "plugins",
                "bravo",
                **self._v2_overrides(version="0.2.0-beta.1", compat=compat_empty),
            )
            self._write_readme(p_b, "### v0.2.0-beta.1 (2026-12-28)\n- [fixed] 测试修复\n")

            with self.assertRaisesRegex(SystemExit, "prerelease"):
                bp.validate_manifest(p_b)
            bp.validate_manifest(p_b, allow_prerelease=True)

            stable_path = root / "release.json"
            art_s = root / "alpha.wlm"
            art_s.write_bytes(b"ALPHA")
            bp.update_release_json(
                stable_path,
                stable_path,
                p_s,
                channel="stable",
                artifact_path=art_s,
                release_url_base="https://example.org/releases/download",
            )

            beta_path = root / "release-beta.json"
            art_b = root / "bravo.wlm"
            art_b.write_bytes(b"BRAVO-BETA")
            pkg_b = root / "M6GA-Plugin-bravo-v0.2.0-beta.1.zip"
            pkg_b.write_bytes(b"ZIP-BRAVO")
            bundle_zip = root / "M6GA-Plugins-v0.5.0-beta.1.zip"
            bundle_zip.write_bytes(b"BUNDLE-DATA")
            bp.update_bundle_release_json(
                beta_path,
                beta_path,
                tag="v0.5.0-beta.1",
                bundle_artifact=bundle_zip,
                plugin_ids=["alpha", "bravo"],
                channel="beta",
                release_url_base="https://example.org/releases/download",
                includes_bootpkg=True,
                min_port_version="v0.5.0-beta.1",
                base_release_path=stable_path,
            )
            bp.update_release_json(
                beta_path,
                beta_path,
                p_b,
                channel="beta",
                base_release_path=stable_path,
                artifact_path=art_b,
                package_path=pkg_b,
                release_url_base="https://example.org/releases/download",
            )
            beta_data = json.loads(beta_path.read_text(encoding="utf-8"))
            self.assertEqual(beta_data["channel"], "beta")
            self.assertEqual(beta_data["bundle"]["tag"], "v0.5.0-beta.1")
            self.assertTrue(beta_data["bundle"]["includes_bootpkg"])
            self.assertFalse(beta_data["bundle"]["stable"])
            by_id = {e["id"]: e for e in beta_data["plugins"]}
            self.assertEqual(by_id["alpha"]["channel"], "stable")
            self.assertEqual(by_id["bravo"]["channel"], "beta")
            self.assertEqual(by_id["bravo"]["package_size_bytes"], len(b"ZIP-BRAVO"))

            with self.assertRaisesRegex(SystemExit, "must not contain '-'"):
                bp.update_bundle_release_json(
                    stable_path,
                    stable_path,
                    tag="v0.5.0-beta.1",
                    bundle_artifact=bundle_zip,
                    plugin_ids=["alpha"],
                    channel="stable",
                    release_url_base="https://example.org/releases/download",
                )
            with self.assertRaisesRegex(SystemExit, "prerelease suffix"):
                bp.update_bundle_release_json(
                    beta_path,
                    beta_path,
                    tag="v0.5.0",
                    bundle_artifact=bundle_zip,
                    plugin_ids=["alpha"],
                    channel="beta",
                    release_url_base="https://example.org/releases/download",
                )

    def test_pack_bundle_zip_includes_assets_bootpkg_and_sums(self) -> None:
        import zipfile

        with tempfile.TemporaryDirectory() as tmp, patch.object(bp, "ROOT", Path(tmp)):
            root = Path(tmp)
            pdir = write_demo_plugin(
                root / "plugins",
                "demo_plugin",
                card_stem="demo",
                assets=[{"source": "assets/sample.wav", "card_path": "FENESTRA/SHUTTER_SOUND/SAMPLE.WAV", "required": False}],
            )
            (pdir / "assets").mkdir()
            (pdir / "assets" / "sample.wav").write_bytes(b"RIFFWAVE")
            wlm = root / "build" / "demo_plugin" / "demo_plugin.wlm"
            wlm.parent.mkdir(parents=True)
            wlm.write_bytes(b"WLM" * 30)
            bootpkg = root / "BOOTPKG.BIN"
            bootpkg.write_bytes(b"FXBPKG02DATA")
            out_zip = root / "dist" / "M6GA-Plugins-v0.5.0-beta.1.zip"
            info = bp.pack_bundle_zip(out_zip, {"demo_plugin": bp.validate_manifest(pdir)}, bootpkg_path=bootpkg)
            self.assertTrue(info["includes_bootpkg"])
            self.assertEqual(info["plugin_ids"], ["demo_plugin"])
            self.assertTrue((out_zip.parent / "SHA256SUMS.txt").is_file())
            with zipfile.ZipFile(out_zip) as zf:
                names = set(zf.namelist())
                self.assertEqual(
                    names,
                    {
                        "FENESTRA/BOOTPKG.BIN",
                        "FENESTRA/PLUGINS/demo.wlm",
                        "FENESTRA/SHUTTER_SOUND/SAMPLE.WAV",
                        "SHA256SUMS.txt",
                    },
                )
                sums = zf.read("SHA256SUMS.txt").decode("utf-8")
                self.assertIn("FENESTRA/PLUGINS/demo.wlm", sums)
                self.assertIn("FENESTRA/BOOTPKG.BIN", sums)
                self.assertIn("FENESTRA/SHUTTER_SOUND/SAMPLE.WAV", sums)
            outer_sums = (out_zip.parent / "SHA256SUMS.txt").read_text(encoding="utf-8")
            self.assertIn("FENESTRA/PLUGINS/demo.wlm", outer_sums)
            self.assertIn("FENESTRA/BOOTPKG.BIN", outer_sums)
            self.assertIn("FENESTRA/SHUTTER_SOUND/SAMPLE.WAV", outer_sums)
            self.assertIn(out_zip.name, outer_sums)

    def test_generate_release_json_emits_icon_fields_when_present(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            pdir = write_demo_plugin(root / "plugins", "demo_plugin", card_stem="demo")
            (pdir / "icon.svg").write_text('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"/>\n', encoding="utf-8")
            out_json = root / "release-beta.json"
            payload = bp.generate_release_json(
                root / "plugins",
                out_json,
                channel="beta",
                icon_url_base="https://raw.githubusercontent.com/Make-Z63-Great-Again/M6GA-Plugins/dev/plugins",
            )
            entry = payload["plugins"][0]
            self.assertEqual(entry["icon_path"], "plugins/demo_plugin/icon.svg")
            self.assertEqual(
                entry["icon_url"],
                "https://raw.githubusercontent.com/Make-Z63-Great-Again/M6GA-Plugins/dev/plugins/demo_plugin/icon.svg",
            )


if __name__ == "__main__":
    unittest.main()
