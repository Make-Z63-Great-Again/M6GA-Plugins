#!/usr/bin/env python3
"""Build a fail-closed IBIS observation profile from a GRAW clip.

This is the host companion to the portable plugin.  It preserves the raw
six-channel file, uses only the first three firmware-order fields as the body
gyro candidate, and never writes a camera control parameter.  The result is a
reviewable profile for a later Port integration after synchronized exposure
and feedback evidence exists.

    python3 -B tools/ibis_optimize.py DSC_0001.graw --json profile.json
    python3 -B tools/ibis_optimize.py DSC_0001.graw --csv corrected.csv
"""
from __future__ import annotations

import argparse
import csv
import json
import struct
from pathlib import Path

from gyro_calibrate import read_graw


WINDOW_SAMPLES = 8
STABLE_CONFIRMATIONS = 3
INPUT_ABS_LIMIT = 256
INPUT_SPAN_LIMIT = 16


def _observer(rows: list[tuple[int, ...]], ticks: list[int], dropped: int) -> dict[str, object]:
    if not rows:
        return {
            "status": "no_data",
            "fallback": "need_quiet_window",
            "bias_internal": [0, 0, 0],
            "stable_run": 0,
            "samples": 0,
            "rejected": 0,
        }
    if dropped:
        return {
            "status": "reject",
            "fallback": "dropped_samples",
            "bias_internal": [0, 0, 0],
            "stable_run": 0,
            "samples": len(rows),
            "rejected": dropped,
        }
    if any(a >= b for a, b in zip(ticks, ticks[1:])):
        return {
            "status": "reject",
            "fallback": "non_monotonic_timestamp",
            "bias_internal": [0, 0, 0],
            "stable_run": 0,
            "samples": len(rows),
            "rejected": 1,
        }

    window: list[tuple[int, int, int]] = []
    stable_run = 0
    bias = [0, 0, 0]
    status = "hold"
    fallback = "need_quiet_window"
    for row in rows:
        window.append(tuple(int(value) for value in row[:3]))
        if len(window) > WINDOW_SAMPLES:
            window.pop(0)
        if len(window) < WINDOW_SAMPLES:
            stable_run = 0
            status, fallback = "hold", "need_quiet_window"
            continue
        means = [sum(sample[axis] for sample in window) // WINDOW_SAMPLES
                 for axis in range(3)]
        quiet = all(
            abs(means[axis]) <= INPUT_ABS_LIMIT and
            max(sample[axis] for sample in window) - min(sample[axis] for sample in window)
            <= INPUT_SPAN_LIMIT
            for axis in range(3)
        )
        if quiet:
            stable_run += 1
            bias = means
            status, fallback = ("ready", "none") if stable_run >= STABLE_CONFIRMATIONS else ("hold", "need_quiet_window")
        else:
            stable_run = 0
            status, fallback = "hold", "input_window_not_quiet"
    return {
        "status": status,
        "fallback": fallback,
        "bias_internal": bias if status == "ready" else [0, 0, 0],
        "stable_run": stable_run,
        "samples": len(rows),
        "rejected": 0,
    }


def build_profile(path: Path) -> dict[str, object]:
    clip = read_graw(path)
    observation = _observer(clip.values, clip.ticks, clip.dropped)
    return {
        "schema": "m6ga.ibis/v1",
        "version": "ibis-plugin-r1",
        "source": str(path.name),
        "source_mode": clip.mode,
        "source_channels": "v[0:3] only; firmware-order body input candidate",
        "bias_units": "Z6III RX internal counts; not degrees/s, pixels, Hall units, or actuator travel",
        "window_samples": WINDOW_SAMPLES,
        "stable_confirmations": STABLE_CONFIRMATIONS,
        "input_abs_limit": INPUT_ABS_LIMIT,
        "input_span_limit": INPUT_SPAN_LIMIT,
        "observer": observation,
        "feedback_gate": {
            "available": False,
            "reason": "public camera.motion.gyro v1 has no synchronized p0/p1 feedback sample",
        },
        "control": {
            "default_enabled": False,
            "applied": False,
            "mode": "read_only_candidate",
            "preserves": ["PI", "integral", "Hall mapping", "speed limit", "soft start", "end stop"],
            "fallback": "raw input remains authoritative",
        },
        "evidence_boundary": {
            "research_base": "Z-Firmware-Analysis research/ibis-r7-r8-20270102 @ 1136c4a",
            "physical_acceptance": False,
            "exposure_synchronization": False,
            "pixel_registration": False,
        },
    }


def write_csv(path: Path, output: Path, profile: dict[str, object]) -> None:
    if output.exists():
        raise ValueError(f"refusing to overwrite {output}")
    clip = read_graw(path)
    observer = profile["observer"]
    bias = observer["bias_internal"] if observer["status"] == "ready" else [0, 0, 0]
    with output.open("x", encoding="ascii", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(["ticks", "raw_c1", "raw_c2", "raw_c3", "raw_c4", "raw_c5", "raw_c6",
                         "corrected_candidate", "candidate_c1", "candidate_c2", "candidate_c3",
                         "candidate_c4", "candidate_c5", "candidate_c6"])
        for ticks, row in zip(clip.ticks, clip.values):
            corrected = [int(row[i]) - int(bias[i]) for i in range(3)] + list(row[3:])
            writer.writerow([ticks, *row, int(observer["status"] == "ready"), *corrected])


def main(argv: list[str] | None = None) -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("graw", type=Path)
    parser.add_argument("--json", type=Path)
    parser.add_argument("--csv", type=Path)
    args = parser.parse_args(argv)
    if not args.json and not args.csv:
        parser.error("choose --json and/or --csv")
    try:
        profile = build_profile(args.graw)
        if args.json:
            if args.json.exists():
                raise ValueError(f"refusing to overwrite {args.json}")
            args.json.write_text(json.dumps(profile, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        if args.csv:
            write_csv(args.graw, args.csv, profile)
        print(json.dumps(profile, ensure_ascii=False, indent=2))
    except (OSError, ValueError, struct.error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
