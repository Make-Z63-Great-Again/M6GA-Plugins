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
    "facereg": {
        "sources": ("src/people.c", "src/face_model.c"),
        "harness": "facereg_people_test.c",
        "flags": ("-Wconversion", "-Wshadow"),
        "summary": re.compile(r"facereg people: (?P<passed>\d+)/(?P<total>\d+) passed"),
        "minimum": 150,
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
        # Format protection is the one switch that starts on: it only keeps files.
        check(f"{tag}: default {'on' if tag == 'safe_format' else 'off'}",
              switch.get("default") is (tag == "safe_format"),
              f"default={switch.get('default')}")
        asked = int(manifest.get("required", "0"), 16)
        source = "".join(p.read_text(encoding="utf-8-sig") for p in
                         sorted((plugin_dir / "src").glob("*.c")) +
                         sorted((plugin_dir / "include").glob("*.h")))
        row_id = manifest.get("menu", {}).get("id")
        check(f"{tag}: menu id is a row the plugin declares",
              row_id is None or f'"{row_id}"' in source, f"id={row_id}")
        if tag in ("nraw_tier", "wav_shutter"):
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


def test_public_export_gate() -> None:
    result = subprocess.run(
        [sys.executable, "-B", str(ROOT / "tools" / "check_public_export.py")],
        capture_output=True, text=True)
    check("check_public_export.py 0 violations", result.returncode == 0,
          (result.stdout + result.stderr).strip().splitlines()[-1]
          if (result.stdout + result.stderr).strip() else "")


PORTABLE_MOCKS = {
    # plugin: (the Port's side for the test Core, seconds of camera time, what the output must contain)
    "guide": ("mock_guide.c", 30, "dot at"),
    "shutter": ("mock_wavs.c", 20, "快门声"),
    "vorient": ("mock_orientation.c", 20, "PORT direction 4"),
    "recfx": ("mock_record.c", 20, "PORT channels 1"),
    "facereg": ("mock_subjects.c", 20, "还没有登记"),
    "hlrange": ("mock_highlight.c", 20, "PORT extra 0"),
    "filmlook": ("mock_photo.c", 90, "photos 14 of 14, whole 13"),
    "photofx": ("mock_photo.c", 90, "photos 14 of 14, whole 13"),
    "photolut": ("mock_photo.c", 90, "photos 14 of 14, whole 13"),
}
# the photo modules: (whole-picture code to compare with, settings)
PORTABLE_PHOTO = {
    "filmlook": ("mock_expect.c", "452"),
    "photofx": ("mock_expect_fx.c", "221"),
    "photolut": ("mock_expect_lut.c", "S1L0"),
}


def write_photo_card(plugin_id: str, folder: Path) -> None:
    setting = PORTABLE_PHOTO[plugin_id][1]
    if plugin_id == "photolut":
        (folder / "LUTS/NLOG").mkdir(parents=True)
        q = 8.0
        lines = ['TITLE "made"', "LUT_3D_SIZE 9"]
        for b in range(9):
            for g in range(9):
                for r in range(9):
                    mean = (r + 2 * g + b) / 4 / q
                    lines.append(" ".join(f"{mean + 1.2 * (v / q - mean):.6f}" for v in (r, g, b)))
        (folder / "LUTS/MADE.cube").write_text("\r\n".join(lines) + "\r\n", newline="")
        setting += "\r\nMADE.cube\r\n"
    (folder / f"{plugin_id.upper()}.CFG").write_text(setting + "\r\n", newline="")


def test_portable_modules() -> None:
    """Whole modules against a small Core on this PC (tests/portable/mock_core.c, Windows fibers)."""
    sdk = find_nraw_sdk()
    if sdk is None or os.name != "nt" or not shutil.which("gcc"):
        print("[SKIP] portable modules (needs FENESTRA_SDK_DIR, Windows and gcc)")
        return
    mocks = ROOT / "tests" / "portable"
    for plugin_id, (mock, seconds, wanted) in PORTABLE_MOCKS.items():
        plugin = ROOT / "plugins" / plugin_id
        with tempfile.TemporaryDirectory(prefix="m6ga-portable-") as tmp:
            exe = Path(tmp) / "module.exe"
            (Path(tmp) / "card" / "FENESTRA").mkdir(parents=True)
            extra = []
            photo = PORTABLE_PHOTO.get(plugin_id)
            if photo:
                extra = [str(mocks / photo[0]), "-DFXP_TEST_SEED=9u"]
                write_photo_card(plugin_id, Path(tmp) / "card/FENESTRA")
            built = subprocess.run(
                ["gcc", "-O2", "-Wall", "-Wextra", "-DFX_PORTABLE=1", "-I", str(sdk / "include"),
                 *(f"-I{plugin / d}" for d in ("include", "include/common", "src", "src/core")),
                 "-I", str(mocks), str(mocks / "mock_core.c"), str(mocks / mock), *extra,
                 *(str(p) for p in sorted((plugin / "src").rglob("*.c"))), "-o", str(exe)],
                capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=120)
            check(f"{plugin_id}: builds against the test Core", built.returncode == 0,
                  built.stderr.strip()[-300:])
            if built.returncode:
                continue
            env = dict(os.environ, MOCK_SET=photo[1] if photo else "", MOCK_ALL="1", MOCK_PHOTO="ok",
                       MOCK_CARD=str(Path(tmp) / "card/FENESTRA"))
            keys = [] if photo else ["press", "0", "at", "5000"]
            run = subprocess.run([str(exe), "card", "full", "v2", str(seconds), *keys], cwd=tmp, env=env,
                                 capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=170)
            check(f"{plugin_id}: runs against the test Core",
                  run.returncode == 0 and "failures 0" in run.stdout and wanted in run.stdout,
                  run.stdout.strip()[-200:])


def main() -> int:
    release_by_id = test_release_schema()
    test_plugin_manifests(release_by_id)
    test_no_bare_addresses()
    test_no_route_assembler()
    test_video_color_lut_contract()
    test_video_color_lut_host()
    test_r3d_ne_policy_host()
    test_nraw_tier_policy_host()
    test_nraw_tier_module_host()
    test_menu2_toggle_sequence()
    test_with_sdk("menu2 toggle: the row follows the saved switch",
                  "menu2_toggle_gate_test.c")
    test_with_sdk("theme: reading again keeps the waiting choice",
                  "theme_module_test.c",
                  ("plugins/theme/include", "plugins/theme/include/common"))
    run_module_host_test("compose", "compose_module_contract_test.c")
    run_module_host_test("wav_shutter", "wav_shutter_module_test.c")
    run_module_host_test("battery_guard", "battery_guard_module_test.c")
    run_module_host_test("fn3", "fn3_module_test.c", ("tests/stubs/fn3",))
    run_module_host_test("photo_enhance", "photo_enhance_module_test.c")
    run_module_host_test("pixel_shift", "pixel_shift_module_test.c")
    run_module_host_test("debug_bridge", "debug_bridge_module_test.c")
    run_module_host_test("r3d_ne", "r3d_ne_module_test.c")
    run_module_host_test("gyro_sidecar", "gyro_sidecar_module_test.c")
    run_module_host_test("video_color_lut",
                         "video_color_lut_startup_resilience_test.c")
    run_module_host_test("ai_model_switch", "ai_model_switch_module_test.c",
                         ("tests/fixtures",))
    test_portable_modules()
    test_service_contracts()
    test_policy_hosts()
    test_menu_v2_contracts()
    test_photo_tools_module_contract()
    test_menu_module_contracts()
    test_fn3_policy_host()
    test_ai_model_switch_policy_host()
    test_zh_font_policy_host()
    test_noise_filter_policy_host()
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
