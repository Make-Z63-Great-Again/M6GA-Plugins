#!/usr/bin/env python3
"""Read actual video PTS and compare the visible motion with synchronised gyro.

Requires FFmpeg. The optional visual comparison requires vidstabdetect (ASCII).
Use a static distant textured scene and calibrated focal length in pixels.
See VIDEO.txt for conventions and tests. Never labels raw EVR channels as VR.
"""
import argparse
from bisect import bisect_right
import csv
from fractions import Fraction
import json
import math
from pathlib import Path
import re
import shutil
from statistics import median
import struct
import subprocess
import tempfile


def ffmpeg_path(executable="ffmpeg"):
    resolved = shutil.which(executable)
    if resolved:
        return str(Path(resolved).resolve())
    if executable == "ffmpeg":
        try:
            import imageio_ffmpeg
            return imageio_ffmpeg.get_ffmpeg_exe()
        except (ImportError, RuntimeError):
            pass
    raise ValueError("install FFmpeg or imageio-ffmpeg")


def ffmpeg(executable, video, options, cwd=None):
    result = subprocess.run([ffmpeg_path(executable), "-nostdin", "-v", "error", "-xerror",
                             "-copyts", "-noautorotate", "-i", str(video.resolve(strict=True)),
                             "-map", "0:v:0", *options], capture_output=True, text=True, cwd=cwd)
    if result.returncode:
        raise ValueError(result.stderr.strip() or "cannot read video stream")
    return result.stdout


def timeline(video, executable="ffmpeg"):
    # Stream copy preserves packet timestamps. B-frame decode order is NOT presentation order.
    frames = ffmpeg(executable, video, ["-c:v", "copy", "-f", "framecrc", "-"])
    base = re.search(r"^#tb 0:\s*(\d+/\d+)", frames, re.M)
    dims = re.search(r"^#dimensions 0:\s*(\d+)x(\d+)", frames, re.M)
    if not base or not dims:
        raise ValueError("missing time base or dimensions")
    tb = Fraction(base[1])
    pts = sorted(int(line.split(",")[2]) for line in frames.splitlines() if line.startswith("0,"))
    if len(pts) < 3 or len(pts) != len(set(pts)) or pts[0] <= -(1 << 62) or tb <= 0:
        raise ValueError("video needs at least three distinct, valid presentation timestamps")
    deltas = {b-a for a, b in zip(pts, pts[1:])}
    # A missing frame, VFR or rounded time base must not become a calibration mode.
    fps = str(1 / (tb * next(iter(deltas)))) if len(deltas) == 1 else None
    return dict(video=video.name, width=int(dims[1]), height=int(dims[2]), time_base=str(tb),
                first_pts=pts[0], frames=len(pts), fps=fps,
                pts_s=[float((p-pts[0])*tb) for p in pts])


def paired(track, path):
    from gyro_calibrate import read_graw
    if not track["fps"]:
        raise ValueError("non-uniform PTS, cannot select a calibration profile automatically")
    if Path(track["video"]).stem.casefold() != path.stem.casefold():
        raise ValueError("expected same-stem video and GRAW")
    clip = read_graw(path, track["fps"])
    duration = (clip.ticks[-1]-clip.ticks[0])/clip.tick_hz
    if abs(duration-track["pts_s"][-1]) > max(0.25, 3/float(Fraction(track["fps"]))):
        raise ValueError("video and GRAW spans disagree, check clip pairing and slow motion")
    track.update(mode=clip.mode, timing=clip.timing, dropped=clip.dropped,
                 samples=len(clip.ticks), sample_span_s=duration)
    return clip


def gyro_integral(path, axes):
    if sorted(axes.upper()) != list("XYZ"):
        raise ValueError("specify each axis exactly once")
    rows = csv.reader(path.read_text(encoding="utf-8-sig").splitlines())
    if next(rows, []) != ["GYROFLOW IMU LOG"]:
        raise ValueError("expected calibrated GCSV")
    header = {}
    for row in rows:
        if row == ["t", "gx", "gy", "gz"]:
            break
        if len(row) >= 2:
            header[row[0]] = row[1]
        if "uncalibrated" in row or (row and row[0] == "# scale_flags"):
            raise ValueError("camera preview GCSV is not a calibrated input")
    if header.get("orientation") != "XYZ" or header.get("id") != "M6GA_Z63_R4":
        raise ValueError("supply the aligned XYZ export")
    tscale, scale = float(header.get("tscale", 0)), float(header.get("gscale", 0))
    if not (0 < tscale < math.inf and 0 < scale < math.inf):
        raise ValueError("invalid GCSV scales")
    ts, rates = [], []
    for row in rows:
        if len(row) != 4:
            raise ValueError("expected a four-column GCSV")
        t = float(row[0])*tscale
        w = [float(row["XYZ".index(c.upper())+1]) * (scale if c.isupper() else -scale)
             for c in axes]
        if not all(math.isfinite(v) for v in (t, *w)) or (ts and t <= ts[-1]):
            raise ValueError("non-finite rate or bad time order")
        ts.append(t)
        rates.append(w)
    if len(ts) < 3 or abs(ts[0]) > 1e-8:
        raise ValueError("gyro must start at video time zero")
    steps = [b-a for a,b in zip(ts, ts[1:])]
    if max(steps) > 2.5*median(steps):
        raise ValueError("gyro timing gap")

    return integrate_rates(ts, rates)


def integrate_rates(ts, rates):
    """Piecewise-linear rate integral, no endpoint extrapolation."""
    integral = [[0.]*3]
    for i in range(1,len(ts)):
        dt = ts[i]-ts[i-1]
        integral.append([v+dt*(a+b)/2 for v,a,b in zip(integral[-1],rates[i-1],rates[i])])

    def at(t):
        if t < ts[0]-1e-8 or t > ts[-1]+1e-8:
            raise ValueError("GCSV does not cover the video timeline")
        i = max(0, min(bisect_right(ts,t)-1, len(ts)-2))
        dt = t-ts[i]
        r = dt/(ts[i+1]-ts[i])
        return [v+dt*(a+(b-a)*r/2) for v,a,b in zip(integral[i],rates[i],rates[i+1])]
    return at


def fit_rotation(matches, width, height, focal):
    """Small camera rotation in a right/down/forward frame; LM is current -> previous."""
    if not (0 < focal < math.inf):
        raise ValueError("invalid focal length")
    rows = []
    for dx,dy,px,py in matches:
        if not all(math.isfinite(c) for c in (dx,dy,px,py)):
            raise ValueError("non-finite motion vector")
        x,y = (px+dx/2-width/2)/focal, (py+dy/2-height/2)/focal
        rows.append(((-x*y, 1+x*x, -y, dx/focal), (-(1+y*y), x*y, x, dy/focal)))
    if len(rows) < 16:
        raise ValueError("too few motion vectors")
    keep = rows
    for _ in range(4):
        matrix = [[sum(r[i]*r[j] for pair in keep for r in pair)
                   for j in range(4)] for i in range(3)]
        for i in range(3):
            pivot = matrix[i][i]
            if pivot < 1e-7:
                raise ValueError("degenerate view")
            matrix[i] = [v / pivot for v in matrix[i]]
            for k in range(3):
                if k != i:
                    matrix[k] = [a-matrix[k][i]*b for a,b in zip(matrix[k],matrix[i])]
        w = [r[3] for r in matrix]
        errors = [focal*math.hypot(*(sum(v*a for v,a in zip(w,r))-r[3] for r in pair))
                  for pair in rows]
        limit = max(1.5, 2.5*median(errors))
        keep = [p for p,e in zip(rows, errors) if e <= limit]
    if len(keep) < max(12, 0.65*len(rows)) or median(errors) > 1.5 or math.hypot(*w) > 0.08:
        raise ValueError("scene not explained by a small coherent rotation")
    return w, len(keep), median(errors)


def visual_motion(video, track, focal, executable):
    with tempfile.TemporaryDirectory() as tmp:
        ffmpeg(executable, video, ["-vf", "vidstabdetect=result=flow.trf:fileformat=ascii:stepsize=2",
                                  "-fps_mode", "passthrough", "-f", "null", "-"], cwd=tmp)
        n = 0
        with (Path(tmp)/"flow.trf").open(encoding="ascii") as stream:
            for line in stream:
                if not line.startswith("Frame "):
                    continue
                n += 1
                if int(line.split()[1]) != n:
                    raise ValueError("non-consecutive flow frames")
                if n > 1:
                    matches = [tuple(map(float, m.split()[:4]))
                               for m in re.findall(r"\(LM ([^)]*)\)", line)]
                    yield fit_rotation(matches, track["width"], track["height"], focal)
        if n != track["frames"]:
            raise ValueError("different numbers of decoded frames and packet PTS")


def compare(video, track, gcsv, focal, axes, mode, executable="ffmpeg"):
    pts = track["pts_s"]
    at = gyro_integral(gcsv, axes)
    at(pts[-1])
    if len(pts) < 6:
        raise ValueError("too few frames")
    result = []
    for i, (motion, n, error) in enumerate(visual_motion(video,track,focal,executable), 1):
        body = [a-b for a,b in zip(at(pts[i]),at(pts[i-1]))]
        diff = [a-b for a,b in zip(body,motion)]
        result.append(dict(t0=pts[i-1],t1=pts[i],body=body,visible=motion,
                           difference=diff, inliers=n, median_error_px=error))
    rms = {key: math.sqrt(sum(sum(v*v for v in row[key]) for row in result)/len(result))
           for key in ("body","visible","difference")}
    return dict(video=video.name, fps=track["fps"], declared_mode=mode, axes=axes,
                focal_px=focal, units="rad/frame", source="estimated optical difference",
                actuator_telemetry=False, rms=rms, intervals=result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    sub = parser.add_subparsers(dest="command",required=True)
    for name in ("timeline", "compare"):
        s = sub.add_parser(name)
        s.add_argument("video", type=Path)
        s.add_argument("output", type=Path)
        if name == "timeline":
            s.add_argument("--raw",type=Path)
        else:
            s.add_argument("--gcsv", required=True,type=Path)
            s.add_argument("--focal-px", required=True,type=float)
            s.add_argument("--to-camera", required=True)
            s.add_argument("--mode", choices=["off","ibis","lens","eis","mixed","unknown"],required=True)
    args = parser.parse_args()
    try:
        exe = ffmpeg_path(args.ffmpeg)
        track = timeline(args.video, exe)
        if args.command == "timeline":
            if args.raw:
                paired(track,args.raw)
            output = track
        else:
            output = compare(args.video, track, args.gcsv, args.focal_px, args.to_camera, args.mode, exe)
        payload = json.dumps(output, ensure_ascii=False, allow_nan=False, indent=2)
        with args.output.open("x",encoding="utf-8") as stream:
            stream.write(payload+"\n")
        print(json.dumps({k:v for k,v in output.items() if k not in ("pts_s","intervals")},ensure_ascii=False))
    except (OSError,ValueError,ArithmeticError,csv.Error,struct.error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
