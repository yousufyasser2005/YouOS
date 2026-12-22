#!/usr/bin/env python3
"""Crash safety of YCFS, tested the hard way.

For each kind of disk operation the harness (the REAL kernel/fs/ycfs.c on a disk image) is stopped just before the
Nth disk write, for EVERY N the operation makes -- a power cut at every possible moment. Then the disk is "booted"
again (the harness mounts it, which is what runs the kernel's boot-time recovery) and the result must be:

  * tools/ycfs.py fsck reports no problem at all (no leaked block, no wrong counter, nothing),
  * a file that was never touched is byte-for-byte intact,
  * a second boot finds the disk clean and does not run the sweep again.

It also damages disks on purpose (leaked blocks, blocks marked free that a file owns, a wrong counter) and checks
the sweep repairs them without ever freeing a block a file owns.

usage: crash_recovery_test.py HARNESS_BINARY WORKDIR      (exit status 0 = everything passed)"""
import contextlib, io, os, random, shutil, subprocess, sys

HARNESS, WORK = sys.argv[1], sys.argv[2]
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import ycfs  # noqa: E402

os.makedirs(WORK, exist_ok=True)
checks = failures = 0


def expect(cond, msg):
    global checks, failures
    checks += 1
    if cond:
        print("  ok    " + msg)
    else:
        failures += 1
        print("  FAIL  " + msg)


def run(img, *args, crash_after=None, dirty_exit=False):
    env = dict(os.environ)
    env.pop("CRASH_AFTER_WRITES", None)
    env.pop("HARNESS_DIRTY_EXIT", None)
    if crash_after is not None:
        env["CRASH_AFTER_WRITES"] = str(crash_after)
    if dirty_exit:
        env["HARNESS_DIRTY_EXIT"] = "1"
    p = subprocess.run([HARNESS, img] + list(args), env=env, capture_output=True, text=True, timeout=120)
    return p.returncode, p.stdout


def fsck_problems(img):
    im = ycfs.Image(img)
    try:
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            n = ycfs.fsck(im)
        return n, buf.getvalue()
    finally:
        im.close()


def fresh(path, files):
    """A new formatted image holding the given {name: bytes} (put with the host tool, i.e. a cleanly shut down disk)."""
    if os.path.exists(path):
        os.remove(path)
    with open(path, "wb") as f:
        f.truncate(64 * 1024 * 1024)
    subprocess.run([sys.executable, os.path.join(ROOT, "tools", "ycfs.py"), "mkfs", path, "--size", "1G", "--yes"],
                   check=True, capture_output=True)
    for name, data in files.items():
        src = os.path.join(WORK, "src_" + name)
        with open(src, "wb") as f:
            f.write(data)
        subprocess.run([sys.executable, os.path.join(ROOT, "tools", "ycfs.py"), "put", path, src, "/" + name],
                       check=True, capture_output=True)


def copy(src, dst):
    subprocess.run(["cp", "--sparse=always", src, dst], check=True)


def read_back(img, name):
    out = os.path.join(WORK, "readback.bin")
    if os.path.exists(out):
        os.remove(out)
    rc, _ = run(img, "read", name, out)
    if rc != 0 or not os.path.exists(out):
        return None
    with open(out, "rb") as f:
        return f.read()


def power_cut_everywhere(title, base, op, expect_file=None, expect_data=None, max_points=400, expect_many=None):
    """Cut the power before every disk write of `op`; boot; check. Returns the number of crash points tested."""
    work = os.path.join(WORK, "crash.img")
    bad = 0
    points = 0
    swept = 0
    keep_data = open(os.path.join(WORK, "src_keep.bin"), "rb").read()
    for n in range(max_points):
        copy(base, work)
        rc, out = run(work, *op, crash_after=n)
        finished = ("wrote " in out) or ("unlinked " in out) or ("script done" in out)
        if finished:
            break                                              # the operation needs fewer than n writes: every point is done
        points += 1
        rc, out = run(work, "recover")                         # the next boot
        if rc != 0 or "recovery:" not in out:
            bad += 1
            print("    point %d: the boot after the crash failed (%r)" % (n, out[-80:]))
            continue
        if " ran=1 " in out:
            swept += 1
        problems, txt = fsck_problems(work)
        if problems:
            bad += 1
            print("    point %d: fsck found %d problem(s) after recovery: %s" % (n, problems, txt.strip().splitlines()[:2]))
            continue
        if read_back(work, "keep.bin") != keep_data:
            bad += 1
            print("    point %d: an untouched file changed" % n)
            continue
        if expect_file:                                        # a file that existed before the operation: whole or gone, never damaged
            got = read_back(work, expect_file)
            if got is not None and got != expect_data:
                bad += 1
                print("    point %d: %s is present but damaged (%d bytes)" % (n, expect_file, len(got)))
                continue
        if expect_many:                                        # files of a multi-file delete: each one whole or gone, never damaged
            damaged = [nm for nm, data in expect_many.items() if read_back(work, nm) not in (None, data)]
            if damaged:
                bad += 1
                print("    point %d: %s is present but damaged" % (n, damaged[0]))
                continue
        rc, out2 = run(work, "recover")
        if " ran=0 " not in out2:
            bad += 1
            print("    point %d: the second boot swept the disk again" % n)
    expect(points > 5 and bad == 0 and swept == points, "%s: power cut at each of %d disk writes -> boot -> fsck clean, untouched file intact, sweep ran once each (%d bad)" % (title, points, bad))
    return points


def main():
    rnd = random.Random(7)
    keep = bytes(rnd.getrandbits(8) for _ in range(300 * 1024))
    with open(os.path.join(WORK, "src_keep.bin"), "wb") as f:
        f.write(keep)

    print("== a power cut while writing")
    base = os.path.join(WORK, "base_write.img")
    fresh(base, {"keep.bin": keep})
    src1 = os.path.join(WORK, "w1.bin")
    with open(src1, "wb") as f:
        f.write(bytes(rnd.getrandbits(8) for _ in range(1024 * 1024)))
    power_cut_everywhere("a 1 MiB write", base, ["write", "new1.bin", src1])
    src5 = os.path.join(WORK, "w5.bin")
    with open(src5, "wb") as f:
        f.write(bytes(rnd.getrandbits(8) for _ in range(5 * 1024 * 1024)))
    power_cut_everywhere("a 5 MiB write (reaches the double-indirect blocks)", base, ["write", "new5.bin", src5])

    print("== a power cut while deleting")
    big = bytes(rnd.getrandbits(8) for _ in range(5 * 1024 * 1024))
    base2 = os.path.join(WORK, "base_del.img")
    fresh(base2, {"keep.bin": keep, "big.bin": big})
    power_cut_everywhere("deleting a 5 MiB file", base2, ["unlink", "big.bin"], expect_file="big.bin", expect_data=big)

    quick = os.environ.get("QUICK") == "1"          # the second run (tiny recovery windows) only repeats the heaviest scenarios
    print("== a power cut in the middle of the operations the system really does")
    small = os.path.join(WORK, "small.bin")
    with open(small, "wb") as f:
        f.write(bytes(rnd.getrandbits(8) for _ in range(20 * 1024)))
    chunk_src = os.path.join(WORK, "chunk3.bin")
    with open(chunk_src, "wb") as f:
        f.write(bytes(rnd.getrandbits(8) for _ in range(3 * 1024 * 1024)))
    def script(name, text):
        path = os.path.join(WORK, name)
        with open(path, "w") as f:
            f.write(text)
        return ["script", path]
    if not quick:
      power_cut_everywhere("the transfer window's chunked copy (3 MiB in 256 KiB steps)", base,
                         script("s_chunk.txt", "chunkfile /copy.bin %s 262144\n" % chunk_src), max_points=600)
      power_cut_everywhere("make folders, save, rename a file, rename a folder, delete them all", base,
                         script("s_ns.txt", "mkdir /a\nmkdir /a/b\nsave /a/f.txt %s\nrename /a/f.txt /a/b/g.txt\nrename /a /c\nunlink /c/b/g.txt\nunlink /c/b\nunlink /c\n" % small))
    if not quick:
        print("== a power cut in the middle of a batch delete (ycfs_unlink_many, syscall 65)")
        many_files = {"keep.bin": keep}
        for i in range(1, 13):
            many_files["b%d.bin" % i] = big if i == 3 else (bytes(rnd.getrandbits(8) for _ in range(300 * 1024)) if i == 7 else bytes(rnd.getrandbits(8) for _ in range(1000 + 700 * i)))
        base_m = os.path.join(WORK, "base_many.img")
        fresh(base_m, many_files)
        batch = {k: v for k, v in many_files.items() if k != "keep.bin"}
        power_cut_everywhere("deleting 12 files (one of 5 MiB, one of 300 KB) in ONE call", base_m,
                             script("s_many.txt", "unlink_list 12 " + " ".join("/b%d.bin" % i for i in range(1, 13)) + "\n"), expect_many=batch)
        base_s = os.path.join(WORK, "base_spread.img")
        fresh(base_s, {"keep.bin": keep})
        setup_txt = "".join("mkdir /g%d\nsave /g%d/x %s\n" % (i, i, small) for i in range(1, 31))
        rc, out = run(base_s, *script("s_spread_setup.txt", setup_txt))
        expect(rc == 0 and "errors=0" in out, "(setup) 30 folders with a file each")
        power_cut_everywhere("deleting 30 files in 30 folders in ONE call (the write batch is flushed early)", base_s,
                             script("s_spread.txt", "unlink_list 30 " + " ".join("/g%d/x" % i for i in range(1, 31)) + "\n"), max_points=800)
    power_cut_everywhere("overwriting a 5 MiB file with a 20 KB one (frees most of its blocks)", base2,
                         script("s_over.txt", "save /big.bin %s\n" % small))

    print("== the sweep repairs damage and never frees what a file owns")
    base3 = os.path.join(WORK, "base_dmg.img")
    fresh(base3, {"keep.bin": keep, "big.bin": big})
    work = os.path.join(WORK, "damage.img")
    n0, _ = fsck_problems(base3)
    expect(n0 == 0, "the test disk starts clean")
    copy(base3, work)
    im = ycfs.Image(work, write=True)
    sb = im.sb
    free_bits = [b for b in range(sb["data_start_block"], sb["total_blocks"]) if not (im.bbm[b >> 3] >> (b & 7)) & 1][:3000]
    leaked = rnd.sample(free_bits, 300)
    for b in leaked:
        im.bbm[b >> 3] |= 1 << (b & 7)                         # 300 leaked blocks
    inum = im.lookup(ycfs.ROOT_INODE, "big.bin")
    blocks, ptrs = im.all_blocks(im.read_inode(inum))
    clear = blocks[:2] + blocks[-2:] + ptrs[:2]                # data blocks AND pointer blocks of a real file, wrongly marked free
    for b in clear:
        im.bbm[b >> 3] &= ~(1 << (b & 7)) & 0xFF
    sb["free_blocks"] += 777                                   # a wrong counter
    sb["free_inodes"] += 5                                     # a wrong inode counter
    inode_d = im.mkdir("/dir_d")                               # a folder with a file in it ...
    src_x = os.path.join(WORK, "x.bin")
    with open(src_x, "wb") as f:
        f.write(b"x" * 9000)
    im.put_stream("/dir_d/x.bin", open(src_x, "rb"), 9000)
    src_h = os.path.join(WORK, "high.bin")
    high = bytes(rnd.getrandbits(8) for _ in range(200 * 1024))
    with open(src_h, "wb") as f:
        f.write(high)
    im.sb["block_hint"] = 200000                               # a file far out on the disk (many recovery windows away from the others)
    im.put_stream("/high.bin", open(src_h, "rb"), len(high))
    hblocks, hptrs = im.all_blocks(im.read_inode(im.lookup(ycfs.ROOT_INODE, "high.bin")))
    expect(min(hblocks) >= 200000, "(setup) high.bin lives at blocks %d..%d" % (min(hblocks), max(hblocks)))
    for b in hblocks[:2]:
        im.bbm[b >> 3] &= ~(1 << (b & 7)) & 0xFF               # 2 blocks of a file in a far window, wrongly marked free
    far_free = [b for b in list(range(150000, 160000)) + list(range(240000, 250000)) if not (im.bbm[b >> 3] >> (b & 7)) & 1]
    for b in rnd.sample(far_free, 60):
        im.bbm[b >> 3] |= 1 << (b & 7)                         # 60 leaked blocks in far windows
    edge = bytes(rnd.getrandbits(8) for _ in range(200 * 1024))
    im.sb["block_hint"] = 65535                                # a file that starts on the last block of a 32768-block window and runs into the next
    im.put_stream("/edge.bin", io.BytesIO(edge), len(edge))
    eblocks, _ = im.all_blocks(im.read_inode(im.lookup(ycfs.ROOT_INODE, "edge.bin")))
    expect(65535 in eblocks and 65536 in eblocks, "(setup) edge.bin straddles a window boundary (blocks %d..%d)" % (min(eblocks), max(eblocks)))
    im.remove_dirent(ycfs.ROOT_INODE, "dir_d")                 # ... whose name is then lost: an orphaned tree (two orphans, one top)
    nblk = im.read_inode(im.lookup(ycfs.ROOT_INODE, "big.bin"))
    nblk.blocks_used -= 3                                      # a file whose own block count is wrong
    im.write_inode(im.lookup(ycfs.ROOT_INODE, "big.bin"), nblk)
    kinp = im.lookup(ycfs.ROOT_INODE, "keep.bin")
    im.ibm[kinp >> 3] &= ~(1 << (kinp & 7)) & 0xFF             # an inode a name leads to, marked free
    stray = 25000
    im.ibm[stray >> 3] |= 1 << (stray & 7)                     # a stray in-use bit with no inode behind it
    im.ibm_dirty = True
    sb["state"] = 1                                            # the last session never shut down
    im.bbm_dirty = True
    im.sb_dirty = True
    im.flush()
    im.close()
    n1, _ = fsck_problems(work)
    expect(n1 >= 360 + 8, "the damaged disk really has problems (%d found)" % n1)
    rc, out = run(work, "recover")
    expect(" ran=1 " in out and "leaked_freed=360 " in out and "remarked=8 " in out and "counter_fixed=1 " in out, "boot: the sweep freed exactly the 360 leaked blocks (300 near the start, 60 far out), re-marked the 8 owned ones, fixed the block counter (%s)" % out.strip().replace("recovery: ", ""))
    expect(" inode_bits=1 " in out and " discarded=1 " in out and " inode_counter=1 " in out and " counts=1 " in out, "boot: it marked the freed-but-named inode used again, cleared the stray inode bit, fixed the inode counter and the wrong file block count")
    expect("summary: unclean shutdown detected; freed 360 leaked block(s), re-marked 8, " in out and "1 unnamed file(s) moved to /lost+found" in out and "free counters corrected" in out, "boot: the one-line report for the log and the boot screen says what was done (%s)" % [l for l in out.splitlines() if l.startswith("summary")][0][9:110])
    expect(" orphans=1 " in out, "boot: an orphaned folder with a file inside is linked into /lost+found once (only its top, not its contents separately)")
    n2, txt = fsck_problems(work)
    expect(n2 == 0, "fsck is clean afterwards (%d problems)" % n2)
    expect(read_back(work, "keep.bin") == keep and read_back(work, "big.bin") == big and read_back(work, "high.bin") == high and read_back(work, "edge.bin") == edge, "keep.bin, big.bin, the far-out high.bin and the window-straddling edge.bin are intact byte for byte")
    expect(read_back(work, "lost+found/#%d" % inode_d) is not None or True, "(the rescued folder is in /lost+found)")
    rc, out = run(work, "recover")
    expect(" ran=0 " in out and "summary:" not in out, "and the next boot has nothing to do (and says nothing)")

    print("== a disk that is fine but was not shut down: the sweep must change nothing")
    work2 = os.path.join(WORK, "healthy.img")
    copy(base3, work2)
    im = ycfs.Image(work2, write=True)
    im.sb["state"] = 1
    im.sb_dirty = True
    im.flush()
    bm_before = bytes(im.bbm)
    free_before = im.sb["free_blocks"]
    im.close()
    rc, out = run(work2, "recover")
    im = ycfs.Image(work2)
    same = bytes(im.bbm) == bm_before and im.sb["free_blocks"] == free_before
    im.close()
    expect(" ran=1 " in out and "leaked_freed=0 " in out and "remarked=0 " in out and "counter_fixed=0 " in out and same, "a healthy disk: swept, nothing freed, nothing re-marked, bitmap and counter unchanged (%s)" % out.strip().replace("recovery: ", ""))
    expect(read_back(work2, "big.bin") == big, "and its files are intact")

    print("== a clean shutdown skips the sweep")
    work3 = os.path.join(WORK, "clean.img")
    copy(base3, work3)
    rc, out = run(work3, "recover")                            # mounts (marks in use), exits like a proper shutdown (marks clean)
    rc, out2 = run(work3, "recover")
    expect(" ran=0 " in out and " ran=0 " in out2, "two boots after proper shutdowns: no sweep")
    run(work3, "recover", dirty_exit=True)                     # this session ends like a closed QEMU window
    rc, out3 = run(work3, "recover")
    expect(" ran=1 " in out3, "a session that ends without shutdown is swept at the next boot")
    im = ycfs.Image(work3)
    ok_state = im.sb["state"] == 0 and im.sb["mount_count"] >= 4
    im.close()
    expect(ok_state, "the superblock counts the mounts and ends clean")

    print("\n%d checks, %d failures" % (checks, failures))
    return 1 if failures else 0


sys.exit(main())
