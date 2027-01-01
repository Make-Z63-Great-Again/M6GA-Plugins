#!/usr/bin/env python3
"""Read-only H1 packet statistics. Rates refer to saved packets, not sensor ODR."""
import argparse
import json
from pathlib import Path
import struct

HEADER = struct.Struct('<8s3Q16I4Q4I')
ROW = struct.Struct('<3QIBBH144s')


def inspect_graw(path):
    with Path(path).open('rb') as f:
        buf = f.read(HEADER.size)
        if len(buf) != HEADER.size or buf[:8] != b'M6GAGRY2':
            raise ValueError('expected an H1 GRAW2 header')
        h = HEADER.unpack(buf)[1:]
        hz, n, lost = h[5:8]
        if h[3] != 1 or h[23:26] != (1, h[4], hz) or not hz or not 0 < n <= 8191:
            raise ValueError('invalid clip or timing header')
        first = last = previous_seq = previous_xyz = previous_stamp = None
        triples = changes = seq_gaps = time_gaps = unverified = 0
        counts = [0] * 6
        for i in range(n):
            buf = f.read(ROW.size)
            if len(buf) != ROW.size:
                raise ValueError(f'truncated packet {i}')
            tick, stamp, prev, seq, count, slot, flags, raw = ROW.unpack(buf)
            if slot > 7 or flags & ~15 or (flags & 1 and slot != (seq - 1) % 8):
                raise ValueError(f'invalid packet metadata at {i}')
            xyz = tuple(struct.unpack_from('<h', raw, j)[0] for j in (26, 50, 74, 12, 36, 60))
            if i:
                if seq == previous_seq or tick < last:
                    raise ValueError(f'duplicate sequence or reversed counter at {i}')
                changes += xyz != previous_xyz
                seq_gaps += seq != (previous_seq + 1) % (1 << 32)
                time_gaps += prev != previous_stamp or stamp <= previous_stamp
            else:
                first = tick
            if flags & 2:
                if not flags & 1 or not stamp or not 1 <= count <= 5 or (
                        prev and (stamp - prev) // 8000 != count):
                    raise ValueError(f'bad history validity at {i}')
                triples += count
                counts[count] += 1
            else:
                unverified += 1
            previous_seq, last, previous_xyz, previous_stamp = seq, tick, xyz, stamp
        if f.read(1) or (first, last) != (h[20], h[21]) or first != h[0]:
            raise ValueError('inconsistent clip boundaries or file length')
    span = (last - first) / hz
    return dict(file=Path(path).name, video_setting_fps=h[9] / h[10] if h[10] else None,
                saved_packets=n, dropped=lost, packet_span_s=span,
                saved_packets_per_s=(n - 1) / span if span else None,
                six_field_changes_per_s=changes / span if span else None,
                sequence_gap_events=seq_gaps, history_time_breaks=time_gaps,
                history_triples=triples, packets_without_verified_history=unverified,
                packets_by_valid_count={j: counts[j] for j in range(1, 6)})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('files', nargs='+')
    try:
        for file in parser.parse_args().files:
            print(json.dumps(inspect_graw(file), ensure_ascii=False, indent=2))
    except (OSError, ValueError) as exc:
        parser.error(str(exc))
