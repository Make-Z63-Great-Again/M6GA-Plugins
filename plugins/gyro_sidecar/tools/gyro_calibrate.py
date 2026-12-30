#!/usr/bin/env python3
"""M6GA R4 六通道离线标定，Python 3.10+，仅使用标准库。

  python3 -B gyro_calibrate.py inspect DSC_0001.graw --csv samples.csv
  python3 -B gyro_calibrate.py fit DSC_0001.graw turns.json profile.json --fps 30000/1001
  python3 -B gyro_calibrate.py export DSC_0002.graw profile.json anchors.json out.gcsv --fps 30000/1001
  python3 -B -m unittest discover -s . -p 'test_gyro_calibrate.py' -v

以首个有效样本为 0 秒，各段互不重叠。机身固定在已知转角的转台上，关闭防抖。
先静止，依次绕 Gyroflow 的 X、Y、Z 轴按右手定则单轴旋转，再做反向独立验证。
静止至少 0.5 秒，各段含起止静止余量，单次转角 15° 到 720°。
每轴保留集及串扰角度误差上限 5%，通道选择不唯一、所选通道饱和或丢样时拒绝。
用独立角度基准复核。若训练和复核同时用了相同的错误比例、方向或轴名，工具无法识别。
turns.json 示例中四列为轴名、起秒、止秒、有符号角度（度）。
{"still":[0,1], "fit":[["X",2,4,90],["Y",5,7,90],["Z",8,10,90]],
 "check":[["X",11,13,-90],["Y",14,16,-90],["Z",17,19,-90]]}

每种机身和录像模式单独建档，按素材真实帧率填写 --fps，已知机内帧率时允许省略。
也可改用 --video video.json，从素材报告读取 fps，例如 "30000/1001"。导出还会核对
按首帧归零的恒定帧率 pts_s 及尾帧覆盖。只用 --fps 时无法检测尾帧覆盖。
anchors.json 每行数据为同一次运动事件的绝对采样 ticks 和视频相对首帧 PTS（秒）。
例如 24 MHz 计数器的三个同步点可写为 [[24000000,0.02],[72000000,2.02],[120000000,4.02]]。
每条素材重新配对，至少两点间隔一秒，尽量覆盖首尾。
漂移上限 5000 ppm，拟合残差上限 2 ms。两点只能求解，建议三点以上检验。
开文件、首个样本和停止事件均不能替代帧同步点。
导出从视频首帧的零秒起，必要时在实际相邻样本之间插值，缺少覆盖则拒绝。
GCSV 按 XYZ 轴输出 rad/s，保留原始文件。输出目标必须为新文件。
配对精度和机身实测决定结果，工具无法验证物理装置、机身身份或防抖机构位移。
https://docs.gyroflow.xyz/app/technical-details/gcsv-format
"""
from __future__ import annotations

import argparse
import csv
import json
import math
import statistics
import struct
from bisect import bisect_left, bisect_right
from dataclasses import dataclass
from fractions import Fraction
from pathlib import Path


@dataclass
class Clip:
    ticks: list[int]
    values: list[tuple[int, ...]]
    tick_hz: int
    fps: str | None
    rec_size: int
    rec_file_type: int
    dropped: int
    timing: dict

    @property
    def mode(self):
        return {"rec_size": self.rec_size, "rec_file_type": self.rec_file_type, "fps": self.fps}


def read_raw_samples(stream, count, first, last):
    """Read validated six-channel rows after a GRAW header."""
    data = stream.read(count * 24 + 1)
    if len(data) != count * 24:
        raise ValueError("sample count and file length disagree")
    rows = list(struct.iter_unpack("<Q6hI", data))
    ticks = [r[0] for r in rows]
    if (ticks[0] != first or ticks[-1] != last or any(row[-1] for row in rows)
            or any(a >= b for a, b in zip(ticks, ticks[1:]))):
        raise ValueError("invalid sample timestamps or reserved fields")
    return ticks, [row[1:7] for row in rows]


def read_graw(path, fps=None):
    """Read R4 little-endian M6GAGRY1; keep the six channels in firmware order."""
    with Path(path).open("rb") as stream:
        if stream.read(8) != b"M6GAGRY1":
            raise ValueError("expected an R4 M6GAGRY1 file")
        (start, duration, _, version, clip_id, hz, count, dropped, _, num, den,
         source, _, _, _, size, kind, _, reserved) = struct.unpack("<3Q16I", stream.read(88))
        opened, first, last, stopped, rev, ident, freq, flags = struct.unpack("<4Q4I", stream.read(48))
        if (version != 1 or rev != 1 or ident != clip_id or not hz or hz != freq
                or reserved or flags & ~7 or not flags & 2 or first != start
                or last - first != duration or not 1 <= count <= 65535):
            raise ValueError("invalid clip metadata or timing")
        ticks, values = read_raw_samples(stream, count, first, last)
    if num and not den:
        raise ValueError("invalid frame rate")
    rate = Fraction(num, den) if num else None
    if fps is not None:
        if isinstance(fps, bool):
            raise ValueError("invalid recording fps")
        supplied = Fraction(fps)
        if rate and supplied != rate:
            raise ValueError("video and clip fps disagree")
        rate = supplied
    if rate is not None and rate <= 0:
        raise ValueError("fps must be positive")
    timing = {"clip_id": clip_id, "open_ticks": opened if flags & 1 else None,
              "first_ticks": first, "last_ticks": last, "stop_ticks": stopped if flags & 4 else None,
              "fps_source": source}
    return Clip(ticks, values, hz, str(rate) if rate else None,
                size, kind, dropped, timing)


def _number(value):
    if type(value) not in (int, float) or not math.isfinite(value):
        raise ValueError("expected a finite JSON number")
    return value


def timing_error(timing):
    stop = timing.get("stop_ticks")
    if stop is not None:
        if stop < timing["last_ticks"]:
            return "stop precedes the last sample"
        if timing["open_ticks"] is not None and stop < timing["open_ticks"]:
            return "stop precedes file creation"
    return None


def _validate_clip(clip):
    if len(clip.ticks) < 2:
        raise ValueError("need at least two samples")
    if error := timing_error(clip.timing):
        raise ValueError(error)
    if not clip.fps:
        raise ValueError("unknown recording fps; supply --video or --fps")
    if clip.dropped:
        raise ValueError(f"clip reports {clip.dropped} dropped samples")
    intervals = [b - a for a, b in zip(clip.ticks, clip.ticks[1:])]
    if max(intervals) > 1.8 * statistics.median(intervals):
        raise ValueError("sample timing gap; no missing motion will be invented")


def fit(clip, turns, *, primary_only=False, frozen=None):
    """Fit with the training turns only. Reject ambiguous and cross-coupled axes."""
    _validate_clip(clip)
    times = [(t - clip.ticks[0]) / clip.tick_hz for t in clip.ticks]
    used = []

    def window(start, end):
        if not 0 <= _number(start) < _number(end) <= times[-1]:
            raise ValueError("invalid calibration window")
        lo, hi = bisect_left(times, start), bisect_right(times, end)
        if hi - lo < 10 or end - start < 0.1:
            raise ValueError("too few samples in calibration window")
        if any(lo < b and hi > a for a, b in used):
            raise ValueError("overlapping calibration windows")
        used.append((lo, hi))
        return lo, hi

    a, b = window(*turns["still"])
    if times[b - 1] - times[a] < 0.5:
        raise ValueError("need at least 0.5 s of stationary samples")
    static = list(zip(*clip.values[a:b]))
    bias = list(map(statistics.fmean, static))
    noise = list(map(statistics.pstdev, static))

    def integrate(group):
        measurements = []
        for axis, start, stop, degrees in turns[group]:
            if axis not in ("X", "Y", "Z") or not 15 <= abs(_number(degrees)) <= 720:
                raise ValueError("expected X/Y/Z and signed turns of 15 to 720 degrees")
            lo, hi = window(start, stop)
            areas = [0.] * 6
            for i in range(lo + 1, hi):
                dt = (clip.ticks[i] - clip.ticks[i - 1]) / clip.tick_hz
                for c in range(6):
                    mean = (clip.values[i][c] + clip.values[i - 1][c]) / 2
                    areas[c] += (mean - bias[c]) * dt
            measurements.append((axis, math.radians(degrees), areas))
        if {r[0] for r in measurements} != set("XYZ"):
            raise ValueError(f"{group} requires all three axes")
        return measurements

    if frozen is not None:
        # The second take must pass with the original bias, axes and gain.
        # Neither its static interval nor any of its turns may retune them.
        _validate_profile(clip, frozen)
        for axis in frozen["axes"].values():
            c = axis["channel"] - 1
            gain = abs(axis["rad_s_per_count"])
            if max(abs(bias[c] - axis["bias"]), noise[c]) * gain > math.radians(1):
                raise ValueError("independent still bias or noise exceeds one degree/s")
            bias[c] = axis["bias"]
    training = integrate("fit")
    axes = {}
    for name in "XYZ":
        candidates = []
        if frozen is not None:
            axes[name] = frozen["axes"][name]
            continue
        for c in range(3 if primary_only else 6):
            on_axis = [(areas[c], angle) for axis, angle, areas in training if axis == name]
            power = sum(x*x for x, _ in on_axis)
            if not power:
                continue
            scale = sum(x*y for x, y in on_axis) / power
            if not scale or max(1, noise[c]) * abs(scale) > math.radians(1):
                continue
            if all(abs(areas[c] * scale - (angle if axis == name else 0)) <= abs(angle) * .05
                   for axis, angle, areas in training):
                candidates.append({"channel": c + 1, "bias": bias[c], "rad_s_per_count": scale,
                                   "still_sigma_rad_s": noise[c] * abs(scale)})
        if len(candidates) != 1:
            raise ValueError(f"{name} has {len(candidates)} plausible channels; need one")
        axes[name] = candidates[0]

    check = integrate("check")
    trials = training + check if frozen is not None else check
    errors = {}
    for name, axis in axes.items():
        if not any(a == b == name and x*y < 0 for a, x, _ in training for b, y, _ in check):
            raise ValueError(f"{name} needs an opposite-direction holdout")
        c = axis["channel"] - 1
        errors[name] = max(abs(areas[c] * axis["rad_s_per_count"] - (angle if a == name else 0))
                           / abs(angle) for a, angle, areas in trials)
        if errors[name] > .05:
            raise ValueError(f"{name} holdout or cross-axis error exceeds 5%")
    profile = {"schema": "m6ga.gyro/v1", "mode": clip.mode, "axes": axes,
               "holdout_max_fraction": errors}
    _validate_profile(clip, profile)
    return profile


def _validate_profile(clip, profile):
    if (not isinstance(profile, dict) or profile.get("schema") != "m6ga.gyro/v1"
            or profile.get("mode") != clip.mode
            or any(type(profile["mode"][k]) is not int for k in ("rec_size", "rec_file_type"))):
        raise ValueError("profile version or recording mode mismatch")
    for field in ("axes", "holdout_max_fraction"):
        if not isinstance(profile.get(field), dict) or set(profile[field]) != set("XYZ"):
            raise ValueError(f"invalid profile {field}")
    channels = set()
    for name in "XYZ":
        axis = profile["axes"][name]
        if not isinstance(axis, dict) or set(axis) != {"channel", "bias", "rad_s_per_count", "still_sigma_rad_s"}:
            raise ValueError(f"invalid profile axis {name}")
        c = axis["channel"]
        if type(c) != int or not 1 <= c <= 6 or c in channels:
            raise ValueError("invalid or duplicate channel")
        channels.add(c)
        if (not 0 < abs(_number(axis["rad_s_per_count"])) <= math.radians(1)
                or not -32768 < _number(axis["bias"]) < 32767
                or not 0 <= _number(axis["still_sigma_rad_s"]) <= math.radians(1)
                or not 0 <= _number(profile["holdout_max_fraction"][name]) <= .05):
            raise ValueError("invalid scale, bias, noise or holdout")
        if any(row[c - 1] in (-32768, 32767) for row in clip.values):
            raise ValueError(f"{name} channel clipped")


def sync_clock(clip, anchors):
    """Linear fit in seconds relative to the first tick, including large counters."""
    if len(anchors) < 2:
        raise ValueError("need at least two tick / video PTS pairs")
    points = []
    for tick, pts in anchors:
        if type(tick) != int or not clip.ticks[0] <= tick <= clip.ticks[-1] or _number(pts) < 0:
            raise ValueError("invalid synchronization point")
        t = (tick - clip.ticks[0]) / clip.tick_hz
        if points and (t <= points[-1][0] or pts <= points[-1][1]):
            raise ValueError("sync pairs must be strictly increasing")
        points.append((t, pts))
    if points[-1][0] - points[0][0] < 1:
        raise ValueError("sync anchors must span at least one second")
    x0, y0 = map(statistics.fmean, zip(*points))
    slope = sum((x - x0) * (y - y0) for x, y in points) / sum((x - x0)**2 for x, _ in points)
    offset = y0 - slope * x0
    residual = max(abs(slope*x + offset - y) for x, y in points)
    if not math.isfinite(slope) or abs(slope - 1) > .005 or residual > .002:
        raise ValueError("implausible clock drift or sync residual")
    if offset > 1e-10:
        raise ValueError(f"no sample at video zero; first sample is {offset:.9f} s late")
    return slope, min(0., offset), residual


def _validate_pts(pts_s, fps):
    if (not isinstance(pts_s, list) or len(pts_s) < 2 or _number(pts_s[0]) != 0
            or any(_number(b) <= a for a, b in zip(pts_s, pts_s[1:]))):
        raise ValueError("invalid video PTS")
    period = float(1 / Fraction(fps))
    if any(abs(t - i * period) > 1e-6 for i, t in enumerate(pts_s)):
        raise ValueError("video PTS disagree with recording fps")


def export(clip, profile, anchors, output, pts_s=None):
    """Generate a 4-column GCSV with its first sample at video time zero."""
    _validate_clip(clip)
    _validate_profile(clip, profile)
    slope, offset, residual = sync_clock(clip, anchors)
    ns = [round(((t - clip.ticks[0]) / clip.tick_hz * slope + offset) * 1e9) for t in clip.ticks]
    if pts_s is not None:
        if not isinstance(pts_s, list) or not pts_s or anchors[-1][1] > _number(pts_s[-1]):
            raise ValueError("invalid video PTS or sync points outside video")
        if round(pts_s[-1] * 1e9) > ns[-1]:
            raise ValueError("motion does not cover the last video frame")
        _validate_pts(pts_s, clip.fps)
    if ns[-1] <= 0 or any(b <= a for a, b in zip(ns, ns[1:])):
        raise ValueError("insufficient time span or timestamp precision")

    axes = [profile["axes"][a] for a in "XYZ"]

    def rates(i):
        return [(clip.values[i][a["channel"] - 1] - a["bias"]) * a["rad_s_per_count"] for a in axes]

    # Gyroflow normalizes away the first timestamp. Interpolate only inside measured coverage.
    index = bisect_right(ns, 0)
    ratio = -ns[index - 1] / (ns[index] - ns[index - 1])
    first = [a + ratio*(b - a) for a, b in zip(rates(index - 1), rates(index))]
    with Path(output).open("x", encoding="ascii", newline="\n") as stream:
        stream.write("GYROFLOW IMU LOG\nversion,1.3\nid,M6GA_Z63_R4\norientation,XYZ\n"
                     "tscale,0.000000001\ngscale,1\nt,gx,gy,gz\n")
        stream.write("0," + ",".join(f"{v:.12g}" for v in first) + "\n")
        for i in range(index, len(ns)):
            stream.write(f"{ns[i]}," + ",".join(f"{v:.12g}" for v in rates(i)) + "\n")
    return {"first_sample_pts_s": offset, "drift_ppm": (slope - 1) * 1e6,
            "max_residual_s": residual, "last_pts_s": ns[-1] / 1e9,
            "rows": len(ns) - index + 1, "tail_checked": pts_s is not None}


def _json(path):
    return json.loads(path.read_text(encoding="utf-8"), parse_constant=_number,
                      parse_float=lambda s: _number(float(s)))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(required=True, dest="command")
    for name, files in (("inspect", ()), ("fit", ("turns", "output")),
                        ("export", ("profile", "anchors", "output"))):
        command = commands.add_parser(name)
        command.add_argument("graw", type=Path)
        for file in files:
            command.add_argument(file, type=Path)
        if name == "inspect":
            command.add_argument("--csv", type=Path, help="export ticks and six untouched EVR channels")
        source = command.add_mutually_exclusive_group()
        source.add_argument("--fps", help="exact recording rate, e.g. 30000/1001")
        source.add_argument("--video", type=Path, help="JSON with fps and relative pts_s")
    args = parser.parse_args(argv)
    try:
        video = _json(args.video) if args.video else None
        if args.video and not video["fps"]:
            raise ValueError("video fps unknown or variable")
        clip = read_graw(args.graw, video["fps"] if args.video else args.fps)
        if args.video:
            _validate_pts(video["pts_s"], clip.fps)
            if video.get("frames", len(video["pts_s"])) != len(video["pts_s"]):
                raise ValueError("video frame count and PTS disagree")
            if "video" in video and Path(video["video"]).stem.casefold() != args.graw.stem.casefold():
                raise ValueError("video and GRAW file names disagree")
            if video.get("mode", clip.mode) != clip.mode or video.get("timing", clip.timing) != clip.timing:
                raise ValueError("video report references a different clip")
        if args.command == "inspect":
            result = {**clip.mode, **clip.timing, "tick_hz": clip.tick_hz,
                      "samples": len(clip.ticks), "dropped": clip.dropped,
                      "timing_error": timing_error(clip.timing)}
            if args.csv:
                with args.csv.open("x", encoding="ascii", newline="") as stream:
                    rows = csv.writer(stream)
                    rows.writerow(["ticks", "seconds", "c1", "c2", "c3", "c4", "c5", "c6"])
                    for tick, values in zip(clip.ticks, clip.values):
                        rows.writerow([tick, (tick - clip.ticks[0]) / clip.tick_hz, *values])
        elif args.command == "fit":
            result = fit(clip, _json(args.turns))
            with args.output.open("x", encoding="utf-8") as stream:
                json.dump(result, stream, indent=2, allow_nan=False)
                stream.write("\n")
        else:
            result = export(clip, _json(args.profile), _json(args.anchors), args.output,
                            video["pts_s"] if args.video else None)
        print(json.dumps(result, allow_nan=False))
    except (ValueError, KeyError, TypeError, OSError, ArithmeticError, struct.error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
