#!/usr/bin/env python3
"""Estimate candidate clock anchors from a calibrated GRAW and a VR-off video.

Use a distant static texture and deliberately varied rotations throughout.
The result is an optical estimate, never sensor or actuator timestamps.
"""
import argparse
from bisect import bisect_left
import json
import math
from pathlib import Path
import struct
from gyro_calibrate import _validate_clip, _validate_profile, sync_clock
from gyro_video import ffmpeg_path, integrate_rates, paired, timeline, visual_motion


def integrator(clip, profile, axes):
    _validate_clip(clip)
    _validate_profile(clip, profile)
    if sorted(axes.upper()) != list("XYZ"):
        raise ValueError("invalid axis permutation")
    table = [(profile["axes"][c.upper()], 1 if c.isupper() else -1) for c in axes]
    rates = [[(row[a["channel"]-1]-a["bias"])*a["rad_s_per_count"]*s
              for a,s in table] for row in clip.values]
    ts = [(tick-clip.ticks[0])/clip.tick_hz for tick in clip.ticks]
    return integrate_rates(ts,rates),ts


def align(clip, profile, axes, pts, visible, radius):
    at,ts = integrator(clip, profile, axes)
    if not 0.01 <= radius <= 1 or len(visible) != len(pts)-1:
        raise ValueError("invalid search radius or frame count")
    # Fit independent offsets on non-overlapping parts of the recording.
    indices = [i for i in range(1,len(pts)) if pts[i-1] > radius and pts[i] < ts[-1]-radius]
    if len(indices) < 60 or pts[indices[-1]]-pts[indices[0]] < 3:
        raise ValueError("need at least 60 intervals spanning three seconds inside the search range")
    anchors,errors = [],[]
    for k in range(4):
        part = indices[k*len(indices)//4:(k+1)*len(indices)//4]
        step = max(1, len(part)//100)
        part = part[::step]
        obs = [visible[i-1] for i in part]
        energy = sum(x*x for row in obs for x in row)
        if energy < len(part)*1e-6:
            raise ValueError("insufficient visible motion")

        def loss(offset):
            # offset maps a video PTS to the gyro time since the first sample.
            error = 0.
            for i,row in zip(part,obs):
                a,b = at(pts[i-1]+offset),at(pts[i]+offset)
                error += sum((y-x-z)**2 for x,y,z in zip(a,b,row))
            return error/energy
        n = math.ceil(radius/.004)
        step_s = radius/n
        candidates = sorted((loss(i*step_s), i*step_s) for i in range(-n,n+1))
        error,shift = candidates[0]
        if abs(shift) >= radius-step_s/2:
            raise ValueError("sync minimum outside search window")
        error,shift = min((loss(shift+i*step_s/20),shift+i*step_s/20) for i in range(-20,21))
        if error > .09 or any(e < error+.025 for e,t in candidates if abs(t-shift) > .025):
            raise ValueError("weak or ambiguous motion match, use independent markers")
        i = bisect_left(ts,pts[part[len(part)//2]]+shift)
        anchors.append([clip.ticks[i],ts[i]-shift])
        errors.append(math.sqrt(error))
    slope,offset,residual = sync_clock(clip,anchors)
    if ts[-1]*slope+offset < pts[-1]:
        raise ValueError("last frame outside gyro coverage")
    return anchors, dict(source="optical estimate", relative_rms=errors,
                         drift_ppm=(slope-1)*1e6, offset_s=offset, max_residual_s=residual)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for key in ("video","raw","profile","output"):
        p.add_argument(key,type=Path)
    p.add_argument("--focal-px",type=float,required=True)
    p.add_argument("--to-camera",required=True)
    p.add_argument("--search-ms",type=float,default=200.)
    p.add_argument("--ffmpeg",default="ffmpeg")
    args = p.parse_args()
    try:
        exe = ffmpeg_path(args.ffmpeg)
        track = timeline(args.video,exe)
        clip = paired(track,args.raw)
        profile = json.loads(args.profile.read_text(encoding="utf-8"))
        _validate_clip(clip)
        _validate_profile(clip,profile)
        optical = [w for w,_,_ in visual_motion(args.video,track,args.focal_px,exe)]
        anchors,stats = align(clip,profile,args.to_camera,track["pts_s"],optical,args.search_ms/1000)
        with args.output.open("x",encoding="utf-8") as out:
            json.dump(anchors,out,allow_nan=False,indent=2)
        print(json.dumps(stats))
    except (OSError,ArithmeticError,ValueError,KeyError,TypeError,struct.error) as error:
        p.error(str(error))


if __name__ == "__main__":
    main()
