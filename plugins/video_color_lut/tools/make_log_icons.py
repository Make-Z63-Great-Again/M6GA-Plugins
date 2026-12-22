#!/usr/bin/env python3
"""Draw the four Log HUD icons in crisp all-caps geometric sans style matching
the native 64x32 fill / 68x36 (+2 px outline) grayscale badge convention, and
emit vcl_log_png.h deterministically with no external font dependencies."""
import argparse
import math
from pathlib import Path
import struct
import zlib

# Coordinate space per glyph: x in [0, w], y in [0, 1] (top = 0, bottom = 1).
# Every glyph uses clean vertical stems, horizontal crossbars, and superellipse
# bowls modeled for 28 px cap height (y = 2..29 in 64x32).
# Primitives:
#   ("rect", x0, y0, x1, y1)
#   ("seg",  x0, y0, x1, y1, sw)          -- crisp flat-end segment
#   ("ring", cx, cy, rx, ry, sw, a0, a1)  -- elliptic arc (degrees, 0=+x, 90=+y)
#   ("rbox", x0, y0, x1, y1, rx, ry, sw, side) -- rounded-rect stroke
#     side: "all" | "open_r" | "top_hook" | "bot_hook" | "C" | "G" | "S" | "3"

SCALE = 4


def seg_dist2(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    l2 = dx * dx + dy * dy
    if l2 == 0.0:
        return (px - ax) ** 2 + (py - ay) ** 2
    t = ((px - ax) * dx + (py - ay) * dy) / l2
    if t < 0.0:
        t = 0.0
    elif t > 1.0:
        t = 1.0
    ex, ey = ax + t * dx, ay + t * dy
    return (px - ex) ** 2 + (py - ey) ** 2


def rrect_sdf(x, y, x0, y0, x1, y1, r):
    """Signed distance to axis-aligned rounded rectangle (negative inside)."""
    cx = 0.5 * (x0 + x1)
    cy = 0.5 * (y0 + y1)
    hx = 0.5 * (x1 - x0) - r
    hy = 0.5 * (y1 - y0) - r
    dx = abs(x - cx) - hx
    dy = abs(y - cy) - hy
    ox = dx if dx > 0.0 else 0.0
    oy = dy if dy > 0.0 else 0.0
    inside = min(max(dx, dy), 0.0)
    return math.hypot(ox, oy) + inside - r


def glyph_hit(ch, x, y, gw, gh, t):
    """Return True if local pixel (x, y) in [0..gw] x [0..gh] is inside glyph."""
    # Normalized coordinates: y in [0, gh], x in [0, gw], stroke thickness t.
    # Outer vertical stroke: t; horizontal bar thickness: hbar (~t).
    hb = t * 0.96
    r_out = min(gw * 0.42, gh * 0.27)
    r_in = max(1.0, r_out - t)
    mid_y = 0.5 * gh

    if ch == "-":
        return (gw * 0.05 <= x <= gw * 0.95 and
                abs(y - mid_y) <= hb * 0.5)

    if ch == "L":
        return (x <= t) or (y >= gh - hb)

    if ch == "O" or ch == "0":
        d_out = rrect_sdf(x, y, 0.0, 0.0, gw, gh, r_out)
        if d_out > 0.0:
            return False
        d_in = rrect_sdf(x, y, t, hb, gw - t, gh - hb, r_in)
        return d_in >= 0.0

    if ch == "G":
        d_out = rrect_sdf(x, y, 0.0, 0.0, gw, gh, r_out)
        if d_out <= 0.0:
            d_in = rrect_sdf(x, y, t, hb, gw - t, gh - hb, r_in)
            if d_in >= 0.0:
                # Open upper-right gap between y = 0.29*gh and mid_y - hb*0.45
                if x > gw * 0.52 and (gh * 0.29 < y < mid_y - hb * 0.48):
                    return False
                return True
        # Horizontal spur bar inward at mid_y to right edge
        if (gw * 0.48 <= x <= gw and
                abs(y - mid_y) <= hb * 0.5):
            return True
        return False

    if ch == "S":
        # Clean two-bowl geometric S: top C-bowl + bottom reverse-C bowl
        overlap = hb * 0.5
        d_top = rrect_sdf(x, y, 0.0, 0.0, gw, mid_y + overlap, r_out * 0.88)
        d_top_in = rrect_sdf(x, y, t, hb, gw - t, mid_y - overlap * 0.95,
                             max(0.8, r_out * 0.88 - t))
        if d_top <= 0.0 and d_top_in >= 0.0:
            # Open right side of top bowl below top arc
            if x > gw * 0.52 and y > gh * 0.27 and y < mid_y - overlap * 0.15:
                pass
            else:
                return True
        d_bot = rrect_sdf(x, y, 0.0, mid_y - overlap, gw, gh, r_out * 0.88)
        d_bot_in = rrect_sdf(x, y, t, mid_y + overlap * 0.95, gw - t, gh - hb,
                             max(0.8, r_out * 0.88 - t))
        if d_bot <= 0.0 and d_bot_in >= 0.0:
            # Open left side of bottom bowl above bottom arc
            if x < gw * 0.48 and y > mid_y + overlap * 0.15 and y < gh * 0.73:
                pass
            else:
                return True
        # Clean center diagonal connector bridging top left to bottom right
        if (abs(y - mid_y) <= hb * 0.55 and t * 0.75 <= x <= gw - t * 0.75):
            return True
        return False

    if ch == "3":
        overlap = hb * 0.5
        d_top = rrect_sdf(x, y, 0.0, 0.0, gw, mid_y + overlap, r_out * 0.88)
        d_top_in = rrect_sdf(x, y, t, hb, gw - t, mid_y - overlap,
                             max(0.8, r_out * 0.88 - t))
        if d_top <= 0.0 and d_top_in >= 0.0:
            if not (x < gw * 0.42 and y > gh * 0.25 and y < mid_y - overlap * 0.15):
                return True
        d_bot = rrect_sdf(x, y, 0.0, mid_y - overlap, gw, gh, r_out * 0.88)
        d_bot_in = rrect_sdf(x, y, t, mid_y + overlap, gw - t, gh - hb,
                             max(0.8, r_out * 0.88 - t))
        if d_bot <= 0.0 and d_bot_in >= 0.0:
            if not (x < gw * 0.42 and y > mid_y + overlap * 0.15 and y < gh * 0.75):
                return True
        if abs(y - mid_y) <= hb * 0.5 and gw * 0.30 <= x <= gw - t * 0.5:
            return True
        return False

    if ch == "1":
        # Crisp geometric condensed 1 with angled flag matching DIN/Nikon style
        cx = gw * 0.62
        if abs(x - cx) <= t * 0.5:
            return True
        # Short diagonal flag at upper-left
        if (x <= cx and y >= 0.0 and y <= gh * 0.30):
            # Line from (cx, hb*0.4) to (0, gh*0.23)
            if seg_dist2(x, y, cx - t * 0.1, hb * 0.45, gw * 0.05, gh * 0.22) <= (hb * 0.48) ** 2:
                return True
        return False

    return False


def render_pair(text, weights, stroke_px, gap_px, fill_w=64, fill_h=32, cap_h=28):
    """Render matched (fill 64x32, outline 68x36) 8-bit grayscale badges.
    Outline is exact 2 px Euclidean dilation minus the fill at (+2, +2)."""
    sw = fill_w * SCALE
    sh = fill_h * SCALE
    top = (fill_h - cap_h) * 0.5
    total_units = sum(weights[c] for c in text)
    avail = fill_w - gap_px * (len(text) - 1)
    unit = avail / total_units

    # Render supersampled binary fill mask
    fmask = bytearray(sw * sh)
    cursor = 0.0
    for ch in text:
        gw = weights[ch] * unit
        x0 = max(0, int(math.floor(cursor * SCALE)))
        x1 = min(sw, int(math.ceil((cursor + gw) * SCALE)))
        y0 = max(0, int(math.floor(top * SCALE)))
        y1 = min(sh, int(math.ceil((top + cap_h) * SCALE)))
        for sy in range(y0, y1):
            ly = (sy + 0.5) / SCALE - top
            for sx in range(x0, x1):
                lx = (sx + 0.5) / SCALE - cursor
                if glyph_hit(ch, lx, ly, gw, cap_h, stroke_px):
                    fmask[sy * sw + sx] = 1
        cursor += gw + gap_px

    # Downsample fill mask to 64x32 grayscale
    fill_px = bytearray(fill_w * fill_h)
    inv_ss = SCALE * SCALE
    for y in range(fill_h):
        for x in range(fill_w):
            cov = 0
            for oy in range(SCALE):
                base = (y * SCALE + oy) * sw + x * SCALE
                cov += sum(fmask[base:base + SCALE])
            fill_px[y * fill_w + x] = (cov * 255 + inv_ss // 2) // inv_ss

    # Build outline mask (68x36) at exact (+2, +2) offset: 0 < dist <= 2.0 px
    out_w, out_h = fill_w + 4, fill_h + 4
    osw, osh = out_w * SCALE, out_h * SCALE
    pad = 2 * SCALE
    rad = 2 * SCALE
    rad2 = rad * rad
    # Precompute circular dilation offsets once (only ~200 points!)
    # Use distance check via separable bounding scan: super fast in Python
    # Copy fill into padded canvas
    padded = bytearray(osw * osh)
    for sy in range(sh):
        dst_row = (sy + pad) * osw + pad
        src_row = sy * sw
        padded[dst_row:dst_row + sw] = fmask[src_row:src_row + sw]

    # Exact Euclidean dilation using per-row active spans
    dil = bytearray(osw * osh)
    dx_by_dy = [int(math.floor(math.sqrt(rad2 - dy * dy)))
                for dy in range(-rad, rad + 1)]
    for sy in range(pad, pad + sh):
        row_off = sy * osw
        # Find filled spans [s, e)
        sx = pad
        end_x = pad + sw
        while sx < end_x:
            if padded[row_off + sx]:
                span_start = sx
                while sx < end_x and padded[row_off + sx]:
                    sx += 1
                span_end = sx - 1
                for i, dy in enumerate(range(-rad, rad + 1)):
                    ny = sy + dy
                    dx = dx_by_dy[i]
                    a = max(0, span_start - dx)
                    b = min(osw, span_end + dx + 1)
                    drow = ny * osw
                    dil[drow + a:drow + b] = b"\x01" * (b - a)
            else:
                sx += 1

    # Subtract exact fill silhouette so outline has ZERO overlap at (+2, +2)
    out_px = bytearray(out_w * out_h)
    for y in range(out_h):
        for x in range(out_w):
            cov = 0
            for oy in range(SCALE):
                base = (y * SCALE + oy) * osw + x * SCALE
                for ox in range(SCALE):
                    if dil[base + ox] and not padded[base + ox]:
                        cov += 1
            out_px[y * out_w + x] = (cov * 255 + inv_ss // 2) // inv_ss

    return (bytes(fill_px), fill_w, fill_h), (bytes(out_px), out_w, out_h)


def png_bytes(pixels, width, height):
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff))

    rows = b"".join(b"\x00" + pixels[y * width:(y + 1) * width]
                    for y in range(height))
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 9))
            + chunk(b"IEND", b""))


def header_text(images):
    lines = ["/* Generated from original geometric strokes by plugins/video_color_lut/tools/make_log_icons.py. */"]
    for name, data in images.items():
        lines.append(f"static const unsigned char {name}[] __attribute__((aligned(8))) = {{")
        for offset in range(0, len(data), 16):
            lines.append("    " + ",".join(str(b) for b in data[offset:offset + 16]) + ",")
        lines.append("};")
    return "\n".join(lines) + "\n"


def main():
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--header", type=Path,
                        default=root / "include/vcl_log_png.h")
    args = parser.parse_args()

    # Proportions tuned to match native 64x32 N-LOG (28 px cap height,
    # bold uniform stems, crisp rounded-rect counters).
    specs = (
        ("slog3", "S-LOG3",
         {"S": 1.00, "-": 0.54, "L": 0.90, "O": 1.12, "G": 1.12, "3": 1.00},
         3.6, 1.8, 28),
        ("log3g10", "LOG3G10",
         {"L": 0.85, "O": 1.10, "G": 1.10, "3": 1.00, "1": 0.65, "0": 1.10},
         2.8, 1.5, 28),
    )

    args.out.mkdir(parents=True, exist_ok=True)
    images = {}
    for prefix, text, weights, stroke_px, gap_px, cap_h in specs:
        (f_px, fw, fh), (o_px, ow, oh) = render_pair(
            text, weights, stroke_px, gap_px, 64, 32, cap_h
        )
        f_png = png_bytes(f_px, fw, fh)
        o_png = png_bytes(o_px, ow, oh)
        images[f"{prefix}_fill"] = f_png
        images[f"{prefix}_outline"] = o_png
        (args.out / f"{prefix}_fill.png").write_bytes(f_png)
        (args.out / f"{prefix}_outline.png").write_bytes(o_png)
    args.header.write_text(header_text(images), encoding="ascii")


if __name__ == "__main__":
    main()
