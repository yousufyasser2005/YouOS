# Folder sizes (v48)

A folder has no size of its own; its size is the sum of everything inside it. The File Manager used to show `dir` in the Size
column and nothing in the side panel or in Properties. Now:

* **Side panel**: selecting a folder shows a **Size** row: `Calculating...` with `N items so far` while it is measured, then the
  total (`915.4 MB`, in the units you chose in Settings -> Files) with `220 files, 12 folders` under it.
* **Properties** (right-click -> Properties) has a **Size:** block under the permissions box: for a *file* its size and the exact
  byte count, for a *folder* the same as the side panel. The dialog is 222 px high now (`FM_PROP_DLG_H`).
* The **Size column keeps `dir`** (a total per row would mean walking every folder of the list).
* `> 915.4 MB` means "at least": a folder nested deeper than 24 levels, an unreadable subfolder, or more than 4,000,000 entries
  was not (fully) counted. `unavailable` / `cannot read this folder`: the listing call failed (also for anything not on `/ycfs`).

## How it works (`user/src/foldersize.h`, pure code)
An incremental walk like the delete job: an explicit stack of frames, one 32-entry listing page per depth, `SYS_READDIR3`
for the listing (64-bit sizes). `fsz_run(z, 2, now)` does at most **2 listing calls per frame**; looking at the entries of a page
already read and leaving a finished folder are free, so a small folder is finished in its first update. A listing page shorter
than 32 entries is the last one, so a folder of 75 entries costs 3 calls (no empty "end" call).

The desktop (`fm_fsz_show` / `fm_fsz_update`): drawing the panel or Properties *records a request* (`g_fsz_want`) and shows what
is known; once per frame (right after `fld_drag_frame`) `fm_fsz_update` starts the walk for the requested folder, advances it,
and drops it when nobody asked for 30 ticks (panel closed, window hidden). A finished result is kept; it is measured again only
when the disk changed (`SYS_FSSEQ`) and at least 100 ticks after the last result (a copy running into the folder changes the
disk all the time). A walk in progress is never restarted for the same folder; another folder replaces it. One walk at a time:
with two File Manager windows showing different folders, the one drawn last (the front one) gets the number and the other
shows `...`.

## Tests
`foldersize_test.c` (48 checks, a fake tree), `foldersize_ycfs_test.py` (the walk on a real YCFS image == the Python reader's totals),
`fsize_ui_test.c` (30 checks in the real desktop.c, incl. pixels), two wiring checks, 26 mutants (25 killed, 1 equivalent).
