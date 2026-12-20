#!/usr/bin/env python3
"""Create a deterministic 512x512 PNG icon using only Python's standard library."""
from pathlib import Path
import struct
import zlib

W = H = 512
pixels = bytearray(W * H * 4)

def blend_rect(x0, y0, x1, y1, color):
    for y in range(max(0, y0), min(H, y1)):
        for x in range(max(0, x0), min(W, x1)):
            i = (y * W + x) * 4
            pixels[i:i+4] = bytes((*color, 255))

# Deep navy gradient background.
for y in range(H):
    for x in range(W):
        t = (x + y) / (W + H)
        color = (
            int(7 + 7 * t),
            int(13 + 13 * t),
            int(25 + 22 * t),
            255,
        )
        i = (y * W + x) * 4
        pixels[i:i+4] = bytes(color)

# Framed tile and restrained accent bars.
blend_rect(36, 36, 476, 44, (37, 61, 83))
blend_rect(36, 468, 476, 476, (37, 61, 83))
blend_rect(36, 44, 44, 468, (37, 61, 83))
blend_rect(468, 44, 476, 468, (37, 61, 83))
blend_rect(72, 94, 440, 102, (49, 87, 105))

# Geometric A mark.
for y in range(130, 385):
    half = int((y - 130) * 0.62)
    left = 256 - half
    right = 256 + half
    if y < 255:
        blend_rect(left, y, left + 18, y + 1, (67, 226, 194))
        blend_rect(right - 18, y, right, y + 1, (67, 226, 194))
    else:
        blend_rect(left, y, left + 18, y + 1, (67, 226, 194))
        blend_rect(right - 18, y, right, y + 1, (67, 226, 194))

# Crossbar and inner negative-space detail.
blend_rect(164, 276, 348, 296, (67, 226, 194))
blend_rect(220, 256, 292, 276, (12, 24, 39))
blend_rect(245, 180, 267, 252, (145, 128, 255))
blend_rect(112, 414, 400, 420, (145, 128, 255))

def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)

raw = bytearray()
for y in range(H):
    raw.append(0)
    start = y * W * 4
    raw.extend(pixels[start:start + W * 4])

png = (
    b"\x89PNG\r\n\x1a\n"
    + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 6, 0, 0, 0))
    + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    + chunk(b"IEND", b"")
)

out = Path(__file__).resolve().parents[1] / "package-assets" / "icon0.png"
out.parent.mkdir(parents=True, exist_ok=True)
out.write_bytes(png)
print(f"Created {out} ({len(png)} bytes)")
