#!/usr/bin/env python3
"""Clean-room PC helper to validate and organize .cube 3D LUT files onto a card.

Uses only the Python standard library.
Validates:
  - UTF-8 / ASCII text content (rejects binary / NUL bytes)
  - File size limit (default 16 MiB)
  - ASCII-safe filename (ending in .cube, no '..')
  - LUT_3D_SIZE in 2..65 (rejects LUT_1D_SIZE)
  - Optional DOMAIN_MIN / DOMAIN_MAX validity (3 finite floats, min < max)
  - Exact RGB triplet row count == LUT_3D_SIZE ** 3

Installs into:
  - <card-root>/FENESTRA/LUTS/ (categorized subfolder or flat mode)
  - Optionally mirrors flat copies into <card-root>/NLOG/ (--nlog)
"""

from __future__ import annotations

import argparse
import math
import re
import shutil
import sys
from dataclasses import dataclass
from pathlib import Path

MIN_LUT_SIZE = 2
MAX_LUT_SIZE = 65
DEFAULT_MAX_MB = 16.0
DEFAULT_MAX_NAME_LEN = 63
SAFE_CUBE_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]*\.cube$", re.IGNORECASE)
SAFE_DIR_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_-]*$")
LUTS_SUBDIR = Path("FENESTRA") / "LUTS"
NLOG_SUBDIR = Path("NLOG")


class LutToolError(ValueError):
    """Raised when a .cube LUT or target path fails validation."""


@dataclass(frozen=True)
class LutInfo:
    path: Path
    size: int
    rows: int
    title: str | None
    file_bytes: int
    domain_min: tuple[float, float, float]
    domain_max: tuple[float, float, float]


def reject_traversal(path: Path, label: str) -> Path:
    if ".." in path.parts:
        raise LutToolError(f"{label} 不允许包含 '..' 路径组件: {path}")
    return path


def validate_safe_cube_name(name: str, max_len: int = DEFAULT_MAX_NAME_LEN) -> str:
    if not name or "/" in name or "\\" in name or ".." in name:
        raise LutToolError(f"非法文件名（禁止路径分隔符或 '..'）: {name!r}")
    try:
        name.encode("ascii")
    except UnicodeEncodeError as exc:
        raise LutToolError(f"文件名必须为纯 ASCII: {name!r}") from exc
    if len(name) > max_len:
        raise LutToolError(f"文件名长度 {len(name)} 超过上限 {max_len} 字符: {name!r}")
    if not SAFE_CUBE_RE.match(name):
        raise LutToolError(f"文件名仅允许 [A-Za-z0-9._-] 且须以 .cube 结尾: {name!r}")
    return name


def sanitize_category(name: str) -> str:
    cleaned = re.sub(r"[^A-Za-z0-9_-]+", "_", name.strip())
    cleaned = re.sub(r"_+", "_", cleaned).strip("_-")
    if not cleaned or not SAFE_DIR_RE.match(cleaned) or len(cleaned) > 32:
        raise LutToolError(f"非法分类目录名: {name!r}")
    return cleaned


def _parse_triplet(tokens: list[str], line_no: int, label: str) -> tuple[float, float, float]:
    if len(tokens) != 3:
        raise LutToolError(f"第 {line_no} 行 {label} 需要 3 个浮点数，实际 {len(tokens)} 个")
    values: list[float] = []
    for tok in tokens:
        try:
            v = float(tok)
        except ValueError as exc:
            raise LutToolError(f"第 {line_no} 行 {label} 包含非法数字: {tok!r}") from exc
        if not math.isfinite(v):
            raise LutToolError(f"第 {line_no} 行 {label} 包含非有限数值: {tok!r}")
        values.append(v)
    return (values[0], values[1], values[2])


def validate_cube_file(
    path: Path,
    *,
    max_mb: float = DEFAULT_MAX_MB,
    max_name_len: int = DEFAULT_MAX_NAME_LEN,
    check_name: bool = True,
) -> LutInfo:
    if path.is_symlink():
        raise LutToolError(f"不允许符号链接文件: {path}")
    if not path.is_file():
        raise LutToolError(f"文件不存在: {path}")
    if path.suffix.lower() != ".cube":
        raise LutToolError(f"仅支持 .cube 文件: {path.name}")
    if check_name:
        validate_safe_cube_name(path.name, max_len=max_name_len)

    max_bytes = int(max_mb * 1024 * 1024)
    if max_bytes <= 0:
        raise LutToolError("--max-mb 必须大于 0")
    size_bytes = path.stat().st_size
    if size_bytes == 0:
        raise LutToolError("文件为空")
    if size_bytes > max_bytes:
        raise LutToolError(
            f"文件大小 {size_bytes} B 超过上限 {max_bytes} B ({max_mb:.1f} MiB)"
        )

    raw = path.read_bytes()
    if b"\x00" in raw:
        raise LutToolError("检测到 NUL 字节，不是合法文本 .cube 文件")
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise LutToolError(f"文件不是有效 UTF-8 文本: {exc}") from exc

    lut_size: int | None = None
    title: str | None = None
    domain_min: tuple[float, float, float] = (0.0, 0.0, 0.0)
    domain_max: tuple[float, float, float] = (1.0, 1.0, 1.0)
    data_rows = 0

    for line_no, raw_line in enumerate(text.splitlines(), 1):
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        upper = line.upper()
        if upper.startswith("TITLE"):
            if data_rows > 0:
                raise LutToolError(f"第 {line_no} 行 TITLE 出现在数据行之后")
            title = line[5:].strip().strip('"')
            continue
        if upper.startswith("LUT_1D_SIZE"):
            raise LutToolError(f"第 {line_no} 行检测到 LUT_1D_SIZE，当前仅支持 3D LUT")
        if upper.startswith("LUT_3D_SIZE"):
            if data_rows > 0:
                raise LutToolError(f"第 {line_no} 行 LUT_3D_SIZE 出现在数据行之后")
            if lut_size is not None:
                raise LutToolError(f"第 {line_no} 行重复声明 LUT_3D_SIZE")
            parts = line.split()
            if len(parts) != 2:
                raise LutToolError(f"第 {line_no} 行 LUT_3D_SIZE 格式错误: {line!r}")
            try:
                lut_size = int(parts[1])
            except ValueError as exc:
                raise LutToolError(f"第 {line_no} 行 LUT_3D_SIZE 不是整数: {parts[1]!r}") from exc
            if lut_size < MIN_LUT_SIZE or lut_size > MAX_LUT_SIZE:
                raise LutToolError(
                    f"LUT_3D_SIZE={lut_size} 超出范围 {MIN_LUT_SIZE}..{MAX_LUT_SIZE}"
                )
            continue
        if upper.startswith("DOMAIN_MIN"):
            if data_rows > 0:
                raise LutToolError(f"第 {line_no} 行 DOMAIN_MIN 出现在数据行之后")
            domain_min = _parse_triplet(line.split()[1:], line_no, "DOMAIN_MIN")
            continue
        if upper.startswith("DOMAIN_MAX"):
            if data_rows > 0:
                raise LutToolError(f"第 {line_no} 行 DOMAIN_MAX 出现在数据行之后")
            domain_max = _parse_triplet(line.split()[1:], line_no, "DOMAIN_MAX")
            continue
        if upper.startswith("LUT_3D_INPUT_RANGE") or upper.startswith("LUT_1D_INPUT_RANGE"):
            raise LutToolError(f"第 {line_no} 行不支持的指令: {line.split()[0]}")

        if lut_size is None:
            raise LutToolError(f"第 {line_no} 行在声明 LUT_3D_SIZE 前出现了数据行")
        _parse_triplet(line.split(), line_no, "RGB 数据")
        data_rows += 1

    if lut_size is None:
        raise LutToolError("缺少必需的 LUT_3D_SIZE 声明")
    for ch in range(3):
        if domain_min[ch] >= domain_max[ch]:
            raise LutToolError(
                f"DOMAIN_MIN[{ch}]={domain_min[ch]} 必须小于 DOMAIN_MAX[{ch}]={domain_max[ch]}"
            )
    expected_rows = lut_size ** 3
    if data_rows != expected_rows:
        raise LutToolError(
            f"数据行数不完整：LUT_3D_SIZE={lut_size} 期望 {expected_rows} 行，实际 {data_rows} 行"
        )
    return LutInfo(
        path=path,
        size=lut_size,
        rows=data_rows,
        title=title,
        file_bytes=size_bytes,
        domain_min=domain_min,
        domain_max=domain_max,
    )


def collect_cube_sources(sources: list[Path]) -> list[tuple[Path, str | None]]:
    """Collect (cube_path, inferred_category) tuples from files or directories."""
    items: list[tuple[Path, str | None]] = []
    for src in sources:
        reject_traversal(src, "输入路径")
        if src.is_symlink():
            raise LutToolError(f"不允许符号链接源路径: {src}")
        if src.is_file():
            items.append((src, None))
        elif src.is_dir():
            base = src.resolve()
            for candidate in sorted(base.rglob("*")):
                if candidate.is_symlink() or not candidate.is_file():
                    continue
                if candidate.suffix.lower() != ".cube":
                    continue
                rel = candidate.relative_to(base)
                category = sanitize_category(rel.parts[0]) if len(rel.parts) > 1 else None
                items.append((candidate, category))
        else:
            raise LutToolError(f"源路径不存在: {src}")
    return items


def _ensure_within(target: Path, root: Path) -> Path:
    resolved_root = root.resolve()
    resolved_target = target.resolve()
    try:
        resolved_target.relative_to(resolved_root)
    except ValueError as exc:
        raise LutToolError(f"目标路径越界: {resolved_target}") from exc
    return resolved_target


def plan_install(
    items: list[tuple[Path, str | None]],
    card_root: Path,
    *,
    mode: str,
    explicit_category: str | None,
    include_nlog: bool,
    max_mb: float,
    max_name_len: int,
) -> list[tuple[LutInfo, list[Path]]]:
    reject_traversal(card_root, "存储卡根目录")
    forced_cat = sanitize_category(explicit_category) if explicit_category else None
    seen_targets: set[Path] = set()
    plan: list[tuple[LutInfo, list[Path]]] = []

    for src, inferred_cat in items:
        info = validate_cube_file(src, max_mb=max_mb, max_name_len=max_name_len, check_name=True)
        targets: list[Path] = []
        if mode == "categorized":
            cat = forced_cat or inferred_cat
            rel_lut = LUTS_SUBDIR / cat / src.name if cat else LUTS_SUBDIR / src.name
        else:
            rel_lut = LUTS_SUBDIR / src.name
        lut_dest = _ensure_within(card_root / rel_lut, card_root)
        if lut_dest in seen_targets:
            raise LutToolError(f"检测到目标文件名冲突: {lut_dest}")
        seen_targets.add(lut_dest)
        targets.append(lut_dest)

        if include_nlog:
            nlog_dest = _ensure_within(card_root / NLOG_SUBDIR / src.name, card_root)
            if nlog_dest in seen_targets:
                raise LutToolError(f"检测到 NLOG 目标文件名冲突: {nlog_dest}")
            seen_targets.add(nlog_dest)
            targets.append(nlog_dest)

        plan.append((info, targets))
    return plan


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=".cube 3D LUT 校验与存储卡整理工具（纯标准库，输出 FENESTRA/LUTS/ 与可选 NLOG/）"
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_val = sub.add_parser("validate", help="校验 .cube 3D LUT 文件或目录")
    p_val.add_argument("sources", nargs="+", type=Path, help=".cube 文件或目录")
    p_val.add_argument("--max-mb", type=float, default=DEFAULT_MAX_MB, help="单文件大小上限 MiB（默认 16）")
    p_val.add_argument("--max-name-len", type=int, default=DEFAULT_MAX_NAME_LEN, help="文件名长度上限（默认 63）")
    p_val.add_argument("--skip-name-check", action="store_true", help="跳过 ASCII 文件名规则校验")

    p_inst = sub.add_parser("install", help="校验并整理 .cube 到 <card-root>/FENESTRA/LUTS/（可选 NLOG/）")
    p_inst.add_argument("sources", nargs="+", type=Path, help=".cube 文件或目录")
    p_inst.add_argument("--card-root", type=Path, required=True, help="存储卡根目录")
    p_inst.add_argument(
        "--mode",
        choices=("categorized", "flat"),
        default="categorized",
        help="categorized 保留一级分类子目录，flat 平铺到 FENESTRA/LUTS/",
    )
    p_inst.add_argument("--category", default=None, help="为 categorized 模式指定统一分类子目录")
    p_inst.add_argument("--nlog", action="store_true", help="同时平铺一份到 <card-root>/NLOG/")
    p_inst.add_argument("--max-mb", type=float, default=DEFAULT_MAX_MB, help="单文件大小上限 MiB（默认 16）")
    p_inst.add_argument("--max-name-len", type=int, default=DEFAULT_MAX_NAME_LEN, help="文件名长度上限（默认 63）")
    p_inst.add_argument("--overwrite", action="store_true", help="允许覆盖目标位置已存在的同名文件")
    p_inst.add_argument("--dry-run", action="store_true", help="仅校验并打印计划，不写入文件")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        if args.command == "validate":
            items = collect_cube_sources(args.sources)
            if not items:
                raise LutToolError("未找到任何 .cube 文件")
            rc = 0
            for path, _ in items:
                try:
                    info = validate_cube_file(
                        path,
                        max_mb=args.max_mb,
                        max_name_len=args.max_name_len,
                        check_name=not args.skip_name_check,
                    )
                    print(
                        f"OK {info.path} | {info.size}^3 ({info.rows} rows) | "
                        f"{info.file_bytes} B"
                    )
                except LutToolError as exc:
                    print(f"FAIL {path}: {exc}", file=sys.stderr)
                    rc = 1
            return rc

        if args.command == "install":
            items = collect_cube_sources(args.sources)
            if not items:
                raise LutToolError("未找到任何 .cube 文件")
            plan = plan_install(
                items,
                args.card_root,
                mode=args.mode,
                explicit_category=args.category,
                include_nlog=args.nlog,
                max_mb=args.max_mb,
                max_name_len=args.max_name_len,
            )
            if not args.overwrite:
                for _, targets in plan:
                    for dest in targets:
                        if dest.exists():
                            raise LutToolError(f"目标文件已存在（使用 --overwrite 覆盖）: {dest}")
            for info, targets in plan:
                for dest in targets:
                    if args.dry_run:
                        print(f"PLAN {info.path} ({info.size}^3) -> {dest}")
                    else:
                        dest.parent.mkdir(parents=True, exist_ok=True)
                        shutil.copy2(info.path, dest)
                        print(f"COPY {info.path} ({info.size}^3) -> {dest}")
            return 0
    except LutToolError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
