#!/usr/bin/env python3
"""Draw the four Log HUD icons (S-Log3 and Log3G10) in clean mixed-case
geometric sans matching the 64x32 fill / 68x36 (+2 px outline) grayscale badge
convention, and emit vcl_log_png.h deterministically with no external fonts."""
import argparse
import math
from pathlib import Path
import struct
import zlib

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
    r = max(0.0, min(r, 0.5 * (x1 - x0), 0.5 * (y1 - y0)))
    hx = 0.5 * (x1 - x0) - r
    hy = 0.5 * (y1 - y0) - r
    dx = abs(x - cx) - hx
    dy = abs(y - cy) - hy
    ox = dx if dx > 0.0 else 0.0
    oy = dy if dy > 0.0 else 0.0
    inside = min(max(dx, dy), 0.0)
    return math.hypot(ox, oy) + inside - r


def glyph_hit(ch, x, y, gw, cap_top, x_top, base_y, desc_y, t):
    """Return True if canvas-relative pixel (x in [0..gw], y in canvas)
    belongs to the glyph. Vertical metrics:
      cap_top = 6, x_top = 12, base_y = 27, desc_y = 30."""
    hb = t * 0.96
    cap_h = base_y - cap_top
    x_h = base_y - x_top
    mid_cap = 0.5 * (cap_top + base_y)
    # Rounder stadium/superellipse radii matching crisp HUD sans
    r_cap = min(gw * 0.49, cap_h * 0.31)
    r_in_cap = max(0.6, r_cap - t)
    r_x = min(gw * 0.49, x_h * 0.39)
    r_in_x = max(0.6, r_x - t)

    if ch == "-":
        return (gw * 0.04 <= x <= gw * 0.96 and
                abs(y - mid_cap) <= hb * 0.5)

    if ch == "L":
        return (cap_top <= y <= base_y) and ((x <= t) or (y >= base_y - hb))

    if ch == "0":
        d_out = rrect_sdf(x, y, 0.0, cap_top, gw, base_y, r_cap)
        if d_out > 0.0:
            return False
        return rrect_sdf(x, y, t, cap_top + hb, gw - t, base_y - hb, r_in_cap) >= 0.0

    if ch == "o":
        d_out = rrect_sdf(x, y, 0.0, x_top, gw, base_y, r_x)
        if d_out > 0.0:
            return False
        return rrect_sdf(x, y, t, x_top + hb, gw - t, base_y - hb, r_in_x) >= 0.0

    if ch == "g":
        bowl_bot = base_y - 1.2
        d_out = rrect_sdf(x, y, 0.0, x_top, gw, bowl_bot, r_x)
        if d_out <= 0.0:
            d_in = rrect_sdf(x, y, t, x_top + hb, gw - t, bowl_bot - hb, r_in_x)
            if d_in >= 0.0:
                return True
        # Clean straight right stem down into descender
        if gw - t <= x <= gw and x_top <= y <= desc_y - hb * 0.72:
            return True
        # Smooth rounded descender hook curving left under the baseline
        d_foot = rrect_sdf(x, y, 0.0, base_y - x_h * 0.55, gw, desc_y, r_x)
        if d_foot <= 0.0 and y >= base_y - 0.6:
            d_fin = rrect_sdf(x, y, t, base_y - x_h * 0.55, gw - t, desc_y - hb, r_in_x)
            if d_fin >= 0.0 and x >= gw * 0.08:
                # Tiny clean notch separating bowl bottom from hook left tip
                if not (x < gw * 0.25 and y < base_y + 0.1):
                    return True
        return False

    if ch == "G":
        g_mid = cap_top + cap_h * 0.53  # matches crisp low crossbar ~y=16..18
        d_out = rrect_sdf(x, y, 0.0, cap_top, gw, base_y, r_cap)
        if d_out <= 0.0:
            d_in = rrect_sdf(x, y, t, cap_top + hb, gw - t, base_y - hb, r_in_cap)
            if d_in >= 0.0:
                if x > gw * 0.48 and (cap_top + cap_h * 0.26 < y < g_mid - hb * 0.48):
                    return False
                return True
        if gw * 0.46 <= x <= gw and abs(y - g_mid) <= hb * 0.5:
            return True
        return False

    if ch == "S":
        overlap = hb * 0.5
        d_top = rrect_sdf(x, y, 0.0, cap_top, gw, mid_cap + overlap, r_cap * 0.94)
        d_top_in = rrect_sdf(x, y, t, cap_top + hb, gw - t, mid_cap - overlap * 0.95,
                             max(0.5, r_cap * 0.94 - t))
        if d_top <= 0.0 and d_top_in >= 0.0:
            if not (x > gw * 0.48 and y > cap_top + cap_h * 0.24 and y < mid_cap - overlap * 0.15):
                return True
        d_bot = rrect_sdf(x, y, 0.0, mid_cap - overlap, gw, base_y, r_cap * 0.94)
        d_bot_in = rrect_sdf(x, y, t, mid_cap + overlap * 0.95, gw - t, base_y - hb,
                             max(0.5, r_cap * 0.94 - t))
        if d_bot <= 0.0 and d_bot_in >= 0.0:
            if not (x < gw * 0.52 and y > mid_cap + overlap * 0.15 and y < base_y - cap_h * 0.24):
                return True
        if abs(y - mid_cap) <= hb * 0.52 and t * 0.60 <= x <= gw - t * 0.60:
            return True
        return False

    if ch == "3":
        # Open-left geometric 3 with clean angled-back terminals and slightly higher bar
        mid3 = cap_top + cap_h * 0.47
        overlap = hb * 0.5
        d_top = rrect_sdf(x, y, 0.0, cap_top, gw, mid3 + overlap, r_cap * 0.94)
        d_top_in = rrect_sdf(x, y, t, cap_top + hb, gw - t, mid3 - overlap,
                             max(0.5, r_cap * 0.94 - t))
        if d_top <= 0.0 and d_top_in >= 0.0:
            if not (x < gw * 0.48 and y > cap_top + cap_h * 0.19 and y < mid3 - overlap * 0.10):
                return True
        d_bot = rrect_sdf(x, y, 0.0, mid3 - overlap, gw, base_y, r_cap * 0.94)
        d_bot_in = rrect_sdf(x, y, t, mid3 + overlap, gw - t, base_y - hb,
                             max(0.5, r_cap * 0.94 - t))
        if d_bot <= 0.0 and d_bot_in >= 0.0:
            if not (x < gw * 0.48 and y > mid3 + overlap * 0.10 and y < base_y - cap_h * 0.19):
                return True
        if abs(y - mid3) <= hb * 0.5 and gw * 0.28 <= x <= gw - t * 0.45:
            return True
        return False

    if ch == "1":
        cx = gw - t * 0.5
        if cap_top <= y <= base_y and abs(x - cx) <= t * 0.5:
            return True
        # Sharp upper-left angled flag matching HUD sans
        if x <= cx and cap_top <= y <= cap_top + cap_h * 0.34:
            if seg_dist2(x, y, cx - t * 0.15, cap_top + hb * 0.52,
                         0.0, cap_top + cap_h * 0.23) <= (hb * 0.48) ** 2:
                return True
        return False

    return False


def render_pair(placements, stroke_px,
                fill_w=64, fill_h=32,
                cap_top=6.0, x_top=12.0, base_y=27.0, desc_y=30.0):
    """Render matched (fill 64x32, outline 68x36) 8-bit grayscale badges.
    Outline is exact 2 px Euclidean dilation minus the fill at (+2, +2)."""
    sw = fill_w * SCALE
    sh = fill_h * SCALE

    fmask = bytearray(sw * sh)
    for ch, x_start, gw in placements:
        x0 = max(0, int(math.floor(x_start * SCALE)))
        x1 = min(sw, int(math.ceil((x_start + gw) * SCALE)))
        y0 = max(0, int(math.floor(cap_top * SCALE)))
        y1 = min(sh, int(math.ceil(desc_y * SCALE)))
        for sy in range(y0, y1):
            ly = (sy + 0.5) / SCALE
            for sx in range(x0, x1):
                lx = (sx + 0.5) / SCALE - x_start
                if glyph_hit(ch, lx, ly, gw, cap_top, x_top, base_y, desc_y, stroke_px):
                    fmask[sy * sw + sx] = 1

    fill_px = bytearray(fill_w * fill_h)
    inv_ss = SCALE * SCALE
    for y in range(fill_h):
        for x in range(fill_w):
            cov = 0
            for oy in range(SCALE):
                base = (y * SCALE + oy) * sw + x * SCALE
                cov += sum(fmask[base:base + SCALE])
            fill_px[y * fill_w + x] = (cov * 255 + inv_ss // 2) // inv_ss

    out_w, out_h = fill_w + 4, fill_h + 4
    osw, osh = out_w * SCALE, out_h * SCALE
    pad = 2 * SCALE
    rad = 2 * SCALE
    rad2 = rad * rad
    padded = bytearray(osw * osh)
    for sy in range(sh):
        dst_row = (sy + pad) * osw + pad
        src_row = sy * sw
        padded[dst_row:dst_row + sw] = fmask[src_row:src_row + sw]

    dil = bytearray(osw * osh)
    dx_by_dy = [int(math.floor(math.sqrt(rad2 - dy * dy)))
                for dy in range(-rad, rad + 1)]
    for sy in range(pad, pad + sh):
        row_off = sy * osw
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

    # Exact mixed-case HUD placement: cap y=6..26, x-height y=12..26,
    # descender y=12..29, 3.0 px stems.
    specs = (
        ("slog3", (
            ("S",  4.0, 9.0),
            ("-", 15.0, 5.5),
            ("L", 22.5, 8.0),
            ("o", 32.0, 8.0),
            ("g", 42.0, 8.0),
            ("3", 52.0, 8.0),
        ), 3.0),
        ("log3g10", (
            ("L",  0.0, 8.0),
            ("o",  9.0, 8.0),
            ("g", 19.0, 8.0),
            ("3", 29.0, 8.0),
            ("G", 39.5, 7.5),
            ("1", 49.0, 5.0),
            ("0", 56.0, 8.0),
        ), 2.9),
    )

    args.out.mkdir(parents=True, exist_ok=True)
    images = {}
    for prefix, placements, stroke_px in specs:
        (f_px, fw, fh), (o_px, ow, oh) = render_pair(placements, stroke_px)
        f_png = png_bytes(f_px, fw, fh)
        o_png = png_bytes(o_px, ow, oh)
        images[f"{prefix}_fill"] = f_png
        images[f"{prefix}_outline"] = o_png
        (args.out / f"{prefix}_fill.png").write_bytes(f_png)
        (args.out / f"{prefix}_outline.png").write_bytes(o_png)
    args.header.write_text(header_text(images), encoding="ascii")


if __name__ == "__main__":
    main()
