#!/usr/bin/env python3
"""Create a deterministic 512x512 PNG icon using only Python's standard library."""
from pathlib import Path
import struct
import zlib

W = H = 512
pixels = bytearray(W * H * 3)

def blend_rect(x0, y0, x1, y1, color):
    for y in range(max(0, y0), min(H, y1)):
        for x in range(max(0, x0), min(W, x1)):
            i = (y * W + x) * 3
            pixels[i:i+3] = bytes(color)

# Deep navy gradient background.
for y in range(H):
    for x in range(W):
        t = (x + y) / (W + H)
        color = (
            int(7 + 7 * t),
            int(13 + 13 * t),
            int(25 + 22 * t),
        )
        i = (y * W + x) * 3
        pixels[i:i+3] = bytes(color)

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
    start = y * W * 3
    raw.extend(pixels[start:start + W * 3])

png = (
    b"\x89PNG\r\n\x1a\n"
    + chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
    + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    + chunk(b"IEND", b"")
)

def validate_png(data):
    signature = bytes((137, 80, 78, 71, 13, 10, 26, 10))
    if not data.startswith(signature):
        raise ValueError("invalid PNG signature")
    offset = 8
    ihdr = None
    idat = bytearray()
    saw_iend = False
    first_chunk = True
    while offset < len(data):
        if offset + 12 > len(data):
            raise ValueError("truncated PNG chunk")
        length = struct.unpack_from(">I", data, offset)[0]
        chunk_type = data[offset + 4:offset + 8]
        end = offset + 12 + length
        if end > len(data):
            raise ValueError("PNG chunk length exceeds file size")
        chunk_data = data[offset + 8:offset + 8 + length]
        stored_crc = struct.unpack_from(">I", data, offset + 8 + length)[0]
        if (zlib.crc32(chunk_type + chunk_data) & 0xffffffff) != stored_crc:
            raise ValueError(f"PNG CRC mismatch in {chunk_type!r}")
        if first_chunk and (chunk_type != b"IHDR" or length != 13):
            raise ValueError("IHDR must be the first 13-byte PNG chunk")
        first_chunk = False
        if chunk_type == b"IHDR":
            if ihdr is not None:
                raise ValueError("duplicate PNG IHDR")
            ihdr = struct.unpack(">IIBBBBB", chunk_data)
        elif chunk_type == b"IDAT":
            if ihdr is None or saw_iend:
                raise ValueError("PNG IDAT appears outside the image data section")
            idat.extend(chunk_data)
        elif chunk_type == b"tRNS":
            raise ValueError("PS4 ICON0 must not contain transparency")
        elif chunk_type == b"IEND":
            if length != 0:
                raise ValueError("PNG IEND chunk must be empty")
            saw_iend = True
            offset = end
            break
        offset = end

    if not saw_iend or offset != len(data) or ihdr is None:
        raise ValueError("PNG is missing IEND or has trailing data")
    width, height, bit_depth, color_type, compression, filtering, interlace = ihdr
    if (width, height, bit_depth, color_type, compression, filtering, interlace) != (
        W, H, 8, 2, 0, 0, 0
    ):
        raise ValueError("ICON0 must be 512x512, 8-bit RGB/24-bit PNG with no alpha")
    decoded = zlib.decompress(bytes(idat))
    stride = 1 + W * 3
    if len(decoded) != H * stride:
        raise ValueError("decoded ICON0 pixel data has an unexpected length")
    if any(decoded[row * stride] != 0 for row in range(H)):
        raise ValueError("generated ICON0 rows must use the PNG None filter")


# PNG IHDR starts at byte 16: bit depth at 24 and color type at 25.
# PS4 ICON0 must be opaque 24-bit RGB, not 32-bit RGBA.
assert png[:8] == bytes((137, 80, 78, 71, 13, 10, 26, 10))
assert png[24] == 8 and png[25] == 2
validate_png(png)

out = Path(__file__).resolve().parents[1] / "package-assets" / "icon0.png"
out.parent.mkdir(parents=True, exist_ok=True)
out.write_bytes(png)
print(f"Created {out} ({len(png)} bytes, 512x512 RGB/24-bit)")
