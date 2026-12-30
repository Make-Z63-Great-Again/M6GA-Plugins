"""Synthetic packet-clock and independent calibration tests."""
from copy import deepcopy
from pathlib import Path
import struct
import tempfile
import unittest

import gyro_calibrate as gc
import gyro_motion as gm
import gyro_packets as gp
from test_gyro_calibrate import TURNS


class PacketTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        raw, mot = self.root/"a.graw", self.root/"a.gvr"
        hz, start = 24_000_000, 1 << 55
        self.stamp = 10_000_000
        data, wire = bytearray(), bytearray()
        for i in range(2001):
            v = [40, -10, 20]
            for name, begin, _, degrees in TURNS["fit"] + TURNS["check"]:
                if 50 <= i - begin*100 < 150:
                    j = "XYZ".index(name)
                    v[(j+1) % 3] += (1000, -500, 800)[j]*(1 if degrees > 0 else -1)
            # Identical history endpoints must not make c4-c6 candidate axes.
            stamp = self.stamp + i*10000
            for repeat in (0, 1):
                tick = start + i*240000 + repeat*24000
                data += struct.pack("<Q6hI", tick, *v, *v, 0)
                flag = gm.REPEAT if repeat else gm.MATCH | gm.HISTORY
                wire += gm.WIRE.pack(tick, stamp, 0 if repeat else stamp-10000, i*2+repeat,
                                     gm.PRIMARY | flag, *v, *v, *([0]*15 if repeat else v*5),
                                     0, 0, 0, 1-repeat, 0, 0, 0, 0)
        hdr = struct.pack("<3Q16I", start, tick-start, 0, 1, 1, hz, 4002, 0, 200,
                          100, 1, 3, 0, 0, 0, 2, 3, 0, 0)
        hdr += struct.pack("<4Q4I", start-1, start, tick, tick+1, 1, 1, hz, 7)
        raw.write_bytes(b"M6GAGRY1"+hdr+data)
        mot.write_bytes(b"M6GAVR01"+hdr+struct.pack("<4I", 1, 96, 4002, 0)+wire)
        self.raw = gc.read_graw(raw)
        self.motion = gm.read_gvr(mot, raw)
        self.clip = gp.packet_clip(self.motion, self.raw)
        self.trial = gp.calibrate(self.clip, "A", "one", TURNS)

    def test_packet_clock_preserves_stationary_matches(self):
        stats = gp.inspect(self.motion, self.root/"tables")
        self.assertEqual(stats["fresh_matches"], 2001)
        self.assertEqual(stats["repeats"], 2001)
        self.assertEqual(stats["matched_packet_hz"], 100)
        self.assertLess(stats["changed_c123_hz"], 1)
        self.assertIsNone(stats["hardware_rate_hz"])
        self.assertEqual(self.clip.ticks[0], self.stamp)
        self.assertEqual(self.clip.tick_hz, 1000000)
        self.assertEqual([axis["channel"] for axis in self.trial["fit"]["axes"].values()], [2, 3, 1])
        with self.assertRaises(FileExistsError):
            gp.inspect(self.motion, self.root/"tables")

    def test_loss(self):
        self.motion.summary.update(incomplete=True, dropped=1)
        with self.assertRaisesRegex(ValueError, "complete"):
            gp.packet_clip(self.motion, self.raw)
        self.motion.summary.update(overflow=1)
        self.assertIsNone(gp.inspect(self.motion)["matched_packet_hz"])

    def test_frozen_parameters(self):
        with self.assertRaisesRegex(ValueError, "independent"):
            gp.calibrate(self.clip, "A", "one", TURNS, self.trial)
        with self.assertRaisesRegex(ValueError, "setup"):
            gp.calibrate(self.clip, "B", "two", TURNS, self.trial)
        with self.assertRaisesRegex(ValueError, "independent"):
            gp.validate(self.trial, self.clip, "A", verified=True)
        altered = deepcopy(TURNS)
        altered["fit"][0][-1] = 100
        with self.assertRaisesRegex(ValueError, "5%"):
            gp.calibrate(self.clip, "A", "two", altered, self.trial)
        self.clip.values = [(v[0]+30, *v[1:]) for v in self.clip.values]
        with self.assertRaisesRegex(ValueError, "bias"):
            gp.calibrate(self.clip, "A", "two", TURNS, self.trial)

    def test_verified_export(self):
        checked = gp.calibrate(self.clip, "A", "two", TURNS, self.trial)
        out = self.root/"out.gcsv"
        video = dict(fps="100", frames=1901, pts_s=[i/100 for i in range(1901)],
                     mode=self.raw.mode, samples=4002, timing=self.raw.timing)
        anchors = [[self.stamp+t*1000000, t-.5] for t in (1, 10, 19)]
        def run():
            return gp.export(self.clip, self.raw, checked, "A", anchors, video, out)
        video["samples"] += 1
        with self.assertRaisesRegex(ValueError, "video"):
            run()
        video["samples"] -= 1
        anchors[1][1] += .02
        with self.assertRaisesRegex(ValueError, "residual"):
            run()
        anchors[1][1] -= .02
        self.assertEqual(run()["rows"], 1951)
        self.assertEqual(list(map(float, out.read_text().splitlines()[7].split(","))), [0.0]*4)
        with self.assertRaises(FileExistsError):
            run()

    def test_mode_and_channel_guard(self):
        wrong = deepcopy(self.trial)
        wrong["fit"]["axes"]["X"]["channel"] = 5
        with self.assertRaisesRegex(ValueError, "history"):
            gp.validate(wrong, self.clip, "A")
        self.clip.fps = "50"
        with self.assertRaisesRegex(ValueError, "mode"):
            gp.validate(self.trial, self.clip, "A")
