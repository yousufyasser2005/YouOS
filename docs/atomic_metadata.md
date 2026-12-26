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
* A delete too large for one transaction (only possible on volumes far larger than 1 GB) is committed in parts.
* `tools/ycfs.py` writes to an image are not journaled (QEMU closed).
