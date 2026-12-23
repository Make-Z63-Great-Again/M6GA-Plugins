#!/usr/bin/env python3
"""Host-side checks for the M6GA-Plugins tree.

Validates release.json against plugins/*/plugin.json, scans plugin sources
for bare firmware addresses and route assembly, compiles/runs the pure C
plugin policy tests, and runs the public-export gate. Pure stdlib, no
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
BARE_ADDR_RE = re.compile(
    r"\b0x(?:00|01|10|ff)[0-9a-fA-F]{6}\b|"
    r"\b0x(?:40|41|42|43|44|45)[0-9a-fA-F]{6}\b|"
    r"\b0x[aA][0-9a-fA-F]{8,}\b"
)
FORBIDDEN_VCL_TOKENS = (
    ("route_asm", re.compile(r"_routes\.S\b")),
    ("cave_write_primitive", re.compile(
        r"\b(?:patch32|patch_block|a64_emit|a64_buf_mov64|z63_fw_addrs|Z63_VA_)\b")),
    ("direct_mmio", re.compile(
        r"\b(?:MMIO|NOR_WRITE)\b|volatile\s+uint(?:8|16|32)_t\s*\*")),
    ("direct_card_io", re.compile(
        r"\bfx_card_boot_(?:open|read_native)\b")),
)
EXPECTED_SERVICES = {
    "photo_tools": {"camera.photo.tools", "z63.menu", "z63.gate"},
    "cfgmenu": {"z63.gate", "z63.menu"},
    "dehaze": {"z63.dehaze", "z63.gate", "z63.menu"},
    "nlog_nr": {
        "z63.tone", "z63.log_curve", "z63.menu", "z63.gate", "z63.nlog_nr",
    },
    "gyro_sidecar": {
        "camera.motion.gyro", "card.files", "z63.menu", "z63.gate",
    },
    "video_color_lut": {
        "camera.video.color", "camera.video.tone", "camera.video.photo_log",
        "camera.video.log_display", "camera.card.config", "z63.file",
        "z63.menu", "z63.gate",
    },
}
EXPECTED_VCL_SERVICES = EXPECTED_SERVICES["video_color_lut"]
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
    "compose": {
        "sources": ("src/compose_policy.c",),
        "harness": "compose_policy_test.c",
        "flags": ("-Wconversion", "-Wshadow"),
        "summary": re.compile(
            r"PASS compose_policy: (?P<passed>\d+)/(?P<total>\d+) "
            r"assertions"),
    },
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
    "photo_tools_xmp": {
        "plugin": "photo_tools",
        "sources": ("src/xmp_meta_core.c",),
        "harness": "xmp_meta_core_test.c",
        "flags": ("-Wconversion", "-Wshadow"),
    },
    "photo_enhance": {
        "sources": ("src/photo_enhance_policy.c",),
        "harness": "photo_enhance_policy_test.c",
        "flags": ("-Wconversion", "-Wshadow"),
    },
    "cfgmenu": {
        "sources": ("src/switch_policy.c", "src/fxmc_config.c"),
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
            "src/lut3d.c", "src/lut_config.c", "src/log_curves.c",
            "src/log_interlock.c", "src/view_assist_policy.c",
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
    "prores_ctrl": {
        "source": "src/menu.c",
        "harness": "prores_ctrl_menu_v2_test.c",
        "prefix": "PASS prores_ctrl menu v2: ",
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
        asked = int(manifest.get("required", "0"), 16)
        source = "".join(p.read_text(encoding="utf-8-sig") for p in
                         sorted((plugin_dir / "src").glob("*.c")) +
                         sorted((plugin_dir / "include").glob("*.h")))
        row_id = manifest.get("menu", {}).get("id")
        check(f"{tag}: menu id is a row the plugin declares",
              row_id is None or f'"{row_id}"' in source, f"id={row_id}")
        if tag in ("prores_ctrl", "nraw_tier", "wav_shutter"):
            check(f"{tag}: does not ask for the patch capability",
                  not asked & 0x20000, f"required={asked:#x}")
            check(f"{tag}: asks for files only when it opens them",
                  bool(asked & 0x40000) == ("fx_sdk_z63_file_open" in source),
                  f"required={asked:#x}")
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


def test_no_route_assembler() -> None:
    routes = sorted(ROOT.glob("plugins/**/*_routes.S"))
    check("no *_routes.S in plugins", not routes,
          "; ".join(p.relative_to(ROOT).as_posix() for p in routes[:5]))


def test_video_color_lut_contract() -> None:
    plugin_dir = ROOT / "plugins" / "video_color_lut"
    manifest = load_json(plugin_dir / "plugin.json")
    if manifest is None:
        return
    check("video_color_lut: requires eight SDK services",
          set(manifest.get("requires", [])) == EXPECTED_VCL_SERVICES,
          f"requires={manifest.get('requires')}")
    module = plugin_dir / "src" / "module.c"
    module_text = module.read_text(encoding="utf-8") if module.is_file() else ""
    missing = sorted(s for s in EXPECTED_VCL_SERVICES if s not in module_text)
    check("video_color_lut: module references all service names",
          not missing, f"missing={missing}")
    for rel in manifest.get("sources", []):
        check(f"video_color_lut: source exists {rel}",
              (plugin_dir / rel).is_file())
    for rel in manifest.get("includes", []):
        check(f"video_color_lut: include dir exists {rel}",
              (plugin_dir / rel).is_dir())
    asm_files = [p.relative_to(ROOT).as_posix() for p in plugin_dir.rglob("*.S")]
    check("video_color_lut: no route assembly in plugin", not asm_files,
          "; ".join(asm_files[:5]))
    offenders = []
    for c_file in sorted(plugin_dir.glob("src/*.c")) + sorted(
            plugin_dir.glob("include/*.h")):
        for number, line in enumerate(
                c_file.read_text(encoding="utf-8").splitlines(), 1):
            for name, pattern in FORBIDDEN_VCL_TOKENS:
                if pattern.search(line):
                    offenders.append(
                        f"{c_file.relative_to(ROOT)}:{number}:{name}")
    check("video_color_lut: no cave/MMU/NOR/card-I/O writes", not offenders,
          "; ".join(offenders[:5]))


def find_compiler() -> str | None:
    def select(found: str) -> str:
        directory = str(Path(found).parent)
        path_entries = os.environ.get("PATH", "").split(os.pathsep)
        if directory.lower() not in (entry.lower() for entry in path_entries):
            os.environ["PATH"] = directory + os.pathsep + os.environ.get("PATH", "")
        return found

    for name in (os.environ.get("CC"), "gcc", "clang", "cc"):
        if not name:
            continue
        found = shutil.which(name)
        if found:
            return select(found)
    if os.name == "nt":
        drive = Path(os.environ.get("SystemDrive", "C:") + os.sep)
        program_files = Path(os.environ.get(
            "ProgramFiles", str(drive / "Program Files")))
        roots = (
            drive / "msys64" / "mingw64" / "bin",
            drive / "msys64" / "ucrt64" / "bin",
            program_files / "LLVM" / "bin",
        )
        for root in roots:
            for exe in ("gcc.exe", "clang.exe"):
                candidate = root / exe
                if candidate.is_file():
                    return select(str(candidate))
    return None


def find_c_compiler() -> str | None:
    return find_compiler()


def test_video_color_lut_host() -> None:
    compiler = find_compiler()
    check("host C compiler available", compiler is not None)
    if compiler is None:
        return
    plugin = ROOT / "plugins" / "video_color_lut"
    sources = [
        ROOT / "tests" / "video_color_lut_fixture.c",
        plugin / "src" / "lut3d.c",
        plugin / "src" / "lut_config.c",
        plugin / "src" / "log_curves.c",
        plugin / "src" / "log_interlock.c",
        plugin / "src" / "view_assist_policy.c",
    ]
    build = ROOT / "build" / "host-tests"
    build.mkdir(parents=True, exist_ok=True)
    exe_name = "video_color_lut_tests.exe" if sys.platform == "win32" else "video_color_lut_tests"
    with tempfile.TemporaryDirectory(prefix="vcl-", dir=build) as tmp:
        exe = Path(tmp) / exe_name
        cmd = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(plugin / "include"),
            *[str(s) for s in sources],
            "-o", str(exe),
        ]
        env = os.environ.copy()
        env["PATH"] = str(Path(compiler).parent) + os.pathsep + env.get("PATH", "")
        built = subprocess.run(cmd, capture_output=True, text=True, env=env)
        detail = (built.stdout + built.stderr).strip().splitlines()
        check("video_color_lut host fixture compiles", built.returncode == 0,
              detail[-1] if detail else "")
        if built.returncode != 0:
            return
        run = subprocess.run([str(exe)], capture_output=True, text=True,
                             timeout=120, env=env)
        out = (run.stdout + run.stderr).strip()
        match = re.search(
            r"video_color_lut host tests: (\d+)/(\d+) passed", out)
        check("video_color_lut host tests pass",
              run.returncode == 0 and match is not None
              and match.group(1) == match.group(2),
              out.splitlines()[-1] if out else "")
        if match:
            check("video_color_lut host check count", int(match.group(2)) >= 500,
                  f"{match.group(2)} checks")


def test_h265_quality_policy() -> None:
    compiler = find_c_compiler()
    check("h265_quality: C compiler available", compiler is not None)
    if compiler is None:
        return
    plugin = ROOT / "plugins" / "h265_quality"
    with tempfile.TemporaryDirectory(prefix="m6ga-h265-") as temporary:
        binary = Path(temporary) / (
            "h265_quality_policy_test.exe" if os.name == "nt"
            else "h265_quality_policy_test"
        )
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(plugin / "include"),
            str(plugin / "src" / "h265_quality_policy.c"),
            str(ROOT / "tests" / "h265_quality_policy_test.c"),
            "-o", str(binary),
        ]
        built = subprocess.run(command, cwd=ROOT, capture_output=True,
                               text=True, timeout=120)
        check("h265_quality: policy test builds", built.returncode == 0,
              (built.stdout + built.stderr).strip())
        if built.returncode != 0:
            return
        result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                text=True, timeout=30)
        output = (result.stdout + result.stderr).strip()
        summary = output.splitlines()[-1] if output else ""
        check("h265_quality: policy unit test", result.returncode == 0, summary)


def test_h265_quality_module() -> None:
    compiler = find_c_compiler()
    sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
    if not sdk_dir:
        print("[SKIP] h265_quality: module host test "
              "(set FENESTRA_SDK_DIR to an exported SDK)")
        return
    check("h265_quality: C compiler available", compiler is not None)
    if compiler is None:
        return
    plugin = ROOT / "plugins" / "h265_quality"
    sdk_include = Path(sdk_dir) / "include"
    check("h265_quality: SDK include available",
          (sdk_include / "fenestra_sdk.h").is_file())
    if not (sdk_include / "fenestra_sdk.h").is_file():
        return
    with tempfile.TemporaryDirectory(prefix="m6ga-h265-module-") as temporary:
        binary = Path(temporary) / (
            "h265_quality_module_test.exe" if os.name == "nt"
            else "h265_quality_module_test"
        )
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(sdk_include), "-I", str(plugin / "include"),
            str(plugin / "src" / "module.c"),
            str(plugin / "src" / "h265_quality_policy.c"),
            str(ROOT / "tests" / "h265_quality_module_test.c"),
            "-o", str(binary),
        ]
        built = subprocess.run(command, cwd=ROOT, capture_output=True,
                               text=True, timeout=120)
        check("h265_quality: module host test builds", built.returncode == 0,
              (built.stdout + built.stderr).strip()[:400])
        if built.returncode != 0:
            return
        result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                text=True, timeout=30)
        output = (result.stdout + result.stderr).strip()
        summary = output.splitlines()[-1] if output else ""
        check("h265_quality: module runtime wiring", result.returncode == 0,
              summary)


def test_prores_policy_host() -> None:
    compiler = find_c_compiler()
    check("prores_ctrl: host C compiler available", compiler is not None)
    if compiler is None:
        return
    env = os.environ.copy()
    env["PATH"] = str(Path(compiler).parent) + os.pathsep + env.get("PATH", "")
    plugin_dir = ROOT / "plugins" / "prores_ctrl"
    with tempfile.TemporaryDirectory(prefix="m6ga-prores-ctrl-") as temporary:
        binary = Path(temporary) / (
            "prc_policy_test.exe" if os.name == "nt" else "prc_policy_test")
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(plugin_dir / "include"),
            str(plugin_dir / "src" / "prc_policy.c"),
            str(ROOT / "tests" / "prc_policy_test.c"),
            "-o", str(binary),
        ]
        built = subprocess.run(command, capture_output=True, text=True, env=env)
        detail = (built.stdout + built.stderr).strip()
        check("prores_ctrl: host unit test builds", built.returncode == 0,
              detail[:400])
        if built.returncode != 0:
            return
        result = subprocess.run([str(binary)], capture_output=True, text=True,
                                env=env)
        output = (result.stdout + result.stderr).strip()
        check("prores_ctrl: host unit tests pass", result.returncode == 0,
              output.splitlines()[-1] if output else "")


def test_prores_record_policy_host() -> None:
    compiler = find_c_compiler()
    check("prores_ctrl: record policy compiler available", compiler is not None)
    if compiler is None:
        return
    env = os.environ.copy()
    env["PATH"] = str(Path(compiler).parent) + os.pathsep + env.get("PATH", "")
    plugin_dir = ROOT / "plugins" / "prores_ctrl"
    with tempfile.TemporaryDirectory(prefix="m6ga-prores-record-") as temporary:
        binary = Path(temporary) / (
            "prc_record_policy_test.exe" if os.name == "nt"
            else "prc_record_policy_test")
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(plugin_dir / "include"),
            str(plugin_dir / "src" / "prc_record_policy.c"),
            str(ROOT / "tests" / "prc_record_policy_test.c"),
            "-o", str(binary),
        ]
        built = subprocess.run(command, capture_output=True, text=True, env=env)
        detail = (built.stdout + built.stderr).strip()
        check("prores_ctrl: record policy test builds", built.returncode == 0,
              detail[:400])
        if built.returncode != 0:
            return
        result = subprocess.run([str(binary)], capture_output=True, text=True,
                                env=env)
        output = (result.stdout + result.stderr).strip()
        check("prores_ctrl: record policy tests pass", result.returncode == 0,
              output.splitlines()[-1] if output else "")


def test_prores_module_contract() -> None:
    plugin_dir = ROOT / "plugins" / "prores_ctrl"
    manifest = load_json(plugin_dir / "plugin.json")
    if manifest is None:
        return
    expected_services = {"z63.prores", "camera.video.record_session", "z63.menu"}
    check("prores_ctrl: requires prores and record_session",
          set(manifest.get("requires", [])) == expected_services,
          f"requires={manifest.get('requires')}")
    module = plugin_dir / "src" / "module.c"
    module_text = module.read_text(encoding="utf-8") if module.is_file() else ""
    required_tokens = (
        "FX_Z63_PRO_RES_BINDING", "FX_Z63_PRO_RES_VERSION",
        "fx_sdk_z63_prores_status", "fx_sdk_z63_prores_policy",
        "fx_sdk_z63_prores_apply", "fx_sdk_z63_prores_restore",
        "FX_Z63_RECORD_BINDING", "FX_Z63_RECORD_VERSION",
        "fx_sdk_z63_record_status", "fx_sdk_z63_record_policy",
        "prc_record_policy_config",
        "fx_sdk_z63_menu2_register", "fx_sdk_z63_menu2_update",
        "fx_sdk_z63_menu2_event", "prc_menu_fill_grade",
        "prc_menu_update_grade",
        "prc_policy_config",
        "prc_menu_select", "prc_plan_apply",
        "prc_plan_restore", "prc_read_row", "prc_commit_apply",
        "prc_fail_apply", "prc_commit_restore", "FX_EVENT_STOP",
    )
    missing = [token for token in required_tokens if token not in module_text]
    check("prores_ctrl: module wires v2 service, UI and policy",
          not missing, f"missing={missing}")
    stale = [token for token in (
        "FX_Z63_GATE_BINDING", "fx_sdk_z63_gate", "fx_sdk_z63_gate_set",
    ) if token in module_text]
    check("prores_ctrl: module never forces the gate",
          not stale, f"stale={stale}")
    check("prores_ctrl: module does not force the feature on",
          "gate_set" not in module_text)
    check("prores_ctrl: module performs no direct card I/O",
          not any(token in module_text for token in
                  ("card.files", "fx_sdk_z63_file", "fx_card_boot_")))

    sdk_value = os.environ.get("FENESTRA_SDK_DIR") or os.environ.get(
        "FENESTRA_SDK")
    if not sdk_value:
        return
    sdk = Path(sdk_value)
    check("prores_ctrl: SDK headers available",
          (sdk / "include" / "fenestra_sdk.h").is_file(), str(sdk))
    check("prores_ctrl: SDK publishes the native video file-type place",
          "FX_Z63_MENU_PLACE_NATIVE_VIDEO_FILE" in
          (sdk / "include" / "fenestra_z63_sdk.h").read_text(
              encoding="utf-8", errors="replace"))
    # tests/prores_ctrl_module_test.c still drives the pre-menu-v2 fx_sdk_ui
    # page state machine and no longer matches module.c; it is not run here.
    # The plugin's menu contract is covered by test_menu_v2_contracts() and
    # the Port-side stock page pick by tests/z63_prores_fixture.c.


def test_r3d_ne_policy_host() -> None:
    compiler = find_c_compiler()
    check("r3d_ne: host C compiler available", compiler is not None)
    if compiler is None:
        return
    policy_src = ROOT / "plugins" / "r3d_ne" / "src" / "r3d_ne_policy.c"
    policy_inc = ROOT / "plugins" / "r3d_ne" / "include"
    harness = ROOT / "tests" / "r3d_ne_policy_test.c"
    with tempfile.TemporaryDirectory(prefix="m6ga-r3d-ne-") as temporary:
        exe = Path(temporary) / (
            "r3d_ne_policy_test" + (".exe" if os.name == "nt" else "")
        )
        build = subprocess.run(
            [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", str(policy_inc), str(policy_src), str(harness),
                "-o", str(exe),
            ],
            capture_output=True, text=True,
        )
        if build.returncode != 0:
            lines = (build.stdout + build.stderr).strip().splitlines()
            check("r3d_ne: policy host tests compile", False,
                  lines[-1] if lines else f"exit {build.returncode}")
            return
        check("r3d_ne: policy host tests compile", True)
        result = subprocess.run([str(exe)], capture_output=True, text=True)
        lines = result.stdout.splitlines()
        passed = sum(1 for line in lines if line.startswith("PASS "))
        failed_lines = [line for line in lines if line.startswith("FAIL ")]
        ok = result.returncode == 0 and passed > 0 and not failed_lines
        detail = f"{passed}/{passed + len(failed_lines)} cases"
        if not ok:
            first = (
                failed_lines[0] if failed_lines
                else (result.stderr.strip() or f"exit {result.returncode}")
            )
            detail += f"; {first}"
        check("r3d_ne: policy host tests", ok, detail)


def test_nraw_tier_policy_host() -> None:
    compiler = find_c_compiler()
    check("nraw_tier: host C compiler available", compiler is not None)
    if compiler is None:
        return
    policy_src = ROOT / "plugins" / "nraw_tier" / "src" / "nraw_tier_policy.c"
    policy_inc = ROOT / "plugins" / "nraw_tier" / "include"
    harness = ROOT / "tests" / "nraw_tier_policy_test.c"
    with tempfile.TemporaryDirectory(prefix="m6ga-nraw-tier-") as temporary:
        exe = Path(temporary) / (
            "nraw_tier_policy_test" + (".exe" if os.name == "nt" else "")
        )
        build = subprocess.run(
            [
                compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                "-I", str(policy_inc), str(policy_src), str(harness),
                "-o", str(exe),
            ],
            capture_output=True, text=True,
        )
        if build.returncode != 0:
            lines = (build.stdout + build.stderr).strip().splitlines()
            check("nraw_tier: policy host tests compile", False,
                  lines[-1] if lines else f"exit {build.returncode}")
            return
        check("nraw_tier: policy host tests compile", True)
        result = subprocess.run([str(exe)], capture_output=True, text=True)
        lines = result.stdout.splitlines()
        passed = sum(1 for line in lines if line.startswith("PASS "))
        failed_lines = [line for line in lines if line.startswith("FAIL ")]
        ok = result.returncode == 0 and passed > 0 and not failed_lines
        detail = f"{passed}/{passed + len(failed_lines)} cases"
        if not ok:
            first = (
                failed_lines[0] if failed_lines
                else (result.stderr.strip() or f"exit {result.returncode}")
            )
            detail += f"; {first}"
        check("nraw_tier: policy host tests", ok, detail)


def find_nraw_sdk() -> Path | None:
    raw = os.environ.get("FENESTRA_SDK_DIR")
    if not raw:
        return None
    sdk = Path(raw)
    return sdk if (sdk / "include" / "fenestra_sdk.h").is_file() else None


def test_nraw_tier_module_host() -> None:
    sdk = find_nraw_sdk()
    if sdk is None:
        print("[SKIP] nraw_tier: module fixture (FENESTRA_SDK_DIR not set)")
        return
    compiler = find_c_compiler()
    check("nraw_tier: module compiler available", compiler is not None)
    if compiler is None:
        return
    plugin = ROOT / "plugins" / "nraw_tier"
    with tempfile.TemporaryDirectory(prefix="m6ga-nraw-module-") as temporary:
        exe = Path(temporary) / (
            "nraw_tier_module_test.exe" if os.name == "nt"
            else "nraw_tier_module_test"
        )
        cmd = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(sdk / "include"),
            "-I", str(plugin / "include"),
            str(plugin / "src" / "module.c"),
            str(plugin / "src" / "nraw_tier_policy.c"),
            str(ROOT / "tests" / "nraw_tier_module_test.c"),
            "-o", str(exe),
        ]
        built = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True,
                               timeout=120)
        detail = (built.stdout + built.stderr).strip()
        check("nraw_tier: module fixture builds", built.returncode == 0,
              detail.splitlines()[-1] if detail else "")
        if built.returncode != 0:
            return
        for mode in ("select", "refused", "status", "disable"):
            run = subprocess.run([str(exe), mode], cwd=ROOT,
                                 capture_output=True, text=True, timeout=60)
            output = (run.stdout + run.stderr).strip()
            check(f"nraw_tier: module fixture {mode}",
                  run.returncode == 0 and f"PASS module-{mode}:" in output,
                  output.splitlines()[-1] if output else "")


def test_menu2_toggle_sequence() -> None:
    sdk = find_nraw_sdk()
    if sdk is None:
        print("[SKIP] menu2 toggle: sequence test (FENESTRA_SDK_DIR not set)")
        return
    compiler = find_c_compiler()
    check("menu2 toggle: C compiler available", compiler is not None)
    if compiler is None:
        return
    with tempfile.TemporaryDirectory(prefix="m6ga-menu2-sequence-") as tmp:
        exe = Path(tmp) / ("test.exe" if os.name == "nt" else "test")
        built = subprocess.run(
            [compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
             "-I", str(sdk / "include"), "-I", str(ROOT / "include"),
             str(ROOT / "tests" / "menu2_toggle_sequence_test.c"),
             "-o", str(exe)],
            cwd=ROOT, capture_output=True, text=True, timeout=120)
        detail = (built.stdout + built.stderr).strip()
        check("menu2 toggle: sequence test builds", built.returncode == 0,
              detail.splitlines()[-1] if detail else "")
        if built.returncode != 0:
            return
        run = subprocess.run([str(exe)], capture_output=True, text=True,
                             timeout=60)
        check("menu2 toggle: menu and module share one request numbering",
              run.returncode == 0, run.stdout.strip())


def test_with_sdk(name: str, source: str, includes: tuple[str, ...] = (),
                  flags: tuple[str, ...] = ()) -> None:
    sdk = find_nraw_sdk()
    if sdk is None:
        print(f"[SKIP] {name} (FENESTRA_SDK_DIR not set)")
        return
    compiler = find_c_compiler()
    check(f"{name}: C compiler available", compiler is not None)
    if compiler is None:
        return
    with tempfile.TemporaryDirectory(prefix="m6ga-sdk-test-") as tmp:
        exe = Path(tmp) / ("test.exe" if os.name == "nt" else "test")
        built = subprocess.run(
            [compiler, "-std=c11", "-Wall", "-Wextra", "-Werror", *flags,
             "-I", str(sdk / "include"), "-I", str(ROOT / "include"),
             *[arg for rel in includes for arg in ("-I", str(ROOT / rel))],
             str(ROOT / "tests" / source), "-o", str(exe)],
            cwd=ROOT, capture_output=True, text=True, timeout=120)
        detail = (built.stdout + built.stderr).strip()
        check(f"{name}: builds", built.returncode == 0, detail[-400:])
        if built.returncode != 0:
            return
        run = subprocess.run([str(exe)], capture_output=True, text=True,
                             encoding="utf-8", errors="replace", timeout=60)
        check(name, run.returncode == 0, run.stdout.strip()[-400:])


def test_opengate_policy() -> None:
    compiler = find_c_compiler()
    check("opengate: C compiler available", compiler is not None)
    if compiler is None:
        return
    plugin = ROOT / "plugins" / "opengate"
    with tempfile.TemporaryDirectory(prefix="m6ga-opengate-") as temporary:
        binary = Path(temporary) / (
            "opengate_policy_test.exe" if os.name == "nt"
            else "opengate_policy_test"
        )
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(plugin / "include"),
            str(plugin / "src" / "opengate_policy.c"),
            str(ROOT / "tests" / "opengate_policy_test.c"),
            "-o", str(binary),
        ]
        built = subprocess.run(command, cwd=ROOT, capture_output=True,
                               text=True, timeout=120)
        check("opengate: policy test builds", built.returncode == 0,
              (built.stdout + built.stderr).strip())
        if built.returncode != 0:
            return
        result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                text=True, timeout=30)
        output = (result.stdout + result.stderr).strip()
        summary = output.splitlines()[-1] if output else ""
        check("opengate: policy unit test", result.returncode == 0, summary)


def test_desqueeze_policy_host() -> None:
    compiler = find_c_compiler()
    check("desqueeze: host C compiler available", compiler is not None)
    if compiler is None:
        return
    env = os.environ.copy()
    env["PATH"] = str(Path(compiler).parent) + os.pathsep + env.get("PATH", "")
    plugin_dir = ROOT / "plugins" / "desqueeze"
    with tempfile.TemporaryDirectory(prefix="m6ga-desqueeze-") as temporary:
        exe = Path(temporary) / (
            "desqueeze_policy_test.exe" if os.name == "nt"
            else "desqueeze_policy_test"
        )
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(plugin_dir / "include"),
            str(plugin_dir / "src" / "desqueeze_policy.c"),
            str(ROOT / "tests" / "desqueeze_policy_test.c"),
            "-o", str(exe),
        ]
        built = subprocess.run(command, capture_output=True, text=True,
                               env=env, timeout=120)
        detail = (built.stdout + built.stderr).strip()
        check("desqueeze: policy host tests compile", built.returncode == 0,
              detail[:400])
        if built.returncode != 0:
            return
        result = subprocess.run([str(exe)], capture_output=True, text=True,
                                env=env, timeout=30)
        lines = (result.stdout + result.stderr).splitlines()
        passed = sum(1 for line in lines if line.startswith("PASS "))
        failed_lines = [line for line in lines if line.startswith("FAIL ")]
        ok = result.returncode == 0 and passed > 0 and not failed_lines
        summary = f"{passed}/{passed + len(failed_lines)} cases"
        if not ok:
            first = (
                failed_lines[0] if failed_lines
                else (result.stderr.strip() or f"exit {result.returncode}")
            )
            summary += f"; {first}"
        check("desqueeze: policy host tests", ok, summary)


def run_module_host_test(plugin_id: str, test_name: str,
                         includes: tuple[str, ...] = ()) -> None:
    """Build one plugin with a host test of its service calls, and run it."""
    sdk_dir = os.environ.get("FENESTRA_SDK_DIR")
    if not sdk_dir:
        print(f"[SKIP] {plugin_id}: module host test "
              "(set FENESTRA_SDK_DIR to an exported SDK)")
        return
    compiler = find_c_compiler()
    check(f"{plugin_id}: C compiler available", compiler is not None)
    if compiler is None:
        return
    plugin = ROOT / "plugins" / plugin_id
    with tempfile.TemporaryDirectory(prefix="m6ga-module-") as temporary:
        binary = Path(temporary) / "module_test.exe"
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(Path(sdk_dir) / "include"), "-I", str(plugin / "include"),
            "-I", str(ROOT / "include"),
            *(item for path in includes for item in ("-I", str(ROOT / path))),
            *(str(path) for path in sorted((plugin / "src").glob("*.c"))),
            str(ROOT / "tests" / test_name), "-o", str(binary),
        ]
        built = subprocess.run(command, cwd=ROOT, capture_output=True,
                               text=True, timeout=120)
        check(f"{plugin_id}: module host test builds", built.returncode == 0,
              (built.stdout + built.stderr).strip()[:400])
        if built.returncode != 0:
            return
        result = subprocess.run([str(binary)], cwd=ROOT, capture_output=True,
                                text=True, timeout=30)
        lines = (result.stdout + result.stderr).splitlines()
        failed = [line for line in lines if line.startswith("FAIL ")]
        check(f"{plugin_id}: module host test", result.returncode == 0,
              "; ".join(failed[:3] or lines[-1:]))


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
        plugin_dir = ROOT / "plugins" / spec.get("plugin", plugin)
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


def test_raw_precapture_module_contract() -> None:
    sdk = os.environ.get("FENESTRA_SDK_DIR")
    if not sdk:
        return
    include = Path(sdk) / "include"
    compiler = find_c_compiler()
    check("raw_precapture: module contract compiler available",
          compiler is not None and (include / "fenestra_sdk.h").is_file())
    if compiler is None or not (include / "fenestra_sdk.h").is_file():
        return
    plugin = ROOT / "plugins" / "raw_precapture"
    with tempfile.TemporaryDirectory(prefix="raw-precapture-module-") as temporary:
        exe = Path(temporary) / (
            "raw_precapture_module_contract_test.exe" if os.name == "nt"
            else "raw_precapture_module_contract_test"
        )
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(include), "-I", str(plugin / "include"),
            "-I", str(ROOT / "include"),
            str(plugin / "src" / "module.c"),
            str(plugin / "src" / "raw_pc_ring.c"),
            str(plugin / "src" / "raw_pc_policy.c"),
            str(ROOT / "tests" / "raw_precapture_module_contract_test.c"),
            "-o", str(exe),
        ]
        built = subprocess.run(command, capture_output=True, text=True,
                               timeout=120)
        detail = (built.stdout + built.stderr).strip()
        check("raw_precapture: module contract test builds",
              built.returncode == 0, detail[-400:])
        if built.returncode != 0:
            return
        result = subprocess.run([str(exe)], capture_output=True, text=True,
                                timeout=30)
        lines = (result.stdout + result.stderr).splitlines()
        passed = sum(1 for line in lines if line.startswith("PASS "))
        failed_lines = [line for line in lines if line.startswith("FAIL ")]
        summary = f"{passed}/{passed + len(failed_lines)} cases"
        check("raw_precapture: module service contract",
              result.returncode == 0 and passed > 0 and not failed_lines,
              summary)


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
        include_name = {
            "cfgmenu": "cfgmenu_menu.h",
            "prores_ctrl": "prc_menu.h",
        }.get(plugin, "vcl_menu.h")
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


def test_photo_tools_module_contract() -> None:
    sdk = os.environ.get("FENESTRA_SDK_DIR")
    if not sdk:
        print("[SKIP] photo_tools: module contract test "
              "(FENESTRA_SDK_DIR not set)")
        return
    include = Path(sdk) / "include"
    compiler = find_c_compiler()
    check("photo_tools: module contract compiler available",
          compiler is not None and (include / "fenestra_sdk.h").is_file())
    if compiler is None or not (include / "fenestra_sdk.h").is_file():
        return
    plugin = ROOT / "plugins" / "photo_tools"
    env = os.environ.copy()
    env["PATH"] = (str(Path(compiler).resolve().parent) + os.pathsep +
                   env.get("PATH", ""))
    with tempfile.TemporaryDirectory(prefix="m6ga-photo-tools-") as temporary:
        exe = Path(temporary) / (
            "photo_tools_module_contract_test.exe" if os.name == "nt"
            else "photo_tools_module_contract_test")
        built = subprocess.run([
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(include), "-I", str(plugin / "include"),
            "-I", str(ROOT / "include"),
            str(plugin / "src" / "module.c"),
            str(plugin / "src" / "photo_tools_policy.c"),
            str(plugin / "src" / "xmp_meta_core.c"),
            str(ROOT / "tests" / "photo_tools_module_contract_test.c"),
            "-o", str(exe),
        ], capture_output=True, text=True, timeout=120, env=env)
        detail = (built.stdout + built.stderr).strip()
        check("photo_tools: module contract test compiles",
              built.returncode == 0, detail[-400:])
        if built.returncode != 0:
            return
        result = subprocess.run([str(exe)], capture_output=True, text=True,
                                timeout=30, env=env)
        lines = (result.stdout + result.stderr).splitlines()
        failed = [line for line in lines if line.startswith("FAIL ")]
        check("photo_tools: module contract",
              result.returncode == 0 and not failed,
              failed[0] if failed else (lines[-1] if lines else ""))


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
            str(plugin / "src" / "lut_config.c"),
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


def test_fn3_policy_host() -> None:
    compiler = find_c_compiler()
    check("fn3: host C compiler available", compiler is not None)
    if compiler is None:
        return
    plugin = ROOT / "plugins" / "fn3"
    with tempfile.TemporaryDirectory(prefix="m6ga-fn3-") as temporary:
        exe = Path(temporary) / ("fn3_policy_test.exe" if os.name == "nt"
                                 else "fn3_policy_test")
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(plugin / "include"),
            str(plugin / "src" / "fn3_policy.c"),
            str(ROOT / "tests" / "fn3_policy_test.c"),
            "-o", str(exe),
        ]
        built = subprocess.run(command, cwd=ROOT, capture_output=True,
                               text=True, timeout=120)
        check("fn3: policy test builds", built.returncode == 0,
              (built.stdout + built.stderr).strip()[:400])
        if built.returncode != 0:
            return
        result = subprocess.run([str(exe)], cwd=ROOT, capture_output=True,
                                text=True, timeout=30)
        check("fn3: policy test", result.returncode == 0 and "PASS " in result.stdout,
              (result.stdout + result.stderr).strip())


def test_ai_model_switch_policy_host() -> None:
    compiler = find_c_compiler()
    check("ai_model_switch: host C compiler available", compiler is not None)
    if compiler is None:
        return
    plugin = ROOT / "plugins" / "ai_model_switch"
    with tempfile.TemporaryDirectory(prefix="m6ga-ai-model-") as temporary:
        exe = Path(temporary) / ("ai_models_policy_test.exe" if os.name == "nt"
                                 else "ai_models_policy_test")
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(plugin / "include"),
            "-I", str(ROOT / "tests" / "fixtures"),
            str(plugin / "src" / "ai_models_policy.c"),
            str(ROOT / "tests" / "ai_models_policy_test.c"),
            "-o", str(exe),
        ]
        built = subprocess.run(command, cwd=ROOT, capture_output=True,
                               text=True, timeout=120)
        check("ai_model_switch: policy test builds", built.returncode == 0,
              (built.stdout + built.stderr).strip()[:400])
        if built.returncode != 0:
            return
        result = subprocess.run([str(exe)], cwd=ROOT, capture_output=True,
                                text=True, timeout=30)
        check("ai_model_switch: policy test",
              result.returncode == 0 and "PASS " in result.stdout,
              (result.stdout + result.stderr).strip())


def test_zh_font_policy_host() -> None:
    compiler = find_c_compiler()
    check("zh_font: host C compiler available", compiler is not None)
    if compiler is None:
        return
    plugin = ROOT / "plugins" / "zh_font"
    with tempfile.TemporaryDirectory(prefix="m6ga-zh-font-") as temporary:
        exe = Path(temporary) / ("zh_font_policy_test.exe" if os.name == "nt"
                                 else "zh_font_policy_test")
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(plugin / "include"),
            str(plugin / "src" / "zh_font_policy.c"),
            str(ROOT / "tests" / "zh_font_policy_test.c"),
            "-o", str(exe),
        ]
        built = subprocess.run(command, cwd=ROOT, capture_output=True,
                               text=True, timeout=120)
        check("zh_font: policy test builds", built.returncode == 0,
              (built.stdout + built.stderr).strip()[:400])
        if built.returncode != 0:
            return
        result = subprocess.run([str(exe)], cwd=ROOT, capture_output=True,
                                text=True, timeout=30)
        check("zh_font: policy test",
              result.returncode == 0 and "PASS " in result.stdout,
              (result.stdout + result.stderr).strip())


def test_noise_filter_policy_host() -> None:
    compiler = find_c_compiler()
    check("noise_filter: host C compiler available", compiler is not None)
    if compiler is None:
        return
    plugin = ROOT / "plugins" / "noise_filter"
    with tempfile.TemporaryDirectory(prefix="m6ga-noise-filter-") as temporary:
        exe = Path(temporary) / ("noise_filter_policy_test.exe" if os.name == "nt"
                                 else "noise_filter_policy_test")
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(plugin / "include"),
            str(plugin / "src" / "noise_filter_policy.c"),
            str(ROOT / "tests" / "noise_filter_policy_test.c"),
            "-o", str(exe),
        ]
        built = subprocess.run(command, cwd=ROOT, capture_output=True,
                               text=True, timeout=120)
        check("noise_filter: policy test builds", built.returncode == 0,
              (built.stdout + built.stderr).strip()[:400])
        if built.returncode != 0:
            return
        result = subprocess.run([str(exe)], cwd=ROOT, capture_output=True,
                                text=True, timeout=30)
        check("noise_filter: policy test",
              result.returncode == 0 and "PASS " in result.stdout,
              (result.stdout + result.stderr).strip())


def test_log_icons() -> None:
    plugin = ROOT / "plugins" / "video_color_lut"
    with tempfile.TemporaryDirectory(prefix="m6ga-log-icons-") as tmp:
        header = Path(tmp) / "vcl_log_png.h"
        built = subprocess.run(
            [sys.executable, "-B",
             str(plugin / "tools" / "make_log_icons.py"),
             "--out", str(Path(tmp) / "png"),
             "--header", str(header)],
            cwd=ROOT, capture_output=True, text=True, timeout=120)
        same = (built.returncode == 0 and header.exists() and
                header.read_bytes() ==
                (plugin / "include" / "vcl_log_png.h").read_bytes())
        check("video_color_lut: Log display icons regenerate from geometry",
              same, (built.stdout + built.stderr).strip()[:200])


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
    test_no_route_assembler()
    test_video_color_lut_contract()
    test_video_color_lut_host()
    test_h265_quality_policy()
    test_h265_quality_module()
    test_prores_policy_host()
    test_prores_record_policy_host()
    test_prores_module_contract()
    test_r3d_ne_policy_host()
    test_nraw_tier_policy_host()
    test_nraw_tier_module_host()
    test_menu2_toggle_sequence()
    test_with_sdk("menu2 toggle: the row follows the saved switch",
                  "menu2_toggle_gate_test.c")
    test_with_sdk("theme: reading again keeps the waiting choice",
                  "theme_module_test.c",
                  ("plugins/theme/include", "plugins/theme/include/common"))
    test_opengate_policy()
    test_desqueeze_policy_host()
    run_module_host_test("compose", "compose_module_contract_test.c")
    run_module_host_test("desqueeze", "desqueeze_module_contract_test.c")
    run_module_host_test("wav_shutter", "wav_shutter_module_test.c")
    run_module_host_test("battery_guard", "battery_guard_module_test.c")
    run_module_host_test("fn3", "fn3_module_test.c", ("tests/stubs/fn3",))
    run_module_host_test("nlog_nr", "nlog_nr_module_test.c")
    run_module_host_test("photo_enhance", "photo_enhance_module_test.c")
    run_module_host_test("pixel_shift", "pixel_shift_module_test.c")
    run_module_host_test("debug_bridge", "debug_bridge_module_test.c")
    run_module_host_test("r3d_ne", "r3d_ne_module_test.c")
    run_module_host_test("gyro_sidecar", "gyro_sidecar_module_test.c")
    run_module_host_test("video_color_lut",
                         "video_color_lut_startup_resilience_test.c")
    run_module_host_test("ai_model_switch", "ai_model_switch_module_test.c",
                         ("tests/fixtures",))
    test_service_contracts()
    test_policy_hosts()
    test_raw_precapture_module_contract()
    test_menu_v2_contracts()
    test_photo_tools_module_contract()
    test_menu_module_contracts()
    test_fn3_policy_host()
    test_ai_model_switch_policy_host()
    test_zh_font_policy_host()
    test_noise_filter_policy_host()
    test_log_icons()
    test_public_export_gate()
    print()
    if failures:
        print(f"{len(failures)} check(s) failed: {failures}")
        return 1
    print(
        f"all host checks passed ({passed_checks} checks, "
        f"{sum(host_cases.values())} batch-2 host cases across "
        f"{len(host_cases)} plugins)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
