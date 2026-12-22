# Thumbnails and folder sizes in the list (v49)

**Thumbnails** (`user/src/thumbs.h`): in grid view, BMP / PNG / JPEG files show a small copy of the picture. Drawing
queues the visible ones; `fm_thumb_update()` decodes at most one per frame with the wallpaper loader (`wall_load`), so
its limits apply: 1920x1080 pixels, PNG/JPEG up to 6 MiB, BMP 24-bit, no progressive JPEG. Anything else keeps its icon.
Cache: 144 entries of 96x60, keyed by path, size and time; kept in memory only. Transparency is ignored.

**Size column** (`user/src/dircache.h`): folder rows show their total (`...` until measured, `-` if unreadable, `>` for a
lower bound). One walker (`foldersize.h`) serves the list, the side panel and Properties; the selected folder goes first.
A number stays on screen while it is re-measured after a disk change. Sorting by size does not order folders by total.
