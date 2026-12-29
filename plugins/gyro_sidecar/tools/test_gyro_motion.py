"""Synthetic packet and join checks. No physical scale is assumed."""
import csv
import io
import json
import struct
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout
from pathlib import Path

import gyro_motion as gm
import gyro_calibrate as gc


START = (1 << 54) + 37
HZ = 24_000_000
V = (-32768, 1, 2, 300, -400, 32767)
H = (501, 502, 503, 401, 402, 403, 301, 302, 303, 201, 202, 203, *V[3:])
ACTIVE = gm.PRIMARY | gm.HISTORY | gm.MATCH


def packet(i, flags=ACTIVE, stamp=40000, prev=0, count=5, history=H):
    return struct.pack("<QQQII6h15h2hBB4I", START + i*HZ//100, stamp, prev, i, flags, *V,
                       *history, *((-32768, 87, 255) if flags & gm.AUX else (0, 0, 0)), count,
                       *((1, 42, 43, 44) if flags & gm.PROFILE else (0,)*4))


def result(kind, flags, ctx=b"", data=b"", observed=0, ticks=START-1):
    # Asynchronous values deliberately differ from GRAW.
    return struct.pack("<QI2BH6h16s132s", ticks, observed, kind, flags, 0,
                       *(V[::-1] if flags & gm.HAS_V else (0,)*6), ctx, data)


class MotionTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name)
        self.gvr = self.base / "clip.gvr"
        self.graw = self.base / "clip.graw"
        self.csv = self.base / "packets.csv"
        self.results = self.base / "results.csv"

    def write(self, packets, samples=2, overflow=0, dropped=0):
        duration = (samples - 1)*HZ//100
        header = struct.pack("<3Q16I", START, duration, round(1e15/HZ), 1, 7, HZ, samples,
                             dropped, 100, 25, 1, 3, 1000000, 0, 0, 4, 2, 0, 0)
        header += struct.pack("<4Q4I", START-HZ, START, START+duration, START+duration+HZ, 1, 7, HZ, 7)
        self.graw.write_bytes(b"M6GAGRY1" + header + b"".join(
            struct.pack("<Q6hI", START+i*HZ//100, *V, 0) for i in range(samples)))
        self.gvr.write_bytes(b"M6GAVR01" + header + struct.pack("<4I", 1, 96, len(packets), overflow)
                             + b"".join(packets))

    def write_v2(self, packets, results=(), lost=0):
        self.write(packets, samples=len(packets))
        old = self.gvr.read_bytes()
        self.gvr.write_bytes(b"M6GAVR02" + old[8:144] +
                             struct.pack("<8I", 2, 96, len(packets), 0, 1, 176, len(results), lost)
                             + old[160:] + b"".join(results))

    def test_scale_codes_and_estimates(self):
        self.write([packet(0)], samples=1)
        old = gm.read_gvr(self.gvr)
        self.assertEqual(old.summary["result_status"], "unsupported")
        self.assertEqual(list(old.results), [])
        # Binary64 scaling precedes weighting. Exact rational folding would
        # yield 4096 and 2048 where the original returns 4095 and 2047.
        estimates = [(-12288, 12288), (-12288, 4095), (-4095, 4095),
                     (-4095, 2047), (-4095, 511), (-8191, 8191)]
        packets = []
        for i in range(8):
            # Same EVR inputs, six different scales. Omit ratio and AUX separately.
            f = ACTIVE | gm.PROFILE | ((i+1 if i < 6 else i-6) << 8)
            data = bytearray(packet(i, f | (0 if i == 7 else gm.AUX), (i+1)*40000, i*40000))
            for offset in (38, 68):
                struct.pack_into("<hh", data, offset, -1521, -1521)
            if i != 7:
                struct.pack_into("<hhB", data, 74, 1521, 1521, 25)
            packets.append(data)
        self.write_v2(packets)
        clip = gm.read_gvr(self.gvr)
        self.assertEqual(clip.summary["result_status"], "none")
        self.assertEqual((clip.summary["ratio_rows"], clip.summary["estimated_rows"]), (7, 6))
        gm.export_csv(clip, self.csv)
        with self.csv.open(newline="") as stream:
            rows = list(csv.DictReader(stream))[::5]
        for n, pair in enumerate(estimates):
            self.assertEqual((int(rows[n]["estimated_x"]), int(rows[n]["estimated_y"])), pair)
        self.assertEqual(rows[4]["ratio_den_y"], "24")
        for row in rows[6:]:
            self.assertEqual((row["estimated_x"], row["estimated_y"]), ("", ""))
        for weight, pair in ((0, (-4096, -4096)), (255, (-4096, -4096)),
                             (50, (-36864, 28672)), (100, (-69632, 61440)),
                             (254, (-170557, 162365))):
            self.assertEqual(gm.estimate_mix(1, (-4096, -4096), (-65536, 65536), weight), pair)

    def test_independent_combined_and_eis_returns(self):
        inputs = (1521, 1521, -65536, 65536, -1521, -1521, 4096, -4096, 25)
        ctx = struct.pack("<8BI2H", 0, 2, 3, 0, 5, 6, 10, 1, 17, 640, 384)
        eis = bytearray(range(132))
        struct.pack_into("<hh", eis, 0x4c, -128, 127)
        struct.pack_into("<hh", eis, 0x6a, 0, -42)
        early = bytes(72) + bytes(eis[72:])
        returns = [
            result(1, 11, b"\x04", struct.pack("<10iB", -4095, 2047, *inputs)),
            result(1, 10, b"\x04", struct.pack("<10iB", 11, 12, *inputs)),
            result(1, 0, data=struct.pack("<2i", -1, 2)),
            result(2, 7, ctx, eis, observed=1, ticks=START+1),
            result(3, 4, ctx[:7] + b"\0" + ctx[8:], early, observed=1, ticks=START+2),
            result(3, 4, ctx[:8] + struct.pack("<I", 1) + ctx[12:], early, observed=1, ticks=START+3),
            result(2, 0, data=eis, observed=1, ticks=START+4)]
        self.write_v2([packet(0)], returns)
        clip = gm.read_gvr(self.gvr, self.graw)
        out = io.StringIO()
        with redirect_stdout(out):
            gm.main([str(self.gvr), "--graw", str(self.graw), "--results-csv", str(self.results)])
        info = json.loads(out.getvalue())
        self.assertEqual(info, clip.summary)
        self.assertEqual(info["result_status"], "present")
        self.assertEqual((info["result_rows"], info["result_lost"], info["result_with_v"]), (7, 0, 2))
        self.assertEqual((info["combined_rows"], info["combined_checked"], info["combined_mismatches"]), (3, 2, 1))
        self.assertEqual((info["eis_processed"], info["eis_early"], info["eis_unknown"]), (1, 2, 1))
        first = next(clip.results)
        self.assertEqual((first.observed, first.ticks, first.v), (0, START-1, V[::-1]))
        self.assertEqual((first.inputs, first.combined, first.recomputed), (inputs, (-4095, 2047), (-4095, 2047)))
        with self.results.open(newline="") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual([r["combined_match"] for r in rows[:3]], ["1", "0", ""])
        self.assertEqual((rows[1]["combined_x"], rows[1]["recomputed_y"]), ("11", "2047"))
        self.assertEqual((rows[2]["c1"], rows[2]["aux1"]), ("", ""))
        self.assertEqual([r["eis_status"] for r in rows[3:]], ["processed", "early_return", "early_return", "unknown"])
        self.assertEqual((rows[3]["par40"], rows[3]["par42"], rows[3]["par48"]), ("640", "384", "17"))
        self.assertEqual((rows[3]["eis_s16_4c"], rows[3]["eis_s16_4e"]), ("-128", "127"))
        self.assertEqual((rows[3]["eis_s16_6a"], rows[3]["eis_s16_6c"]), ("0", "-42"))
        for row in rows[4:]:
            self.assertEqual((row["eis_s16_4c"], row["eis_s16_4e"]), ("", ""))
            self.assertEqual((row["eis_s16_6a"], row["eis_s16_6c"]), ("", ""))
        for row, raw in zip(rows, returns, strict=True):
            self.assertEqual(bytes.fromhex(row["context_hex"] + row["data_hex"]), raw[28:])
            self.assertNotIn(None, row)

    def test_result_clock_and_eis_word_guard(self):
        # A low byte of 1 would incorrectly select the early return.
        ctx = struct.pack("<8BI2H", 1, 2, 3, 4, 5, 6, 10, 1, 0x10203001, 640, 384)
        before = result(2, 6, ctx, observed=0, ticks=START-1)
        during = result(1, 0, observed=1, ticks=START)
        after = result(2, 6, ctx, observed=1, ticks=START+1)
        self.write_v2([packet(0)], [before, during, after])
        clip = gm.read_gvr(self.gvr, self.graw)
        self.assertEqual(clip.summary["eis_early"], 0)
        self.assertEqual(next(clip.results).eis_context[8], 0x10203001)
        self.assertEqual(clip.summary["result_timing_errors"], 0)
        self.assertFalse(clip.summary["incomplete"])
        for bad in ([after, before], [result(1, 0, observed=1, ticks=START-1)],
                    [result(1, 0, observed=0, ticks=START+1)],
                    [result(2, 6, ctx, observed=1, ticks=START+HZ+1)]):
            self.write_v2([packet(0)], bad)
            clip = gm.read_gvr(self.gvr, self.graw)
            self.assertGreater(clip.summary["result_timing_errors"], 0)
            self.assertTrue(clip.summary["incomplete"])
            self.assertEqual(len(list(clip.results)), len(bad))

    def test_independent_difference_modes(self):
        data = bytearray(132)
        struct.pack_into("<hh", data, 0x4c, -42, 0)
        struct.pack_into("<hh", data, 0x6a, 0, 36)
        for mode in (0, 1, 2, 3, 4):
            for mode_b in (0, 1):
                ctx = struct.pack("<8BI2H", mode, 2, 3, mode_b, 5, 6, 10, 1, 257, 640, 384)
                self.write_v2([packet(0)], [result(2, 6, ctx, data)])
                row = next(gm.read_gvr(self.gvr, self.graw).results)
                self.assertEqual(row.eis_pair, None if mode else (-42, 0))
                self.assertEqual(row.eis_pair_b, None if mode_b else (0, 36))
                self.assertEqual(row.data, data)

    def test_result_loss_and_output_guards(self):
        self.write_v2([packet(0)], lost=0xffffffff)
        clip = gm.read_gvr(self.gvr)
        self.assertEqual((clip.summary["result_status"], clip.summary["result_lost"]), ("loss", 0xffffffff))
        self.assertTrue(clip.summary["incomplete"])
        self.results.write_text("existing")
        for target in (self.csv, self.results):
            with redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                gm.main([str(self.gvr), "--csv", str(self.csv), "--results-csv", str(target)])
            self.assertFalse(self.csv.exists())
        with self.assertRaises(FileExistsError):
            gm.export_results_csv(clip, self.results)
        self.assertEqual(self.results.read_text(), "existing")

    def test_v2_invalid_header_flags_padding_and_counts(self):
        self.write_v2([packet(0)], [result(1, 0)])
        original = self.gvr.read_bytes()
        for blob in (original[:172], original[:-1], original+b"?", b"M6GAVR01"+original[8:]):
            self.gvr.write_bytes(blob)
            with self.assertRaises(ValueError):
                gm.read_gvr(self.gvr)
        for pos, value in ((144,1), (160,0), (164,175), (168,16384), (176+29,7),
                           (176+29,8), (272+8,2), (272+12,4), (272+13,16),
                           (272+14,1), (272+16,1), (272+28,1), (272+43,1),
                           (272+52,1), (272+175,1)):
            data = bytearray(original)
            if pos < 176:
                struct.pack_into("<I", data, pos, value)
            else:
                data[pos] = value
            self.gvr.write_bytes(data)
            with self.subTest(pos=pos), self.assertRaises(ValueError):
                gm.read_gvr(self.gvr)
        for row in (result(1, 4), result(1, 8), result(1, 8, b"\x07"), result(2, 8),
                    result(1, 2, data=bytes(41)+b"\x01"), result(3, 6), result(3, 0, b"?"),
                    result(3, 4, bytes(7) + b"\x01\x02")):
            self.write_v2([packet(0)], [row])
            with self.assertRaises(ValueError):
                gm.read_gvr(self.gvr)

    def test_catchup_repeat_and_csv(self):
        self.write([packet(0), packet(1, gm.HISTORY, 56000, 40000, 2),
                    packet(1, ACTIVE | gm.PROFILE | gm.AUX, 64000, 56000, 1),
                    packet(2, gm.PRIMARY | gm.REPEAT, 64000, 0, 0, (0,)*15)], samples=3)
        out = io.StringIO()
        with redirect_stdout(out):
            gm.main([str(self.gvr), "--graw", str(self.graw), "--csv", str(self.csv)])
        info = json.loads(out.getvalue())
        self.assertTrue(info["paired"])
        self.assertFalse(info["incomplete"])
        self.assertFalse(info["actuator_telemetry"])
        self.assertEqual((info["history_points"], info["repeats"], info["primary"]), (8, 1, 3))
        with self.csv.open(newline="") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual(len(rows), 16)
        self.assertEqual(rows[0]["ticks"], str(START))
        self.assertEqual(rows[0]["nominal_offset"], "-32000")
        self.assertEqual([r["valid"] for r in rows[5:10]], list("00011"))
        self.assertEqual(rows[5]["h1"], "501")
        self.assertEqual(rows[5]["nominal_offset"], "")
        for key in ("internal_a", "internal_b", "aux_a", "aux_b", "effective_weight",
                    "ttl_c4", "ttl_c5", "c5_8000"):
            self.assertEqual(rows[5][key], "")
        for key in ("aux_a", "aux_b", "effective_weight"):
            self.assertEqual(rows[0][key], "")
        self.assertEqual(rows[14]["effective_weight"], "0")
        self.assertEqual(rows[14]["aux_a"], "1411889")
        self.assertEqual(rows[8]["nominal_offset"], "-8000")
        self.assertEqual(rows[14]["h3"], str(V[5]))
        self.assertEqual(rows[14]["aux1"], "-32768")
        self.assertEqual(rows[14]["weight"], "255")
        self.assertEqual(rows[14]["profile3"], "44")
        self.assertEqual(rows[15]["h1"], "")
        self.assertEqual(rows[15]["slot"], "")
        with self.assertRaises(FileExistsError):
            gm.export_csv(gm.read_gvr(self.gvr), self.csv)

    def test_explicit_loss_and_snapshot(self):
        self.write([packet(0, ACTIVE | gm.GAP, 48000, 0, 6),
                    packet(1, gm.PRIMARY | gm.GAP | gm.SNAPSHOT, 0, 0, 0),
                    packet(2, gm.PRIMARY | gm.GAP, 0, 0, 0, (0,)*15)], samples=4, overflow=1, dropped=2)
        clip = gm.read_gvr(self.gvr, self.graw)
        self.assertTrue(clip.summary["incomplete"])
        self.assertEqual(clip.summary["missing_primary"], 1)
        self.assertEqual(clip.summary["invalid_counts"], 1)
        self.assertEqual(clip.summary["history_points"], 0)
        self.assertEqual(clip.summary["snapshots"], 1)
        self.assertEqual(list(clip.rows)[1].history[-1], V[3:])
        self.write([packet(0)], samples=1)
        self.assertTrue(gm.read_gvr(self.gvr, self.graw).summary["paired"])

    def test_count_and_stamp_disagreement_keeps_raw_only(self):
        self.write([packet(0), packet(1, ACTIVE | gm.GAP, 56000, 40000, 5)])
        clip = gm.read_gvr(self.gvr, self.graw)
        self.assertEqual(clip.summary["history_points"], 5)
        self.assertEqual(clip.summary["invalid_counts"], 1)
        self.assertEqual(list(clip.rows)[1].count, 5)
        self.assertEqual(list(clip.rows)[1].valid_count, 0)

    def test_impossible_overflow_and_changed_repeat(self):
        repeat = packet(1, gm.PRIMARY | gm.REPEAT, 40000, 0, 0, (0,)*15)
        for loss in (1, 0xffffffff):
            self.write([packet(0), repeat], overflow=loss)
            with self.assertRaises(ValueError):
                gm.read_gvr(self.gvr)
        self.write([packet(0)], overflow=7)
        self.assertEqual(gm.read_gvr(self.gvr).summary["missing_primary"], 1)
        self.write([packet(0), repeat])
        for path, offset in ((self.gvr, 160 + 96 + 38), (self.graw, 144 + 24 + 14)):
            data = bytearray(path.read_bytes())
            data[offset] ^= 1
            path.write_bytes(data)
        with self.assertRaisesRegex(ValueError, "repeat"):
            gm.read_gvr(self.gvr, self.graw)

    def test_single_sample_and_stop_validity(self):
        self.write([packet(0)], samples=1)
        clip = gc.read_graw(self.graw)
        self.assertEqual(clip.values, [V])
        with self.assertRaisesRegex(ValueError, "two samples"):
            gc.fit(clip, {})
        with self.assertRaisesRegex(ValueError, "two samples"):
            gc.export(clip, {}, [], self.csv)
        self.assertFalse(self.csv.exists())
        self.write([packet(0), packet(1, stamp=80000, prev=40000)])
        for observed in (True, False):
            for path in (self.gvr, self.graw):
                data = bytearray(path.read_bytes())
                struct.pack_into("<Q", data, 120, START - 1)
                struct.pack_into("<I", data, 140, 7 if observed else 3)
                path.write_bytes(data)
            info = gm.read_gvr(self.gvr, self.graw).summary
            self.assertEqual(info["incomplete"], observed)
            self.assertEqual(bool(info["timing_error"]), observed)
            out = io.StringIO()
            with redirect_stdout(out):
                gc.main(["inspect", str(self.graw)])
            self.assertEqual(bool(json.loads(out.getvalue())["timing_error"]), observed)
            clip = gc.read_graw(self.graw)
            if observed:
                with self.assertRaisesRegex(ValueError, "stop"):
                    gc.fit(clip, {})
                with self.assertRaisesRegex(ValueError, "stop"):
                    gc.export(clip, {}, [], self.csv)
                self.assertFalse(self.csv.exists())
            else:
                gc._validate_clip(clip)
        self.assertTrue(gc.timing_error({"open_ticks": 101, "last_ticks": 90, "stop_ticks": 100}))

    def test_mode_and_aux_survive_missing_profile(self):
        data = bytearray(packet(0, ACTIVE | gm.AUX))
        struct.pack_into("<I", data, 80, 7)
        self.write([data], samples=1)
        clip = gm.read_gvr(self.gvr, self.graw)
        gm.export_csv(clip, self.csv)
        with self.csv.open(newline="") as stream:
            first = next(csv.DictReader(stream))
        self.assertEqual((first["mode"], first["aux2"], first["profile1"]), ("7", "87", ""))

    def test_integer_intermediates_and_c5_warning(self):
        cases = [
            (1521, -1521, 255, (-4096, -4096, -65536, -65536, 0, 18, -18, 0)),
            (-1521, 1521, 50, (4096, 4096, 65536, 65536, 50, -18, 18, 0)),
            (-83, 84, 254, (223, 226, 3576, 3619, 254, 0, 1, 0)),
            (84, -83, 0, (-226, -223, -3619, -3576, 0, 1, 0, 0)),
            (32767, -32768, 100, (-88240, -88243, -1411846, -1411889, 100, 393, -393, 1)),
        ]
        packets = []
        for i, (a, b, weight, _) in enumerate(cases):
            data = bytearray(packet(i, ACTIVE | gm.AUX | gm.PROFILE, (i+1)*40000, i*40000))
            for offset in (38, 68, 74):
                struct.pack_into("<hh", data, offset, a, b)
            data[78] = weight
            packets.append(data)
        self.write(packets, samples=len(packets))
        clip = gm.read_gvr(self.gvr)
        self.assertEqual(clip.summary["c5_8000_rows"], 1)
        self.assertFalse(clip.summary["incomplete"])
        gm.export_csv(clip, self.csv)
        with self.csv.open(newline="") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual(len(rows), 5*len(cases))
        for row in rows:
            a, b, weight, expected = cases[int(row["index"])]
            self.assertEqual((int(row["c4"]), int(row["c5"]), int(row["weight"])), (a, b, weight))
            self.assertEqual(tuple(int(row[k]) for k in (
                "internal_a", "internal_b", "aux_a", "aux_b", "effective_weight",
                "ttl_c4", "ttl_c5", "c5_8000")), expected)

    def test_metadata_and_each_raw_value(self):
        self.write([packet(0), packet(1, stamp=80000, prev=40000)])
        raw = self.graw.read_bytes()
        for n in (0, 24, 96, 144, 152, 162, 164, 168, 186):
            changed = bytearray(raw)
            changed[n] ^= 1
            self.graw.write_bytes(changed)
            with self.subTest(offset=n), self.assertRaises(ValueError):
                gm.read_gvr(self.gvr, self.graw)

    def test_reject_corrupt_files(self):
        self.write([packet(0), packet(1, stamp=80000, prev=40000)])
        data = self.gvr.read_bytes()
        for blob in (data[:83], data[:-1], data+b"?", data[1:]):
            self.gvr.write_bytes(blob)
            with self.assertRaises(ValueError):
                gm.read_gvr(self.gvr)
        for pos in (96+32, 144, 148, 152, 160+24, 160+29, 160+36, 160+72, 160+74, 160+90):
            damaged = bytearray(data)
            damaged[pos] ^= 1
            self.gvr.write_bytes(damaged)
            with self.subTest(offset=pos), self.assertRaises(ValueError):
                gm.read_gvr(self.gvr, self.graw)
        for second in (packet(0), packet(1), packet(1, gm.HISTORY, 80000),
                       packet(1, ACTIVE | gm.REPEAT, 80000)):
            self.write([packet(0), second])
            with self.assertRaises(ValueError):
                gm.read_gvr(self.gvr)


if __name__ == "__main__":
    unittest.main()
