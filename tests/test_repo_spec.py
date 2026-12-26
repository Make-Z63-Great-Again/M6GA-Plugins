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
            self.assertEqual(payload["schema"], "m6ga.release/v1")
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


if __name__ == "__main__":
    unittest.main()
