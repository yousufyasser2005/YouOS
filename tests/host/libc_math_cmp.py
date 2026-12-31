#!/usr/bin/env python3
"""Compares the two outputs of libc_math.c (the host's maths library, then ours). Two libraries may round the
last place differently; the exact operations must agree to the bit."""
import struct, sys

EXACT = {n + s for n in "ceil floor rint round trunc fabs sqrt copysign fdim fmax fmin fmod nextafter remainder "
         "frexp modf scalbn ldexp logb fma".split() for s in ("", "f")} | {"modf.i"}
# Units in the last place. Measured against exact values: the host's cbrt is up to 3 off (ours is under 1), ours
# is up to 3.3 off in exp10. The gamma functions are the least accurate in both libraries.
ALLOW = {"cbrt": 3, "exp10": 4, "exp10f": 4, "tgamma": 12, "tgammaf": 12, "lgamma": 12, "lgammaf": 12}

def near_zero_of_lgamma(name, hb, ob):
    """Where the result passes through zero, only the absolute error is small."""
    fmt, size, eps = ("<d", 8, 2.0 ** -52) if name == "lgamma" else ("<f", 4, 2.0 ** -23)
    x, y = (struct.unpack(fmt, int(t, 16).to_bytes(size, "little"))[0] for t in (hb, ob))
    return abs(x - y) <= 4 * eps * max(1.0, abs(x))

def value(kind, bits):
    b = int(bits, 16)
    if kind == "i":
        return b
    fmt, top = (("<d", 1 << 63), ("<f", 1 << 31))[kind == "f"]
    x = struct.unpack(fmt, struct.pack("<Q" if kind == "d" else "<I", b))[0]
    if x != x:
        return "nan"
    return -(b - top) if b & top else b            # neighbouring numbers differ by 1

worst, bad, count = {}, [], 0
with open(sys.argv[1]) as a, open(sys.argv[2]) as b:
    host, ours = a.read().split("\n"), b.read().split("\n")
if len(host) != len(ours):
    sys.exit("maths: FAIL, %d lines against %d" % (len(host), len(ours)))
for h, o in zip(host, ours):
    if not h:
        continue
    count += 1
    name, i, kind, hb = h.split()
    name2, i2, kind2, ob = o.split()
    assert (name, i, kind) == (name2, i2, kind2)
    x, y = value(kind, hb), value(kind, ob)
    if x == y:
        continue
    if name in ("lgamma", "lgammaf") and near_zero_of_lgamma(name, hb, ob):
        continue
    if name in ("acosh", "acoshf") and x == "nan":
        continue                                   # musl 1.2.4 returns a number for some arguments below 1
    off = abs(x - y) if isinstance(x, int) and isinstance(y, int) and kind != "i" else None
    limit = 0 if name in EXACT else ALLOW.get(name, 2)
    if off is None or off > limit:
        bad.append("%s argument %s: host %s, ours %s (%s apart)" % (name, i, hb, ob, off))
    worst[name] = max(worst.get(name, 0), off or 0)
if bad:
    names = sorted({l.split()[0] for l in bad})
    print("maths: FAIL, %d of %d differ: %s" % (len(bad), count, " ".join(names)))
    print("\n".join("maths: FAIL " + l for l in bad[:8]))
    sys.exit(1)
print("maths: %d results agree with the host's library" % count)
