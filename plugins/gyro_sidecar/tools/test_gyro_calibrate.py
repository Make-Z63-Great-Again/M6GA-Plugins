"""Deterministic six-channel fixture. Synthetic inputs never constitute physical calibration."""
import csv
import io
import json
import math
import struct
import tempfile
import unittest
from contextlib import redirect_stdout
from copy import deepcopy
from pathlib import Path

import gyro_calibrate as gc


START = (1 << 54) + 67  # Absolute ticks exceed the integer precision of a double.
HZ = 24_000_000
FPS = "30000/1001"
TURNS = {"still": [0, 1], "fit": [["X", 2, 4, 90], ["Y", 5, 7, 90], ["Z", 8, 10, 90]],
         "check": [["X", 11, 13, -90], ["Y", 14, 16, -90], ["Z", 17, 19, -90]]}
BIAS = [53, 10, 20, 30, -40, -50]
CHANNELS = [4, 0, 5]
STEP = [-1000, 250, 500]


def fixture(path, *, fps=(30000, 1001), dropped=0):
    n = 2001
    duration = HZ * 20
    with path.open("wb") as stream:
        stream.write(b"M6GAGRY1")
        stream.write(struct.pack("<3Q16I", START, duration, round(1e15/HZ), 1, 7, HZ, n,
                                 dropped, 100, *fps, int(bool(fps[0])), 1000000, 0, 0, 4, 2, 0, 0))
        stream.write(struct.pack("<4Q4I", START - HZ, START, START + duration,
                                 START + duration + HZ, 1, 7, HZ, 7))
        for i in range(n):
            values = BIAS.copy()
            values[2] += i % 2  # Unrelated channel.
            for axis, begin, _, angle in TURNS["fit"] + TURNS["check"]:
                if 50 <= i - begin*100 < 150:
                    j = "XYZ".index(axis)
                    values[CHANNELS[j]] += STEP[j] * (1 if angle > 0 else -1)
            stream.write(struct.pack("<Q6hI", START + i*HZ//100, *values, 0))


def anchors():
    # Video zero falls halfway across the leading edge of the X turn.
    return [[START + HZ*t, (t - 2.495)*1.0001] for t in (3, 10, 20)]


class CalibrationTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.raw = self.root / "input.graw"
        self.out = self.root / "calibrated.gcsv"
        fixture(self.raw)
        self.clip = gc.read_graw(self.raw)

    def test_fit_signed_axes_and_export(self):
        profile = gc.fit(self.clip, TURNS)
        for name, c, delta in zip("XYZ", CHANNELS, STEP):
            axis = profile["axes"][name]
            self.assertEqual(axis["channel"], c + 1)
            self.assertEqual(axis["bias"], BIAS[c])
            self.assertAlmostEqual(axis["rad_s_per_count"], math.pi / (2*delta))
            self.assertLess(profile["holdout_max_fraction"][name], 1e-10)
        info = gc.export(self.clip, profile, anchors(), self.out)
        self.assertAlmostEqual(info["first_sample_pts_s"], -2.4952495)
        self.assertAlmostEqual(info["drift_ppm"], 100)
        self.assertLess(info["max_residual_s"], 1e-10)
        text = self.out.read_text()
        self.assertIn("orientation,XYZ\ntscale,0.000000001\ngscale,1\nt,gx,gy,gz\n", text)
        rows = list(csv.reader(text.split("t,gx,gy,gz\n")[1].splitlines()))
        self.assertEqual(len(rows), info["rows"])
        self.assertEqual(rows[0][0], "0")
        self.assertAlmostEqual(float(rows[0][1]), math.pi / 4, places=9)
        self.assertEqual(rows[1][0], "5000500")
        self.assertTrue(all(len(r) == 4 for r in rows))
        self.assertAlmostEqual(float(rows[1][1]), math.pi / 2)
        self.assertAlmostEqual(float(rows[1201][2]), -math.pi / 2)
        self.assertAlmostEqual(float(rows[1501][3]), -math.pi / 2)
        with self.assertRaises(FileExistsError):
            gc.export(self.clip, profile, anchors(), self.out)
        self.assertEqual(text, self.out.read_text())

    def test_bad_input_files(self):
        data = self.raw.read_bytes()
        for invalid in [data[1:], data[:-1], data + b"x", data[:168] + data[144:168] + data[192:],
                        data[:92] + b"x" + data[93:], data[:140] + b"\x0f" + data[141:],
                        data[:164] + b"x" + data[165:], data[:104] + bytes(8) + data[112:]]:
            self.raw.write_bytes(invalid)
            with self.assertRaises(ValueError):
                gc.read_graw(self.raw)

    def test_mode_and_loss(self):
        profile = gc.fit(self.clip, TURNS)
        with self.assertRaisesRegex(ValueError, "fps disagree"):
            gc.read_graw(self.raw, "30")
        fixture(self.raw, fps=(0, 0))
        with self.assertRaisesRegex(ValueError, "unknown recording fps"):
            gc.fit(gc.read_graw(self.raw), TURNS)
        for attr, value in (("fps", "30"), ("rec_size", 5), ("rec_file_type", 7)):
            other = gc.read_graw(self.raw, FPS)
            setattr(other, attr, value)
            with self.assertRaisesRegex(ValueError, "mode mismatch"):
                gc.export(other, profile, anchors(), self.out)
        fixture(self.raw, dropped=1)
        damaged = gc.read_graw(self.raw)
        self.assertEqual(damaged.dropped, 1)
        with self.assertRaisesRegex(ValueError, "dropped"):
            gc.fit(damaged, TURNS)
        with self.assertRaisesRegex(ValueError, "dropped"):
            gc.export(damaged, profile, anchors(), self.out)
        del self.clip.ticks[200]
        del self.clip.values[200]
        with self.assertRaisesRegex(ValueError, "timing gap"):
            gc.fit(self.clip, TURNS)
        self.assertFalse(self.out.exists())

    def test_reject_bad_training_and_holdout(self):
        for key, value in (("still", [0, .1]), ("fit", TURNS["fit"][:2]), ("check", TURNS["fit"]),
                           ("check", [["X", 11, 13, -60]] + TURNS["check"][1:]),
                           ("check", [["X", 11, 13, 90]] + TURNS["check"][1:])):
            with self.assertRaises(ValueError):
                gc.fit(self.clip, {**TURNS, key: value})
        for duplicate in (True, False):
            clip = deepcopy(self.clip)
            for i, row in enumerate(clip.values):
                data = list(row)
                if duplicate:
                    data[2] = data[4]
                else:
                    data[4] = 0
                clip.values[i] = tuple(data)
            with self.assertRaisesRegex(ValueError, "plausible channels"):
                gc.fit(clip, TURNS)
        self.clip.values[110] = (32767, *self.clip.values[110][1:])
        with self.assertRaisesRegex(ValueError, "clipped"):
            gc.fit(self.clip, TURNS)

    def test_reject_bad_sync_and_profile(self):
        profile = gc.fit(self.clip, TURNS)
        for pairs in (anchors()[:1], anchors()[::-1], [[START, 0], [START + HZ, 1.1]],
                      [[START, .02], [START + HZ, 1.02]], [[START, 0], [START + HZ, math.nan]],
                      [[START, 0], [START + HZ, 1.01], [START + HZ*2, 2]]):
            with self.assertRaises(ValueError):
                gc.export(self.clip, profile, pairs, self.out)
        with self.assertRaisesRegex(ValueError, "last video frame"):
            gc.export(self.clip, profile, anchors()[:2], self.out, [0, 19])
        profile["axes"]["X"]["channel"] = 1
        with self.assertRaisesRegex(ValueError, "duplicate"):
            gc.export(self.clip, profile, anchors(), self.out)
        self.assertFalse(self.out.exists())

    def test_cli(self):
        def write(name, obj):
            path = self.root / name
            path.write_text(json.dumps(obj))
            return str(path)

        def run(*args):
            stream = io.StringIO()
            with redirect_stdout(stream):
                gc.main(list(args))
            return json.loads(stream.getvalue())

        profile = str(self.root / "profile.json")
        video = write("video.json", {"fps": FPS, "pts_s": [i*1001/30000 for i in range(600)]})
        samples = self.root / "raw.csv"
        self.assertEqual(run("inspect", str(self.raw), "--csv", str(samples))["first_ticks"], START)
        with samples.open() as stream:
            rows = csv.reader(stream)
            self.assertEqual(len(next(rows)), 8)
            self.assertEqual(next(rows), [str(START), "0.0", *map(str, BIAS)])
        run("fit", str(self.raw), write("turns.json", TURNS), profile, "--fps", FPS)
        info = run("export", str(self.raw), profile, write("anchors.json", [[START, 0], [START + HZ, 1]]),
                   str(self.out), "--video", video)
        self.assertTrue(info["tail_checked"])
        self.assertEqual(info["rows"], 2001)


if __name__ == "__main__":
    unittest.main()
