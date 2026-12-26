#!/usr/bin/env python3
"""ycfs_unlink_many (SYS_UNLINKV): deleting many files in one call must leave EXACTLY the disk that deleting them one by
one leaves (byte for byte), with a small fraction of the disk writes, and refuse what ycfs_unlink refuses.

The real kernel/fs/ycfs.c runs in the harness on disk images. Scenarios: many files in one folder (small, indirect and
double-indirect files, an empty folder), files spread over 30 folders (the write batch fills up and flushes early), a
list that stops at a missing path / a non-empty folder, more than 32 paths, an empty list, a duplicate path, and a reboot
afterwards (clean shutdown, fsck clean).

usage: unlink_many_test.py HARNESS_BINARY WORKDIR      (exit status 0 = everything passed)"""
import contextlib, io, os, random, subprocess, sys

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


def mkimg(name):
    path = os.path.join(WORK, name)
    if os.path.exists(path):
        os.remove(path)
    with open(path, "wb") as f:
        f.truncate(64 * 1024 * 1024)
    subprocess.run([sys.executable, os.path.join(ROOT, "tools", "ycfs.py"), "mkfs", path, "--size", "1G", "--yes"],
                   check=True, capture_output=True)
    return path


def twin(base, name):
    """A copy of a formatted image. (mkfs stamps the root folder with the time of day, so two separate mkfs runs can differ
    by a second: every pair of disks that is compared starts from ONE formatted image.)"""
    path = os.path.join(WORK, name)
    subprocess.run(["cp", "--sparse=always", base, path], check=True)
    return path


def script(img, text, tag="s"):
    p = os.path.join(WORK, tag + ".txt")
    with open(p, "w") as f:
        f.write(text)
    r = subprocess.run([HARNESS, img, "script", p], capture_output=True, text=True, timeout=120)
    return r.returncode, r.stdout


def problems(img):
    im = ycfs.Image(img)
    try:
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            n = ycfs.fsck(im)
        return n
    finally:
        im.close()


def exists(img, path):
    im = ycfs.Image(img)
    try:
        return im.resolve(path) is not None
    finally:
        im.close()


def same_image(a, b):
    """Every byte outside the journal region, whose leftovers depend on how the changes were grouped."""
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "tools"))
    import ycfs
    im = ycfs.Image(a)
    start = ycfs.START + im.sb["journal_start_block"] * ycfs.BLOCK
    end = start + im.sb["journal_num_blocks"] * ycfs.BLOCK
    im.close()
    with open(a, "rb") as fa, open(b, "rb") as fb:
        pos = 0
        while True:
            x, y = bytearray(fa.read(1 << 20)), bytearray(fb.read(1 << 20))
            lo, hi = max(start - pos, 0), min(end - pos, len(x))
            if lo < hi:
                x[lo:hi] = y[lo:hi] = bytes(hi - lo)
            if x != y:
                return False
            if not x:
                return True
            pos += len(x)


def field(out, key):
    for line in out.splitlines():
        for tok in line.split():
            if tok.startswith(key + "="):
                return int(tok.split("=")[1])
    return None


def main():
    rnd = random.Random(11)
    small = os.path.join(WORK, "small.bin"); open(small, "wb").write(bytes(rnd.getrandbits(8) for _ in range(3000)))
    mid = os.path.join(WORK, "mid.bin"); open(mid, "wb").write(bytes(rnd.getrandbits(8) for _ in range(600 * 1024)))
    big = os.path.join(WORK, "big.bin"); open(big, "wb").write(bytes(rnd.getrandbits(8) for _ in range(6 * 1024 * 1024)))

    print("== one folder: 70 small files (the folder itself is bigger than one block), a 600 KB file (indirect), a 6 MB file (double indirect), an empty folder")
    setup = "mkdir /d\nmkdir /d/sub\n" + "".join("save /d/f%d %s\n" % (i, small) for i in range(1, 71))
    setup += "save /d/m1 %s\nsave /d/b1 %s\n" % (mid, big)
    base1 = mkimg("base1.img")
    A, B = twin(base1, "A.img"), twin(base1, "B.img")
    for img in (A, B):
        rc, out = script(img, setup, "setup")
        expect(rc == 0 and "errors=0" in out, "(setup) the folder is filled")
    one = "".join("unlink /d/f%d\n" % i for i in range(1, 71)) + "unlink /d/m1\nunlink /d/b1\nunlink /d/sub\nunlink /d\n"
    rcA, outA = script(A, one, "one")
    many = "unlink_many /d f 70\nunlink_list 3 /d/m1 /d/b1 /d/sub\nunlink /d\n"
    rcB, outB = script(B, many, "many")
    expect(rcA == 0 and rcB == 0 and "errors=0" in outB, "both ways finish without an error")
    expect(field(outB, "removed") == 70, "70 small files removed in chunks of 32 + 32 + 6")
    expect(field(outB, "writes") is not None and field(outB, "writes") <= 40, "...with at most 40 disk writes in all (one by one it is 12 per file = 840): %s" % field(outB, "writes"))
    lst = [l for l in outB.splitlines() if l.startswith("LIST")]
    expect(len(lst) == 1 and field(lst[0], "removed") == 3 and field(lst[0], "writes") <= 16, "a 600 KB file, a 6 MB file and a folder in one call: removed=3 (%s)" % (lst[0] if lst else "?"))
    expect(same_image(A, B), "the disk after the batch is BYTE FOR BYTE the disk after deleting one by one")
    expect(problems(A) == 0 and problems(B) == 0, "fsck: no problem, and no leaked block either")

    print("== files spread over 30 folders: the write batch fills up and is flushed early")
    setup = "".join("mkdir /g%d\nsave /g%d/x %s\n" % (i, i, small) for i in range(1, 31))
    base2 = mkimg("base2.img")
    C, D = twin(base2, "C.img"), twin(base2, "D.img")
    for img in (C, D):
        rc, out = script(img, setup, "setup2")
        expect(rc == 0 and "errors=0" in out, "(setup) 30 folders with a file each")
    rcC, _ = script(C, "".join("unlink /g%d/x\n" % i for i in range(1, 31)), "one2")
    rcD, outD = script(D, "unlink_list 30 " + " ".join("/g%d/x" % i for i in range(1, 31)) + "\n", "many2")
    expect(rcC == 0 and rcD == 0 and field(outD, "removed") == 30, "30 paths in 30 folders: all removed")
    expect(field(outD, "writes") is not None and 14 < field(outD, "writes") < 120, "it needed more than one flush (%s writes) but far fewer than one by one (360)" % field(outD, "writes"))
    expect(same_image(C, D), "the disk is byte for byte the same as deleting one by one")
    expect(problems(D) == 0, "fsck clean")

    print("== lists that stop, and limits")
    E = mkimg("E.img")
    rc, out = script(E, "mkdir /d\nmkdir /sub\nsave /sub/inner %s\n" % small + "".join("save /d/f%d %s\n" % (i, small) for i in range(1, 71)), "setup3")
    expect(rc == 0 and "errors=0" in out, "(setup)")
    rc, out = script(E, "unlink_list 3 /d/f1 /d/f2 /d/f3 /d/nope /d/f5\n", "stop1")
    expect(rc == 0 and "removed=3 expected=3" in out, "a missing path in the middle: the first 3 are removed, the call stops")
    expect(not exists(E, "/d/f1") and not exists(E, "/d/f3") and exists(E, "/d/f5") and exists(E, "/d/f4"), "f1..f3 are gone, f4 and f5 (after the missing one) are untouched")
    rc, out = script(E, "unlink_list 1 /d/f4 /sub /d/f6\n", "stop2")
    expect(rc == 0 and "removed=1 expected=1" in out and exists(E, "/sub/inner") and exists(E, "/d/f6") and not exists(E, "/d/f4"), "a non-empty folder is refused like ycfs_unlink refuses it; what follows is untouched")
    rc, out = script(E, "unlink_list 1 /d/f7 /d/f7\n", "dup")
    expect(rc == 0 and "removed=1 expected=1" in out and not exists(E, "/d/f7"), "the same path twice: removed once, the second is refused")
    rc, out = script(E, "unlink_list 1 /d/f60 /d/f60\n", "dup_big")
    expect(rc == 0 and "removed=1 expected=1" in out and not exists(E, "/d/f60"), "the same path twice in a folder bigger than one block (read through the bulk path): removed once")
    rc, out = script(E, "unlink_list 0\n", "empty")
    expect(rc == 0 and "removed=0 expected=0" in out and "writes=0" in out, "an empty list does nothing (0 writes)")
    paths = " ".join("/d/f%d" % i for i in range(8, 8 + 35))
    rc, out = script(E, "unlink_list 32 " + paths + "\n", "many35")
    expect(rc == 0 and "removed=32 expected=32" in out and not exists(E, "/d/f39") and exists(E, "/d/f40"), "35 paths: 32 are handled, the last 3 are left for the next call")
    expect(problems(E) == 0, "fsck clean after all of that")

    print("== reboot after a batch delete")
    r = subprocess.run([HARNESS, E, "recover"], capture_output=True, text=True, timeout=60)
    expect(r.returncode == 0 and " ran=0 " in r.stdout, "the next boot finds a cleanly shut down disk (no recovery sweep): %s" % r.stdout.strip()[:70])

    print("\n%d checks, %d failed" % (checks, failures))
    return 1 if failures else 0


sys.exit(main())
