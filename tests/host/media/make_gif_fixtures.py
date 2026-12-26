#!/usr/bin/env python3
"""Writes tests/host/media/data/*.gif. Run once by hand (needs Pillow); the
results are committed, so the test itself needs no extra tool."""
import os, struct
from PIL import Image

d = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")

def palette(n):
    return bytes(c for i in range(n) for c in ((i * 37) & 255, (i * 91 + 5) & 255, (i * 53 + 9) & 255))

def image(w, h, data):
    im = Image.frombytes("P", (w, h), bytes(data))
    im.putpalette(palette(256))
    return im

def noise(n, mod):
    s, out = 1, bytearray()
    for _ in range(n):
        s = (s * 1103515245 + 12345) & 0xFFFFFFFF
        out.append((s >> 16) % mod)
    return out

# 160x120 noise fills the 4096-entry dictionary many times over
image(160, 120, noise(160 * 120, 256)).save(os.path.join(d, "noise.gif"), interlace=False, optimize=False)
image(61, 47, [(x * 3 + y) % 256 for y in range(47) for x in range(61)]).save(
    os.path.join(d, "interlaced.gif"), interlace=True, optimize=False)
# long runs exercise the "code not yet in the table" case
image(200, 100, [(y // 9) % 4 for y in range(100) for x in range(200)]).save(
    os.path.join(d, "runs.gif"), interlace=False, optimize=False)

def lzw_literals(pix):
    """2-bit LZW without compression: a clear code before every two literals."""
    codes = []
    for i, p in enumerate(pix):
        if i % 2 == 0: codes.append(4)
        codes.append(p)
    codes.append(5)
    acc = bits = 0; out = bytearray()
    for c in codes:
        acc |= c << bits; bits += 3
        while bits >= 8: out.append(acc & 255); acc >>= 8; bits -= 8
    if bits: out.append(acc)
    return bytes([2, len(out)]) + bytes(out) + b"\0"

def frame(x, y, w, h, pix, delay=5, dispose=1, transparent=None, local=None):
    g = b"\x21\xF9\x04" + bytes([(dispose << 2) | (transparent is not None)])
    g += struct.pack("<H", delay) + bytes([transparent or 0, 0])
    g += b"\x2C" + struct.pack("<HHHH", x, y, w, h) + (b"\x81" + local if local else b"\0")
    return g + lzw_literals(pix)

# 4x4 canvas; global colours: red, green, blue, white
glob = bytes([255,0,0, 0,255,0, 0,0,255, 255,255,255])
anim = b"GIF89a" + struct.pack("<HH", 4, 4) + b"\x81\0\0" + glob
anim += b"\x21\xFF\x0BNETSCAPE2.0\x03\x01\x07\0\0"
anim += frame(0, 0, 4, 4, [0] * 16, delay=20)                          # all red
anim += frame(1, 1, 2, 2, [1, 3, 3, 1], dispose=2, transparent=3)      # green diagonal, then cleared
anim += frame(0, 0, 2, 1, [2, 2], dispose=3, delay=0)                  # blue, then restored
anim += frame(3, 3, 2, 2, [0, 0, 0, 0], local=bytes([9,8,7]) * 4)      # own palette, clipped
anim += b"\x3B"
open(os.path.join(d, "anim.gif"), "wb").write(anim)
