#!/usr/bin/env python3
"""Join binary PPM images side by side into one PNG. Usage: ppm2png.py OUT.png IN.ppm..."""
import struct, sys, zlib

def read(path):
    data = open(path, "rb").read()
    _, size, _, pixels = data.split(b"\n", 3)
    w, h = map(int, size.split())
    return w, h, pixels
images = [read(p) for p in sys.argv[2:]]
height = max(h for _, h, _ in images)
rows = [b"\0" + b"".join(p[y * w * 3:(y + 1) * w * 3].ljust(w * 3, b"\0") for w, h, p in images) for y in range(height)]
chunk = lambda tag, d: struct.pack(">I", len(d)) + tag + d + struct.pack(">I", zlib.crc32(tag + d))
header = struct.pack(">IIBBBBB", sum(w for w, _, _ in images), height, 8, 2, 0, 0, 0)
open(sys.argv[1], "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(b"".join(rows))) + chunk(b"IEND", b""))
