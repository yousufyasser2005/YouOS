#!/usr/bin/env python3
"""Deflate streams and archives for unzip_test.c, made by Python's zlib and zipfile."""
import io, os, random, struct, sys, warnings, zipfile, zlib

warnings.filterwarnings("ignore", "Duplicate name")   # one archive needs it

d = sys.argv[1]
r = random.Random(11)

def save(name, data):
    open(os.path.join(d, name), "wb").write(data)

words = [bytes(r.randrange(97, 123) for _ in range(r.randrange(2, 9))) for _ in range(300)]
plain = [
    b"",
    b"a",
    b"a" * 100000,                                        # one long copy chain
    b" ".join(r.choice(words) for _ in range(60000)),     # dynamic codes
    bytes(r.getrandbits(8) for _ in range(150000)),       # stored blocks
    bytes(r.getrandbits(8) for _ in range(32768)) * 4,    # copies from the far end of the window
]
for i, p in enumerate(plain):
    save("plain%d" % i, p)
    for tag, level, strategy in (("a", 9, zlib.Z_DEFAULT_STRATEGY), ("b", 0, zlib.Z_DEFAULT_STRATEGY),
                                 ("c", 6, zlib.Z_FIXED)):
        c = zlib.compressobj(level, zlib.DEFLATED, -15, 8, strategy)
        save("raw%d%s" % (i, tag), c.compress(p) + c.flush())

def archive(name, entries, method=zipfile.ZIP_DEFLATED):
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w", method) as z:
        for n, data in entries:
            z.writestr(n, data)
    save(name, b.getvalue())
    return bytearray(b.getvalue())

good = [("readme.txt", b"hello\n"), ("empty", b""), ("pics/", b""), ("docs/deep/er/words.txt", plain[3]),
        ("docs/runs.bin", plain[2]), ("big.bin", plain[4] * 8), ("\u0645\u0644\u0641.txt", b"x\n")]
a = archive("good.zip", good)
for i, (n, data) in enumerate(good):
    save("name%d" % i, n.encode())
    save("data%d" % i, data)

archive("unsafe.zip", [("ok.txt", b"1"), ("../out.txt", b"2")])
archive("longname.zip", [("ok.txt", b"1"), ("n" * 32 + ".txt", b"2")])
archive("twice.zip", [("same", b"1"), ("same", b"2")])
# the second member's checksum is wrong: found only while unpacking
a = archive("badcrc.zip", [("one.txt", b"first\n"), ("two.txt", plain[3])])
struct.pack_into("<I", a, a.rindex(b"PK\x01\x02") + 16, 1)
save("badcrc.zip", a)
a = archive("locked.zip", [("one.txt", b"1"), ("two.txt", b"2")])
struct.pack_into("<H", a, a.rindex(b"PK\x01\x02") + 8, 1)
save("locked.zip", a)
# the directory promises less than the data unpacks to
a = archive("bomb.zip", [("small", b"z" * 500000)])
struct.pack_into("<I", a, a.index(b"PK\x01\x02") + 24, 100)
save("bomb.zip", a)
save("notzip.zip", b"just text" * 10)
