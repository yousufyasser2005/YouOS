#!/usr/bin/env python3
"""Archives for zip_test.c, built with Python's zipfile (an independent writer)."""
import io, os, random, struct, sys, zipfile

d = sys.argv[1]
rnd = random.Random(7)
files = {
    "hello.txt": b"Hello from YouOS\n",
    "empty.txt": b"",
    "dir/": b"",
    "dir/text.txt": b"the quick brown fox jumps over the lazy dog\n" * 2000,
    "dir/noise.bin": bytes(rnd.getrandbits(8) for _ in range(200000)),
    "\u0645\u0644\u0641.txt": "\u0645\u0631\u062d\u0628\u0627\n".encode(),
}

def build(method, comment=b""):
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w", method) as z:
        for n, data in files.items():
            z.writestr(zipfile.ZipInfo(n, (2026, 12, 26, 10, 30, 0)), data, compress_type=method)
        z.comment = comment
    return b.getvalue()

def save(name, data):
    open(os.path.join(d, name), "wb").write(data)

deflated = build(zipfile.ZIP_DEFLATED)
save("deflated.zip", deflated)
save("stored.zip", build(zipfile.ZIP_STORED))
# a long comment holding a fake end record: the search must skip it
save("comment.zip", build(zipfile.ZIP_DEFLATED, b"PK\x05\x06" + b"x" * 5000))
save("prefixed.zip", b"#!stub\n" * 300 + deflated)
for i, data in enumerate(files.values()):
    save("expect%d" % i, data)

class Pipe(io.RawIOBase):          # unseekable: forces data descriptors
    def __init__(self): self.b = bytearray()
    def writable(self): return True
    def write(self, x): self.b += x; return len(x)
p = Pipe()
with zipfile.ZipFile(p, "w", zipfile.ZIP_DEFLATED) as z:
    for n, data in files.items():
        z.writestr(n, data)
save("descriptor.zip", bytes(p.b))

b = io.BytesIO()
with zipfile.ZipFile(b, "w") as z:
    for n in ["../evil", "/abs", "a/../../b", "a//b", "./x", "back\\slash", "ctl\x01",
              "n" * 32, "d/" + "n" * 31, "L" * 300, "ok/sub/"]:
        z.writestr(n, b"")
save("names.zip", b.getvalue())

def patched(sig, off, value, fmt="<H"):
    a = bytearray(build(zipfile.ZIP_DEFLATED))
    struct.pack_into(fmt, a, a.index(sig) + off, value)
    return bytes(a)
CD, END = b"PK\x01\x02", b"PK\x05\x06"
# a well-formed but false end record inside the comment, not reaching the end
save("fakeend.zip", build(zipfile.ZIP_DEFLATED, END + bytes(18) + b"tail"))
# comment lengths that put the real record across the search window boundary
for n in range(990, 1031):
    save("split%d.zip" % n, build(zipfile.ZIP_STORED, b"c" * n))
a = bytearray(deflated)            # first entry's data reaches into the directory
at = a.index(CD)
struct.pack_into("<I", a, at + 20, struct.unpack_from("<I", a, a.index(b"PK\x03\x04") + 18)[0]
                 + a.index(CD) - 40)
save("overrun.zip", bytes(a))
a = bytearray(deflated)            # last directory record runs past the directory
struct.pack_into("<H", a, a.rindex(CD) + 32, 9)
save("overlong.zip", bytes(a))
save("encrypted.zip", patched(CD, 8, 1))
save("method.zip", patched(CD, 10, 12))
save("badcrc.zip", patched(CD, 16, 0xDEADBEEF, "<I"))
save("zip64.zip", patched(END, 16, 0xFFFFFFFF, "<I"))
save("multidisk.zip", patched(END, 4, 1))
save("badoffset.zip", patched(CD, 42, 0x7FFFFFF0, "<I"))
save("hugesize.zip", patched(CD, 20, 0x7FFFFFF0, "<I"))
