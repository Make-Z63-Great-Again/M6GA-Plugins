#!/usr/bin/env python3
"""Build, validation, changelog, PR-scope, and release-catalog CLI for M6GA-Plugins."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from datetime import date, datetime, timezone
from pathlib import Path, PureWindowsPath
from tempfile import NamedTemporaryFile
import zipfile

ROOT = Path(__file__).resolve().parents[1]
PLUGIN_SCHEMA = "m6ga.plugin/v1"
PLUGIN_SCHEMA_V2 = "m6ga.plugin/v2"
SUPPORTED_PLUGIN_SCHEMAS = (PLUGIN_SCHEMA, PLUGIN_SCHEMA_V2)
RELEASE_SCHEMA = "m6ga.release/v2"
CHANGELOG_SCHEMA = "m6ga.changelog/v1"
REQUIRED_MANIFEST_FIELDS = (
    "schema", "id", "version", "kind", "target", "maintainers",
    "entry", "required", "optional",
)
REQUIRED_V2_FIELDS = (
    "name_zh", "name_en", "description_zh", "description_en",
    "category", "menus", "compat",
)
REQUIRED_README_HEADINGS = (
    "## 维护者",
    "## 支持环境与依赖",
    "## 功能与使用",
    "## 测试记录",
    "## 更新日志",
)
PLUGIN_ID_RE = re.compile(r"^[a-z0-9][a-z0-9_-]{0,14}$")
HANDLE_RE = re.compile(r"^@[A-Za-z0-9](?:[A-Za-z0-9\u00b7.-]{0,38})$")
VERSION_RE = re.compile(
    r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(?:-(alpha|beta|rc)\.([1-9]\d*))?$"
)
MIN_PORT_VERSION_RE = re.compile(
    r"[vV]?(?:[0-9]|[1-9][0-9]|1[0-9]{2}|2[0-4][0-9]|25[0-5])"
    r"\.(?:[0-9]|[1-9][0-9]|1[0-9]{2}|2[0-4][0-9]|25[0-5])"
    r"\.(?:[0-9]|[1-9][0-9]|1[0-9]{2}|2[0-4][0-9]|25[0-5])"
    r"(?:-(?:alpha|beta|rc)\.(?:[1-9]|[1-5][0-9]|6[0-3]))?"
)
CHANGELOG_HEADING_RE = re.compile(
    r"^### v((?:0|[1-9]\d*)\.(?:0|[1-9]\d*)\.(?:0|[1-9]\d*)"
    r"(?:-(?:alpha|beta|rc)\.[1-9]\d*)?) \((\d{4}-\d{2}-\d{2})\)$"
)
UNRELEASED_HEADING_RE = re.compile(r"^### (?:未发布|Unreleased)(?:[（(].*[)）])?$")
CHANGE_TAG_RE = re.compile(
    r"^\[(added|fixed|changed|breaking|compat|security)\]\s*(.+)$",
    re.IGNORECASE,
)
CARD_PATH_RE = re.compile(r"^[A-Za-z0-9._-]+(?:/[A-Za-z0-9._-]+)*$")
ALLOWED_CATEGORIES = {"photo", "video", "focus", "display", "audio", "system", "assist", "tools"}
ALLOWED_EXT_CONTROLS = {"toggle", "status"}
ALLOWED_NATIVE_CONTROLS = {"toggle", "choice", "list", "radio", "subpage", "action", "status"}
LIFECYCLE_TRIGGERS = {
    "pixel_shift": "native_menu",
    "debug_bridge": "dev_usb",
    **dict.fromkeys((
        "photo_look", "photo_tools", "photo_enhance", "raw_precapture",
        "video_color_lut", "vidrate", "recfx", "gyro_sidecar", "opengate", "desqueeze",
        "nraw_tier", "r3d_ne", "nlog_nr", "vorient", "compose", "af_overlay",
        "guide", "shutter", "facereg", "ai_model_switch",
    ), "scene"),
}
RESERVED_NAMES = {
    "con", "prn", "aux", "nul",
    *(f"com{i}" for i in range(1, 10)),
    *(f"lpt{i}" for i in range(1, 10)),
}
PRERELEASE_RANK = {"alpha": 0, "beta": 1, "rc": 2}


def load_json(path: Path) -> dict:
    try:
        obj = json.loads(path.read_text(encoding="utf-8"))
        if not isinstance(obj, dict):
            raise SystemExit(f"build: {path} must be a JSON object")
        return obj
    except (OSError, UnicodeError, json.JSONDecodeError) as exc:
        raise SystemExit(f"build: cannot parse {path}: {exc}") from exc


def write_json(path: Path, payload: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )


def version_sort_key(ver: str) -> tuple[int, int, int, int, int, int]:
    m = VERSION_RE.fullmatch(ver)
    if not m:
        raise SystemExit(f"build: invalid semver version {ver!r}")
    major, minor, patch = int(m.group(1)), int(m.group(2)), int(m.group(3))
    pre_label, pre_num = m.group(4), m.group(5)
    if pre_label is None:
        return (major, minor, patch, 1, 0, 0)
    return (major, minor, patch, 0, PRERELEASE_RANK[pre_label], int(pre_num))


def is_prerelease(ver: str) -> bool:
    m = VERSION_RE.fullmatch(ver)
    return bool(m and m.group(4) is not None)


def validate_min_port_version(pid: str, mpv: object, label: str = "min_port_version") -> str:
    if (
        not isinstance(mpv, str)
        or not MIN_PORT_VERSION_RE.fullmatch(mpv.strip())
        or re.fullmatch(r"[vV]?0\.0\.0", mpv.strip())
    ):
        raise SystemExit(
            f"build: {pid} invalid {label}={mpv!r} (expected SemVer e.g. 'v0.4.0-alpha.4')"
        )
    return mpv.strip()


def validate_nonempty_line(pid: str, value: object, field: str, max_len: int) -> None:
    if (
        not isinstance(value, str)
        or not value.strip()
        or re.search(r"[\x00-\x1f]", value)
        or len(value) > max_len
    ):
        raise SystemExit(
            f"build: {pid} {field} must be a single nonempty line (<= {max_len} chars)"
        )


def resolve_plugin_relpath(plugin_dir: Path, rel: str, label: str) -> Path:
    if not isinstance(rel, str) or not rel or PureWindowsPath(rel).anchor or "\0" in rel:
        raise SystemExit(f"build: invalid {label} path {rel!r} in {plugin_dir.name}")
    parts = PureWindowsPath(rel).parts
    if ".." in parts:
        raise SystemExit(f"build: {label} path escapes plugin dir: {rel!r}")
    root = plugin_dir.resolve()
    resolved = (root / rel).resolve()
    if resolved != root and root not in resolved.parents:
        raise SystemExit(f"build: {label} path resolves outside plugin dir: {rel!r}")
    return resolved


# Temporarily exempted while paused C40 work is in progress.
EXTENSIONS_SWITCH_EXEMPT = {"burst_c40"}

# Legacy m6ga.plugin/v1 entries already on main before card_stem became mandatory.
LEGACY_V1_CARD_STEM_FALLBACK = {
    "grid_unlock": "gridunlk",
    "lang_switch": "langsw",
}


def resolve_card_stem(manifest: dict) -> str:
    pid = manifest["id"]
    if "card_stem" in manifest:
        return manifest["card_stem"]
    if manifest.get("schema") == PLUGIN_SCHEMA and pid in LEGACY_V1_CARD_STEM_FALLBACK:
        return LEGACY_V1_CARD_STEM_FALLBACK[pid]
    return pid


def validate_menus(pid: str, menus: object) -> None:
    """Enforce AGENTS.md §0: extensions_switch required and allows only toggle/status controls."""
    if not isinstance(menus, dict):
        raise SystemExit(f"build: {pid} menus must be an object")
    if "extensions_switch" not in menus or "native_menus" not in menus:
        raise SystemExit(
            f"build: {pid} menus must declare both 'extensions_switch' and 'native_menus'"
        )
    ext = menus["extensions_switch"]
    if ext is None:
        if pid not in EXTENSIONS_SWITCH_EXEMPT:
            raise SystemExit(
                f"build: {pid} menus.extensions_switch is required (cannot be null)"
            )
    else:
        if not isinstance(ext, dict):
            raise SystemExit(f"build: {pid} menus.extensions_switch must be an object or null")
        for req in ("path_zh", "path_en", "control"):
            if req not in ext:
                raise SystemExit(f"build: {pid} menus.extensions_switch lacks '{req}'")
        validate_nonempty_line(pid, ext["path_zh"], "menus.extensions_switch.path_zh", 120)
        validate_nonempty_line(pid, ext["path_en"], "menus.extensions_switch.path_en", 120)
        ctrl = ext["control"]
        if ctrl not in ALLOWED_EXT_CONTROLS:
            raise SystemExit(
                f"build: {pid} menus.extensions_switch.control={ctrl!r} violates AGENTS.md §0 "
                f"(allowed: {sorted(ALLOWED_EXT_CONTROLS)}; put selection items in menus.native_menus)"
            )
        if "place" in ext:
            place = ext["place"]
            if not isinstance(place, str) or not re.fullmatch(r"cat_[a-z0-9_]+", place):
                raise SystemExit(
                    f"build: {pid} menus.extensions_switch.place={place!r} must match ^cat_[a-z0-9_]+$"
                )
    native = menus["native_menus"]
    if not isinstance(native, list):
        raise SystemExit(f"build: {pid} menus.native_menus must be a list")
    for idx, item in enumerate(native):
        if not isinstance(item, dict):
            raise SystemExit(f"build: {pid} menus.native_menus[{idx}] must be an object")
        for req in ("place", "path_zh", "path_en", "control"):
            if req not in item:
                raise SystemExit(f"build: {pid} menus.native_menus[{idx}] lacks '{req}'")
        place = item["place"]
        if not isinstance(place, str) or not place.strip() or place.startswith("cat_"):
            raise SystemExit(
                f"build: {pid} menus.native_menus[{idx}].place={place!r} cannot be a cat_* extensions slot"
            )
        validate_nonempty_line(pid, item["path_zh"], f"menus.native_menus[{idx}].path_zh", 120)
        validate_nonempty_line(pid, item["path_en"], f"menus.native_menus[{idx}].path_en", 120)
        if item["control"] not in ALLOWED_NATIVE_CONTROLS:
            raise SystemExit(
                f"build: {pid} menus.native_menus[{idx}].control={item['control']!r} invalid"
            )
        for opt in ("i_menu_path_zh", "i_menu_path_en"):
            if opt in item and item[opt] is not None:
                validate_nonempty_line(pid, item[opt], f"menus.native_menus[{idx}].{opt}", 120)


def validate_assets(plugin_dir: Path, pid: str, assets: object) -> None:
    if not isinstance(assets, list):
        raise SystemExit(f"build: {pid} assets must be a list")
    for idx, item in enumerate(assets):
        if not isinstance(item, dict):
            raise SystemExit(f"build: {pid} assets[{idx}] must be an object")
        for req in ("source", "card_path", "required"):
            if req not in item:
                raise SystemExit(f"build: {pid} assets[{idx}] lacks '{req}'")
        src = resolve_plugin_relpath(plugin_dir, item["source"], f"assets[{idx}].source")
        if not src.is_file():
            raise SystemExit(f"build: {pid} assets[{idx}].source not found: {item['source']}")
        card_path = item["card_path"]
        if (
            not isinstance(card_path, str)
            or not CARD_PATH_RE.fullmatch(card_path)
            or ".." in card_path.split("/")
        ):
            raise SystemExit(f"build: {pid} assets[{idx}].card_path invalid: {card_path!r}")
        if not isinstance(item["required"], bool):
            raise SystemExit(f"build: {pid} assets[{idx}].required must be boolean")
        if "description_zh" in item and not isinstance(item["description_zh"], str):
            raise SystemExit(f"build: {pid} assets[{idx}].description_zh must be string")


def validate_compat(pid: str, compat: object, *, allow_unverified: bool = False) -> str:
    if not isinstance(compat, dict):
        raise SystemExit(f"build: {pid} compat must be an object")
    for req in ("camera_models", "firmware", "min_port_version", "verified_hardware"):
        if req not in compat:
            raise SystemExit(f"build: {pid} compat lacks '{req}'")
    for field in ("camera_models", "firmware"):
        vals = compat[field]
        if (
            not isinstance(vals, list)
            or not vals
            or any(not isinstance(v, str) or not v.strip() for v in vals)
        ):
            raise SystemExit(f"build: {pid} compat.{field} must be a non-empty list of strings")
    mpv = validate_min_port_version(pid, compat["min_port_version"], "compat.min_port_version")
    verified = compat["verified_hardware"]
    if not isinstance(verified, list):
        raise SystemExit(f"build: {pid} compat.verified_hardware must be a list")
    for idx, entry in enumerate(verified):
        if not isinstance(entry, dict):
            raise SystemExit(f"build: {pid} compat.verified_hardware[{idx}] must be an object")
        for req in ("model", "firmware", "port_version", "date"):
            if req not in entry or not isinstance(entry[req], str) or not entry[req].strip():
                raise SystemExit(
                    f"build: {pid} compat.verified_hardware[{idx}].{req} must be a nonempty string"
                )
        try:
            date.fromisoformat(entry["date"])
        except ValueError as exc:
            raise SystemExit(
                f"build: {pid} compat.verified_hardware[{idx}].date invalid: {entry['date']!r}"
            ) from exc
    if not verified and not allow_unverified:
        raise SystemExit(
            f"build: {pid} compat.verified_hardware must be non-empty (main accepts verified releases only)"
        )
    return mpv


def validate_manifest(plugin_dir: Path, *, allow_prerelease: bool = False) -> dict:
    manifest_path = plugin_dir / "plugin.json"
    if not manifest_path.is_file():
        raise SystemExit(f"build: missing {manifest_path}")
    manifest = load_json(manifest_path)
    for field in REQUIRED_MANIFEST_FIELDS:
        if field not in manifest:
            raise SystemExit(f"build: {manifest_path} lacks field '{field}'")
    schema = manifest["schema"]
    if schema not in SUPPORTED_PLUGIN_SCHEMAS:
        raise SystemExit(
            f"build: unsupported schema {schema!r}, want one of {SUPPORTED_PLUGIN_SCHEMAS}"
        )
    pid = manifest["id"]
    if not isinstance(pid, str) or not PLUGIN_ID_RE.fullmatch(pid) or pid in RESERVED_NAMES:
        raise SystemExit(f"build: invalid plugin id {pid!r}")
    if "lifecycle" in manifest:
        trigger = LIFECYCLE_TRIGGERS.get(pid)
        if not trigger or manifest["lifecycle"] != {"mode": "on_demand", "triggers": [trigger]}:
            raise SystemExit(f"build: invalid lifecycle for {pid}")
    if (
        len(pid) > 8
        and "card_stem" not in manifest
        and not (schema == PLUGIN_SCHEMA and pid in LEGACY_V1_CARD_STEM_FALLBACK)
    ):
        raise SystemExit(f"build: {pid} needs a FAT32 card_stem")
    if "card_stem" in manifest:
        stem = manifest["card_stem"]
        if (
            not isinstance(stem, str)
            or not re.fullmatch(r"[a-z0-9][a-z0-9_-]{0,7}", stem)
            or stem in RESERVED_NAMES
        ):
            raise SystemExit(f"build: {pid} invalid FAT32 card_stem")
    if pid != plugin_dir.name:
        raise SystemExit(f"build: manifest id {pid!r} != directory {plugin_dir.name!r}")
    if not isinstance(manifest["version"], str) or not VERSION_RE.fullmatch(manifest["version"]):
        raise SystemExit(f"build: {pid} invalid version {manifest['version']!r}")
    for field in ("required", "optional"):
        if not isinstance(manifest[field], str) or not re.fullmatch(r"0[xX][0-9a-fA-F]{1,8}", manifest[field]):
            raise SystemExit(f"build: {pid} invalid capability mask {field}")
    for field in ("sources", "includes", "requires", "provides", "conflicts"):
        items = manifest.get(field, [])
        if not isinstance(items, list) or any(not isinstance(v, str) or not v.strip() for v in items):
            raise SystemExit(f"build: {pid} {field} must be a list of nonempty strings")
    for field in ("simd", "always_keep"):
        if field in manifest and not isinstance(manifest[field], bool):
            raise SystemExit(f"build: {pid} {field} must be boolean")
    if "switch" in manifest:
        switch = manifest["switch"]
        if not isinstance(switch, dict) or switch.get("default") is not False:
            raise SystemExit(f"build: {pid} switch.default must be false")
    if "menu" in manifest:
        for name in ("help_zh", "help_en"):
            help_text = manifest["menu"].get(name) if isinstance(manifest["menu"], dict) else None
            if (
                not isinstance(help_text, str)
                or not help_text.strip()
                or re.search(r"[\x00-\x1f\ud800-\udfff]", help_text)
                or len(help_text.encode("utf-16-le")) > 60
            ):
                raise SystemExit(f"build: {pid} menu.{name} must be 1..30 UTF-16 units on one line")
    if manifest["kind"] != "portable" or manifest["target"] != "portable":
        raise SystemExit(f"build: {pid} must declare kind='portable' and target='portable'")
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
    top_mpv = None
    if "min_port_version" in manifest:
        top_mpv = validate_min_port_version(pid, manifest["min_port_version"])
    if "menus" in manifest:
        validate_menus(pid, manifest["menus"])
    if "assets" in manifest:
        validate_assets(plugin_dir, pid, manifest["assets"])
    if schema == PLUGIN_SCHEMA_V2:
        for field in REQUIRED_V2_FIELDS:
            if field not in manifest:
                raise SystemExit(f"build: {pid} ({PLUGIN_SCHEMA_V2}) lacks required field '{field}'")
        if is_prerelease(manifest["version"]) and not allow_prerelease:
            raise SystemExit(
                f"build: {pid} ({PLUGIN_SCHEMA_V2}) cannot use prerelease version {manifest['version']!r} on main"
            )
        validate_nonempty_line(pid, manifest["name_zh"], "name_zh", 24)
        validate_nonempty_line(pid, manifest["name_en"], "name_en", 40)
        validate_nonempty_line(pid, manifest["description_zh"], "description_zh", 160)
        validate_nonempty_line(pid, manifest["description_en"], "description_en", 240)
        if manifest["category"] not in ALLOWED_CATEGORIES:
            raise SystemExit(
                f"build: {pid} invalid category={manifest['category']!r} "
                f"(expected one of {sorted(ALLOWED_CATEGORIES)})"
            )
        compat_mpv = validate_compat(pid, manifest["compat"], allow_unverified=allow_prerelease)
        if top_mpv is not None and top_mpv != compat_mpv:
            raise SystemExit(
                f"build: {pid} min_port_version={top_mpv!r} != compat.min_port_version={compat_mpv!r}"
            )
    return manifest


def parse_changelog(
    readme_path: Path,
    pid: str,
    expected_version: str,
    *,
    allow_legacy_v1: bool = False,
) -> dict:
    """Parse '## 更新日志' from README.md into m6ga.changelog/v1 format."""
    text = readme_path.read_text(encoding="utf-8")
    if "## 更新日志" not in text:
        raise SystemExit(f"build: {readme_path} missing required heading '## 更新日志'")
    section = text.split("## 更新日志", 1)[1].split("\n## ", 1)[0]
    versions: list[dict] = []
    current: dict | None = None
    in_unreleased = False
    seen: set[str] = set()
    has_subheadings = False
    legacy_changes: list[dict] = []

    for raw_line in section.splitlines():
        line = raw_line.strip()
        if line.startswith("### "):
            has_subheadings = True
            if UNRELEASED_HEADING_RE.fullmatch(line):
                in_unreleased = True
                current = None
                continue
            m = CHANGELOG_HEADING_RE.fullmatch(line)
            if not m:
                raise SystemExit(
                    f"build: {readme_path} invalid changelog heading {line!r} "
                    "(expected '### vX.Y.Z (YYYY-MM-DD)')"
                )
            ver, dt = m.group(1), m.group(2)
            try:
                date.fromisoformat(dt)
            except ValueError as exc:
                raise SystemExit(f"build: {readme_path} invalid changelog date {dt!r}") from exc
            if ver in seen:
                raise SystemExit(f"build: {readme_path} duplicate changelog version {ver!r}")
            seen.add(ver)
            in_unreleased = False
            current = {
                "version": ver,
                "date": dt,
                "prerelease": is_prerelease(ver),
                "tag": f"{pid}@v{ver}",
                "changes": [],
            }
            versions.append(current)
            continue
        if in_unreleased:
            continue
        if line.startswith(("- ", "* ")):
            body = line[2:].strip()
            if not body:
                continue
            tm = CHANGE_TAG_RE.fullmatch(body)
            item = (
                {"type": tm.group(1).lower(), "text": tm.group(2).strip()}
                if tm
                else {"type": "other", "text": body}
            )
            if current is None:
                legacy_changes.append(item)
            else:
                current["changes"].append(item)

    if not versions:
        if allow_legacy_v1 and not has_subheadings and legacy_changes:
            versions.append({
                "version": expected_version,
                "date": None,
                "prerelease": is_prerelease(expected_version),
                "tag": f"{pid}@v{expected_version}",
                "changes": legacy_changes,
            })
        else:
            raise SystemExit(
                f"build: {readme_path} must contain at least one formal version heading "
                "('### vX.Y.Z (YYYY-MM-DD)') under '## 更新日志'"
            )
    for prev, curr in zip(versions, versions[1:]):
        if version_sort_key(prev["version"]) <= version_sort_key(curr["version"]):
            raise SystemExit(
                f"build: {readme_path} changelog versions must be strictly descending: "
                f"{prev['version']} before {curr['version']}"
            )
    if versions[0]["version"] != expected_version:
        raise SystemExit(
            f"build: {readme_path} latest changelog version {versions[0]['version']!r} "
            f"!= plugin.json version {expected_version!r}"
        )
    return {
        "schema": CHANGELOG_SCHEMA,
        "id": pid,
        "latest_version": versions[0]["version"],
        "source": f"plugins/{pid}/README.md",
        "versions": versions,
    }


def validate_readme(plugin_dir: Path, manifest: dict) -> dict:
    readme_path = plugin_dir / "README.md"
    if not readme_path.is_file():
        raise SystemExit(f"build: missing {readme_path}")
    if any(p != readme_path for p in plugin_dir.rglob("*.[mM][dD]")):
        raise SystemExit(f"build: {plugin_dir.name} must have only one README.md")
    text = readme_path.read_text(encoding="utf-8")
    headings = {line.strip() for line in text.splitlines() if line.startswith("## ")}
    for heading in REQUIRED_README_HEADINGS:
        if heading not in headings:
            raise SystemExit(f"build: {readme_path} missing required heading '{heading}'")
    owners = text.split("## 维护者", 1)[1].split("\n## ", 1)[0]
    for handle in manifest["maintainers"]:
        if not re.search(r"(?<![\w-])" + re.escape(handle) + r"(?![a-zA-Z0-9-])", owners):
            raise SystemExit(f"build: {readme_path} must mention maintainer '{handle}'")
    return parse_changelog(
        readme_path,
        manifest["id"],
        manifest["version"],
        allow_legacy_v1=(manifest["schema"] == PLUGIN_SCHEMA),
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
        return "PR touches files outside plugins/<id>/: " + ", ".join(outside)
    if len(touched_plugins) > 1:
        return "PR touches multiple plugin directories: " + ", ".join(sorted(touched_plugins))
    return None


def discover_plugin_dirs(plugins_root: Path) -> list[Path]:
    if not plugins_root.is_dir():
        return []
    return sorted(
        p for p in plugins_root.iterdir()
        if p.is_dir() and not p.name.startswith(".")
    )


def sha256_and_size(path: Path) -> tuple[str, int]:
    digest = hashlib.sha256()
    size = 0
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            digest.update(chunk)
            size += len(chunk)
    return digest.hexdigest(), size


def infer_menus_from_v1(manifest: dict) -> dict:
    menu = manifest.get("menu") if isinstance(manifest.get("menu"), dict) else {}
    place = str(menu.get("place", ""))
    title_zh = str(menu.get("title_zh") or manifest.get("switch", {}).get("name_zh") or manifest["id"])
    title_en = str(menu.get("title_en") or manifest["id"])
    if place.startswith("native_"):
        return {
            "extensions_switch": None,
            "native_menus": [
                {
                    "place": place,
                    "path_zh": title_zh,
                    "path_en": title_en,
                    "i_menu_path_zh": None,
                    "i_menu_path_en": None,
                    "control": "toggle",
                }
            ],
        }
    if place.startswith("cat_"):
        return {
            "extensions_switch": {
                "place": place,
                "path_zh": f"设定 › 扩展功能 › {title_zh}",
                "path_en": f"Setup > Extensions > {title_en}",
                "control": "toggle",
            },
            "native_menus": [],
        }
    return {"extensions_switch": None, "native_menus": []}


def build_release_pointer(
    plugin_dir: Path,
    manifest: dict,
    changelog: dict,
    *,
    tag: str | None = None,
    artifact_path: Path | None = None,
    release_url_base: str | None = None,
    changelog_url_base: str | None = None,
    icon_url_base: str | None = None,
    yanked: bool = False,
    yanked_reason: str | None = None,
) -> dict:
    pid = manifest["id"]
    stem = resolve_card_stem(manifest)
    card_file = f"{stem}.wlm"
    ver = manifest["version"]
    resolved_tag = tag or f"{pid}@v{ver}"
    latest = changelog["versions"][0]

    size_bytes: int | None = None
    sha256: str | None = None
    if artifact_path is not None:
        if not artifact_path.is_file():
            raise SystemExit(f"build: artifact not found: {artifact_path}")
        sha256, size_bytes = sha256_and_size(artifact_path)

    download_url: str | None = None
    if release_url_base:
        download_url = f"{release_url_base.rstrip('/')}/{resolved_tag}/{card_file}"
    changelog_url: str | None = None
    if changelog_url_base:
        changelog_url = f"{changelog_url_base.rstrip('/')}/{pid}.json"

    assets_out = []
    for asset in manifest.get("assets", []):
        src = resolve_plugin_relpath(plugin_dir, asset["source"], "asset")
        a_sha: str | None = None
        a_size: int | None = None
        if src.is_file() and artifact_path is not None:
            a_sha, a_size = sha256_and_size(src)
        a_url: str | None = None
        if release_url_base:
            a_url = f"{release_url_base.rstrip('/')}/{resolved_tag}/{Path(asset['card_path']).name}"
        a_entry = {
            "source": asset["source"],
            "card_path": asset["card_path"],
            "required": asset["required"],
            "size_bytes": a_size,
            "sha256": a_sha,
            "download_url": a_url,
        }
        if "description_zh" in asset:
            a_entry["description_zh"] = asset["description_zh"]
        assets_out.append(a_entry)

    pointer = {
        "version": ver,
        "tag": resolved_tag,
        "date": latest["date"],
        "card_file": card_file,
        "card_path": f"FENESTRA/PLUGINS/{card_file}",
        "size_bytes": size_bytes,
        "sha256": sha256,
        "download_url": download_url,
        "changelog_url": changelog_url,
        "assets": assets_out,
        "latest_notes": latest["changes"],
        "yanked": yanked,
    }
    if yanked_reason:
        pointer["yanked_reason"] = yanked_reason
    return pointer


def build_catalog_entry(
    plugin_dir: Path,
    manifest: dict,
    changelog: dict,
    *,
    channel: str = "stable",
    tag: str | None = None,
    artifact_path: Path | None = None,
    package_path: Path | None = None,
    release_url_base: str | None = None,
    changelog_url_base: str | None = None,
    icon_url_base: str | None = None,
    yanked: bool = False,
    yanked_reason: str | None = None,
) -> dict:
    if channel not in ("stable", "beta"):
        raise SystemExit(f"build: invalid channel {channel!r} (expected 'stable' or 'beta')")
    pid = manifest["id"]
    switch = manifest.get("switch") if isinstance(manifest.get("switch"), dict) else {}
    menu = manifest.get("menu") if isinstance(manifest.get("menu"), dict) else {}

    if manifest["schema"] == PLUGIN_SCHEMA_V2:
        name_zh = manifest["name_zh"]
        name_en = manifest["name_en"]
        desc_zh = manifest["description_zh"]
        desc_en = manifest["description_en"]
        category = manifest["category"]
        menus = manifest["menus"]
        compat = manifest["compat"]
        min_port = compat["min_port_version"]
    else:
        name_zh = str(manifest.get("name_zh") or switch.get("name_zh") or menu.get("title_zh") or pid)
        name_en = str(manifest.get("name_en") or menu.get("title_en") or pid)
        desc_zh = str(manifest.get("description_zh") or switch.get("description") or menu.get("help_zh") or name_zh)
        desc_en = str(manifest.get("description_en") or menu.get("help_en") or name_en)
        raw_group = str(manifest.get("category") or switch.get("group") or "")
        category = raw_group if raw_group in ALLOWED_CATEGORIES else "tools"
        menus = manifest.get("menus") or infer_menus_from_v1(manifest)
        compat = manifest.get("compat")
        min_port = manifest.get("min_port_version")

    release = build_release_pointer(
        plugin_dir,
        manifest,
        changelog,
        tag=tag,
        artifact_path=artifact_path,
        release_url_base=release_url_base,
        changelog_url_base=changelog_url_base,
        icon_url_base=icon_url_base,
        yanked=yanked,
        yanked_reason=yanked_reason,
    )

    package_url: str | None = None
    package_sha256: str | None = None
    package_size_bytes: int | None = None
    if package_path is not None:
        if not package_path.is_file():
            raise SystemExit(f"build: package not found: {package_path}")
        package_sha256, package_size_bytes = sha256_and_size(package_path)
        if release_url_base:
            package_url = f"{release_url_base.rstrip('/')}/{release['tag']}/{package_path.name}"

    entry = {
        "id": pid,
        "manifest_schema": manifest["schema"],
        "channel": channel,
        "version": release["version"],
        "tag": release["tag"],
        "date": release["date"],
        "card_file": release["card_file"],
        "card_path": release["card_path"],
        "name_zh": name_zh,
        "name_en": name_en,
        "description_zh": desc_zh,
        "description_en": desc_en,
        "category": category,
        "maintainers": manifest["maintainers"],
        "required_sdk_services": manifest.get("requires", []),
        "conflicts": manifest.get("conflicts", []),
        "min_port_version": min_port,
        "default_state": "enabled" if switch.get("default") else "disabled",
        "source_dir": f"plugins/{pid}",
        "compat": compat,
        "menus": menus,
        "size_bytes": release["size_bytes"],
        "sha256": release["sha256"],
        "download_url": release["download_url"],
        "changelog_url": release["changelog_url"],
        "assets": release["assets"],
        "latest_notes": release["latest_notes"],
        "yanked": release["yanked"],
    }
    if package_path is not None:
        entry["package_url"] = package_url
        entry["package_sha256"] = package_sha256
        entry["package_size_bytes"] = package_size_bytes
    icon_file = plugin_dir / "icon.svg"
    if icon_file.is_file():
        entry["icon_path"] = f"plugins/{pid}/icon.svg"
        entry["icon_url"] = f"{icon_url_base.rstrip('/')}/{pid}/icon.svg" if icon_url_base else None
    if "yanked_reason" in release:
        entry["yanked_reason"] = release["yanked_reason"]
    return entry


def generate_changelogs(
    plugins_root: Path,
    out_dir: Path,
    plugin_ids: list[str] | None = None,
    *,
    allow_prerelease: bool = False,
) -> list[dict]:
    if plugin_ids:
        dirs = [plugins_root / pid for pid in plugin_ids]
    else:
        dirs = discover_plugin_dirs(plugins_root)
    results = []
    out_dir.mkdir(parents=True, exist_ok=True)
    for plugin_dir in dirs:
        manifest = validate_manifest(plugin_dir, allow_prerelease=allow_prerelease)
        changelog = validate_readme(plugin_dir, manifest)
        write_json(out_dir / f"{manifest['id']}.json", changelog)
        results.append(changelog)
    return results


def _merge_plugins_index(base_release_path: Path | None, existing_path: Path) -> tuple[dict[str, dict], dict | None]:
    by_id: dict[str, dict] = {}
    bundle: dict | None = None
    for src_path in (base_release_path, existing_path):
        if src_path is None or not src_path.is_file():
            continue
        data = load_json(src_path)
        plugins_list = data.get("plugins", [])
        if not isinstance(plugins_list, list):
            raise SystemExit(f"build: invalid plugins array in {src_path}")
        for entry in plugins_list:
            if isinstance(entry, dict) and "id" in entry:
                by_id[entry["id"]] = entry
        if src_path == existing_path and "bundle" in data:
            if data["bundle"] is None or isinstance(data["bundle"], dict):
                bundle = data["bundle"]
    return by_id, bundle


def generate_release_json(
    plugins_root: Path,
    out_path: Path,
    *,
    channel: str = "stable",
    bundle: dict | None = None,
    release_url_base: str | None = None,
    changelog_url_base: str | None = None,
    icon_url_base: str | None = None,
    updated_at: str | None = None,
) -> dict:
    if channel not in ("stable", "beta"):
        raise SystemExit(f"build: invalid channel {channel!r} (expected 'stable' or 'beta')")
    allow_pre = channel == "beta"
    entries = []
    stems = set()
    for plugin_dir in discover_plugin_dirs(plugins_root):
        manifest = validate_manifest(plugin_dir, allow_prerelease=allow_pre)
        changelog = validate_readme(plugin_dir, manifest)
        stem = resolve_card_stem(manifest)
        if stem in stems:
            raise SystemExit(f"build: duplicate card filename {stem}.wlm")
        stems.add(stem)
        entries.append(
            build_catalog_entry(
                plugin_dir,
                manifest,
                changelog,
                channel=channel,
                release_url_base=release_url_base,
                changelog_url_base=changelog_url_base,
                icon_url_base=icon_url_base,
            )
        )
    payload = {
        "schema": RELEASE_SCHEMA,
        "channel": channel,
        "generated_by": "scripts/build_plugin.py --gen-release",
        "updated_at": updated_at,
        "bundle": bundle,
        "plugins": entries,
    }
    write_json(out_path, payload)
    return payload


def update_release_json(
    existing_path: Path,
    out_path: Path,
    plugin_dir: Path,
    *,
    channel: str = "stable",
    base_release_path: Path | None = None,
    tag: str | None = None,
    artifact_path: Path | None = None,
    package_path: Path | None = None,
    release_url_base: str | None = None,
    changelog_url_base: str | None = None,
    icon_url_base: str | None = None,
    yanked: bool = False,
    yanked_reason: str | None = None,
) -> dict:
    """Incrementally replace only one plugin's entry in release.json / release-beta.json."""
    if channel not in ("stable", "beta"):
        raise SystemExit(f"build: invalid channel {channel!r} (expected 'stable' or 'beta')")
    by_id, existing_bundle = _merge_plugins_index(base_release_path, existing_path)
    manifest = validate_manifest(plugin_dir, allow_prerelease=(channel == "beta"))
    changelog = validate_readme(plugin_dir, manifest)
    pid = manifest["id"]
    stem = resolve_card_stem(manifest)

    for other_id, entry in by_id.items():
        if other_id != pid and entry.get("card_file") == f"{stem}.wlm":
            raise SystemExit(f"build: duplicate card filename {stem}.wlm")

    by_id[pid] = build_catalog_entry(
        plugin_dir,
        manifest,
        changelog,
        channel=channel,
        tag=tag,
        artifact_path=artifact_path,
        package_path=package_path,
        release_url_base=release_url_base,
        changelog_url_base=changelog_url_base,
        icon_url_base=icon_url_base,
        yanked=yanked,
        yanked_reason=yanked_reason,
    )

    payload = {
        "schema": RELEASE_SCHEMA,
        "channel": channel,
        "generated_by": "scripts/build_plugin.py --update-release",
        "updated_at": datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "bundle": existing_bundle,
        "plugins": [by_id[k] for k in sorted(by_id)],
    }
    write_json(out_path, payload)
    return payload


def _validate_bundle_tag(tag: str, channel: str) -> None:
    if not isinstance(tag, str) or not tag.strip() or ".." in tag:
        raise SystemExit(f"build: invalid bundle tag {tag!r}")
    if not re.fullmatch(r"[A-Za-z0-9._-]+", tag):
        raise SystemExit(f"build: bundle tag contains invalid characters: {tag!r}")
    if channel == "stable" and "-" in tag:
        raise SystemExit(f"build: stable bundle tag {tag!r} must not contain '-'")
    if channel == "beta" and "-" not in tag:
        raise SystemExit(f"build: beta bundle tag {tag!r} must contain a prerelease suffix (e.g. -beta.1)")


def update_bundle_release_json(
    existing_path: Path,
    out_path: Path,
    *,
    tag: str,
    bundle_artifact: Path,
    plugin_ids: list[str],
    channel: str = "stable",
    release_url_base: str | None = None,
    includes_bootpkg: bool = False,
    min_port_version: str | None = None,
    base_release_path: Path | None = None,
) -> dict:
    """Update the top-level bundle pointer in release.json / release-beta.json while preserving plugins[]."""
    if channel not in ("stable", "beta"):
        raise SystemExit(f"build: invalid channel {channel!r} (expected 'stable' or 'beta')")
    _validate_bundle_tag(tag, channel)
    if not bundle_artifact.is_file():
        raise SystemExit(f"build: bundle artifact not found: {bundle_artifact}")
    if not release_url_base:
        raise SystemExit("build: --update-bundle requires --release-url-base")
    mpv = validate_min_port_version("bundle", min_port_version) if min_port_version else None
    sha256, size_bytes = sha256_and_size(bundle_artifact)
    by_id, _ = _merge_plugins_index(base_release_path, existing_path)
    now = datetime.now(timezone.utc)
    bundle_obj = {
        "tag": tag,
        "stable": channel == "stable",
        "date": now.strftime("%Y-%m-%d"),
        "download_url": f"{release_url_base.rstrip('/')}/{tag}/{bundle_artifact.name}",
        "sha256": sha256,
        "size_bytes": size_bytes,
        "includes_bootpkg": bool(includes_bootpkg),
        "min_port_version": mpv,
        "plugin_ids": sorted(set(plugin_ids)),
    }
    payload = {
        "schema": RELEASE_SCHEMA,
        "channel": channel,
        "generated_by": "scripts/build_plugin.py --update-bundle",
        "updated_at": now.strftime("%Y-%m-%dT%H:%M:%SZ"),
        "bundle": bundle_obj,
        "plugins": [by_id[k] for k in sorted(by_id)],
    }
    write_json(out_path, payload)
    return payload


def _zip_write_deterministic(zf: zipfile.ZipFile, arcname: str, data: bytes) -> None:
    info = zipfile.ZipInfo(filename=arcname, date_time=(2026, 1, 1, 0, 0, 0))
    info.compress_type = zipfile.ZIP_DEFLATED
    info.external_attr = 0o644 << 16
    zf.writestr(info, data)


def pack_bundle_zip(
    out_zip: Path,
    manifests: dict[str, dict],
    *,
    bootpkg_path: Path | None = None,
    static_gates: bool = False,
) -> dict:
    """Create a deterministic unified bundle zip containing WLMs, declared assets, optional BOOTPKG.BIN, and SHA256SUMS.txt."""
    if not manifests:
        raise SystemExit("bundle: no plugins selected")
    entries: dict[str, bytes] = {}
    stems: set[str] = set()
    for pid in sorted(manifests):
        manifest = manifests[pid]
        stem = resolve_card_stem(manifest)
        if len(stem) > 8 or stem in stems:
            raise SystemExit(f"bundle: {pid} needs a unique 8.3 card_stem")
        stems.add(stem)
        src = ROOT / "build" / pid / f"{pid}.wlm"
        if not src.is_file():
            raise SystemExit(f"bundle: missing compiled module {src}")
        if static_gates:
            static_gate_manifest(src, manifest, stem)
        entries[f"FENESTRA/PLUGINS/{stem}.wlm"] = src.read_bytes()
        plugin_dir = ROOT / "plugins" / pid
        for asset in manifest.get("assets", []):
            card_path = asset["card_path"]
            if (
                not isinstance(card_path, str)
                or not CARD_PATH_RE.fullmatch(card_path)
                or ".." in card_path.split("/")
                or not card_path.startswith("FENESTRA/")
            ):
                raise SystemExit(f"bundle: {pid} invalid asset card_path {card_path!r}")
            asset_src = resolve_plugin_relpath(plugin_dir, asset["source"], "asset")
            if not asset_src.is_file():
                raise SystemExit(f"bundle: {pid} missing asset {asset['source']}")
            data = asset_src.read_bytes()
            if card_path in entries and entries[card_path] != data:
                raise SystemExit(f"bundle: conflicting asset card_path {card_path!r}")
            entries[card_path] = data
    if bootpkg_path is not None:
        if not bootpkg_path.is_file():
            raise SystemExit(f"bundle: BOOTPKG.BIN not found: {bootpkg_path}")
        entries["FENESTRA/BOOTPKG.BIN"] = bootpkg_path.read_bytes()

    sums_lines = [
        f"{hashlib.sha256(entries[path]).hexdigest()}  {path}"
        for path in sorted(entries)
    ]
    sums_bytes = ("\n".join(sums_lines) + "\n").encode("utf-8")

    out_zip.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(out_zip, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        for path in sorted(entries):
            _zip_write_deterministic(zf, path, entries[path])
        _zip_write_deterministic(zf, "SHA256SUMS.txt", sums_bytes)

    z_sha, z_size = sha256_and_size(out_zip)
    outer_sums_lines = sums_lines + [f"{z_sha}  {out_zip.name}"]
    (out_zip.parent / "SHA256SUMS.txt").write_text(
        "\n".join(outer_sums_lines) + "\n",
        encoding="utf-8",
        newline="\n",
    )
    return {
        "path": str(out_zip),
        "sha256": z_sha,
        "size_bytes": z_size,
        "includes_bootpkg": bootpkg_path is not None,
        "plugin_ids": sorted(manifests),
    }


def plugin_info(plugin_dir: Path, *, channel: str = "stable", tag: str | None = None) -> dict:
    if channel not in ("stable", "beta"):
        raise SystemExit(f"build: invalid channel {channel!r} (expected 'stable' or 'beta')")
    manifest = validate_manifest(plugin_dir, allow_prerelease=(channel == "beta"))
    changelog = validate_readme(plugin_dir, manifest)
    pid = manifest["id"]
    stem = resolve_card_stem(manifest)
    min_port = (
        manifest["compat"]["min_port_version"]
        if manifest["schema"] == PLUGIN_SCHEMA_V2
        else manifest.get("min_port_version")
    )
    return {
        "id": pid,
        "schema": manifest["schema"],
        "channel": channel,
        "version": manifest["version"],
        "tag": tag or f"{pid}@v{manifest['version']}",
        "card_stem": stem,
        "card_file": f"{stem}.wlm",
        "min_port_version": min_port,
        "date": changelog["versions"][0]["date"],
        "assets": manifest.get("assets", []),
    }


def validate_sdk_dir() -> Path:
    raw = os.environ.get("FENESTRA_SDK_DIR")
    if not raw:
        raise SystemExit("build: --compile requires FENESTRA_SDK_DIR")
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
        raise SystemExit(f"build: {sdk_dir} has headers but no fenestra.py")
    return sdk_dir


def add_menu_fields(path: Path, manifest: dict) -> None:
    built = load_json(path)
    for field in ("switch", "menu", "menus", "lifecycle", "always_keep", "min_port_version", "name_zh", "name_en", "category", "compat"):
        if manifest.get(field) is not None:
            built[field] = manifest[field]
    if "min_port_version" not in built and isinstance(manifest.get("compat"), dict):
        built["min_port_version"] = manifest["compat"]["min_port_version"]
    write_json(path, built)


def compile_plugin(sdk_dir: Path, plugin_dir: Path, manifest: dict) -> int:
    cmd = [
        sys.executable, "-B", str(sdk_dir / "fenestra.py"), "module",
        str(plugin_dir / manifest["entry"]),
        "--id", manifest["id"], "--version", manifest["version"],
        "--portable",
        "--required", manifest["required"],
        "--optional", manifest.get("optional", "0x0"),
        "--emit-manifest", "--overwrite",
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
    min_port = manifest.get("min_port_version") or (
        manifest["compat"]["min_port_version"] if isinstance(manifest.get("compat"), dict) else None
    )
    if min_port:
        cmd += ["--min-port-version", str(min_port).strip()]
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


def static_gate_manifest(src: Path, manifest: dict, stem: str) -> dict:
    path = src.with_suffix(".manifest.json")
    built = load_json(path)
    pid = manifest["id"]
    switch = manifest.get("switch")
    ext = manifest.get("menus", {}).get("extensions_switch")
    if (not isinstance(switch, dict) or switch.get("default") is not False or not switch.get("id")
            or not isinstance(ext, dict) or ext.get("control") != "toggle"):
        raise SystemExit(f"pack: {pid} needs a default-off extensions toggle")
    # The SDK records the long build name. Only the staged pair uses the FAT32 stem.
    if (built.get("package_id") != pid or built.get("file") != src.name or src.stem != pid
            or built.get("card_stem", stem) != stem or switch.get("card_stem", stem) != stem):
        raise SystemExit(f"pack: {path} does not match {pid} / {stem}.wlm")
    if built.get("target") != "portable" or built.get("portable") is not True or built.get("entry_abi") != 1:
        raise SystemExit(f"pack: {path} must describe portable EL0")
    for field in ("version", "feature_id", "switch", "menu", "menus", "lifecycle", "always_keep", "name_zh", "name_en"):
        if built.get(field) != manifest.get(field):
            raise SystemExit(f"pack: {path} has stale {field}, rebuild {pid}")
    if (built.get("sha256"), built.get("bytes")) != sha256_and_size(src):
        raise SystemExit(f"pack: {path} digest or size differs from {src.name}")
    return dict(built, card_stem=stem)


def stage_plugins(dest: Path, manifests: dict[str, dict], *, static_gates: bool = False) -> None:
    # FAT32 discovery rejects mangled long names. Only the staged copies use 8.3 names.
    files = {}
    for pid, manifest in manifests.items():
        stem = resolve_card_stem({**manifest, "id": pid})
        name = f"{stem}.wlm"
        if len(stem) > 8 or name in files:
            raise SystemExit(f"pack: {pid} needs a unique 8.3 card_stem")
        src = ROOT / "build" / pid / f"{pid}.wlm"
        if not src.is_file():
            raise SystemExit(f"pack: missing {src}")
        files[name] = src
        if static_gates:
            files[f"{stem}.manifest.json"] = static_gate_manifest(src, manifest, stem)
    if not files:
        raise SystemExit("pack: no plugins selected")
    target = dest / "PLUGINS"
    if target.resolve() != dest.resolve() / "PLUGINS":
        raise SystemExit("pack: PLUGINS must be a local directory")
    if any(p.name not in files for p in target.glob("*.[wW][lL][mM]")):
        raise SystemExit("pack: unrelated WLM files found, use a fresh PACK_DIR")
    if static_gates and any(p.name not in files for p in target.glob("*.manifest.json")):
        raise SystemExit("pack: unrelated manifests found, use a fresh PACK_DIR")
    copies = {target / name: src for name, src in files.items()}
    if "shutter" in manifests:
        copies[dest / "SHUTTER_SOUND" / "HAJIMI.WAV"] = ROOT / "plugins/shutter/assets/HAJIMI.WAV"
    for path, src in copies.items():
        if ((isinstance(src, Path) and not src.is_file()) or path.is_symlink()
                or path.parent.resolve() != dest.resolve() / path.parent.name):
            raise SystemExit(f"pack: invalid source or destination for {path.name}")
    for path, src in copies.items():
        path.parent.mkdir(parents=True, exist_ok=True)
        with NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
            staged = Path(tmp.name)
        try:
            if isinstance(src, dict):
                write_json(staged, src)
            else:
                shutil.copyfile(src, staged)
            staged.replace(path)
        finally:
            staged.unlink(missing_ok=True)
    print(f"pack: staged {len(manifests)} plugin(s) in {dest}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "plugin", nargs="*",
        help="plugin ids under plugins/ (default: all plugins)",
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
        help="regenerate release.json (m6ga.release/v2) from plugins/*/",
    )
    parser.add_argument(
        "--gen-changelogs", action="store_true",
        help="generate per-plugin changelogs/<id>.json from README.md",
    )
    parser.add_argument(
        "--changelogs-dir", type=Path, default=None,
        help="output directory for --gen-changelogs (default: <repo>/changelogs)",
    )
    parser.add_argument(
        "--update-release", type=Path, default=None,
        help="incrementally update one plugin entry in an existing release.json / release-beta.json",
    )
    parser.add_argument(
        "--update-bundle", type=Path, default=None,
        help="update the top-level bundle entry in an existing release.json / release-beta.json",
    )
    parser.add_argument(
        "--channel", choices=("stable", "beta"), default="stable",
        help="release channel for validation and catalog generation (default: stable)",
    )
    parser.add_argument(
        "--base-release", type=Path, default=None,
        help="fallback release.json merged underneath when updating release-beta.json",
    )
    parser.add_argument("--plugin-info", metavar="ID", default=None, help="print release metadata JSON for one plugin")
    parser.add_argument("--artifact", type=Path, default=None, help="built .wlm file for sha256/size_bytes")
    parser.add_argument("--package", type=Path, default=None, help="optional single-plugin .zip package")
    parser.add_argument("--tag", default=None, help="override release tag (default: <id>@v<version>)")
    parser.add_argument("--bundle-tag", default=None, help="release tag for --update-bundle (e.g. v0.5.0 or v0.5.0-beta.2)")
    parser.add_argument("--bundle-artifact", type=Path, default=None, help="bundle .zip path for --update-bundle")
    parser.add_argument("--includes-bootpkg", action="store_true", help="mark bundle as containing FENESTRA/BOOTPKG.BIN")
    parser.add_argument("--min-port-version", default=None, help="minimum Port version recorded for --update-bundle")
    parser.add_argument("--pack-bundle", type=Path, default=None, help="create unified bundle .zip from compiled plugins")
    parser.add_argument("--bootpkg", type=Path, default=None, help="optional BOOTPKG.BIN embedded into --pack-bundle")
    parser.add_argument("--release-url-base", default=None, help="base URL for release download links")
    parser.add_argument("--changelog-url-base", default=None, help="base URL for changelogs/<id>.json links")
    parser.add_argument("--icon-url-base", default=None, help="base URL for plugins/<id>/icon.svg links")
    parser.add_argument("--out", type=Path, default=None, help="output path for --gen-release, --update-release, or --update-bundle")
    parser.add_argument("--yank", action="store_true", help="mark the updated channel pointer as yanked")
    parser.add_argument("--yank-reason", default=None, help="reason for yanking a release pointer")
    parser.add_argument("--stage", type=Path, help="stage compiled files under a local FENESTRA directory")
    parser.add_argument("--static-gates", action="store_true",
                        help="with --stage or --pack-bundle, pair short-name WLMs with host manifests and omit burst_c40")
    args = parser.parse_args()
    if args.static_gates and not (args.stage or args.pack_bundle):
        parser.error("--static-gates requires --stage or --pack-bundle")
    if args.static_gates and len(set(args.plugin)) != len(args.plugin):
        parser.error("duplicate plugin id for --static-gates")

    allow_pre = args.channel == "beta"

    if args.check_pr is not None:
        out = subprocess.check_output(
            ["git", "diff", "--no-renames", "--name-only", "-z", f"{args.check_pr}...HEAD"],
            cwd=ROOT,
            encoding="utf-8",
        )
        err = check_pr_paths(out.split("\0"))
        if err:
            raise SystemExit(f"build: {err}")
        print(f"build: PR scope check ok against {args.check_pr}")
        return 0

    if args.plugin_info is not None:
        pid = args.plugin_info
        if not PLUGIN_ID_RE.fullmatch(pid) or pid in RESERVED_NAMES:
            raise SystemExit(f"build: invalid plugin id {pid!r}")
        print(json.dumps(plugin_info(ROOT / "plugins" / pid, channel=args.channel, tag=args.tag), ensure_ascii=False, indent=2))
        return 0

    if args.gen_changelogs:
        out_dir = args.changelogs_dir or (ROOT / "changelogs")
        items = generate_changelogs(ROOT / "plugins", out_dir, args.plugin or None, allow_prerelease=allow_pre)
        print(f"build: wrote {len(items)} changelog file(s) in {out_dir}")
        return 0

    if args.update_bundle is not None:
        if not args.bundle_tag or args.bundle_artifact is None:
            raise SystemExit("build: --update-bundle requires --bundle-tag and --bundle-artifact")
        out_path = args.out or args.update_bundle
        plugin_ids = args.plugin or [p.name for p in discover_plugin_dirs(ROOT / "plugins")]
        payload = update_bundle_release_json(
            args.update_bundle,
            out_path,
            tag=args.bundle_tag,
            bundle_artifact=args.bundle_artifact,
            plugin_ids=plugin_ids,
            channel=args.channel,
            release_url_base=args.release_url_base,
            includes_bootpkg=args.includes_bootpkg,
            min_port_version=args.min_port_version,
            base_release_path=args.base_release,
        )
        print(f"build: updated bundle {args.bundle_tag} in {out_path} ({len(payload['plugins'])} plugin(s))")
        return 0

    if args.update_release is not None:
        if len(args.plugin) != 1:
            raise SystemExit("build: --update-release requires exactly one plugin id")
        pid = args.plugin[0]
        if not PLUGIN_ID_RE.fullmatch(pid) or pid in RESERVED_NAMES:
            raise SystemExit(f"build: invalid plugin id {pid!r}")
        out_path = args.out or args.update_release
        payload = update_release_json(
            args.update_release,
            out_path,
            ROOT / "plugins" / pid,
            channel=args.channel,
            base_release_path=args.base_release,
            tag=args.tag,
            artifact_path=args.artifact,
            package_path=args.package,
            release_url_base=args.release_url_base,
            changelog_url_base=args.changelog_url_base,
            icon_url_base=args.icon_url_base,
            yanked=args.yank,
            yanked_reason=args.yank_reason,
        )
        print(f"build: updated {pid} in {out_path} ({len(payload['plugins'])} plugin(s))")
        return 0

    if args.gen_release:
        out_path = args.out or (ROOT / "release.json")
        payload = generate_release_json(
            ROOT / "plugins",
            out_path,
            channel=args.channel,
            release_url_base=args.release_url_base,
            changelog_url_base=args.changelog_url_base,
            icon_url_base=args.icon_url_base,
        )
        print(f"build: wrote {out_path} with {len(payload['plugins'])} plugin(s)")
        return 0

    plugin_dirs = []
    for pid in args.plugin:
        if not PLUGIN_ID_RE.fullmatch(pid) or pid in RESERVED_NAMES:
            raise SystemExit(f"build: invalid plugin id {pid!r}")
        plugin_dirs.append(ROOT / "plugins" / pid)
    if not plugin_dirs:
        plugin_dirs = discover_plugin_dirs(ROOT / "plugins")
    if args.static_gates:
        plugin_dirs = [p for p in plugin_dirs if p.name not in EXTENSIONS_SWITCH_EXEMPT]

    manifests = {}
    for plugin_dir in plugin_dirs:
        manifest = validate_manifest(plugin_dir, allow_prerelease=allow_pre)
        validate_readme(plugin_dir, manifest)
        manifests[plugin_dir.name] = manifest
    print(f"build: manifest and README validation ok for {sorted(manifests)}")

    if args.compile:
        sdk_dir = validate_sdk_dir()
        for plugin_dir in plugin_dirs:
            status = compile_plugin(sdk_dir, plugin_dir, manifests[plugin_dir.name])
            if status:
                return status
    if args.stage:
        stage_plugins(args.stage, manifests, static_gates=args.static_gates)
    if args.pack_bundle is not None:
        info = pack_bundle_zip(
            args.pack_bundle,
            manifests,
            bootpkg_path=args.bootpkg,
            static_gates=args.static_gates,
        )
        print(json.dumps(info, ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
