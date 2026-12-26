#!/usr/bin/env python3
"""Build, validation, PR-scope, and release-manifest CLI for M6GA-Plugins."""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PLUGIN_SCHEMA = "m6ga.plugin/v1"
RELEASE_SCHEMA = "m6ga.release/v1"
REQUIRED_MANIFEST_FIELDS = (
    "schema", "id", "version", "kind", "target", "maintainers",
    "entry", "required", "optional",
)
REQUIRED_README_HEADINGS = (
    "## 维护者",
    "## 支持环境与依赖",
    "## 功能与使用",
    "## 测试记录",
    "## 更新日志",
)
PLUGIN_ID_RE = re.compile(r"^[a-z0-9][a-z0-9_-]{0,14}$")
HANDLE_RE = re.compile(r"^@[A-Za-z0-9](?:[A-Za-z0-9-]{0,38})$")
RESERVED_NAMES = {
    "con", "prn", "aux", "nul",
    *(f"com{i}" for i in range(1, 10)),
    *(f"lpt{i}" for i in range(1, 10)),
}


def load_json(path: Path) -> dict:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise SystemExit(f"build: cannot parse {path}: {exc}") from exc


def resolve_plugin_relpath(plugin_dir: Path, rel: str, label: str) -> Path:
    if not isinstance(rel, str) or not rel or rel.startswith(("/", "\\")):
        raise SystemExit(f"build: invalid {label} path {rel!r} in {plugin_dir.name}")
    parts = Path(rel).parts
    if ".." in parts:
        raise SystemExit(f"build: {label} path escapes plugin dir: {rel!r}")
    root = plugin_dir.resolve()
    resolved = (root / rel).resolve()
    if resolved != root and root not in resolved.parents:
        raise SystemExit(f"build: {label} path resolves outside plugin dir: {rel!r}")
    return resolved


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
    pid = manifest["id"]
    if not isinstance(pid, str) or not PLUGIN_ID_RE.fullmatch(pid) or pid in RESERVED_NAMES:
        raise SystemExit(f"build: invalid plugin id {pid!r}")
    if pid != plugin_dir.name:
        raise SystemExit(f"build: manifest id {pid!r} != directory {plugin_dir.name!r}")
    if manifest["kind"] != "portable" or manifest["target"] != "portable":
        raise SystemExit(
            f"build: {pid} must declare kind='portable' and target='portable'"
        )
    maintainers = manifest["maintainers"]
    if not isinstance(maintainers, list) or not maintainers:
        raise SystemExit(f"build: {pid} 'maintainers' must be a non-empty list")
    for handle in maintainers:
        if not isinstance(handle, str) or not HANDLE_RE.fullmatch(handle):
            raise SystemExit(
                f"build: {pid} invalid maintainer handle {handle!r} (expected @github-handle)"
            )
    entry = resolve_plugin_relpath(plugin_dir, manifest["entry"], "entry")
    if not entry.is_file():
        raise SystemExit(f"build: entry {entry} not found")
    for rel in manifest.get("sources", []):
        src = resolve_plugin_relpath(plugin_dir, rel, "source")
        if not src.is_file():
            raise SystemExit(f"build: source {rel} not found under {plugin_dir}")
    for rel in manifest.get("includes", []):
        inc = resolve_plugin_relpath(plugin_dir, rel, "include")
        if not inc.is_dir():
            raise SystemExit(f"build: include dir {rel} not found under {plugin_dir}")
    if "optimize" in manifest and str(manifest["optimize"]) not in ("2", "s", "z"):
        raise SystemExit(f"build: {pid} invalid optimize={manifest['optimize']!r} (expected '2', 's', or 'z')")
    for field, lo, hi, align in (
        ("native_stack_bytes", 32768, 8388608, 4096),
        ("user_stack_bytes", 4096, 8388608, 4096),
        ("period_ms", 8, 5000, 1),
        ("budget_ms", 10, 2000, 1),
    ):
        if field in manifest and manifest[field] is not None:
            val = manifest[field]
            if isinstance(val, bool) or not isinstance(val, int) or not (lo <= val <= hi) or (val % align):
                raise SystemExit(
                    f"build: {pid} invalid {field}={val!r} (expected int in {lo}..{hi}, align={align})"
                )
    if "min_port_version" in manifest and manifest["min_port_version"] is not None:
        mpv = manifest["min_port_version"]
        if not isinstance(mpv, str) or not re.fullmatch(
            r"[vV]?(?:[0-9]|[1-9][0-9]|1[0-9]{2}|2[0-4][0-9]|25[0-5])"
            r"\.(?:[0-9]|[1-9][0-9]|1[0-9]{2}|2[0-4][0-9]|25[0-5])"
            r"\.(?:[0-9]|[1-9][0-9]|1[0-9]{2}|2[0-4][0-9]|25[0-5])"
            r"(?:-(?:alpha|beta|rc)\.(?:[1-9]|[1-5][0-9]|6[0-3]))?",
            mpv.strip(),
        ) or re.fullmatch(r"[vV]?0\.0\.0", mpv.strip()):
            raise SystemExit(
                f"build: {pid} invalid min_port_version={mpv!r} (expected SemVer e.g. 'v0.4.0-alpha.3')"
            )
    return manifest


def validate_readme(plugin_dir: Path, manifest: dict) -> None:
    readme_path = plugin_dir / "README.md"
    if not readme_path.is_file():
        raise SystemExit(f"build: missing {readme_path}")
    text = readme_path.read_text(encoding="utf-8")
    for heading in REQUIRED_README_HEADINGS:
        if heading not in text:
            raise SystemExit(
                f"build: {readme_path} missing required heading '{heading}'"
            )
    for handle in manifest["maintainers"]:
        if handle not in text:
            raise SystemExit(
                f"build: {readme_path} must mention maintainer '{handle}'"
            )


def check_pr_paths(paths: list[str]) -> str | None:
    """Return error string if changed paths violate the single-plugin-folder PR rule."""
    clean = [p.strip().replace("\\", "/") for p in paths if p.strip()]
    if not clean:
        return None
    touched_plugins: set[str] = set()
    outside: list[str] = []
    for rel in clean:
        parts = rel.split("/")
        if len(parts) >= 3 and parts[0] == "plugins" and parts[1]:
            touched_plugins.add(parts[1])
        else:
            outside.append(rel)
    if outside:
        return (
            "PR touches files outside plugins/<id>/: " + ", ".join(outside)
        )
    if len(touched_plugins) > 1:
        return (
            "PR touches multiple plugin directories: "
            + ", ".join(sorted(touched_plugins))
        )
    return None


def discover_plugin_dirs(plugins_root: Path) -> list[Path]:
    if not plugins_root.is_dir():
        return []
    return sorted(
        p for p in plugins_root.iterdir()
        if p.is_dir() and not p.name.startswith(".")
    )


def generate_release_json(plugins_root: Path, out_path: Path) -> dict:
    entries = []
    for plugin_dir in discover_plugin_dirs(plugins_root):
        manifest = validate_manifest(plugin_dir)
        validate_readme(plugin_dir, manifest)
        entries.append({
            "id": manifest["id"],
            "version": manifest["version"],
            "maintainers": manifest["maintainers"],
            "required_sdk_services": manifest.get("requires", []),
            "default_state": "enabled" if manifest.get("switch", {}).get("default") else "disabled",
            "source_dir": f"plugins/{manifest['id']}",
        })
    payload = {
        "schema": RELEASE_SCHEMA,
        "generated_by": "scripts/build_plugin.py --gen-release",
        "plugins": entries,
    }
    out_path.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    return payload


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
    built = load_json(path)
    for field in ("switch", "menu", "always_keep", "min_port_version"):
        if manifest.get(field) is not None:
            built[field] = manifest[field]
    path.write_text(
        json.dumps(built, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )


def compile_plugin(sdk_dir: Path, plugin_dir: Path, manifest: dict) -> int:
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
    if manifest.get("min_port_version"):
        cmd += ["--min-port-version", str(manifest["min_port_version"]).strip()]
    for field, flag in (
        ("native_stack_bytes", "--native-stack-bytes"),
        ("user_stack_bytes", "--user-stack-bytes"),
        ("period_ms", "--period-ms"),
        ("budget_ms", "--budget-ms"),
    ):
        if manifest.get(field) is not None:
            cmd += [flag, str(manifest[field])]
    print("build: " + " ".join(cmd))
    status = subprocess.run(cmd).returncode
    if status == 0:
        add_menu_fields(
            ROOT / "build" / manifest["id"] / f"{manifest['id']}.manifest.json",
            manifest,
        )
    return status


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "plugin", nargs="?", default=None,
        help="plugin id under plugins/ (default: validate all, compile none)",
    )
    parser.add_argument(
        "--compile", action="store_true",
        help="invoke the Fenestra SDK builder (default: validate only)",
    )
    parser.add_argument(
        "--check-pr", metavar="BASE_REF", default=None,
        help="verify git diff BASE_REF...HEAD touches at most one plugins/<id>/ directory",
    )
    parser.add_argument(
        "--gen-release", action="store_true",
        help="regenerate release.json from plugins/*/plugin.json",
    )
    args = parser.parse_args()

    if args.check_pr is not None:
        out = subprocess.check_output(
            ["git", "diff", "--name-only", f"{args.check_pr}...HEAD"],
            cwd=ROOT,
            text=True,
        )
        err = check_pr_paths(out.splitlines())
        if err:
            raise SystemExit(f"build: {err}")
        print(f"build: PR scope check ok against {args.check_pr}")
        return 0

    if args.gen_release:
        payload = generate_release_json(ROOT / "plugins", ROOT / "release.json")
        print(f"build: wrote release.json with {len(payload['plugins'])} plugin(s)")
        return 0

    if args.plugin:
        plugin_dirs = [ROOT / "plugins" / args.plugin]
        if not plugin_dirs[0].is_dir():
            raise SystemExit(f"build: no such plugin directory: {plugin_dirs[0]}")
    else:
        plugin_dirs = discover_plugin_dirs(ROOT / "plugins")
        if not plugin_dirs:
            print("build: no plugins registered yet under plugins/")
            return 0

    manifests = {}
    for plugin_dir in plugin_dirs:
        manifest = validate_manifest(plugin_dir)
        validate_readme(plugin_dir, manifest)
        manifests[plugin_dir.name] = manifest
    print(f"build: manifest and README validation ok for {sorted(manifests)}")

    if not args.compile:
        return 0
    sdk_dir = validate_sdk_dir()
    if sdk_dir is None:
        return 0
    status = 0
    for plugin_dir in plugin_dirs:
        status |= compile_plugin(sdk_dir, plugin_dir, manifests[plugin_dir.name])
    return status


if __name__ == "__main__":
    raise SystemExit(main())
