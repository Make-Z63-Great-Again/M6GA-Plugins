#!/usr/bin/env python3
"""Draw the four Log HUD icons from geometric strokes and emit vcl_log_png.h."""
import argparse
import math
from pathlib import Path
import struct
import zlib


def ellipse(cx, cy, rx, ry, count=32):
    return [
        (cx + rx * math.cos(2.0 * math.pi * i / count),
         cy + ry * math.sin(2.0 * math.pi * i / count))
        for i in range(count + 1)
    ]


def arc(cx, cy, rx, ry, start, end, count=36):
    return [
        (cx + rx * math.cos(math.radians(start + (end - start) * i / count)),
         cy + ry * math.sin(math.radians(start + (end - start) * i / count)))
        for i in range(count + 1)
    ]


G_ARC = arc(0.50, 0.47, 0.41, 0.39, -40, -310)
GLYPHS = {
    "S": [[(0.88, 0.25), (0.82, 0.15), (0.68, 0.08), (0.47, 0.08),
           (0.27, 0.13), (0.12, 0.24), (0.12, 0.38), (0.22, 0.47),
           (0.46, 0.52), (0.72, 0.57), (0.88, 0.66), (0.88, 0.77),
           (0.76, 0.84), (0.52, 0.86), (0.30, 0.83), (0.12, 0.72)]],
    "-": [[(0.10, 0.49), (0.90, 0.49)]],
    "L": [[(0.10, 0.08), (0.10, 0.86), (0.88, 0.86)]],
    "o": [ellipse(0.50, 0.60, 0.42, 0.24)],
    "g": [ellipse(0.47, 0.57, 0.39, 0.22),
          [(0.86, 0.36), (0.86, 0.86), (0.83, 0.95), (0.72, 0.98),
           (0.56, 0.97), (0.38, 0.92)]],
    "3": [[(0.15, 0.20), (0.28, 0.10), (0.50, 0.08), (0.72, 0.12),
           (0.85, 0.23), (0.82, 0.36), (0.68, 0.45), (0.48, 0.49)],
          [(0.48, 0.49), (0.70, 0.50), (0.86, 0.60), (0.88, 0.72),
           (0.76, 0.82), (0.55, 0.86), (0.32, 0.84), (0.15, 0.74)]],
    "G": [G_ARC, [G_ARC[-1], (0.90, 0.68), (0.90, 0.49), (0.50, 0.49)]],
    "1": [[(0.18, 0.34), (0.52, 0.08), (0.52, 0.86)],
          [(0.18, 0.86), (0.86, 0.86)]],
    "0": [ellipse(0.50, 0.47, 0.39, 0.39)],
}
WIDTHS = {"S": 0.43, "-": 0.25, "L": 0.34, "o": 0.36, "g": 0.38,
          "3": 0.36, "G": 0.45, "1": 0.24, "0": 0.42}


def draw_icon(text, width, height, outlined):
    scale = 4
    mask = bytearray(width * scale * height * scale)
    gap = 0.05
    target = min(28.0, height - 6.0)
    available = width - 4.0
    glyph_height = min(
        target, available / (sum(WIDTHS[c] for c in text) + gap * (len(text) - 1))
    )
    top = (height - glyph_height) / 2.0
    cursor = (width - sum(WIDTHS[c] * glyph_height for c in text)
              - gap * glyph_height * (len(text) - 1)) / 2.0
    outer = max(1.15, glyph_height * (0.080 if outlined else 0.062))
    inner = max(0.55, glyph_height * 0.038) if outlined else None
    sw, sh = width * scale, height * scale
    outer2 = outer * outer
    inner2 = inner * inner if inner is not None else -1.0

    for char in text:
        cell_width = WIDTHS[char] * glyph_height
        segments = []
        for line in GLYPHS[char]:
            points = [(cursor + x * cell_width, top + y * glyph_height)
                      for x, y in line]
            segments.extend(zip(points, points[1:]))
        xs = [p[0] for seg in segments for p in seg]
        ys = [p[1] for seg in segments for p in seg]
        x0 = max(0, int(math.floor((min(xs) - outer) * scale)))
        x1 = min(sw, int(math.ceil((max(xs) + outer) * scale)))
        y0 = max(0, int(math.floor((min(ys) - outer) * scale)))
        y1 = min(sh, int(math.ceil((max(ys) + outer) * scale)))
        for sy in range(y0, y1):
            y = (sy + 0.5) / scale
            for sx in range(x0, x1):
                x = (sx + 0.5) / scale
                hits_outer = False
                hits_inner = False
                for (ax, ay), (bx, by) in segments:
                    dx, dy = bx - ax, by - ay
                    length2 = dx * dx + dy * dy
                    t = 0.0 if length2 == 0.0 else (
                        ((x - ax) * dx + (y - ay) * dy) / length2
                    )
                    t = max(0.0, min(1.0, t))
                    px, py = ax + t * dx, ay + t * dy
                    distance2 = (x - px) ** 2 + (y - py) ** 2
                    if distance2 <= outer2:
                        hits_outer = True
                        if not outlined:
                            break
                    if outlined and distance2 < inner2:
                        hits_inner = True
                        break
                if hits_outer and not hits_inner:
                    mask[sy * sw + sx] = 1
        cursor += cell_width + gap * glyph_height

    pixels = bytearray(width * height)
    for y in range(height):
        for x in range(width):
            covered = 0
            for oy in range(scale):
                row = (y * scale + oy) * sw + x * scale
                covered += sum(mask[row:row + scale])
            pixels[y * width + x] = (covered * 255 + scale * scale // 2) // (scale * scale)
    return bytes(pixels), width, height


def png_bytes(pixels, width, height):
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff))

    rows = b"".join(b"\x00" + pixels[y * width:(y + 1) * width] for y in range(height))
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

    specifications = (
        ("slog3_fill", "S-Log3", 64, 32, False),
        ("slog3_outline", "S-Log3", 68, 36, True),
        ("log3g10_fill", "Log3G10", 64, 32, False),
        ("log3g10_outline", "Log3G10", 68, 36, True),
    )
    args.out.mkdir(parents=True, exist_ok=True)
    images = {}
    for name, text, width, height, outlined in specifications:
        pixels, width, height = draw_icon(text, width, height, outlined)
        data = png_bytes(pixels, width, height)
        images[name] = data
        (args.out / f"{name}.png").write_bytes(data)
    args.header.write_text(header_text(images), encoding="ascii")


if __name__ == "__main__":
    main()
