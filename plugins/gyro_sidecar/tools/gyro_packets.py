"""GVR match-clock diagnostics and independent, known-angle calibration (R6)."""
import argparse
import csv
import hashlib
import json
import struct
from fractions import Fraction
from pathlib import Path

import gyro_calibrate as gc
import gyro_motion as gm

SCHEMA = "m6ga.gyro.match-us/v1"


def fresh(row):
    return (row.flags & gm.PRIMARY and row.flags & gm.MATCH and row.valid_count
            and not row.flags & gm.GAP)


def inspect(motion, folder=None):
    info = motion.summary.copy()
    rows = [r for r in motion.rows if r.flags & gm.PRIMARY]
    packets = [r for r in rows if fresh(r)]
    duration = (info["last_ticks"] - info["first_ticks"]) / info["tick_hz"]
    changes = sum(a.v[:3] != b.v[:3] for a, b in zip(rows, rows[1:]))
    points = sum(r.valid_count for r in motion.rows if not r.flags & gm.GAP)
    span = (packets[-1].stamp - packets[0].stamp) if packets else 0
    unknown = info["primary"] - len(packets) - info["repeats"]
    broken = (unknown or info["missing_primary"] or info["overflow"] or info["gaps"]
              or info["invalid_counts"] or info["snapshots"])
    info.update(observation_rows_hz=(info["samples"]-1)/duration if duration else None,
                changed_c123_hz=changes/duration if duration and not info["missing_primary"] else None,
                fresh_matches=len(packets), unclassified_primary=unknown,
                matched_packet_hz=(len(packets)-1)*1e6/span if span and not broken else None,
                usable_history_points=points, nominal_history_points_per_s=points/duration if duration else None,
                physical_calibration=False, hardware_rate_hz=None)
    if folder is not None:
        folder.mkdir(exist_ok=False)
        with (folder/"primary.csv").open("x", newline="") as f:
            w = csv.writer(f)
            w.writerow(["raw_index", "ticks", "stamp_us", "c1", "c2", "c3"])
            w.writerows((r.index, r.ticks, r.stamp, *r.v[:3]) for r in packets)
        with (folder/"history.csv").open("x", newline="") as f:
            w = csv.writer(f)
            w.writerow(["raw_index", "stamp_us", "nominal_delta_us", "nominal_us", "c4", "c5", "c6"])
            for r in motion.rows:
                if r.valid_count and not r.flags & gm.GAP:
                    for i, h in enumerate(r.history[-r.valid_count:], 1-r.valid_count):
                        w.writerow([r.index, r.stamp, i*8000, r.stamp+i*8000, *h])
        save(folder/"diagnostics.json", info)
    return info


def packet_clip(motion, raw):
    info = inspect(motion)
    if (not info["paired"] or info["incomplete"] or info["unclassified_primary"]
            or not info["matched_packet_hz"] or not raw.fps):
        raise ValueError("need complete paired packets and a known recording rate")
    rows = [r for r in motion.rows if fresh(r)]
    if len(rows) != info["history_rows"]:
        raise ValueError("history recovery cannot restore missing c1-c3")
    stamps = [r.stamp for r in rows]
    # Keep absolute packet microseconds separate from the 24 MHz observation clock.
    clip = gc.Clip(stamps, [r.v for r in rows], 1000000, raw.fps, raw.rec_size,
                   raw.rec_file_type, raw.dropped,
                   dict(first_ticks=stamps[0], last_ticks=stamps[-1], stop_ticks=None))
    gc._validate_clip(clip)
    return clip


def save(path, data):
    with path.open("x", encoding="utf-8") as f:
        json.dump(data, f, indent=2, allow_nan=False)
        f.write("\n")


def validate(profile, clip, setup, verified=False):
    if (profile["schema"] != SCHEMA or profile["setup"] != setup
            or not setup.strip() or set(profile["fit"]["axes"]) != set("XYZ")):
        raise ValueError("wrong profile, body or setup")
    gc._validate_profile(clip, profile["fit"])
    if any(a["channel"] > 3 for a in profile["fit"]["axes"].values()):
        raise ValueError("history channels cannot be used as calibrated rates")
    if verified:
        check = profile.get("independent")
        if (not check or check["raw_sha256"] == profile["raw_sha256"] or
                set(check["max_fraction"]) != set("XYZ") or
                any(not 0 <= gc._number(x) <= .05 for x in check["max_fraction"].values())):
            raise ValueError("independent angle validation required")


def calibrate(clip, setup, digest, turns, profile=None):
    if not setup.strip():
        raise ValueError("specify camera, build, optics and stabilization state")
    if profile is None:
        return dict(schema=SCHEMA, setup=setup, raw_sha256=digest,
                    fit=gc.fit(clip, turns, primary_only=True))
    validate(profile, clip, setup)
    if digest == profile["raw_sha256"]:
        raise ValueError("use an independent recording for verification")
    trial = gc.fit(clip, turns, primary_only=True, frozen=profile["fit"])
    return dict(profile, independent=dict(raw_sha256=digest,
                                         max_fraction=trial["holdout_max_fraction"]))


def export(clip, raw, profile, setup, anchors, video, output):
    validate(profile, clip, setup, verified=True)
    if (video["mode"] != raw.mode or video["timing"] != raw.timing
            or Fraction(video["fps"]) != Fraction(raw.fps)
            or video["frames"] != len(video["pts_s"]) or video["samples"] != len(raw.ticks)):
        raise ValueError("video report does not match GRAW")
    if len(anchors) < 3:
        raise ValueError("need at least three packet stamp_us / PTS pairs")
    return gc.export(clip, profile["fit"], anchors, output, video["pts_s"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    for name, files in (("inspect", []), ("fit", ["turns", "output"]),
                        ("check", ["turns", "profile", "output"]),
                        ("export", ["profile", "anchors", "video", "output"])):
        p = commands.add_parser(name)
        for key in ["gvr", "graw"] + files:
            p.add_argument(key, type=Path)
        if name == "inspect":
            p.add_argument("--out", type=Path)
        else:
            p.add_argument("--setup", required=True, help="body/build/lens/VR configuration ID")
    args = parser.parse_args()
    try:
        if args.gvr.stem.casefold() != args.graw.stem.casefold():
            raise ValueError("expected same-stem GVR and GRAW")
        motion = gm.read_gvr(args.gvr, args.graw)
        if args.command == "inspect":
            result = inspect(motion, args.out)
        else:
            raw = gc.read_graw(args.graw)
            clip = packet_clip(motion, raw)
            if args.command == "export":
                video = gc._json(args.video)
                if Path(video["video"]).stem.casefold() != args.graw.stem.casefold():
                    raise ValueError("video name does not match GRAW")
                result = export(clip, raw, gc._json(args.profile), args.setup, gc._json(args.anchors),
                                video, args.output)
            else:
                digest = hashlib.sha256(args.graw.read_bytes()).hexdigest()
                result = calibrate(clip, args.setup, digest, gc._json(args.turns),
                                   gc._json(args.profile) if args.command == "check" else None)
                save(args.output, result)
        print(json.dumps(result, allow_nan=False))
    except (KeyError, TypeError, ValueError, ArithmeticError, OSError, struct.error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
