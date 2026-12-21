#!/usr/bin/env python3
"""Host-side checks for the M6GA-Plugins scaffold.

Validates release.json against plugins/*/plugin.json, scans plugin sources
for bare firmware addresses, and runs the public-export gate. Pure stdlib,
no third-party deps.
"""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PLUGIN_SCHEMA = "m6ga.plugin/v1"
RELEASE_SCHEMA = "m6ga.release/v1"
REQUIRED_PLUGIN_FIELDS = (
    "schema", "id", "version", "kind", "target", "entry",
    "required", "optional",
)
REQUIRED_RELEASE_PLUGIN_FIELDS = (
    "id", "version", "required_sdk_services", "default_state", "source_dir",
)
ID_RE = re.compile(r"^[a-z0-9_-]{1,15}$")
VERSION_RE = re.compile(r"^\d+\.\d+\.\d+$")
# Bare firmware addresses: 8-hex-digit constants like 0x00C12345 in plugin
# C sources. Plugins must go through SDK service handles, never raw addresses.
BARE_ADDR_RE = re.compile(r"\b0x(?:00|01|10|ff)[0-9a-fA-F]{6}\b")
EXPECTED_PHOTO_TOOLS_SERVICES = {
    "z63.photo.tools", "z63.menu", "z63.gate",
}
FORBIDDEN_PHOTO_TOOLS_TOKENS = (
    ("route_asm", re.compile(r"_routes\.S\b")),
    ("firmware_symbol", re.compile(r"\bfx_z63_")),
    ("cave_write_primitive", re.compile(
        r"\b(?:patch32|patch_block|a64_emit|a64_buf_mov64)\b")),
    ("direct_mmio", re.compile(
        r"\b(?:MMIO|NOR_WRITE)\b|volatile\s+uint(?:8|16|32)_t\s*\*")),
    ("atomic_or_volatile", re.compile(r"\batomic_|\bvolatile\b")),
    ("direct_card_io", re.compile(
        r"\bfx_card_boot_(?:open|read_native)\b")),
)

failures: list[str] = []
checks_run = 0


def check(name: str, ok: bool, detail: str = "") -> None:
    global checks_run
    checks_run += 1
    status = "PASS" if ok else "FAIL"
    print(f"[{status}] {name}" + (f" - {detail}" if detail else ""))
    if not ok:
        failures.append(name)


def load_json(path: Path) -> dict | None:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        check(f"parse {path.relative_to(ROOT)}", False, str(exc))
        return None


def test_release_schema() -> dict[str, dict]:
    release = load_json(ROOT / "release.json")
    if release is None:
        return {}
    check("release.json schema", release.get("schema") == RELEASE_SCHEMA,
          f"schema={release.get('schema')!r}")
    plugins = release.get("plugins")
    check("release.json plugins is list", isinstance(plugins, list))
    by_id: dict[str, dict] = {}
    for entry in plugins or []:
        missing = [f for f in REQUIRED_RELEASE_PLUGIN_FIELDS if f not in entry]
        check(f"release entry {entry.get('id')!r} fields", not missing,
              f"missing={missing}")
        pid = entry.get("id", "")
        check(f"release id format {pid!r}", bool(ID_RE.match(pid)))
        check(f"release version format {pid!r}",
              bool(VERSION_RE.match(entry.get("version", ""))))
        check(f"release source_dir exists {pid!r}",
              (ROOT / entry.get("source_dir", "")).is_dir())
        by_id[pid] = entry
    return by_id


def test_plugin_manifests(release_by_id: dict[str, dict]) -> None:
    plugins_root = ROOT / "plugins"
    dirs = sorted(p for p in plugins_root.iterdir() if p.is_dir())
    check("release covers every plugin dir",
          {p.name for p in dirs} == set(release_by_id),
          f"dirs={[p.name for p in dirs]} release={sorted(release_by_id)}")
    for plugin_dir in dirs:
        manifest = load_json(plugin_dir / "plugin.json")
        if manifest is None:
            continue
        tag = manifest.get("id", plugin_dir.name)
        missing = [f for f in REQUIRED_PLUGIN_FIELDS if f not in manifest]
        check(f"{tag}: manifest fields", not missing, f"missing={missing}")
        check(f"{tag}: schema", manifest.get("schema") == PLUGIN_SCHEMA)
        check(f"{tag}: id matches dir", manifest.get("id") == plugin_dir.name)
        check(f"{tag}: version format",
              bool(VERSION_RE.match(manifest.get("version", ""))))
        check(f"{tag}: entry exists",
              (plugin_dir / manifest.get("entry", "")).is_file())
        switch = manifest.get("switch", {})
        check(f"{tag}: default off", switch.get("default") is False,
              f"default={switch.get('default')}")
        release_entry = release_by_id.get(plugin_dir.name)
        if release_entry is not None:
            check(f"{tag}: release/manifest version match",
                  release_entry.get("version") == manifest.get("version"))
            check(f"{tag}: release services match manifest requires",
                  sorted(release_entry.get("required_sdk_services", []))
                  == sorted(manifest.get("requires", [])))


def test_no_bare_addresses() -> None:
    offenders = []
    for c_file in sorted(ROOT.glob("plugins/**/*.c")) + sorted(
            ROOT.glob("plugins/**/*.h")):
        for number, line in enumerate(
                c_file.read_text(encoding="utf-8").splitlines(), 1):
            if BARE_ADDR_RE.search(line):
                offenders.append(f"{c_file.relative_to(ROOT)}:{number}")
    check("no bare firmware addresses in plugin sources", not offenders,
          "; ".join(offenders[:5]))


def test_photo_tools_contract() -> None:
    plugin_dir = ROOT / "plugins" / "photo_tools"
    manifest = load_json(plugin_dir / "plugin.json")
    if manifest is None:
        return
    check("photo_tools: requires three SDK services",
          set(manifest.get("requires", [])) == EXPECTED_PHOTO_TOOLS_SERVICES,
          f"requires={manifest.get('requires')}")
    module = plugin_dir / "src" / "module.c"
    module_text = module.read_text(encoding="utf-8") if module.is_file() else ""
    missing = sorted(
        service for service in EXPECTED_PHOTO_TOOLS_SERVICES
        if service not in module_text
    )
    check("photo_tools: module references all service names",
          not missing, f"missing={missing}")
    for rel in manifest.get("sources", []):
        check(f"photo_tools: source exists {rel}",
              (plugin_dir / rel).is_file())
    for rel in manifest.get("includes", []):
        check(f"photo_tools: include dir exists {rel}",
              (plugin_dir / rel).is_dir())
    asm_files = [
        path.relative_to(ROOT).as_posix()
        for path in plugin_dir.rglob("*.S")
    ]
    check("photo_tools: no route assembly in plugin", not asm_files,
          "; ".join(asm_files[:5]))
    offenders = []
    for c_file in sorted(plugin_dir.glob("src/*.c")) + sorted(
            plugin_dir.glob("include/*.h")):
        for number, line in enumerate(
                c_file.read_text(encoding="utf-8").splitlines(), 1):
            for name, pattern in FORBIDDEN_PHOTO_TOOLS_TOKENS:
                if pattern.search(line):
                    offenders.append(
                        f"{c_file.relative_to(ROOT)}:{number}:{name}"
                    )
    check("photo_tools: pure policy has no firmware or card primitives",
          not offenders, "; ".join(offenders[:5]))


def find_c_compiler() -> str | None:
    candidates = []
    env = os.environ.get("CC")
    if env:
        candidates.append(env)
    candidates += ["gcc", "clang", "cc"]
    drive = os.environ.get("SystemDrive", "C:")
    candidates += [
        f"{drive}/msys64/mingw64/bin/gcc.exe",
        f"{drive}/msys64/ucrt64/bin/gcc.exe",
    ]
    program_files = os.environ.get("ProgramFiles")
    if program_files:
        candidates.append(
            str(Path(program_files) / "LLVM" / "bin" / "clang.exe")
        )
    for candidate in candidates:
        found = shutil.which(candidate)
        if found:
            return found
        path = Path(candidate)
        if path.is_file():
            return str(path)
    return None


def test_photo_tools_host() -> None:
    compiler = find_c_compiler()
    check("photo_tools: host C compiler available", compiler is not None)
    if compiler is None:
        return
    env = os.environ.copy()
    env["PATH"] = (
        str(Path(compiler).parent) + os.pathsep + env.get("PATH", "")
    )
    plugin_dir = ROOT / "plugins" / "photo_tools"
    with tempfile.TemporaryDirectory(prefix="m6ga-photo-tools-") as temporary:
        binary = Path(temporary) / (
            "photo_tools_policy_test.exe"
            if os.name == "nt"
            else "photo_tools_policy_test"
        )
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(plugin_dir / "include"),
            str(plugin_dir / "src" / "photo_tools_policy.c"),
            str(ROOT / "tests" / "photo_tools_policy_test.c"),
            "-o", str(binary),
        ]
        built = subprocess.run(
            command, capture_output=True, text=True, env=env
        )
        detail = (built.stdout + built.stderr).strip()
        check("photo_tools: host unit test builds", built.returncode == 0,
              detail[:400])
        if built.returncode != 0:
            return
        result = subprocess.run(
            [str(binary)], capture_output=True, text=True,
            timeout=120, env=env
        )
        output = (result.stdout + result.stderr).strip()
        match = re.search(r"photo_tools policy: (\d+) checks passed", output)
        count = int(match.group(1)) if match else 0
        check("photo_tools: host unit tests pass",
              result.returncode == 0 and match is not None,
              output.splitlines()[-1] if output else "")
        check("photo_tools: host check count", count >= 140,
              f"{count} checks")


def test_public_export_gate() -> None:
    result = subprocess.run(
        [sys.executable, "-B", str(ROOT / "tools" / "check_public_export.py")],
        capture_output=True, text=True)
    check("check_public_export.py 0 violations", result.returncode == 0,
          (result.stdout + result.stderr).strip().splitlines()[-1]
          if (result.stdout + result.stderr).strip() else "")


def main() -> int:
    release_by_id = test_release_schema()
    test_plugin_manifests(release_by_id)
    test_no_bare_addresses()
    test_photo_tools_contract()
    test_photo_tools_host()
    test_public_export_gate()
    print()
    if failures:
        print(f"{len(failures)} check(s) failed: {failures}")
        return 1
    print(f"all scaffold checks passed ({checks_run} checks)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
