#!/usr/bin/env python3
"""Writes the JPEG pairs in tests/host/media/data. Run once by hand (needs
Pillow); the results are committed. Each pair is the same picture at the same
quality, saved baseline and progressive, so both hold the same coefficients."""
import os
from PIL import Image

d = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")

def picture(w, h, grey):
    im = Image.new("RGB", (w, h))
    s = 1
    px = []
    for y in range(h):
        for x in range(w):
            s = (s * 1103515245 + 12345) & 0xFFFFFFFF
            n = (s >> 16) % 40                      # noise keeps many AC terms
            px.append(((x * 5 + n) & 255, (y * 7 + n) & 255, ((x + y) * 3) & 255))
    im.putdata(px)
    return im.convert("L") if grey else im

cases = [("j444", 40, 24, 0, False, {}), ("j422", 57, 33, 1, False, {}),
         ("j420", 75, 53, 2, False, {}), ("jgrey", 31, 45, 0, True, {}),
         ("jtiny", 1, 1, 2, False, {}), ("jflat", 160, 120, 2, False, {}),
         ("jrst", 66, 50, 2, False, {"restart_marker_blocks": 3})]
for name, w, h, sub, grey, extra in cases:
    im = picture(w, h, grey)
    if name == "jflat":                             # long end-of-band runs
        im = Image.new("RGB", (w, h), (40, 90, 200))
        im.paste((230, 30, 30), (20, 20, 70, 60))
    for suffix, prog in (("b", False), ("p", True)):
        kw = dict(quality=92, progressive=prog, **extra)
        if not grey: kw["subsampling"] = sub
        im.save(os.path.join(d, name + suffix + ".jpg"), "JPEG", **kw)
