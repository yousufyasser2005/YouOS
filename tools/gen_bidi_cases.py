#!/usr/bin/env python3
"""Writes tests/host/data/bidi_cases.txt: reference answers for tests/host/bidi_test.c, from two independent libraries
(pip install python-bidi arabic_reshaper). The output is committed, so running the tests needs neither."""
import os, random, sys
from bidi import get_display
import arabic_reshaper
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
hx = lambda s: " ".join("%X" % ord(c) for c in s)
random.seed(int(sys.argv[1]) if len(sys.argv) > 1 else 54)
N = int(sys.argv[2]) if len(sys.argv) > 2 else 1500
ALPHA = list("abZ 12") * 3 + list("\u0628\u062A\u0631\u062F\u0633") * 4 + list("  .,:/+-%()[]_!'#$") + ["\u0663", "\u060C", "\u061F", "\u05D0"]
out = []
for _ in range(N):                      # order: "O base|text|the characters left to right on screen"
    s = "".join(random.choice(ALPHA) for _ in range(random.randint(1, 14)))
    for base in "LR":
        out.append("O%s|%s|%s" % (base, hx(s), hx(get_display(s, base_dir=base))))
reshaper = arabic_reshaper.ArabicReshaper({"delete_harakat": True, "support_zwj": False})
LETTERS = [chr(c) for c in list(range(0x621, 0x63B)) + list(range(0x641, 0x64B)) + [0x67E, 0x686, 0x698, 0x6A4, 0x6A9, 0x6AF, 0x6CC]]
for _ in range(N):                      # shapes: "S|word|the joined forms in typing order"
    w = "".join(random.choice(LETTERS + ["\u0644", "\u0627"] * 6) for _ in range(random.randint(1, 8)))
    out.append("S|%s|%s" % (hx(w), hx(reshaper.reshape(w))))
open(os.path.join(ROOT, "tests/host/data/bidi_cases.txt"), "w").write("\n".join(out) + "\n")
print(len(out), "cases")
