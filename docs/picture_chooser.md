# The picture chooser (v39)

**Settings -> Personalization -> Choose picture...** opens a *chooser*: an ordinary File Manager window in a restricted
mode. Nothing here is a second file browser, so folders, breadcrumbs, back/forward, sorting, libraries and search all work
as usual.

## What is different from a normal File Manager window
* **Footer** (48 px, `chooser.h`): "Selected: name" (or a hint), a **Select** button (greyed until a picture is selected)
  and **Cancel**. The file area above it is exactly 48 px shorter.
* **Filter**: folders are always listed, files only when their last extension is `bmp`, `png`, `jpg` or `jpeg`
  (any case). The filter is applied right after loading, in the folder listing *and* in library / search results, so
  sorting, scrolling and the status line only ever see what is visible.
* **Only choosing**: no right-click menu; Delete, Ctrl+C and Ctrl+X do nothing; Ctrl+V does nothing.
* **Select / Enter / double-click on a picture** calls `wall_set(path)` (the same code as the old right-click entry
  and the `wallpaper` command). The window closes only when it worked; a refused picture (too big, progressive JPEG,
  ...) leaves the chooser open and shows the reason as a notification, so another can be tried.
* **Esc** closes the chooser (if a search is active the first Esc only clears it). **Enter** on a folder opens it.
* It **opens in the folder of the current wallpaper** (or the disk). Asking again brings the open chooser forward.
* Minimum size 600 x 422: the whole sidebar (down to "Recent"), the status line and the footer must fit.

## Code
* `user/src/chooser.h` - pure view model: `ch_layout`, `ch_hit`, `ch_keep`, `ch_can_pick`, `ch_label`, `ch_key`,
  `ch_dblclick`, `ch_start_dir`, `ch_is_image_name`. Test: `tests/host/chooser_test.c`.
* `desktop.c` - `FMState.chooser` (filter id, 0 = normal), `open_files_ex`, `open_picture_chooser`, `fm_filter_chooser`,
  `fm_chooser_footer`, `fm_chooser_can_pick`, `fm_chooser_pick`, `fm_activate`. Test: `tests/host/chooser_ui_test.c`
  (the real desktop.c on a fake disk; `FM_DUMP_DIR=/tmp/dump` writes PPM pictures).

## Reuse
Notepad's Open / Save can later use the same window: add a filter id (e.g. `CH_F_TEXT`) to `ch_name_ok`, a purpose
for what Select does, and (for Save) a name field in the footer.
