#!/usr/bin/env python3
"""Host-side checks for the M6GA-Plugins scaffold.

Validates release.json against plugins/*/plugin.json, scans plugin sources
for bare firmware addresses and route assembly, compiles/runs the pure C
cfgmenu policy tests, and runs the public-export gate. Pure stdlib, no
third-party deps.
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

failures: list[str] = []
passed_checks = 0
cfgmenu_policy_cases = 0


def check(name: str, ok: bool, detail: str = "") -> None:
    global passed_checks
    status = "PASS" if ok else "FAIL"
    print(f"[{status}] {name}" + (f" - {detail}" if detail else ""))
    if not ok:
        failures.append(name)
    else:
        passed_checks += 1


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


def test_no_route_assembly() -> None:
    offenders = [
        path.relative_to(ROOT).as_posix()
        for path in sorted(ROOT.glob("plugins/**/*_routes.S"))
    ]
    check("no *_routes.S in plugin tree", not offenders,
          "; ".join(offenders[:5]))


def test_cfgmenu_contract() -> None:
    manifest = load_json(ROOT / "plugins" / "cfgmenu" / "plugin.json")
    if manifest is None:
        return
    requires = sorted(manifest.get("requires", []))
    check("cfgmenu: declares z63.gate/z63.menu",
          requires == ["z63.gate", "z63.menu"],
          f"requires={requires}")


def find_c_compiler() -> str | None:
    candidates = []
    env_cc = os.environ.get("CC", "").strip()
    if env_cc:
        candidates.append(env_cc)
    candidates.extend(["gcc", "clang", "cc"])
    for candidate in candidates:
        found = shutil.which(candidate)
        if found:
            return found
    return None


def test_cfgmenu_policy_host() -> None:
    global cfgmenu_policy_cases
    compiler = find_c_compiler()
    check("cfgmenu: host C compiler available", compiler is not None,
          "" if compiler else "set CC or install gcc/clang")
    if compiler is None:
        return
    plugin = ROOT / "plugins" / "cfgmenu"
    sources = [
        plugin / "src" / "switch_policy.c",
        plugin / "src" / "fxmc_config.c",
    ]
    harness = ROOT / "tests" / "cfgmenu_policy_test.c"
    with tempfile.TemporaryDirectory(prefix="m6ga-cfgmenu-") as temporary:
        exe = Path(temporary) / (
            "cfgmenu_policy_test" + (".exe" if os.name == "nt" else "")
        )
        build = subprocess.run(
            [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-Wpedantic", "-I", str(plugin / "include"),
                *map(str, sources), str(harness), "-o", str(exe),
            ],
            capture_output=True, text=True,
        )
        if build.returncode != 0:
            lines = (build.stdout + build.stderr).strip().splitlines()
            check("cfgmenu: policy host tests compile", False,
                  lines[-1] if lines else f"exit {build.returncode}")
            return
        check("cfgmenu: policy host tests compile", True)
        result = subprocess.run([str(exe)], capture_output=True, text=True)
        lines = result.stdout.splitlines()
        passed = sum(1 for line in lines if line.startswith("PASS "))
        failed_lines = [line for line in lines if line.startswith("FAIL ")]
        cfgmenu_policy_cases = passed
        ok = result.returncode == 0 and passed > 0 and not failed_lines
        detail = f"{passed}/{passed + len(failed_lines)} cases"
        if not ok:
            first = (
                failed_lines[0] if failed_lines
                else (result.stderr.strip() or f"exit {result.returncode}")
            )
            detail += f"; {first}"
        check("cfgmenu: policy host tests", ok, detail)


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
    test_no_route_assembly()
    test_cfgmenu_contract()
    test_cfgmenu_policy_host()
    test_public_export_gate()
    print()
    if failures:
        print(f"{len(failures)} check(s) failed: {failures}")
        return 1
    print(
        f"all scaffold checks passed ({passed_checks} checks, "
        f"{cfgmenu_policy_cases} cfgmenu host cases)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
