#!/usr/bin/env python3
"""Host-side checks for the M6GA-Plugins scaffold.

Validates release.json against plugins/*/plugin.json, scans plugin sources
for bare firmware addresses, compiles/runs the pure C policy tests, and runs
the public-export gate. Pure stdlib, no third-party deps.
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
BARE_ADDR_RE = re.compile(
    r"\b0x(?:00|01|10|ff)[0-9a-fA-F]{6}\b|"
    r"\b0x(?:40|41|42|43|44|45)[0-9a-fA-F]{6}\b|"
    r"\b0x[aA][0-9a-fA-F]{8,}\b"
)
EXPECTED_SERVICES = {
    "photo_tools": {"z63.photo.tools", "z63.menu", "z63.gate"},
    "cfgmenu": {"z63.gate", "z63.menu"},
    "dehaze": {"z63.dehaze", "z63.gate", "z63.menu"},
    "nlog_nr": {
        "z63.tone", "z63.log_curve", "z63.menu", "z63.gate", "z63.nlog_nr",
    },
    "gyro_sidecar": {
        "camera.motion.gyro", "card.files", "z63.menu", "z63.gate",
    },
    "video_color_lut": {
        "z63.log_curve", "z63.view_assist", "z63.tone", "z63.file",
        "z63.menu", "z63.gate",
    },
}
FORBIDDEN_TOKENS = {
    "photo_tools": (
        ("route_asm", re.compile(r"_routes\.S\b")),
        ("firmware_symbol", re.compile(r"\bfx_z63_")),
        ("cave_write_primitive", re.compile(
            r"\b(?:patch32|patch_block|a64_emit|a64_buf_mov64)\b")),
        ("direct_mmio", re.compile(
            r"\b(?:MMIO|NOR_WRITE)\b|volatile\s+uint(?:8|16|32)_t\s*\*")),
        ("atomic_or_volatile", re.compile(r"\batomic_|\bvolatile\b")),
        ("direct_card_io", re.compile(
            r"\bfx_card_boot_(?:open|read_native)\b")),
    ),
    "dehaze": (
        ("route_asm", re.compile(r"_routes\.S\b")),
        ("raw_photo_setting_hook", re.compile(
            r"\bfx_z63_photo_setting_(?:get|set)\b")),
        ("direct_port_preimage", re.compile(
            r"\bfx_z63_dehaze_preimage_check\b")),
        ("direct_firmware_read", re.compile(
            r"volatile\s+uint(?:8|16|32)_t\s*\*")),
        ("pinned_setter_word", re.compile(r"(?i)14337dbf")),
    ),
    "gyro_sidecar": (
        ("route_asm", re.compile(r"_routes\.S\b")),
        ("atomic", re.compile(r"\b(?:_Atomic|atomic_[a-z_]+)\b")),
        ("volatile", re.compile(r"\bvolatile\b")),
        ("port_raw_io", re.compile(
            r"\b(?:fx_z63_journal_native_|fx_z63_pixel_card_|fx_card_boot_|"
            r"fx_z63_gyro_evr_hook|gyro_routes|patch32|a64_emit)\b")),
    ),
}
HOST_TESTS = {
    "pixel_shift": {
        "sources": ("src/pixel_shift_policy.c",),
        "harness": "pixel_shift_policy_test.c",
        "flags": ("-Wconversion", "-Wshadow"),
        "summary": re.compile(
            r"PASS pixel_shift_policy: (?P<passed>\d+)/(?P<total>\d+) "
            r"assertions"),
    },
    "photo_tools": {
        "sources": ("src/photo_tools_policy.c",),
        "harness": "photo_tools_policy_test.c",
        "flags": ("-Wconversion", "-Wshadow"),
        "summary": re.compile(
            r"photo_tools policy: (?P<passed>\d+) checks passed"),
        "minimum": 140,
    },
    "photo_enhance": {
        "sources": ("src/photo_enhance_policy.c",),
        "harness": "photo_enhance_policy_test.c",
        "flags": ("-Wconversion", "-Wshadow"),
    },
    "cfgmenu": {
        "sources": ("src/switch_policy.c", "src/fxmc_config.c",
                    "src/gate_record.c"),
        "harness": "cfgmenu_policy_test.c",
        "flags": ("-Wpedantic",),
    },
    "dehaze": {
        "sources": ("src/dehaze_policy.c",),
        "harness": "dehaze_policy_test.c",
        "flags": ("-Wconversion", "-Wshadow"),
    },
    "nlog_nr": {
        "sources": ("src/nlog_nr_policy.c",),
        "harness": "nlog_nr_policy_test.c",
        "flags": ("-Wconversion", "-Wshadow"),
        "summary": re.compile(
            r"nlog_nr host tests: (?P<passed>\d+)/(?P<total>\d+) passed"),
        "minimum": 180,
    },
    "blacklevel": {
        "sources": ("src/blacklevel_policy.c",),
        "harness": "blacklevel_policy_test.c",
        "flags": ("-Wconversion", "-Wshadow"),
    },
    "raw_precapture": {
        "sources": ("src/raw_pc_ring.c", "src/raw_pc_policy.c"),
        "harness": "raw_pc_policy_test.c",
        "flags": (),
    },
    "gyro_sidecar": {
        "sources": ("src/gyro_sidecar_policy.c",),
        "harness": "gyro_sidecar_policy_test.c",
        "flags": ("-Wconversion", "-Wshadow"),
        "summary": re.compile(
            r"gyro_sidecar host tests: (?P<passed>\d+)/(?P<total>\d+) passed"),
        "minimum": 250,
    },
    "video_color_lut": {
        "sources": (
            "src/lut3d.c", "src/log_curves.c", "src/log_interlock.c",
            "src/view_assist_policy.c",
        ),
        "harness": "video_color_lut_fixture.c",
        "flags": ("-Wconversion", "-Wshadow"),
        "summary": re.compile(
            r"video_color_lut host tests: (?P<passed>\d+)/(?P<total>\d+) "
            r"passed"),
        "minimum": 100,
    },
}
MENU_V2_TESTS = {
    "cfgmenu": {
        "source": "src/menu.c",
        "harness": "cfgmenu_menu_v2_test.c",
        "prefix": "PASS cfgmenu menu v2: ",
    },
    "video_color_lut": {
        "source": "src/menu.c",
        "harness": "video_color_lut_menu_v2_test.c",
        "prefix": "PASS video_color_lut menu v2: ",
    },
}

failures: list[str] = []
passed_checks = 0
host_cases: dict[str, int] = {}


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
        for rel in manifest.get("sources", []):
            check(f"{tag}: source exists {rel}",
                  (plugin_dir / rel).is_file())
        for rel in manifest.get("includes", []):
            check(f"{tag}: include dir exists {rel}",
                  (plugin_dir / rel).is_dir())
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
        for path in sorted(ROOT.glob("plugins/**/*.S"))
    ]
    check("no assembly in plugin tree", not offenders,
          "; ".join(offenders[:5]))


def test_service_contracts() -> None:
    for plugin, expected in EXPECTED_SERVICES.items():
        plugin_dir = ROOT / "plugins" / plugin
        manifest = load_json(plugin_dir / "plugin.json")
        if manifest is None:
            continue
        check(f"{plugin}: requires expected SDK services",
              set(manifest.get("requires", [])) == expected,
              f"requires={manifest.get('requires')}")
        text_paths = [plugin_dir / "src" / "module.c"]
        text_paths += sorted((plugin_dir / "include").glob("*.h"))
        service_text = "\n".join(
            path.read_text(encoding="utf-8")
            for path in text_paths if path.is_file()
        )
        missing = sorted(service for service in expected
                         if service not in service_text)
        check(f"{plugin}: module/header reference all service names",
              not missing, f"missing={missing}")

    for plugin, patterns in FORBIDDEN_TOKENS.items():
        plugin_dir = ROOT / "plugins" / plugin
        offenders = []
        for source in (sorted(plugin_dir.glob("src/*.c")) +
                       sorted(plugin_dir.glob("include/*.h"))):
            for number, line in enumerate(
                    source.read_text(encoding="utf-8").splitlines(), 1):
                for name, pattern in patterns:
                    if pattern.search(line):
                        offenders.append(
                            f"{source.relative_to(ROOT)}:{number}:{name}")
        check(f"{plugin}: pure policy has no raw Port/firmware primitives",
              not offenders, "; ".join(offenders[:5]))


def find_c_compiler() -> str | None:
    candidates = []
    env_cc = os.environ.get("CC", "").strip()
    if env_cc:
        candidates.append(env_cc)
    candidates.extend(["gcc", "clang", "cc"])
    if os.name == "nt":
        drive = Path(os.environ.get("SystemDrive", "C:") + os.sep)
        candidates.extend([
            str(drive / "msys64" / "mingw64" / "bin" / "gcc.exe"),
            str(drive / "msys64" / "ucrt64" / "bin" / "gcc.exe"),
            str(drive / "msys64" / "clang64" / "bin" / "clang.exe"),
            str(Path(os.environ.get("ProgramFiles", "C:/Program Files")) /
                "LLVM" / "bin" / "clang.exe"),
        ])
    for candidate in candidates:
        found = shutil.which(candidate)
        if found:
            return found
        path = Path(candidate)
        if path.is_file():
            return str(path)
    return None


def test_policy_hosts() -> None:
    compiler = find_c_compiler()
    check("host C compiler available", compiler is not None,
          "" if compiler else "set CC or install gcc/clang")
    if compiler is None:
        return
    env = os.environ.copy()
    env["PATH"] = (str(Path(compiler).resolve().parent) + os.pathsep +
                   env.get("PATH", ""))
    for plugin, spec in HOST_TESTS.items():
        plugin_dir = ROOT / "plugins" / plugin
        sources = [plugin_dir / rel for rel in spec["sources"]]
        harness = ROOT / "tests" / spec["harness"]
        with tempfile.TemporaryDirectory(
                prefix=f"m6ga-{plugin.replace('_', '-')}-") as temporary:
            binary = Path(temporary) / (
                spec["harness"].removesuffix(".c") +
                (".exe" if os.name == "nt" else ""))
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                *spec["flags"], "-I", str(plugin_dir / "include"),
                *map(str, sources), str(harness), "-o", str(binary),
            ]
            built = subprocess.run(
                command, cwd=ROOT, capture_output=True, text=True,
                timeout=120, env=env)
            build_detail = (built.stdout + built.stderr).strip()
            build_detail = (build_detail.splitlines()[-1]
                            if build_detail else "")
            check(f"{plugin}: policy host tests compile",
                  built.returncode == 0, build_detail[:400])
            if built.returncode != 0:
                continue
            result = subprocess.run(
                [str(binary)], cwd=ROOT, capture_output=True, text=True,
                timeout=120, env=env)
            output = (result.stdout + result.stderr).strip()
            if "summary" in spec:
                match = spec["summary"].search(output)
                passed = int(match.group("passed")) if match else 0
                groups = match.groupdict() if match else {}
                total = int(groups["total"]) if "total" in groups else passed
                minimum = spec.get("minimum", 1)
                ok = (result.returncode == 0 and match is not None and
                      passed == total and passed >= minimum)
                host_cases[plugin] = passed
                detail = (f"{passed}/{total} cases" if match else
                          output.splitlines()[-1] if output else
                          f"exit {result.returncode}")
            else:
                lines = result.stdout.splitlines()
                passed = sum(1 for line in lines if line.startswith("PASS "))
                failed = [line for line in lines if line.startswith("FAIL ")]
                total = passed + len(failed)
                ok = (result.returncode == 0 and passed > 0 and not failed)
                host_cases[plugin] = passed
                detail = f"{passed}/{total} cases"
                if not ok:
                    first = (failed[0] if failed else
                             result.stderr.strip() or
                             f"exit {result.returncode}")
                    detail += f"; {first}"
            check(f"{plugin}: policy host tests", ok, detail)


def test_menu_v2_contracts() -> None:
    compiler = find_c_compiler()
    check("menu v2 host C compiler available", compiler is not None)
    if compiler is None:
        return
    env = os.environ.copy()
    env["PATH"] = (str(Path(compiler).resolve().parent) + os.pathsep +
                   env.get("PATH", ""))
    for plugin, spec in MENU_V2_TESTS.items():
        plugin_dir = ROOT / "plugins" / plugin
        module = plugin_dir / "src" / "module.c"
        module_text = module.read_text(encoding="utf-8")
        check(f"{plugin}: module registers self-declared menu rows",
              "fx_sdk_z63_menu2_register" in module_text and
              "fx_sdk_z63_menu2_event" in module_text)
        include_name = "cfgmenu_menu.h" if plugin == "cfgmenu" else "vcl_menu.h"
        check(f"{plugin}: module uses its menu descriptor",
              include_name in module_text)
        with tempfile.TemporaryDirectory(
                prefix=f"m6ga-{plugin.replace('_', '-')}-menu2-") as tmp:
            exe = Path(tmp) / (
                spec["harness"].removesuffix(".c") +
                (".exe" if os.name == "nt" else ""))
            command = [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", str(ROOT / "tests" / "stubs"),
                "-I", str(plugin_dir / "include"),
                str(plugin_dir / spec["source"]),
                str(ROOT / "tests" / "stubs" / "menu2_registry.c"),
                str(ROOT / "tests" / spec["harness"]),
                "-o", str(exe),
            ]
            built = subprocess.run(
                command, cwd=ROOT, capture_output=True, text=True,
                timeout=120, env=env)
            detail = (built.stdout + built.stderr).strip()
            detail = detail.splitlines()[-1] if detail else ""
            check(f"{plugin}: menu v2 contract test compiles",
                  built.returncode == 0, detail[:400])
            if built.returncode != 0:
                continue
            result = subprocess.run(
                [str(exe)], cwd=ROOT, capture_output=True, text=True,
                timeout=60, env=env)
            lines = (result.stdout + result.stderr).splitlines()
            passed = sum(1 for line in lines if line.startswith("PASS "))
            failed = [line for line in lines if line.startswith("FAIL ")]
            summary = next((line for line in lines
                            if line.startswith(spec["prefix"])), "")
            check(f"{plugin}: menu v2 declaration + unload contract",
                  result.returncode == 0 and passed > 0 and not failed,
                  summary or (failed[0] if failed else
                              f"exit {result.returncode}"))


def test_menu_module_contracts() -> None:
    sdk = os.environ.get("FENESTRA_SDK_DIR")
    if not sdk:
        return
    sdk_root = Path(sdk)
    include = sdk_root / "include"
    if not (include / "fenestra_sdk.h").is_file():
        include = sdk_root
    if not (include / "fenestra_sdk.h").is_file():
        check("menu module contract SDK headers", False, str(include))
        return
    compiler = find_c_compiler()
    check("menu module contract compiler available", compiler is not None)
    if compiler is None:
        return
    env = os.environ.copy()
    env["PATH"] = (str(Path(compiler).resolve().parent) + os.pathsep +
                   env.get("PATH", ""))
    plugin = ROOT / "plugins" / "cfgmenu"
    with tempfile.TemporaryDirectory(prefix="m6ga-cfgmenu-contract-") as tmp:
        exe = Path(tmp) / (
            "cfgmenu_module_contract_test.exe"
            if os.name == "nt" else "cfgmenu_module_contract_test")
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(include), "-I", str(plugin / "include"),
            str(plugin / "src" / "module.c"),
            str(plugin / "src" / "menu.c"),
            str(plugin / "src" / "switch_policy.c"),
            str(plugin / "src" / "fxmc_config.c"),
            str(ROOT / "tests" / "cfgmenu_module_contract_test.c"),
            "-o", str(exe),
        ]
        built = subprocess.run(
            command, cwd=ROOT, capture_output=True, text=True,
            timeout=120, env=env)
        detail = (built.stdout + built.stderr).strip()
        detail = detail.splitlines()[-1] if detail else ""
        check("cfgmenu: module contract test compiles",
              built.returncode == 0, detail[:400])
        if built.returncode != 0:
            return
        result = subprocess.run(
            [str(exe)], cwd=ROOT, capture_output=True, text=True,
            timeout=60, env=env)
        lines = (result.stdout + result.stderr).splitlines()
        passed = sum(1 for line in lines if line.startswith("PASS "))
        failed = [line for line in lines if line.startswith("FAIL ")]
        summary = next((line for line in lines
                        if line.startswith("PASS cfgmenu module contract: ")),
                       "")
        check("cfgmenu: module menu v2 runtime contract",
              result.returncode == 0 and passed > 0 and not failed,
              summary or (failed[0] if failed else
                          f"exit {result.returncode}"))

    plugin = ROOT / "plugins" / "video_color_lut"
    with tempfile.TemporaryDirectory(prefix="m6ga-vcl-contract-") as tmp:
        exe = Path(tmp) / (
            "video_color_lut_module_contract_test.exe"
            if os.name == "nt" else "video_color_lut_module_contract_test")
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(include), "-I", str(plugin / "include"),
            str(plugin / "src" / "module.c"),
            str(plugin / "src" / "menu.c"),
            str(plugin / "src" / "lut3d.c"),
            str(plugin / "src" / "log_curves.c"),
            str(plugin / "src" / "log_interlock.c"),
            str(plugin / "src" / "view_assist_policy.c"),
            str(ROOT / "tests" / "video_color_lut_module_contract_test.c"),
            "-o", str(exe),
        ]
        built = subprocess.run(
            command, cwd=ROOT, capture_output=True, text=True,
            timeout=120, env=env)
        detail = (built.stdout + built.stderr).strip()
        detail = detail.splitlines()[-1] if detail else ""
        check("video_color_lut: module contract test compiles",
              built.returncode == 0, detail[:400])
        if built.returncode != 0:
            return
        result = subprocess.run(
            [str(exe)], cwd=ROOT, capture_output=True, text=True,
            timeout=60, env=env)
        lines = (result.stdout + result.stderr).splitlines()
        passed = sum(1 for line in lines if line.startswith("PASS "))
        failed = [line for line in lines if line.startswith("FAIL ")]
        summary = next((line for line in lines
                        if line.startswith("SUMMARY ")), "")
        check("video_color_lut: module menu v2 runtime contract",
              result.returncode == 0 and passed > 0 and not failed,
              summary or (failed[0] if failed else
                          f"exit {result.returncode}"))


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
    test_service_contracts()
    test_policy_hosts()
    test_menu_v2_contracts()
    test_menu_module_contracts()
    test_public_export_gate()
    print()
    if failures:
        print(f"{len(failures)} check(s) failed: {failures}")
        return 1
    print(
        f"all scaffold checks passed ({passed_checks} checks, "
        f"{sum(host_cases.values())} host cases across "
        f"{len(host_cases)} plugins)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
