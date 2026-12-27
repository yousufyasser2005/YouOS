# YCFS crash safety (v31)

## What can go wrong
A power cut, a hang that makes you close the QEMU window, or a kernel crash can stop the machine between two disk
writes of one operation. YCFS is journaled, but the journal only promises that a *committed* transaction is finished;
it does not make every operation atomic:

* **Allocation** reserves blocks in the bitmap *before* the data and the inode are written. A cut in between leaves
  blocks marked used that no file owns (a *leak*): 257 blocks for a 1 MiB write.
* **Delete** frees the inode inside the journal but the data blocks afterwards, outside it (a big file has more blocks
  than the journal can log). A cut in between leaks the whole file; a cut earlier can leave an *orphan*: the
  directory entry gone, the inode and its blocks still there.
* **Rename** adds the new name before it removes the old one; a cut between leaves two names for one file.
* **Counters** (free blocks, free inodes, a file's block count) can lag behind.

None of these can give one block to two files or damage committed data; they only waste or confuse bookkeeping.

## What v31 does about it
The superblock carries `state` (0 = clean, 1 = mounted), `mount_count` and `recovered_blocks`.

* Mount sets `state = MOUNTED`. `shutdown` and `reboot` (the syscalls and the kernel console) end with
  `ycfs_shutdown_prepare()`: flush, `state = CLEAN`, and the storage lock is kept so nothing writes afterwards.
* If mount finds `state != CLEAN`, the previous session did not shut down: `ycfs_recover()` runs before anything else
  uses the disk (after the journal replay). Steps, in the order `tools/ycfs.py fsck --repair` uses:
  1. walk every directory from the root (which inodes does a name lead to);
  2. inode bitmap: named but marked free -> marked used; marked used but not a real inode -> freed;
  3. blocks: rebuild the owned set from every in-use inode's pointers (direct, indirect, double indirect, the pointer
     blocks), window by window (`REC_WIN` blocks, fixed memory), compare with the bitmap: leaks freed, owned-but-free
     marked used, each file's block count and the free-block counter corrected;
  4. orphans (a real inode nobody names) linked into `/lost+found` as `#<inode>`; only the top of an orphaned tree;
     a second name for something already named (a rename cut short) is removed, the file untouched;
  5. free-inode counter recomputed.
  It never frees a block a file owns. A clean boot skips all of this (2 disk reads); the sweep costs a few hundred.
* When the sweep ran, the boot screen says so and prints what it did ("freed N leaked block(s), moved N file(s) to
  /lost+found, ..."); the syslog gets the same `YCFS` line (`syslog ycfs` in the terminal). After login the desktop
  shows an "Unclean shutdown" notification, also when the sweep found nothing to repair.
* `tools/ycfs.py` preserves the new fields, `info` shows them, `fsck --repair` leaves the disk marked clean.

## The system log across restarts (v53)
* The newest 8 KB of log lines are kept in `/ycfs/syslog.log` (root, 0644). Each boot adds `=== boot <date> UTC ===`.
* `syslog_write` only changes RAM, because it also runs in interrupts. The file is written from the desktop's
  per-frame `SYS_TICKS` (at most every 2 s, skipped while another operation holds the disk), at mount, and at
  shutdown / reboot.
* The file is always 8192 bytes, so rewriting it allocates nothing.
* Lines not yet written are lost if the machine stops: up to about 2 s normally, more if the desktop itself is hung
  or a long disk operation was running. A kernel panic line is not saved here (`crashlog` has the panic record).

## Atomic operations (v58)
Create, new folder, rename, delete, permissions and owner are all-or-nothing: see `docs/atomic_metadata.md`. Older
text in this file that describes leftovers after a cut during those operations applies to v57 and before.
Since S4 the same holds for saving and writing file contents (copy on write); the limits are listed there.

## Limits
* A file whose extension was cut short can keep blocks beyond its size (at most one chunk, 1 MiB); they belong to the
  file and are freed when it is deleted or truncated.
* A deleted file whose delete was cut short reappears as `/lost+found/#<n>` instead of vanishing.
* If the machine does not actually power off or reset after `shutdown`/`reboot` (no ACPI on real hardware yet), the
  storage lock stays held and further disk writes wait forever; by design, the disk already says "clean".
* Directory trees with more than 4096 folders pending at once, or more than 2^20 inodes, skip steps 1, 2 and 4 (the
  block sweep still runs).

## How it is tested (tests/host/crash_recovery_test.py)
The real `ycfs.c` runs in a harness on a disk image; `CRASH_AFTER_WRITES=N` ends the process just before the Nth disk
write. For each operation the test cuts the power at **every** N, boots, and requires: `fsck` finds nothing, an
untouched file is intact, and a second boot finds the disk clean. Operations: 1 MiB write, 5 MiB write (double
indirect), delete, the transfer window's chunked copy, folder/rename/delete chains, overwrite of a big file. It also
damages disks on purpose (leaks, wrongly freed blocks and inodes, wrong counters, an orphaned folder, files in far
windows and on a window boundary) and runs everything again with tiny windows.
