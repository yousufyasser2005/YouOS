#!/usr/bin/env python3
"""usage: syslog_test.py HARNESS WORKDIR -- the persistent system log, including a power cut at every write."""
import contextlib, io, os, subprocess, sys
H, W = sys.argv[1], sys.argv[2]
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import ycfs  # noqa: E402
os.makedirs(W, exist_ok=True)
fails = 0


def run(img, mode, crash=None):
    env = dict(os.environ)
    env.pop("CRASH_AFTER_WRITES", None)
    if crash is not None:
        env["CRASH_AFTER_WRITES"] = str(crash)
    p = subprocess.run([H, img, mode], env=env, capture_output=True, text=True, timeout=60)
    return p.returncode, p.stdout


def copy(a, b):
    subprocess.run(["cp", "--sparse=always", a, b], check=True)


def clean(img):
    im = ycfs.Image(img)
    try:
        with contextlib.redirect_stdout(io.StringIO()):
            return ycfs.fsck(im) == 0
    finally:
        im.close()


def expect(c, m):
    global fails
    print(("  ok    " if c else "  FAIL  ") + m)
    fails += 0 if c else 1


base = os.path.join(W, "base.img")
with open(base, "wb") as f:
    f.truncate(64 * 1024 * 1024)
subprocess.run([sys.executable, os.path.join(ROOT, "tools", "ycfs.py"), "mkfs", base, "--size", "1G", "--yes"], check=True, capture_output=True)
for mode in ("first", "second"):
    img = os.path.join(W, "a.img")
    if mode == "first":
        copy(base, img)
    rc, out = run(img, mode)
    print(out, end="")
    expect(rc == 0 and clean(img), "%s boot: exit status and fsck" % mode)

keep = os.path.join(W, "keep.img")
copy(base, keep)
run(keep, "keep")
img = os.path.join(W, "cut.img")
copy(keep, img)
total = int(run(img, "cut")[1].split()[-1])
bad, kept = [], 0
for n in range(total):
    copy(keep, img)
    run(img, "cut", n)
    rc, out = run(img, "after")
    if rc != 0 or not clean(img) or not out.startswith(("kept", "lost")) or "Disk " not in out:
        bad.append((n, rc, out))
    kept += out.startswith("kept")
expect(total > 1 and not bad, "power cut before each of the %d writes of a save: mounts, repairs, fsck clean, notes it%s" % (total, " " + str(bad[:2]) if bad else ""))
expect(kept == total, "the earlier session's line survives every one of those cuts (%d of %d)" % (kept, total))
sys.exit(1 if fails else 0)
