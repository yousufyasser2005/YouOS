# Disk usage: SYS_FSSTAT (syscall 64, v41)

`sys_fsstat(FsStat* out)` fills 64 bytes (`include/kernel/fsstat.h`, the same header in the kernel and in user programs):
`block_size`, `total_blocks` (the whole file system, metadata included: the number `tools/ycfs.py info` calls *size*),
`free_blocks`, `total_inodes`, `free_inodes`, `data_start` (blocks before the data area), two reserved zeros.
Returns 0, or -1 when `out` is NULL (an older kernel answers -1 for the unknown number too).

* **No lock, no disk access**: it only reads the superblock counters, so it is safe to call on every frame and never waits
  behind a long write or copy.
* **Blocks a running write has set aside** (the allocation pool) but not used yet are counted as free
  (`ycfs_get_stats`, `pool_acct` in `kernel/fs/ycfs.c`), so the number goes down smoothly while a big file is written
  instead of dropping by the whole pool at once. The kernel is not preemptible and there is no wait between the two stores
  that claim the pool, so a reader never sees a half-updated state.
* Helpers (pure, host-tested in `tests/host/fsstat_test.c`): `fss_valid`, `fss_total_bytes / free / used`, `fss_items`
  (used inodes minus slot 0 and the root folder), `fss_used_permille` (tenths of a percent; never 0 while anything is used),
  `fss_bar_px` (never empty while anything is used, never full while anything is free), `fss_level`, `fss_fmt_percent`.
* Tests: the real `ycfs.c` in the kernel harness (`ycfs_kernel_harness fsstat`: creates, writes, deletes, and watches the
  numbers *during* a 3 MiB write) and a cross-check against what `tools/ycfs.py info` reads from the same disk image;
  `tests/host/storage_ui_test.c` drives the real Settings page.
