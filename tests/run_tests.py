#!/usr/bin/env python3
"""Host-side checks for the M6GA-Plugins tree.

Validates release.json against plugins/*/plugin.json, scans plugin sources
for bare firmware addresses and route assembly, compiles/runs the pure C
plugin policy tests, and runs the public-export gate. Pure stdlib, no
third-party deps.
"""

from __future__ import annotations

import json
import math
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
EXPECTED_VCL_SERVICES = {
    "z63.log_curve", "z63.view_assist", "z63.tone", "z63.file",
}
FORBIDDEN_VCL_TOKENS = (
    ("route_asm", re.compile(r"_routes\.S\b")),
    ("cave_write_primitive", re.compile(
        r"\b(?:patch32|patch_block|a64_emit|a64_buf_mov64|z63_fw_addrs|Z63_VA_)\b")),
    ("direct_mmio", re.compile(
        r"\b(?:MMIO|NOR_WRITE)\b|volatile\s+uint(?:8|16|32)_t\s*\*")),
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


def test_no_route_assembler() -> None:
    routes = sorted(ROOT.glob("plugins/**/*_routes.S"))
    check("no *_routes.S in plugins", not routes,
          "; ".join(p.relative_to(ROOT).as_posix() for p in routes[:5]))


def test_video_color_lut_contract() -> None:
    plugin_dir = ROOT / "plugins" / "video_color_lut"
    manifest = load_json(plugin_dir / "plugin.json")
    if manifest is None:
        return
    check("video_color_lut: requires four SDK services",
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


def test_video_color_lut_curve_formulas() -> None:
    source = (
        ROOT / "plugins" / "video_color_lut" / "src" / "log_curves.c"
    ).read_text(encoding="utf-8")
    for name in ("vcl_log3g10_curve", "vcl_slog3_curve"):
        body = source.split(f"const uint16_t {name}[229] = {{", 1)[1].split(
            "};", 1)[0]
        values = [int(value, 16) for value in re.findall(
            r"0x([0-9A-Fa-f]+)u", body)]
        check(f"video_color_lut: {name} has 229 points", len(values) == 229)
        check(f"video_color_lut: {name} is monotonic",
              values == sorted(values))
        if len(values) == 229:
            if name == "vcl_log3g10_curve":
                def curve(x: float) -> float:
                    return 0.224282 * math.log10(
                        (x + 0.01) * 155.975327 + 1.0)
                expected_codes = [94, 341, 494]
            else:
                def curve(x: float) -> float:
                    if x < 0.01125:
                        return (
                            x * (171.2102946929 - 95.0) / 0.01125 + 95.0
                        ) / 1023.0
                    return (
                        420.0 + 261.5 * math.log10((x + 0.01) / 0.19)
                    ) / 1023.0
                expected_codes = [95, 420, 598]
            expected = [int(math.floor(curve(i / 228.0) * 32768.0 + 0.5))
                        for i in range(229)]
            check(f"video_color_lut: {name} matches source formula",
                  values == expected)

            def code10(x: float) -> int:
                t = x * 228.0
                i = min(int(t), 228)
                v = (values[i] if i == 228 else
                     values[i] + (values[i + 1] - values[i]) * (t - i))
                return int(round(v / 32768.0 * 1023.0))

            check(f"video_color_lut: {name} 0/18/90% code values",
                  [code10(x) for x in (0.0, 0.18, 0.90)] == expected_codes)


def test_video_color_lut_module_contract() -> None:
    sdk = os.environ.get("FENESTRA_SDK_DIR")
    if not sdk:
        return
    include = Path(sdk) / "include"
    compiler = find_compiler()
    check("video_color_lut: module contract compiler available",
          compiler is not None and (include / "fenestra_sdk.h").is_file())
    if compiler is None or not (include / "fenestra_sdk.h").is_file():
        return
    plugin = ROOT / "plugins" / "video_color_lut"
    sources = [
        ROOT / "tests" / "video_color_lut_module_contract_test.c",
        plugin / "src" / "module.c",
        plugin / "src" / "lut3d.c",
        plugin / "src" / "log_curves.c",
        plugin / "src" / "log_interlock.c",
        plugin / "src" / "view_assist_policy.c",
    ]
    with tempfile.TemporaryDirectory(
            prefix="video-color-lut-module-") as temporary:
        exe = Path(temporary) / (
            "video_color_lut_module_contract_test.exe"
            if os.name == "nt" else "video_color_lut_module_contract_test"
        )
        command = [
            compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
            "-Wconversion", "-Wshadow",
            "-I", str(include), "-I", str(plugin / "include"),
            *[str(path) for path in sources], "-o", str(exe),
        ]
        built = subprocess.run(command, capture_output=True, text=True,
                               timeout=120)
        detail = (built.stdout + built.stderr).strip()
        check("video_color_lut: module contract test builds",
              built.returncode == 0, detail[-400:])
        if built.returncode != 0:
            return
        result = subprocess.run([str(exe)], capture_output=True, text=True,
                                timeout=30)
        lines = (result.stdout + result.stderr).splitlines()
        passed = sum(1 for line in lines if line.startswith("PASS "))
        failed_lines = [line for line in lines if line.startswith("FAIL ")]
        summary = f"{passed}/{passed + len(failed_lines)} cases"
        check("video_color_lut: module contract tests pass",
              result.returncode == 0 and passed > 0 and not failed_lines,
              summary)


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
    test_video_color_lut_curve_formulas()
    test_video_color_lut_module_contract()
    test_h265_quality_policy()
    test_prores_policy_host()
    test_r3d_ne_policy_host()
    test_nraw_tier_policy_host()
    test_opengate_policy()
    test_desqueeze_policy_host()
    test_public_export_gate()
    print()
    if failures:
        print(f"{len(failures)} check(s) failed: {failures}")
        return 1
    print(f"all host checks passed ({checks_run} checks)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
