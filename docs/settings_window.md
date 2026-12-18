# The Settings window (v37, v38)

Opens at 760 x 520 (content area), minimum 640 x 420, resizable like the other windows.

## Layout

* **Left:** a search box and the page list (Personalization, Display, Sound, Network, Date & time, Language,
  Users & accounts, Storage, Files, Updates, Info). The coloured square is a placeholder icon (the page's initial).
* **Right:** a header (page title and one-line description) and the body: a column of cards, scrollable with the
  wheel, the scrollbar track or by dragging the thumb. Scroll positions start at the top whenever a page is opened.
* **Search:** type anywhere in the window (or Ctrl+F). Every word you type must match; a word matches an item's title,
  its keywords or its page name; titles rank first. The body then lists the matching settings; Enter, or a click, opens
  the page. Esc (or the x in the box) clears the search. With no search active, Up / Down switch pages.

## Pages

| Page | What it has now |
|---|---|
| Personalization | accent colour; wallpaper (preview, name, **Choose picture...** [temporary: opens the File Manager, see below], **Use default**); fonts (note) |
| Display | resolution and interface scale (read-only: set by GRUB) |
| Sound | note (not implemented) |
| Network | Wi-Fi, Bluetooth, Ethernet (LAN), VPN: each shows "Cannot find ... hardware" |
| Date & time | current local time, 24/12-hour, seconds; **time zone** picker (v42: - / + through the 38 real UTC offsets, example places shown, saved as `tz_offset_min` in yos.conf); manual time and automatic time are stubs |
| Language | system language, keyboard layout, input languages: read-only (English / US) |
| Users & accounts | signed-in user; **Account setup...** (asks for the root password first, as before) |
| Storage | disk usage bar for /ycfs (v41): "used of total", percentage, free space, number of files and folders; amber from 90%, red from 97%; asks the kernel on every draw (SYS_FSSTAT, syscall 64); "not available" if the call fails |
| Files | decimal / binary file sizes (also `units`); saved as `units=dec\|bin` in `yos.conf` |
| Updates | version and build; the two buttons say that no update server exists yet |
| Info | system, version, build, display, memory; processor model and vendor and the hypervisor, from CPUID |

**Choose picture...** is a stop-gap: it opens the File Manager and says to right-click a picture and choose *Set as
wallpaper*. A proper chooser (the Open dialog with an image filter, any file on the disk) is the next step.

The Ethernet card says "Cannot find LAN hardware" as asked, plus a line that the kernel has a network driver but no
settings interface exists yet (the boot log shows the RTL8139 working, so the plain error alone would be untrue).

## How it is built

* `user/src/setview.h` (tests/host/setview_test.c): pure layout, page list, search, hit-testing, scrolling and keys. The
  search box is a `LineEdit`, so it has a caret, selection, copy / paste and the clipboard history.
* `desktop.c`: each page is ONE function that runs in three modes (measure / draw / click), so the drawn control and the
  clickable area are the same code. Pages are measured every frame for the scrollbar.
* A **clip rectangle** (`clip_set` / `clip_reset`) in `px()` / `px_alpha()`: the body is drawn clipped, so scrolled
  content never covers the header, the sidebar or the desktop. Any code can use it; always call `clip_reset()` after.
* Tests through the real `desktop.c`: tests/host/settings_ui_test.c draws all 11 pages, checks that nothing lands
  outside the window, that scrolling does not change a pixel of the header or sidebar, that the drawn controls are the
  clickable ones, and drives search, keys, wheel and thumb drag.

## v38 fixes (from the first real run)

* **Maximize / restore:** restore used to jump to a fixed 560 x 420, below the minimum size of Settings (640 x 448) and of
  the File Manager (600 x 388): the content was laid out for the minimum but the frame was smaller, so the header stuck out.
  Now a window remembers its geometry when maximized and restore goes back to exactly that (never below the window's own
  minimum, always fully on screen); a window below its minimum is lifted to it whenever it is drawn; moving or resizing a
  maximized window ends the maximized state. (`wm_toggle_max`, tests/host/settings_ui_test.c)
* **Accent colour:** it used to reach only the text cursor, a few menus and terminal windows. Now `ACCENT` is the system
  accent (`cfg_accent`), every window takes it (frame, title line, taskbar pill, focus ring) including windows opened later,
  and choosing a colour updates all open windows. App icons keep their own fixed colours.
* **Layout at narrow widths:** the wallpaper buttons now sit under the preview, the units buttons shrink to fit, card
  descriptions that do not fit end in "...", and a test scans every page at 640, 760 and 1100 px, at the top and the end,
  for anything crossing into the right margin.
* **Wheel:** `wheel_dispatch()` (testable) replaces the inline block in `main()`. The first 40 wheel reports are logged as
  `[wheel] -1 at 812,430 window id 13 scroll 0 -> 48`, or `no window under the pointer`, so a wheel that does nothing can
  be diagnosed from the serial line. Note: a page that fits the window has nothing to scroll (Files is short).
