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

## Not yet atomic
* Writing, appending, truncating (stage 2). Creating a file and writing its contents are two steps: a cut between them
  leaves an empty file.
* Saving over a file rewrites it in place: a cut can leave a mix of old and new (stage 3).
* A delete too large for one transaction is committed in parts. The volume has one bitmap block per 128 MB (32 on a
  4 GB disk), so a single file cannot need that before about 7 GB; a list of files is split between files.
* `tools/ycfs.py` writes to an image are not journaled (QEMU closed).

## The DMA self test's scratch area (v59)
The ATA driver proves DMA on 256 sectors it may overwrite. It used to look for blank sectors near the end of the disk;
a disk filled once (deleting does not blank) had none, so DMA stayed off and every disk write was slow. It is now started
after the mount and lent part of the idle journal (`ycfs_dma_scratch_lba`).
