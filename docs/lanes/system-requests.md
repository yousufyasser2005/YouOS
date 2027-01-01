# What the System lane needs from the Apps lane

## Wallpaper decoders: your two checks first (S18)
`wall_load()` calling `wall_decode_any()` is written and works, but two checks in `tests/host/wall_cfg_test.c` expect
the old behaviour: "a fully transparent pixel still shows its colour" and "a PNG one pixel wider than the cap" is
refused. Please make both accept either behaviour (`#ifdef HAVE_WALL_DECODE_ANY`, which I will define in
`desktop.c`). Then I swap the call in. Also: the refusal text "not a BMP, PNG or JPEG picture" is checked there.

* **Bug, please fix first: File Manager cannot open anything by double-click while a copy runs.**
  `apps/files.h`, `fm_fill()` ends with `fm_last_fi=-1;fm_last_tick=0;`. During a copy the disk keeps changing, so
  `fm_index_frame()` calls `fm_fill(1)` about every 0.3 s, and the second click of a double-click is taken for a
  first one. Found by reading the code; the user reports it (folders and files do not open until the copy ends).
  Suggestion: when `keep_view` is set, keep the first click, matched by the entry's key (`fm_entry_key`), not by
  its index, because the reload may reorder the list. A host test: click, change `sys_fsseq`, run a frame, click.
  Check the chooser and the Open/Save dialogs for the same reset.
