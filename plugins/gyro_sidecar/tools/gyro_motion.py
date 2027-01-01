"""Inspect R5 GVR motion and function outputs, optionally verifying GRAW."""
import argparse
import csv
import json
import struct
from dataclasses import dataclass
from pathlib import Path

from gyro_calibrate import read_raw_samples, timing_error


PRIMARY, HISTORY, MATCH, AUX, GAP, REPEAT, PROFILE, SNAPSHOT = (1 << i for i in range(8))
WIRE = struct.Struct("<3Q2I6h15h2h2B4I")
RESULT = struct.Struct("<QI2BH6h16s132s")
HAS_V, HAS_INPUT_OR_RUN, HAS_CONTEXT, HAS_RATIO = 1, 2, 4, 8
# (common numerator, X denominator, Y denominator), EVR branch only.
RATIOS = (None, (1, 1, 1), (1, 1, 3), (1, 3, 3), (1, 3, 6), (1, 3, 24), (2, 3, 3))


@dataclass(frozen=True)
class MotionRow:
    ticks: int
    stamp: int
    previous: int
    index: int
    flags: int
    v: tuple
    history: tuple
    aux: tuple
    weight: int
    count: int
    mode: int
    profile: tuple

    @property
    def ratio_code(self):
        return (self.flags >> 8) & 7

    @property
    def valid_count(self):
        if not self.flags & HISTORY or not 1 <= self.count <= 5:
            return 0
        if self.previous and (self.stamp - self.previous) // 8000 != self.count:
            return 0
        return self.count


@dataclass(frozen=True)
class ResultRow:
    ticks: int
    observed: int
    kind: int
    flags: int
    reserved: int
    v: tuple
    context: bytes
    data: bytes

    @property
    def ratio_code(self):
        return self.context[0] if self.flags & HAS_RATIO else 0

    @property
    def combined(self):
        if self.kind == 1:
            return struct.unpack_from("<2i", self.data)

    @property
    def inputs(self):
        if self.kind == 1 and self.flags & HAS_INPUT_OR_RUN:
            return struct.unpack_from("<8iB", self.data, 8)

    @property
    def recomputed(self):
        values = self.inputs
        if values and self.ratio_code:
            return estimate_mix(self.ratio_code, values[6:8], values[2:4], values[8])

    @property
    def eis_context(self):
        if self.flags & HAS_CONTEXT:
            # C2.01 checks one byte at +45 and an unsigned word at +48.
            return struct.unpack("<8BI2H", self.context)

    @property
    def eis_processed(self):
        if self.flags & HAS_CONTEXT:
            return bool(self.flags & HAS_INPUT_OR_RUN)

    @property
    def eis_pair(self):
        # Each branch has an independent mode check. Unwritten bytes in
        # the pre-cleared output are not measurements, even when zero.
        if self.eis_processed and self.eis_context[0] == 0:
            return struct.unpack_from("<2h", self.data, 0x4c)

    @property
    def eis_pair_b(self):
        if self.eis_processed and self.eis_context[3] == 0:
            return struct.unpack_from("<2h", self.data, 0x6a)


@dataclass(frozen=True)
class MotionClip:
    summary: dict
    data: bytes
    result_data: bytes = b""

    @property
    def rows(self):
        # Decode lazily so long clips do not keep a Python object for every point.
        for r in WIRE.iter_unpack(self.data):
            yield MotionRow(*r[:5], r[5:11], tuple(r[i:i+3] for i in range(11, 26, 3)),
                            r[26:28], *r[28:31], r[31:])

    @property
    def results(self):
        for r in RESULT.iter_unpack(self.result_data):
            yield ResultRow(*r[:5], r[5:11], *r[11:])


def _check_results(clip, raw):
    info = clip.summary
    prior = None
    for n, row in enumerate(clip.results):
        f = row.flags
        # Results can be recorded before the first or after the last EVR sample.
        # The snapshot count is not a sample index or a synchronized join key.
        if (row.kind not in (1, 2, 3) or row.reserved or row.observed > info["samples"]
                or (not f & HAS_V and any(row.v))):
            raise ValueError(f"invalid result kind, reserved field, count or channels at row {n}")
        # Both producers take the stream lock when appending. Equal ticks
        # are possible, but the number of accepted samples cannot decrease.
        i, t = row.observed, row.ticks
        lower = (raw[0][i-1] if raw else info["first_ticks"]) if i else 0
        upper = info["stop_ticks"]
        if i < info["samples"]:
            next_tick = raw[0][i] if raw else info["last_ticks"]
            upper = min(next_tick, upper) if upper is not None else next_tick
        if (t == (1 << 64) - 1 or t < lower or (upper is not None and t > upper)
                or (prior is not None and (i < prior.observed or t < prior.ticks))):
            info["result_timing_errors"] += 1
        prior = row
        if row.kind == 1:
            if (f & ~(HAS_V | HAS_INPUT_OR_RUN | HAS_RATIO)
                    or any(row.context[1:]) or not 0 <= row.context[0] < len(RATIOS)
                    or bool(f & HAS_RATIO) != bool(row.context[0])
                    or any(row.data[41 if f & HAS_INPUT_OR_RUN else 8:])):
                raise ValueError(f"invalid combined result fields at row {n}")
            info["combined_rows"] += 1
            if (pair := row.recomputed) is not None:
                info["combined_checked"] += 1
                info["combined_mismatches"] += int(row.combined != pair)
        else:
            ctx = row.eis_context
            if (f & ~(HAS_V | HAS_INPUT_OR_RUN | HAS_CONTEXT)
                    or (ctx is None and (any(row.context) or f & HAS_INPUT_OR_RUN))
                    or (ctx and bool(ctx[7] and ctx[8] > 1) != row.eis_processed)):
                raise ValueError(f"invalid EIS result fields at row {n}")
            info[f"eis_path_{row.kind}"] += 1
            if ctx is None:
                info["eis_unknown"] += 1
            elif row.eis_processed:
                info["eis_processed"] += 1
            else:
                info["eis_early"] += 1
        info["result_with_v"] += int(bool(f & HAS_V))


def read_gvr(path, graw=None):
    """Check the complete file before export. Declared data loss stays visible."""
    with Path(path).open("rb") as stream:
        header = stream.read(160)
        if len(header) != 160 or header[:8] not in (b"M6GAVR01", b"M6GAVR02"):
            raise ValueError("expected an R5 M6GAVR01 or M6GAVR02 file")
        (start, duration, _, version, ident, hz, samples, dropped, _, num, den,
         source, _, _, _, size, kind, _, reserved) = struct.unpack_from("<3Q16I", header, 8)
        opened, first, last, stopped, rev, clip_id, freq, flags = struct.unpack_from("<4Q4I", header, 96)
        fmt, stride, rows, overflow = struct.unpack_from("<4I", header, 144)
        if (version != 1 or rev != 1 or fmt != int(header[6:8]) or stride != WIRE.size or reserved
                or ident != clip_id or not hz or hz != freq or not flags & 2 or flags & ~7
                or first != start or last - first != duration or (num and not den)
                or not 1 <= samples <= 65535 or duration < samples - 1
                or (samples == 1 and duration) or rows > 65535
                or not samples <= rows + overflow <= 7*samples):
            raise ValueError("invalid motion header, counters or dimensions")
        result_rows = result_lost = 0
        if fmt == 2:
            extra = stream.read(16)
            if len(extra) != 16:
                raise ValueError("truncated GVR result header")
            result_rev, size_bytes, result_rows, result_lost = struct.unpack("<4I", extra)
            if result_rev != 1 or size_bytes != RESULT.size or result_rows > 16383:
                raise ValueError("invalid result version, stride or count")
        data = stream.read(rows*stride)
        result_data = stream.read(result_rows * RESULT.size + 1)
        if len(data) != rows*stride or len(result_data) != result_rows * RESULT.size:
            raise ValueError("motion record count and file length disagree")
    raw = None
    if graw is not None:
        with Path(graw).open("rb") as stream:
            if stream.read(144) != b"M6GAGRY1" + header[8:144]:
                raise ValueError("GRAW and GVR clip metadata or timing differ")
            raw = read_raw_samples(stream, samples, first, last)
    info = dict(clip_id=ident, tick_hz=hz, samples=samples, dropped=dropped, rows=rows,
                overflow=overflow, rec_size=size, rec_file_type=kind, fps_source=source,
                fps=f"{num}/{den}" if num else None, first_ticks=first, last_ticks=last,
                open_ticks=opened if flags & 1 else None, stop_ticks=stopped if flags & 4 else None,
                paired=raw is not None, primary=0, history_rows=0, history_points=0, matches=0,
                repeats=0, snapshots=0, gaps=0, invalid_counts=0, aux_rows=0, profile_rows=0,
                c5_8000_rows=0, actuator_telemetry=False, gvr_version=fmt, ratio_rows=0,
                estimated_rows=0, result_rows=result_rows, result_lost=result_lost,
                result_with_v=0, result_timing_errors=0, combined_rows=0, combined_checked=0, combined_mismatches=0,
                eis_path_2=0, eis_path_3=0, eis_processed=0, eis_early=0, eis_unknown=0)
    info["result_status"] = ("unsupported" if fmt == 1 else "loss" if result_lost else
                             "present" if result_rows else "none")
    info["timing_error"] = timing_error(info)
    clip = MotionClip(info, data, result_data)
    prior = None
    group_size = 0
    last_stamp = 0
    last_endpoint = None
    for n, row in enumerate(clip.rows):
        f = row.flags
        if (f & ~(0x7ff if fmt == 2 else 255) or row.ratio_code >= len(RATIOS)
                or not f & (PRIMARY | HISTORY) or
                (not f & PRIMARY and f & ~(HISTORY | GAP)) or
                (f & HISTORY and f & (REPEAT | SNAPSHOT)) or
                (f & REPEAT and f & SNAPSHOT) or
                (not f & AUX and (any(row.aux) or row.weight)) or
                (not f & PROFILE and any(row.profile)) or (not f & PRIMARY and row.mode) or
                (f & AUX and row.mode in (0, 2)) or not f & (HISTORY | REPEAT | GAP)):
            raise ValueError(f"invalid flags or inactive fields at row {n}")
        if (row.index >= samples or not first <= row.ticks <= last
                or (row.index == 0 and row.ticks != first)
                or (row.index == samples - 1 and row.ticks != last)):
            raise ValueError(f"EVR index or timestamp outside clip at row {n}")
        if prior and row.index == prior.index:
            group_size += 1
            if (group_size > 7 or prior.flags & PRIMARY or row.ticks != prior.ticks
                    or row.v != prior.v or not f & HISTORY):
                raise ValueError(f"invalid EVR packet group at row {n}")
        else:
            group_size = 1
            if prior and (not prior.flags & PRIMARY or row.index < prior.index or row.ticks <= prior.ticks):
                raise ValueError(f"incomplete or reversed EVR group at row {n}")
        if raw and (row.ticks != raw[0][row.index] or row.v != raw[1][row.index]):
            raise ValueError(f"GRAW and GVR ticks or channels differ at row {n}")
        if f & HISTORY:
            if row.stamp <= last_stamp or row.previous >= row.stamp:
                raise ValueError(f"invalid history timestamp at row {n}")
            if not f & GAP and (not row.valid_count or
                    (row.previous and (row.stamp-row.previous)//8000 != row.count) or
                    (last_stamp and not overflow and row.previous != last_stamp)):
                raise ValueError(f"unmarked history gap at row {n}")
            last_stamp = row.stamp
            last_endpoint = row.history[-1]
            info["history_points"] += row.valid_count
            info["invalid_counts"] += int(not row.valid_count)
        elif (row.count or row.previous or (not f & REPEAT and row.stamp)
              or (not f & SNAPSHOT and any(map(any, row.history)))
              or (f & REPEAT and (not row.stamp or row.stamp < last_stamp
                                  or (row.stamp == last_stamp and row.v[3:] != last_endpoint)
                                  or (row.stamp != last_stamp and not overflow)))):
            raise ValueError(f"invalid repeated or untimed packet at row {n}")
        if f & MATCH and not f & HISTORY:
            raise ValueError(f"match without history at row {n}")
        if f & (MATCH | SNAPSHOT) and row.history[-1] != row.v[3:]:
            raise ValueError(f"EVR and history endpoint differ at row {n}")
        for flag, key in ((PRIMARY, "primary"), (HISTORY, "history_rows"), (MATCH, "matches"),
                          (AUX, "aux_rows"), (GAP, "gaps"), (REPEAT, "repeats"),
                          (PROFILE, "profile_rows"), (SNAPSHOT, "snapshots")):
            info[key] += int(bool(f & flag))
        if f & PRIMARY and row.v[4] == -32768:
            info["c5_8000_rows"] += 1
        if row.ratio_code:
            info["ratio_rows"] += 1
            info["estimated_rows"] += int(bool(f & AUX))
        prior = row
    info["missing_primary"] = samples - info["primary"]
    if prior and not prior.flags & PRIMARY:
        raise ValueError("unterminated EVR packet group")
    # The producer drops whole EVR groups of one to seven rows.
    if not info["missing_primary"] <= overflow <= 7*info["missing_primary"]:
        raise ValueError("EVR group loss and declared overflow disagree")
    _check_results(clip, raw)
    info["incomplete"] = bool(dropped or overflow or result_lost or info["timing_error"]
                              or info["result_timing_errors"] or info["combined_mismatches"]
                              or info["gaps"] or info["invalid_counts"]
                              or info["snapshots"] or info["matches"] + info["repeats"] < samples)
    return clip


def _trunc(n, d):
    # Firmware signed integer division truncates toward zero.
    return n // d if n >= 0 else -((-n) // d)


def estimate_mix(code, main, aux, weight):
    """Replay the two binary64 divisions and final signed FCVTZS in order."""
    if not 1 <= code < len(RATIOS):
        raise ValueError("unsupported EVR ratio code")
    num, dx, dy = RATIOS[code]
    pct = 0 if weight == 255 else weight
    return tuple(max(-2147483648, min(2147483647,
                     int(main[i]*num/d + aux[i]*num/d*pct/100)))
                 for i, d in enumerate((dx, dy)))


def _intermediates(row):
    if not row.flags & PRIMARY:
        return (None,)*8
    c4, c5 = row.v[3:5]
    aux = (None, None, None)
    if row.flags & AUX:
        aux = (-_trunc(row.aux[0]*65536, 1521), _trunc(row.aux[1]*65536, 1521),
               0 if row.weight == 255 else row.weight)
    return (-_trunc(c4*4096, 1521), _trunc(c5*4096, 1521), *aux,
            _trunc(c4*12, 1000), _trunc(c5*12, 1000), int(c5 == -32768))


def export_csv(clip, target):
    """Preserve every raw slot. Only an observed count can mark a point valid."""
    with Path(target).open("x", encoding="ascii", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow("row,index,ticks,flags,primary,gap,c1,c2,c3,c4,c5,c6,stamp,previous,"
                        "count,valid_count,slot,valid,nominal_offset,h1,h2,h3,aux1,aux2,weight,"
                        "mode,profile1,profile2,profile3,dropped,overflow,internal_a,internal_b,"
                        "aux_a,aux_b,effective_weight,ttl_c4,ttl_c5,c5_8000,ratio_code,"
                        "ratio_num,ratio_den_x,ratio_den_y,estimated_x,estimated_y".split(","))
        for n, row in enumerate(clip.rows):
            f = row.flags
            derived = _intermediates(row)
            code = row.ratio_code
            estimated = (estimate_mix(code, derived[:2], derived[2:4], row.weight)
                         if code and f & AUX else (None, None))
            slots = range(5) if f & (HISTORY | SNAPSHOT) else (None,)
            for i in slots:
                valid = i is not None and i >= 5 - row.valid_count
                writer.writerow([n, row.index, row.ticks, f, int(bool(f & PRIMARY)), int(bool(f & GAP)),
                                 *row.v, row.stamp, row.previous, row.count, row.valid_count, i,
                                 int(valid), (i-4)*8000 if valid else None,
                                 *(row.history[i] if i is not None else (None,)*3),
                                 *((*row.aux, row.weight) if f & AUX else (None,)*3),
                                 row.mode if f & PRIMARY else None,
                                 *(row.profile if f & PROFILE else (None,)*3),
                                 clip.summary["dropped"], clip.summary["overflow"], *derived,
                                 code or None, *(RATIOS[code] or (None,)*3), *estimated])


def export_results_csv(clip, target):
    """Export function results independently of EVR rows, retaining raw bytes."""
    with Path(target).open("x", encoding="ascii", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow("row,ticks,observed,kind,path,flags,result_lost,c1,c2,c3,c4,c5,c6,"
                        "combined_x,combined_y,aux1,aux2,aux_a,aux_b,main1,main2,internal_a,"
                        "internal_b,weight,ratio_code,ratio_num,ratio_den_x,ratio_den_y,"
                        "recomputed_x,recomputed_y,combined_match,eis_status,par0,par1,par2,"
                        "par3,par4,par5,par44,par45,par48,par40,par42,eis_s16_4c,eis_s16_4e,"
                        "eis_s16_6a,eis_s16_6c,context_hex,data_hex".split(","))
        for n, row in enumerate(clip.results):
            code = row.ratio_code
            recomputed = row.recomputed
            status = None
            if row.kind != 1:
                status = ("unknown" if row.eis_processed is None else
                          "processed" if row.eis_processed else "early_return")
            writer.writerow([n, row.ticks, row.observed, row.kind,
                             ("", "combined", "eis_2", "eis_3")[row.kind], row.flags,
                             clip.summary["result_lost"], *(row.v if row.flags & HAS_V else (None,)*6),
                             *(row.combined or (None,)*2), *(row.inputs or (None,)*9),
                             code or None, *(RATIOS[code] or (None,)*3),
                             *(recomputed or (None,)*2),
                             int(recomputed == row.combined) if recomputed is not None else None,
                             status, *(row.eis_context or (None,)*11), *(row.eis_pair or (None,)*2),
                             *(row.eis_pair_b or (None,)*2), row.context.hex(), row.data.hex()])


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("gvr", type=Path)
    parser.add_argument("--graw", type=Path, help="verify the GRAW header and every EVR join")
    parser.add_argument("--csv", type=Path, help="new CSV file with raw slots and validity flags")
    parser.add_argument("--results-csv", type=Path, help="new CSV file with independent function returns")
    args = parser.parse_args(argv)
    try:
        clip = read_gvr(args.gvr, args.graw)
        targets = [p.resolve() for p in (args.csv, args.results_csv) if p]
        if len(set(targets)) != len(targets) or any(p.exists() for p in targets):
            raise ValueError("use distinct, new CSV paths")
        if args.csv:
            export_csv(clip, args.csv)
        if args.results_csv:
            export_results_csv(clip, args.results_csv)
        print(json.dumps(clip.summary))
    except (ValueError, OSError, struct.error) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
