# Batched deletes (v47)

**Problem.** Deleting one file costs 12 separate, synchronous disk writes (measured on the real `ycfs.c`): the directory
block, the directory's inode, the inode bitmap and the superblock - each logged in the journal and then written - then the
commit record, the journal wipe, and finally the block bitmap and the superblock again for the freed data blocks. Every
write is its own disk command (~11 ms in QEMU), hence ~0.13 s per file and 4 s for a folder of 32 files.

**Fix.** `ycfs_unlink_many(paths, n)` (up to 32 paths, files or empty folders) does the same two phases for all of them at once:

1. *Names and inodes* - for every path: the same checks as `ycfs_unlink`, clear the directory entry, free the inode. The
   writes of this phase are collected in a small overlay (the **write batch**, 24 blocks) instead of going to the disk;
   reads see the overlay first (`read_block`, and the bulk read in `ycfs_read_impl` via `batch_patch`), so every step behaves
   as if its writes had happened. Then every distinct block is written **once**, as ONE journaled transaction.
2. *Data blocks* - free every file's blocks; again collected and written once (plain writes, not journaled, exactly like the
   single delete: a crash here can only leak blocks, which the boot recovery frees).

32 files in one folder cost 12 writes - what a single delete costs. If the overlay fills up (files spread over many folders)
it is written out early and the batch goes on; the flush order is the order blocks were first changed, as in the one-by-one code.

**Guarantees (all tested on the real `ycfs.c`):**
* the disk after a batch is **byte for byte** the disk after deleting the same files one by one (`tests/host/unlink_many_test.py`);
* a power cut before each of the disk writes of a batch recovers to a clean fsck, with files either whole or gone
  (`crash_recovery_test.py`: 12 files incl. 5 MiB / 300 KB ones, and 30 files in 30 folders);
* the call removes a *prefix* of the list: it stops at the first path that `ycfs_unlink` would refuse (missing, no permission,
  non-empty folder, the same path twice) and touches nothing after it; the return value says how many were removed.

**Syscall 65, `SYS_UNLINKV(packed, len, count)`** (`include/kernel/unlinkv.h`): `count` NUL-terminated paths packed back to back
in `len` bytes (at most 32 paths / 8192 bytes); returns the number removed from the start, or -1 for bad arguments.
`/ycfs` runs go to `ycfs_unlink_many`; any other path is deleted alone with the old call. User library: `sys_unlink_many`.

**File Manager.** The delete job (`ftj_del_step` in `fs_tree.h`) gathers the run of consecutive files of the current listing
(up to 32) and sends them in one call. Folders, a run of one file, and everything after a refusal or a failure go through
`sys_unlink`, which reports exactly what failed; a kernel without the call answers -1 and everything is deleted one by one.
Progress counts every file exactly.

**Not changed.** Moving to the (non-existent) Trash, multi-select and the terminal's `rm` are separate topics; the old
`ycfs_unlink` path is unchanged (it is now built from the same helpers `unlink_check` / `unlink_free_blocks`).

Tests: `unlink_many_test.py` (24 checks), `unlinkv_test.c` (13), the batch scenarios of `crash_recovery_test.py`,
`fs_tree_test` + suite section "batched deletes" (call counts, refused file, no-batch kernel, progress), wiring checks
(`BATCH_MAX <= YCFS_MAX_STAGE`, syscall table position and numbers).
