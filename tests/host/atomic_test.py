#!/usr/bin/env python3
"""usage: atomic_test.py HARNESS WORKDIR -- every operation, cut at every disk write: the old state or the new one, and
nothing left for the boot repair to do."""
import contextlib, io, os, struct, subprocess, sys
H, W = sys.argv[1], sys.argv[2]
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import ycfs  # noqa: E402
os.makedirs(W, exist_ok=True)
fails = 0
OPS = ["create", "create_grow", "mkdir", "rename", "move", "movedir", "unlink", "rmdir", "chmod", "chown", "unlink_many",
       "w_new", "w_longer", "w_shorter", "w_same", "w_empty", "w_middle", "w_append", "w_copyover", "w_system"]


def expect(c, m):
    global fails
    print(("  ok    " if c else "  FAIL  ") + m)
    fails += 0 if c else 1


def run(img, op, **env):
    e = dict(os.environ)
    e.pop("CUT", None)
    e.pop("SEED", None)
    e.pop("FAIL", None)
    e.pop("THEN", None)
    e.pop("STAYS", None)
    e.update({k: str(v) for k, v in env.items()})
    p = subprocess.run([H, img, op], env=e, capture_output=True, text=True, timeout=60)
    out = p.stdout
    if op == "snap":
        out = "".join(l for l in out.splitlines(True) if not l.startswith("  "))
    return p.returncode, out


def copy(a, b):
    subprocess.run(["cp", "--sparse=always", a, b], check=True)


def clean(img):
    im = ycfs.Image(img)
    try:
        dirty = im.journal_dirty()
        with contextlib.redirect_stdout(io.StringIO()):
            return not dirty and ycfs.fsck(im) == 0
    finally:
        im.close()


base = os.path.join(W, "base.img")
with open(base, "wb") as f:
    f.truncate(64 * 1024 * 1024)
subprocess.run([sys.executable, os.path.join(ROOT, "tools", "ycfs.py"), "mkfs", base, "--size", "1G", "--yes"], check=True, capture_output=True)
rc, out = run(base, "setup")
expect(rc == 0 and clean(base), "setup")
img, ref = os.path.join(W, "cut.img"), os.path.join(W, "ref.img")
copy(base, ref)
before = run(ref, "snap")[1]
for op in OPS:
    copy(base, ref)
    rc, out = run(ref, op)
    total = int(out.split()[-1]) if rc == 0 else 0
    after = run(ref, "snap")[1]
    bad, seen = [], {"old": 0, "new": 0}
    for n in range(total):
        for seed in (0, 1, 2 + 3 * n):                 # lose every unflushed write / keep all / a random half
            copy(base, img)
            rc, _ = run(img, op, CUT=n, SEED=seed)
            rc2, snap = run(img, "snap")
            snap = snap.replace("NOTE Disk checked, nothing needed repair", "NOTE -")
            which = "old" if snap == before else "new" if snap == after else None
            if rc != 7 or rc2 != 0 or which is None or not clean(img):
                bad.append((n, seed, rc, rc2, snap.strip().splitlines()[-3:]))
            else:
                seen[which] += 1
    expect(total > 0 and before != after and not bad and seen["old"] and seen["new"],
           "%-11s cut before each of %2d writes: old state %3d times, new %3d, never anything else %s" % (op, total, seen["old"], seen["new"], bad[:2] if bad else ""))
# a disk write that ERRORS (no power cut): the operation fails cleanly or has happened, and the mount carries on
for op in ("create", "unlink", "move", "unlink_many", "w_longer", "w_shorter", "w_middle", "w_copyover"):
    copy(base, ref)
    total = int(run(ref, op)[1].split()[-1])
    states = []
    for start in (base, ref):                                  # the old and the new state, each followed by one more operation
        other = os.path.join(W, "o.img")
        copy(start, other)
        run(other, "after")
        states.append(run(other, "snap")[1])
    bad = []
    for n in range(total):
        copy(base, img)
        rc, out = run(img, op, FAIL=n, THEN=1)
        snap = run(img, "snap")[1].replace("NOTE Disk checked, nothing needed repair", "NOTE -")
        ok_call = "result 0" in out
        want = states[1 if ok_call else 0]
        # a failed write after the commit record leaves the journal for the next operation to overwrite: not covered here
        if not ("then 0" in out and clean(img) and snap == want):
            bad.append((n, out.strip(), snap.strip().splitlines()[-3:]))
    expect(not bad, "%-11s with each disk write failing in turn: nothing half done, and the next operation works %s" % (op, bad[:1] if bad else ""))

# the disk fails from some write until the call returns, then works again. A committed change that could not be put in
# place must survive: no further writes until the next boot.
for op in ("create", "unlink", "move", "unlink_many", "w_longer", "w_shorter", "w_middle", "w_copyover"):
    copy(base, ref)
    total = int(run(ref, op)[1].split()[-1])
    done = run(ref, "snap")[1]
    states = []
    for start in (base, ref):
        other = os.path.join(W, "o.img")
        copy(start, other)
        run(other, "after")
        states.append(run(other, "snap")[1])
    bad, refused = [], 0
    for n in range(total):
        copy(base, img)
        rc, out = run(img, op, FAIL=n, THEN=1, STAYS=1)
        snap = run(img, "snap")[1].replace("NOTE Disk checked, nothing needed repair", "NOTE -")
        ok_call, then = "result 0" in out, "then 0" in out
        refused += not then
        want = states[1 if ok_call else 0] if then else done
        if not (snap == want and clean(img) and (then or ok_call)):
            bad.append((n, out.strip(), snap.strip().splitlines()[-3:]))
    expect(not bad and refused, "%-11s disk failing for the rest of the call: nothing half done, a stuck change is kept for the next boot %s" % (op, bad[:1] if bad else ""))

# a committed but unapplied journal that is damaged must be ignored
J = None
copy(base, ref)
total = int(run(ref, "rename")[1].split()[-1])
committed = os.path.join(W, "committed.img")
for n in range(total):
    copy(base, committed)
    run(committed, "rename", CUT=n, SEED=1)
    im = ycfs.Image(committed)
    J = ycfs.START + im.sb["journal_start_block"] * ycfs.BLOCK
    im.close()
    with open(committed, "rb") as f:
        f.seek(J)
        magic, count = struct.unpack("<II", f.read(8))
        f.seek(J + (1 + count) * ycfs.BLOCK)
        if magic == 0x32524A59 and struct.unpack("<I", f.read(4))[0] == 0x32434A59:
            break
copy(committed, img)
new_state = run(img, "snap")[1].replace("NOTE Disk checked, nothing needed repair", "NOTE -")
copy(base, img)
run(img, "rename")
expect(new_state == run(img, "snap")[1], "cut right after the commit record: replay finishes the operation")
copy(committed, img)
expect("completed an interrupted operation" in subprocess.run([H, img, "snap"], capture_output=True, text=True).stdout, "and the boot says so")
for what, off in (("a journaled block", ycfs.BLOCK + 100), ("the commit record's sequence", (1 + count) * ycfs.BLOCK + 8),
                  ("the commit record's checksum", (1 + count) * ycfs.BLOCK + 16)):
    copy(committed, img)
    with open(img, "r+b") as f:
        f.seek(J + off)
        b = f.read(1)
        f.seek(J + off)
        f.write(bytes([b[0] ^ 0x55]))
    snap = run(img, "snap")[1].replace("NOTE Disk checked, nothing needed repair", "NOTE -")
    expect(snap == before and clean(img), "damaged %s: the journal is ignored, the old state stays" % what)

small = os.path.join(W, "small.img")
if os.path.exists(small):
    os.remove(small)
with open(small, "wb") as f:
    f.truncate(96 * 1024 * 1024)
r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "ycfs.py"), "mkfs", small, "--size", "96M", "--yes"], capture_output=True, text=True)
rc, out = run(small, "fill")
expect(r.returncode == 0 and rc == 0 and clean(small), "a create that fails for lack of space takes nothing %s" % (out.strip() if rc else ""))

copy(base, img)
rc, out = run(img, "inplace")
expect(rc == 0 and clean(img), "a full disk: a save over a file works in place, one that needs room changes nothing %s" % (out.strip() if rc else ""))

# the place lent to the DMA self test: inside the journal, not its first block, and never while the journal is in use
rc, out = run(base, "scratch")
im = ycfs.Image(base)
j0 = (ycfs.START + im.sb["journal_start_block"] * ycfs.BLOCK) // 512
jn = im.sb["journal_num_blocks"] * 8
im.close()
lba = int(out.split("scratch ")[1].split()[0])
expect(lba % 256 == 0 and j0 + 8 <= lba and lba + 256 <= j0 + jn, "the DMA test area is 256 aligned sectors inside the journal")
copy(base, ref)
with open(ref, "r+b") as f:
    f.seek(lba * 512)
    f.write(bytes([0x5A]) * (256 * 512))
rc, out = run(ref, "snap")
expect(out == before and clean(ref), "overwriting that area changes nothing")

copy(base, ref)
rc, out = run(ref, "selftest")
expect(rc == 0 and "selftest 0" in out and "interrupted" not in out and run(ref, "snap")[1] == before and clean(ref), "the boot-time journal self test passes and changes nothing")
sys.exit(1 if fails else 0)
