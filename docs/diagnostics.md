# Reading the serial log (what the kernel and the desktop tell you)

Run QEMU with `-serial stdio` and keep the terminal open: this is where problems explain themselves.

## `[hang]` -- the freeze detective (v34)
The desktop calls SYS_TICKS once per frame. If it does not for 2 s, the kernel writes ONE report (nothing appears on the
screen; it is serial-only) and then a one-line reminder every 10 s while it lasts, and a line when the desktop runs again:

    [hang] ===== the desktop has made no progress for 2.1 s =====
    [hang] desktop = pid 5, BLOCKED, on the STORAGE LOCK
    [hang] storage lock: held by pid 9 (copyd, RUNNING), depth 1, 2 waiting
    [hang] open files 12/64, free pages 61000
    [hang]   pid 1  kernel      SLEEPING cpu 5000  wakes at 100
    [hang]   pid 5  desktop     BLOCKED  cpu 3000  waits on STORAGE LOCK
    [hang]   pid 9  copyd       RUNNING  cpu 90000
    [hang] verdict: the desktop is queued behind the STORAGE LOCK, held by pid 9 (copyd, RUNNING); the owner is busy ...

The verdict names the situation:
* **busy loop inside the desktop** -- the desktop is RUNNING but never finishes a frame (a bug in the desktop's own code).
* **starved** -- READY but not scheduled; it names who is running instead.
* **queued behind the STORAGE LOCK, the owner is busy with the disk** -- slow, not stuck (a big transfer).
* **DEADLOCK** -- the lock's owner is itself waiting for that same lock.
* **owner is not running while holding the lock** -- waiting for something else with the lock held: a slow disk, or a
  possible deadlock if the report repeats (the reminders show whether the owner changes).
* **lost wake-up** -- waiting on a lock nobody holds, a timed sleep whose time has passed, or a child that is gone.
A long operation inside the desktop (decoding a big picture) also triggers a report; the verdict says "busy loop".
If the machine hangs so hard that even the timer stops, no report can be printed: the last line before silence then
tells where it stopped (the `[slow]` lines and the `[media]` lines below).

## `[media]` -- opening pictures, sounds, videos (v34)
    [media] pic.png: opened in 50 ms
    [media] bad.png: FAILED (IMG: decode error ...) after 20 ms
Every attempt is timed, and a failure also shows a notification with the reason (it used to be silent when the
terminal window was closed). A slow open during a transfer shows up here as a big number.

## `[slow] syscall N took ...` (older)
A system call that touched the disk for a long time, with the disk activity during it. Common numbers: 20 = mkdir,
21 = unlink (about 0.13 s each: every delete is journaled and flushed), 62 = the File Manager's folder listing (waits for
a transfer chunk, up to 0.1-0.2 s), 6 = open, 8 = read.

## Boot lines
* `PMM initialized` then `reserved up to N KB (kernel image ends at N KB, boot info at A-B KB)`: the memory layout.
  If `kernel image ends` approaches `boot info`, memory is getting tight (the reservation grows by itself).
* `YCFS: unclean shutdown detected, disk repaired` and the line under it: what the boot-time repair did.

## Terminal commands
`syslog [word]` (the real last 24 lines, or only lines containing `word`), `units [dec|bin]` (file sizes in KB = 1000 or
KiB = 1024; remembered), `fsseq`, `lsl [path]`, `lib <name> [search]`. Settings -> Storage shows the disk usage bar (`docs/storage_stats.md`).
