#!/usr/bin/env python3
"""foldersize.h on a REAL YCFS image: the totals it finds must equal the totals the Python tool (tools/ycfs.py, an independent
reader of the on-disk format) computes by walking the same folders. Several shapes: files of every size class (direct,
indirect and double-indirect blocks), a folder bigger than one listing page, nested folders, an empty folder, a file
that is not a folder, a missing folder.

usage: foldersize_ycfs_test.py HARNESS_BINARY WORKDIR"""
import os, random, subprocess, sys

HARNESS, WORK = sys.argv[1], sys.argv[2]
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import ycfs  # noqa: E402

os.makedirs(WORK, exist_ok=True)
checks = failures = 0


def expect(cond, msg):
    global checks, failures
    checks += 1
    print(("  ok    " if cond else "  FAIL  ") + msg)
    if not cond:
        failures += 1


def blob(name, n, seed):
    p = os.path.join(WORK, name); rnd = random.Random(seed)
    open(p, "wb").write(bytes(rnd.getrandbits(8) for _ in range(n)))
    return p


def oracle(img, path):
    """(bytes, files, dirs) of everything under `path` (a /ycfs/... path), from the Python reader."""
    im = ycfs.Image(img)
    try:
        num = im.resolve(path[len("/ycfs"):] or "/")
        b = f = d = 0
        for _p, _n, ino in im.walk(num):
            if ino.mode == ycfs.TYPE_DIR:
                d += 1
            else:
                f += 1; b += ino.size
        return b, f, d
    finally:
        im.close()


def fsize(img, path):
    r = subprocess.run([HARNESS, img, "fsize", path], capture_output=True, text=True, timeout=120)
    for line in r.stdout.splitlines():
        if line.startswith("FSIZE"):
            return dict(t.split("=") for t in line.split()[1:])
    return None


def main():
    img = os.path.join(WORK, "fz.img")
    if os.path.exists(img):
        os.remove(img)
    with open(img, "wb") as f:
        f.truncate(64 * 1024 * 1024)
    subprocess.run([sys.executable, os.path.join(ROOT, "tools", "ycfs.py"), "mkfs", img, "--size", "1G", "--yes"], check=True, capture_output=True)
    s1, s3k, s600k, s6m = blob("a.bin", 1, 1), blob("b.bin", 3000, 2), blob("c.bin", 600 * 1024, 3), blob("d.bin", 6 * 1024 * 1024 + 123, 4)
    text = "mkdir /t\nsave /t/small %s\nsave /t/mid %s\nsave /t/big %s\nmkdir /t/empty\nmkdir /t/deep\nmkdir /t/deep/a\nmkdir /t/deep/a/b\n" % (s3k, s600k, s6m)
    text += "save /t/deep/a/b/leaf %s\nsave /t/deep/one %s\nsave /t/zero /dev/null\n" % (s3k, s1)
    text += "mkdir /t/many\n" + "".join("save /t/many/f%02d %s\n" % (i, s3k) for i in range(75))
    open(os.path.join(WORK, "setup.txt"), "w").write(text)
    r = subprocess.run([HARNESS, img, "script", os.path.join(WORK, "setup.txt")], capture_output=True, text=True, timeout=120)
    expect(r.returncode == 0 and "errors=0" in r.stdout, "(setup) a tree of 82 files and 5 folders on a real image")

    for path, what in [("/ycfs/t", "the whole tree"), ("/ycfs/t/many", "a folder of 75 files (3 listing pages)"), ("/ycfs/t/deep", "nested folders"),
                       ("/ycfs/t/empty", "an empty folder"), ("/ycfs/t/deep/a/b", "a folder with one file"), ("/ycfs", "the root of the disk")]:
        want = oracle(img, path); got = fsize(img, path)
        ok = got is not None and got["state"] == "2" and (int(got["bytes"]), int(got["files"]), int(got["dirs"])) == want and got["trunc"] == "0"
        expect(ok, "%s: %s -> %d bytes, %d files, %d folders%s" % (what, path, want[0], want[1], want[2], "" if ok else "   (got %s)" % got))
    got = fsize(img, "/ycfs/t/many")
    expect(got is not None and int(got["calls"]) == 3, "75 entries = 3 listing calls (2 full pages + a short one: no empty end call): %s" % (got and got["calls"]))
    got = fsize(img, "/ycfs/t/small")
    expect(got is not None and got["state"] == "3", "a file is not a folder: FSZ_ERROR")
    got = fsize(img, "/ycfs/t/nothing")
    expect(got is not None and got["state"] == "3", "a missing folder: FSZ_ERROR")
    print("\n%d checks, %d failed" % (checks, failures))
    return 1 if failures else 0


sys.exit(main())
