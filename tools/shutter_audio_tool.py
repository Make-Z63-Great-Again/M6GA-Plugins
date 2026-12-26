#!/usr/bin/env python3
"""Clean-room PC helper to convert and validate custom shutter sound WAV files.

Uses only the Python standard library (wave, struct, math, pathlib, argparse).
Converts arbitrary 8-48 kHz uncompressed PCM WAV inputs into the camera-ready
format expected by FENESTRA/SHUTTER_SOUND/:
  - 48000 Hz sample rate
  - 16-bit signed little-endian PCM
  - Stereo (2 channels)
  - Duration <= 1.5 s (<= 72000 frames; <= 288000 PCM bytes, well under the
    524288-byte camera.photo.wav_shutter publish limit)
  - ASCII-safe filename (max 31 chars to fit WAVS_NAME_MAX = 32 incl. NUL)
"""

from __future__ import annotations

import argparse
import math
import re
import struct
import sys
import wave
from dataclasses import dataclass
from pathlib import Path

TARGET_RATE_HZ = 48_000
TARGET_CHANNELS = 2
TARGET_SAMPWIDTH = 2
MIN_INPUT_RATE_HZ = 8_000
MAX_INPUT_RATE_HZ = 48_000
MAX_INPUT_CHANNELS = 8
MAX_DURATION_MS = 1_500.0
MAX_FRAMES = int(TARGET_RATE_HZ * MAX_DURATION_MS / 1_000.0)
MAX_PCM_BYTES = 524_288
MAX_NAME_LEN = 31
SAFE_NAME_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._-]*\.wav$", re.IGNORECASE)
DEST_SUBDIR = Path("FENESTRA") / "SHUTTER_SOUND"


@dataclass(frozen=True)
class WavInfo:
    sample_rate_hz: int
    channels: int
    sampwidth: int
    frames: int
    pcm_bytes: int
    duration_ms: float


class AudioToolError(ValueError):
    """Raised when an input file, filename, or output path fails validation."""


def validate_safe_filename(name: str) -> str:
    """Ensure a filename is ASCII-safe, has no path traversal, and fits WAVS_NAME_MAX."""
    if not name or "/" in name or "\\" in name or ".." in name:
        raise AudioToolError(f"非法文件名（禁止路径分隔符或 '..'）: {name!r}")
    try:
        name.encode("ascii")
    except UnicodeEncodeError as exc:
        raise AudioToolError(f"文件名必须为纯 ASCII: {name!r}") from exc
    if len(name) > MAX_NAME_LEN:
        raise AudioToolError(
            f"文件名长度 {len(name)} 超过上限 {MAX_NAME_LEN} 字符: {name!r}"
        )
    if not SAFE_NAME_RE.match(name):
        raise AudioToolError(
            f"文件名仅允许 [A-Za-z0-9._-] 且须以 .wav 结尾: {name!r}"
        )
    return name


def sanitize_filename(stem: str) -> str:
    """Convert an arbitrary stem into a safe ASCII .wav filename (<= 31 chars)."""
    cleaned = re.sub(r"[^A-Za-z0-9_-]+", "_", stem.strip())
    cleaned = re.sub(r"_+", "_", cleaned).strip("._-")
    if not cleaned:
        cleaned = "shutter"
    max_stem = MAX_NAME_LEN - 4  # reserve ".wav"
    if len(cleaned) > max_stem:
        cleaned = cleaned[:max_stem].rstrip("._-") or "shutter"
    return validate_safe_filename(cleaned + ".wav")


def reject_traversal(path: Path, label: str) -> Path:
    if ".." in path.parts:
        raise AudioToolError(f"{label} 不允许包含 '..' 路径组件: {path}")
    return path


def resolve_dest_path(card_root: Path, filename: str) -> Path:
    """Resolve <card_root>/FENESTRA/SHUTTER_SOUND/<filename> without escaping root."""
    reject_traversal(card_root, "目标根目录")
    safe_name = validate_safe_filename(filename)
    root_resolved = card_root.resolve()
    dest_dir = (root_resolved / DEST_SUBDIR).resolve()
    dest = (dest_dir / safe_name).resolve()
    try:
        dest.relative_to(root_resolved)
    except ValueError as exc:
        raise AudioToolError(f"输出路径越界: {dest}") from exc
    return dest


def _decode_sample(raw: bytes, offset: int, sampwidth: int) -> float:
    if sampwidth == 1:
        return (raw[offset] - 128) / 128.0
    if sampwidth == 2:
        value = struct.unpack_from("<h", raw, offset)[0]
        return value / 32768.0
    if sampwidth == 3:
        b0 = raw[offset]
        b1 = raw[offset + 1]
        b2 = raw[offset + 2]
        value = b0 | (b1 << 8) | (b2 << 16)
        if value & 0x800000:
            value -= 0x1000000
        return value / 8388608.0
    if sampwidth == 4:
        value = struct.unpack_from("<i", raw, offset)[0]
        return value / 2147483648.0
    raise AudioToolError(f"不支持的 PCM 位深: {sampwidth * 8}-bit（仅支持 8/16/24/32-bit）")


def read_pcm_wav(path: Path) -> tuple[int, list[tuple[float, float]]]:
    """Read an 8-48 kHz uncompressed PCM WAV and return (sample_rate, stereo_frames)."""
    if not path.is_file():
        raise AudioToolError(f"输入文件不存在: {path}")
    try:
        with wave.open(str(path), "rb") as wf:
            comptype = wf.getcomptype()
            if comptype != "NONE":
                raise AudioToolError(f"仅支持未压缩 PCM WAV（当前压缩类型: {comptype}）")
            rate = wf.getframerate()
            channels = wf.getnchannels()
            sampwidth = wf.getsampwidth()
            nframes = wf.getnframes()
            raw = wf.readframes(nframes)
    except wave.Error as exc:
        raise AudioToolError(f"无法解析 WAV 文件 {path}: {exc}") from exc

    if rate < MIN_INPUT_RATE_HZ or rate > MAX_INPUT_RATE_HZ:
        raise AudioToolError(
            f"输入采样率 {rate} Hz 超出支持范围 {MIN_INPUT_RATE_HZ}-{MAX_INPUT_RATE_HZ} Hz"
        )
    if channels < 1 or channels > MAX_INPUT_CHANNELS:
        raise AudioToolError(f"不支持的声道数: {channels}（支持 1-{MAX_INPUT_CHANNELS}）")
    if sampwidth not in (1, 2, 3, 4):
        raise AudioToolError(f"不支持的 PCM 位深: {sampwidth * 8}-bit")

    frame_bytes = channels * sampwidth
    actual_frames = len(raw) // frame_bytes
    if actual_frames <= 0:
        raise AudioToolError(f"输入 WAV 不含有效音频帧: {path}")

    stereo: list[tuple[float, float]] = []
    for i in range(actual_frames):
        base = i * frame_bytes
        if channels == 1:
            s = _decode_sample(raw, base, sampwidth)
            stereo.append((s, s))
        elif channels == 2:
            left = _decode_sample(raw, base, sampwidth)
            right = _decode_sample(raw, base + sampwidth, sampwidth)
            stereo.append((left, right))
        else:
            acc = 0.0
            for ch in range(channels):
                acc += _decode_sample(raw, base + ch * sampwidth, sampwidth)
            mono = acc / float(channels)
            stereo.append((mono, mono))
    return rate, stereo


def trim_silence(
    frames: list[tuple[float, float]], threshold_db: float
) -> list[tuple[float, float]]:
    if not frames:
        return frames
    threshold = math.pow(10.0, threshold_db / 20.0)
    first = 0
    while first < len(frames) and max(abs(frames[first][0]), abs(frames[first][1])) < threshold:
        first += 1
    if first >= len(frames):
        raise AudioToolError("静音裁剪后没有剩余有效音频")
    last = len(frames) - 1
    while last > first and max(abs(frames[last][0]), abs(frames[last][1])) < threshold:
        last -= 1
    return frames[first : last + 1]


def slice_frames(
    frames: list[tuple[float, float]],
    sample_rate_hz: int,
    start_ms: float | None,
    end_ms: float | None,
    max_ms: float,
) -> list[tuple[float, float]]:
    if max_ms <= 0.0 or max_ms > MAX_DURATION_MS:
        raise AudioToolError(f"--max-ms 必须在 (0, {MAX_DURATION_MS}] 范围内")
    start_idx = 0
    end_idx = len(frames)
    if start_ms is not None:
        if start_ms < 0.0:
            raise AudioToolError("--start-ms 不能为负数")
        start_idx = min(end_idx, int(round(start_ms * sample_rate_hz / 1_000.0)))
    if end_ms is not None:
        if end_ms <= 0.0:
            raise AudioToolError("--end-ms 必须大于 0")
        end_idx = min(end_idx, int(round(end_ms * sample_rate_hz / 1_000.0)))
    if end_idx <= start_idx:
        raise AudioToolError("裁剪后的音频区间为空，请检查 --start-ms / --end-ms")
    trimmed = frames[start_idx:end_idx]
    max_frames = int(math.floor(max_ms * sample_rate_hz / 1_000.0))
    if len(trimmed) > max_frames:
        trimmed = trimmed[:max_frames]
    return trimmed


def resample_linear(
    frames: list[tuple[float, float]], src_rate: int, dst_rate: int
) -> list[tuple[float, float]]:
    """Linearly resample stereo frames from src_rate to dst_rate."""
    if src_rate == dst_rate or len(frames) <= 1:
        return list(frames)
    ratio = src_rate / float(dst_rate)
    out_len = max(1, int(round(len(frames) * dst_rate / float(src_rate))))
    last = len(frames) - 1
    result: list[tuple[float, float]] = []
    for i in range(out_len):
        pos = i * ratio
        idx = int(pos)
        if idx >= last:
            result.append(frames[last])
            continue
        frac = pos - idx
        l0, r0 = frames[idx]
        l1, r1 = frames[idx + 1]
        result.append((l0 + (l1 - l0) * frac, r0 + (r1 - r0) * frac))
    return result


def normalize_peak(
    frames: list[tuple[float, float]], target_db: float
) -> list[tuple[float, float]]:
    peak = 0.0
    for left, right in frames:
        m = max(abs(left), abs(right))
        if m > peak:
            peak = m
    if peak <= 0.0:
        return frames
    target_amp = math.pow(10.0, target_db / 20.0)
    gain = target_amp / peak
    return [(left * gain, right * gain) for left, right in frames]


def apply_fades(
    frames: list[tuple[float, float]],
    sample_rate_hz: int,
    fade_in_ms: float,
    fade_out_ms: float,
) -> list[tuple[float, float]]:
    if fade_in_ms < 0.0 or fade_out_ms < 0.0:
        raise AudioToolError("淡入/淡出时长不能为负数")
    n = len(frames)
    if n == 0:
        return frames
    in_len = min(n, int(round(fade_in_ms * sample_rate_hz / 1_000.0)))
    out_len = min(n, int(round(fade_out_ms * sample_rate_hz / 1_000.0)))
    out = list(frames)
    if in_len > 0:
        for i in range(in_len):
            gain = i / float(in_len)
            l, r = out[i]
            out[i] = (l * gain, r * gain)
    if out_len > 0:
        for i in range(out_len):
            idx = n - 1 - i
            gain = i / float(out_len)
            l, r = out[idx]
            out[idx] = (l * gain, r * gain)
    return out


def encode_stereo_s16(frames: list[tuple[float, float]]) -> bytes:
    buf = bytearray(len(frames) * 4)
    offset = 0
    for left, right in frames:
        li = max(-32768, min(32767, int(round(left * 32767.0))))
        ri = max(-32768, min(32767, int(round(right * 32767.0))))
        struct.pack_into("<hh", buf, offset, li, ri)
        offset += 4
    return bytes(buf)


def write_wav_s16_stereo(path: Path, frames: list[tuple[float, float]]) -> None:
    if len(frames) <= 0:
        raise AudioToolError("输出音频帧数必须大于 0")
    if len(frames) > MAX_FRAMES:
        frames = frames[:MAX_FRAMES]
    pcm = encode_stereo_s16(frames)
    if len(pcm) > MAX_PCM_BYTES:
        raise AudioToolError(f"PCM 字节数 {len(pcm)} 超过上限 {MAX_PCM_BYTES}")
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(TARGET_CHANNELS)
        wf.setsampwidth(TARGET_SAMPWIDTH)
        wf.setframerate(TARGET_RATE_HZ)
        wf.writeframes(pcm)


def validate_output_wav(path: Path, check_name: bool = True) -> WavInfo:
    """Validate that path satisfies camera shutter WAV requirements."""
    if not path.is_file():
        raise AudioToolError(f"文件不存在: {path}")
    if check_name:
        validate_safe_filename(path.name)
    try:
        with wave.open(str(path), "rb") as wf:
            comptype = wf.getcomptype()
            rate = wf.getframerate()
            channels = wf.getnchannels()
            sampwidth = wf.getsampwidth()
            frames = wf.getnframes()
    except wave.Error as exc:
        raise AudioToolError(f"无效 WAV 文件 {path}: {exc}") from exc

    errors: list[str] = []
    if comptype != "NONE":
        errors.append(f"压缩类型必须为 PCM(NONE)，当前为 {comptype}")
    if rate != TARGET_RATE_HZ:
        errors.append(f"采样率必须为 {TARGET_RATE_HZ} Hz，当前为 {rate} Hz")
    if channels != TARGET_CHANNELS:
        errors.append(f"声道数必须为 {TARGET_CHANNELS}（立体声），当前为 {channels}")
    if sampwidth != TARGET_SAMPWIDTH:
        errors.append(f"位深必须为 {TARGET_SAMPWIDTH * 8}-bit，当前为 {sampwidth * 8}-bit")
    pcm_bytes = frames * channels * sampwidth
    duration_ms = (frames * 1_000.0 / float(rate)) if rate > 0 else 0.0
    if frames <= 0:
        errors.append("帧数必须大于 0")
    if duration_ms > MAX_DURATION_MS + 1e-6 or frames > MAX_FRAMES:
        errors.append(f"时长 {duration_ms:.2f} ms 超过上限 {MAX_DURATION_MS:.0f} ms")
    if pcm_bytes > MAX_PCM_BYTES:
        errors.append(f"PCM 大小 {pcm_bytes} B 超过上限 {MAX_PCM_BYTES} B")
    if errors:
        raise AudioToolError("; ".join(errors))
    return WavInfo(
        sample_rate_hz=rate,
        channels=channels,
        sampwidth=sampwidth,
        frames=frames,
        pcm_bytes=pcm_bytes,
        duration_ms=duration_ms,
    )


def convert_file(
    input_path: Path,
    output_path: Path,
    *,
    start_ms: float | None = None,
    end_ms: float | None = None,
    max_ms: float = MAX_DURATION_MS,
    do_trim_silence: bool = False,
    silence_db: float = -45.0,
    normalize_db: float | None = -1.0,
    fade_in_ms: float = 2.0,
    fade_out_ms: float = 15.0,
) -> WavInfo:
    src_rate, frames = read_pcm_wav(input_path)
    if do_trim_silence:
        frames = trim_silence(frames, silence_db)
    frames = slice_frames(frames, src_rate, start_ms, end_ms, max_ms)
    frames = resample_linear(frames, src_rate, TARGET_RATE_HZ)
    if len(frames) > MAX_FRAMES:
        frames = frames[:MAX_FRAMES]
    if normalize_db is not None:
        frames = normalize_peak(frames, normalize_db)
    frames = apply_fades(frames, TARGET_RATE_HZ, fade_in_ms, fade_out_ms)
    write_wav_s16_stereo(output_path, frames)
    return validate_output_wav(output_path, check_name=True)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="快门音效 WAV 转换与校验工具（纯标准库，输出 48 kHz / 16-bit / 立体声 / <= 1.5s）"
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_conv = sub.add_parser("convert", help="转换并校验输入 WAV 到目标路径或 FENESTRA/SHUTTER_SOUND/")
    p_conv.add_argument("input", type=Path, help="输入 PCM WAV（8-48 kHz）")
    dest_group = p_conv.add_mutually_exclusive_group(required=True)
    dest_group.add_argument("--card-root", type=Path, help="存储卡根目录，自动写入 FENESTRA/SHUTTER_SOUND/")
    dest_group.add_argument("--output", type=Path, help="直接指定输出 .wav 文件路径")
    p_conv.add_argument("--name", help="输出文件名（ASCII 安全，<=31 字符，仅配合 --card-root）")
    p_conv.add_argument("--start-ms", type=float, default=None, help="起始裁剪时间（毫秒）")
    p_conv.add_argument("--end-ms", type=float, default=None, help="结束裁剪时间（毫秒）")
    p_conv.add_argument("--max-ms", type=float, default=MAX_DURATION_MS, help="最大时长（毫秒，<=1500）")
    p_conv.add_argument("--trim-silence", action="store_true", help="裁剪首尾静音")
    p_conv.add_argument("--silence-db", type=float, default=-45.0, help="静音阈值 dBFS（默认 -45）")
    p_conv.add_argument("--normalize-db", type=float, default=-1.0, help="峰值归一化目标 dBFS（默认 -1.0）")
    p_conv.add_argument("--no-normalize", action="store_true", help="禁用音量归一化")
    p_conv.add_argument("--fade-in-ms", type=float, default=2.0, help="淡入时长（毫秒，默认 2）")
    p_conv.add_argument("--fade-out-ms", type=float, default=15.0, help="淡出时长（毫秒，默认 15）")

    p_val = sub.add_parser("validate", help="校验 WAV 文件是否符合相机快门音格式")
    p_val.add_argument("files", nargs="+", type=Path, help="待校验的 .wav 文件")
    p_val.add_argument("--skip-name-check", action="store_true", help="跳过 ASCII/长度文件名校验")
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        if args.command == "convert":
            reject_traversal(args.input, "输入路径")
            if args.card_root is not None:
                out_name = validate_safe_filename(args.name) if args.name else sanitize_filename(args.input.stem)
                output_path = resolve_dest_path(args.card_root, out_name)
            else:
                if args.name:
                    raise AudioToolError("--name 仅配合 --card-root 使用")
                reject_traversal(args.output, "输出路径")
                validate_safe_filename(args.output.name)
                output_path = args.output
            norm = None if args.no_normalize else args.normalize_db
            info = convert_file(
                args.input,
                output_path,
                start_ms=args.start_ms,
                end_ms=args.end_ms,
                max_ms=args.max_ms,
                do_trim_silence=args.trim_silence,
                silence_db=args.silence_db,
                normalize_db=norm,
                fade_in_ms=args.fade_in_ms,
                fade_out_ms=args.fade_out_ms,
            )
            print(
                f"OK {output_path} | {info.sample_rate_hz} Hz | "
                f"{info.sampwidth * 8}-bit | {info.channels} ch | "
                f"{info.frames} frames ({info.duration_ms:.1f} ms, {info.pcm_bytes} B)"
            )
            return 0

        if args.command == "validate":
            rc = 0
            for path in args.files:
                try:
                    info = validate_output_wav(path, check_name=not args.skip_name_check)
                    print(
                        f"OK {path} | {info.sample_rate_hz} Hz | "
                        f"{info.sampwidth * 8}-bit | {info.channels} ch | "
                        f"{info.frames} frames ({info.duration_ms:.1f} ms, {info.pcm_bytes} B)"
                    )
                except AudioToolError as exc:
                    print(f"FAIL {path}: {exc}", file=sys.stderr)
                    rc = 1
            return rc
    except AudioToolError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
