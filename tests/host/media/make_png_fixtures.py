#!/usr/bin/env python3
"""PNGs of every format, written here with zlib, each with its expected RGBA.
Also lists them in cases.txt as: name width height."""
import os, random, struct, sys, zlib

d = sys.argv[1]
CH = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}
ADAM7 = [(0,0,8,8),(4,0,8,8),(0,4,4,8),(2,0,4,4),(0,2,2,4),(1,0,2,2),(0,1,1,2)]

def chunk(t, body):
    return struct.pack(">I", len(body)) + t + body + struct.pack(">I", zlib.crc32(t + body))

def pack(samples, depth):
    if depth == 16: return b"".join(struct.pack(">H", s) for s in samples)
    acc = n = 0; out = bytearray()
    for s in samples:
        acc = (acc << depth) | s; n += depth
        if n == 8: out.append(acc); acc = n = 0
    if n: out.append(acc << (8 - n))
    return bytes(out)

def paeth(a, b, c):
    p = a + b - c; pa, pb, pc = abs(p-a), abs(p-b), abs(p-c)
    return a if pa <= pb and pa <= pc else (b if pb <= pc else c)

def filtered(rows, bpp, start):
    out = bytearray(); prev = None
    for y, r in enumerate(rows):
        f = (y + start) % 5; out.append(f)
        for i, x in enumerate(r):
            a = r[i-bpp] if i >= bpp else 0
            b = prev[i] if prev else 0
            c = prev[i-bpp] if prev and i >= bpp else 0
            out.append((x - [0, a, b, (a+b)//2, paeth(a, b, c)][f]) & 255)
        prev = r
    return bytes(out)

cases = []
def make(name, w, h, ct, depth, interlace, trns, split=0, seed=1):
    r = random.Random(seed); top = (1 << depth) - 1
    ncol = min(1 << depth, 200)
    pal = bytes(r.randrange(256) for _ in range(ncol * 3))
    px = [[tuple(r.randrange(ncol if ct == 3 else top + 1) for _ in range(CH[ct]))
           for _ in range(w)] for _ in range(h)]
    key = px[0][0] if trns and ct in (0, 2) else None
    if key:                                   # make the key colour common
        for row in px:
            for x in range(0, w, 3): row[x] = key
            if ct == 2 and w > 1: row[1] = key[:2] + (key[2] ^ 1,)    # near miss
    alphas = bytes(r.randrange(256) for _ in range(ncol // 2)) if trns and ct == 3 else b""
    to8 = lambda v: v >> 8 if depth == 16 else v * 255 // top
    want = bytearray()
    for row in px:
        for s in row:
            if ct == 3:
                want += pal[s[0]*3:s[0]*3+3]
                want.append(alphas[s[0]] if s[0] < len(alphas) else 255)
            elif ct in (0, 4):
                want += bytes([to8(s[0])] * 3)
                want.append(to8(s[1]) if ct == 4 else (0 if s == key else 255))
            else:
                want += bytes(to8(v) for v in s[:3])
                want.append(to8(s[3]) if ct == 6 else (0 if s == key else 255))
    bpp = (CH[ct] * depth + 7) // 8
    raw = b""
    for k, (x0, y0, dx, dy) in enumerate(ADAM7 if interlace else [(0, 0, 1, 1)]):
        rows = [pack([v for x in range(x0, w, dx) for v in px[y][x]], depth) for y in range(y0, h, dy)]
        if rows and rows[0]: raw += filtered(rows, bpp, k)
    z = zlib.compress(raw)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, ct, 0, 0, interlace))
    if ct == 3: png += chunk(b"PLTE", pal)
    if key: png += chunk(b"tRNS", b"".join(struct.pack(">H", v) for v in key))
    if alphas: png += chunk(b"tRNS", alphas)
    step = split or len(z)
    for i in range(0, len(z), step): png += chunk(b"IDAT", z[i:i+step])
    png += chunk(b"IEND", b"")
    open(os.path.join(d, name + ".png"), "wb").write(png)
    open(os.path.join(d, name + ".rgba"), "wb").write(bytes(want))
    cases.append("%s %d %d" % (name, w, h))

n = 0
for ct, depths in [(0,[1,2,4,8,16]), (2,[8,16]), (3,[1,2,4,8]), (4,[8,16]), (6,[8,16])]:
    for depth in depths:
        for il in (0, 1):
            n += 1
            make("t%d_d%d_i%d" % (ct, depth, il), 37, 23, ct, depth, il, False, seed=n)
            if ct in (0, 2, 3):
                make("t%d_d%d_i%d_trns" % (ct, depth, il), 19, 11, ct, depth, il, True, seed=n+100)
for w, h in [(1,1), (1,9), (9,1), (3,3), (5,2)]:     # Adam7 passes that are empty
    make("small_%dx%d" % (w, h), w, h, 6, 8, 1, False, seed=w*10+h)
make("split", 64, 48, 2, 8, 0, False, split=97)
def bad(name, ct, extra, raw):
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 2, 1, 8, ct, 0, 0, 0))
    png += extra + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
    open(os.path.join(d, name + ".png"), "wb").write(png)
bad("badindex", 3, chunk(b"PLTE", bytes(6)), b"\0\x01\x02")   # index 2 of 0..1
bad("badfilter", 0, b"", b"\x05\x01\x02")
open(os.path.join(d, "cases.txt"), "w").write("\n".join(cases) + "\n")
