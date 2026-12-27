# Atomic metadata

Plan (approved): 1 names and permissions, 2 write / append / truncate, 3 saving over a file.

## The journal (v58)
Changed blocks are held in memory (at most 64), then: descriptor + block contents to the journal, flush; one commit
record with a checksum, flush (the operation happens here); blocks to their places, flush; descriptor zeroed. At mount a
matching commit record means "apply"; anything else is ignored. The disk layout is unchanged; the record format is new.
A journal left by v57 or older is dropped (that format wrote in place before committing).

If a committed change cannot be written into place (three tries), the file system takes no more writes until a
restart, which applies it.

## Stage 1 (v58)
Create, mkdir, rename / move, delete (one or many), chmod, chown: after a power cut, the old state or the new one.
An operation that fails (disk full, write error) leaves nothing behind.

## Stages 2 and 3 (S4): file contents
A save, a write, an append and the first chunk of a copy over a file leave, after a power cut, the old contents or the
new ones. A save that fails (disk full, write error) changes nothing.

* **Copy on write.** File data is never journaled. It goes to blocks that are free on disk; an overwritten block gets
  a new block, and the old one is freed by the same commit that switches the pointer. The disk layout is unchanged.
* **One transaction** per `ycfs_savefile` / `ycfs_save_system` (create, contents and length together), per chunk of
  `ycfs_write_chunk`, and per `ycfs_write` (longer than 16 MB: per 16 MB piece).

## Not atomic
* A file copied in chunks is atomic per chunk: a cut leaves the chunks written so far. Replacing a file this way
  loses the old one at the first chunk. A copy that must be all or nothing has to write under another name and rename.
* **A full disk**, or one without room for the new copies, overwrites in place as before, so that saving still works.
  The same for more than 64 MB of overwritten data in one save.
* A delete too large for one transaction is committed in parts. The volume has one bitmap block per 128 MB (32 on a
  4 GB disk), so a single file cannot need that before about 7 GB; a list of files is split between files.
* `tools/ycfs.py` writes to an image are not journaled (QEMU closed).

## The DMA self test's scratch area (v59)
The ATA driver proves DMA on 256 sectors it may overwrite. It used to look for blank sectors near the end of the disk;
a disk filled once (deleting does not blank) had none, so DMA stayed off and every disk write was slow. It is now started
after the mount and lent part of the idle journal (`ycfs_dma_scratch_lba`).
