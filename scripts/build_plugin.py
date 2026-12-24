#!/usr/bin/env python3
"""Build entry for M6GA plugins.

Validates the plugin manifest, checks that the Fenestra SDK header export
tree (FENESTRA_SDK_DIR) looks sane, and invokes the SDK module builder as a
build placeholder. Without FENESTRA_SDK_DIR it stops after validation.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REQUIRED_MANIFEST_FIELDS = (
    "schema", "id", "version", "kind", "target", "entry",
    "required", "optional",
)
PLUGIN_SCHEMA = "m6ga.plugin/v1"


def load_json(path: Path) -> dict:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise SystemExit(f"build: cannot parse {path}: {exc}") from exc


def validate_manifest(plugin_dir: Path) -> dict:
    manifest_path = plugin_dir / "plugin.json"
    if not manifest_path.is_file():
        raise SystemExit(f"build: missing {manifest_path}")
    manifest = load_json(manifest_path)
    for field in REQUIRED_MANIFEST_FIELDS:
        if field not in manifest:
            raise SystemExit(f"build: {manifest_path} lacks field '{field}'")
    if manifest["schema"] != PLUGIN_SCHEMA:
        raise SystemExit(
            f"build: unsupported schema {manifest['schema']!r}, want {PLUGIN_SCHEMA!r}"
        )
    if manifest["id"] != plugin_dir.name:
        raise SystemExit(
            f"build: manifest id {manifest['id']!r} != directory {plugin_dir.name!r}"
        )
    entry = plugin_dir / manifest["entry"]
    if not entry.is_file():
        raise SystemExit(f"build: entry {entry} not found")
    for rel in manifest.get("sources", []):
        if not (plugin_dir / rel).is_file():
            raise SystemExit(f"build: source {rel} not found under {plugin_dir}")
    return manifest


def validate_sdk_dir() -> Path | None:
    raw = os.environ.get("FENESTRA_SDK_DIR")
    if not raw:
        print("build: FENESTRA_SDK_DIR not set; manifest validated, compile skipped")
        return None
    sdk_dir = Path(raw)
    candidates = [
        sdk_dir / "include" / "fenestra_sdk.h",
        sdk_dir / "fenestra_sdk.h",
    ]
    if not any(c.is_file() for c in candidates):
        raise SystemExit(
            f"build: FENESTRA_SDK_DIR={sdk_dir} does not contain fenestra_sdk.h; "
            "export the SDK headers first (host/export_sdk in M6GA-Fenestra)"
        )
    if not (sdk_dir / "fenestra.py").is_file():
        print(
            f"build: warning: {sdk_dir} has headers but no fenestra.py; "
            "compile step cannot run, stopping after header check"
        )
        return None
    return sdk_dir


def add_menu_fields(path: Path, manifest: dict) -> None:
    """Copy the fields the boot package tool reads but the SDK builder does not know.

    Without them the camera packs a switched-off plugin away after the first
    start and has no menu row left to switch it on again.
    """
    built = load_json(path)
    for field in ("switch", "menu", "always_keep"):
        if manifest.get(field) is not None:
            built[field] = manifest[field]
    path.write_text(json.dumps(built, ensure_ascii=False, indent=2) + "\n",
                    encoding="utf-8", newline="\n")


def compile_placeholder(sdk_dir: Path, plugin_dir: Path, manifest: dict) -> int:
    import subprocess

    cmd = [
        sys.executable, "-B", str(sdk_dir / "fenestra.py"), "module",
        str(plugin_dir / manifest["entry"]),
        "--id", manifest["id"], "--version", manifest["version"],
        "--portable",
        "--required", manifest["required"],
        "--optional", manifest.get("optional", "0x0"),
        "--emit-manifest",
        "--output-dir", str(ROOT / "build" / manifest["id"]),
    ]
    for inc in manifest.get("includes", []):
        cmd += ["--include-dir", str(plugin_dir / inc)]
    for src in manifest.get("sources", []):
        cmd += ["--source", str(plugin_dir / src)]
    if manifest.get("feature_id"):
        cmd += ["--feature-id", manifest["feature_id"]]
    for svc in manifest.get("requires", []):
        cmd += ["--requires", svc]
    for svc in manifest.get("provides", []):
        cmd += ["--provides", svc]
    for other in manifest.get("conflicts", []):
        cmd += ["--conflicts", other]
    if manifest.get("simd"):
        cmd += ["--simd"]
    if manifest.get("optimize"):
        cmd += ["--optimize", str(manifest["optimize"])]
    print("build: " + " ".join(cmd))
    status = subprocess.run(cmd).returncode
    if status == 0:
        add_menu_fields(ROOT / "build" / manifest["id"] / f"{manifest['id']}.manifest.json",
                        manifest)
    return status


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "plugin", nargs="?", default=None,
        help="plugin id under plugins/ (default: validate all, compile none)",
    )
    parser.add_argument(
        "--compile", action="store_true",
        help="actually invoke the SDK builder (default: validate only)",
    )
    args = parser.parse_args()

    if args.plugin:
        plugin_dirs = [ROOT / "plugins" / args.plugin]
        if not plugin_dirs[0].is_dir():
            raise SystemExit(f"build: no such plugin directory: {plugin_dirs[0]}")
    else:
        plugins_root = ROOT / "plugins"
        plugin_dirs = sorted(p for p in plugins_root.iterdir() if p.is_dir())
        if not plugin_dirs:
            raise SystemExit("build: no plugins under plugins/")

    manifests = {p.name: validate_manifest(p) for p in plugin_dirs}
    print(f"build: manifest validation ok for {sorted(manifests)}")

    if not args.compile:
        return 0
    sdk_dir = validate_sdk_dir()
    if sdk_dir is None:
        return 0
    status = 0
    for plugin_dir in plugin_dirs:
        status |= compile_placeholder(sdk_dir, plugin_dir, manifests[plugin_dir.name])
    return status


if __name__ == "__main__":
    raise SystemExit(main())
