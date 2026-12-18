# Settings file and wallpaper (v35)

## /ycfs/yos.conf

Plain text, one `key=value` per line. `version=1` is written first, `#end` last. You may edit it by hand (it opens in
Notepad); changes apply at the next start.

    # YouOS settings. ...
    version=1
    accent=58A6FF
    clock24=1
    clock_secs=1
    tz_offset_min=120
    icon0.x=60
    icon0.y=80
    ...
    wallpaper=/ycfs/pictures/lake.jpg
    #end

Rules (implemented and tested in `user/src/cfgstore.h`, `tests/host/cfgstore_test.c`):

* A key this build does not know is **kept** and written back. A missing key means "default". So adding a setting never
  invalidates an existing file, and an older build does not wipe a newer build's settings (a higher `version=` is never
  lowered).
* The reader is tolerant: CRLF, blank lines, `#` comments, spaces around `=`, duplicate keys (the last wins). Lines it
  cannot use are counted, not fatal. Keys are `a-z 0-9 _ .` (max 31), values max 255 characters, 160 keys.
* The boot log says what it found: `[cfg] yos.conf: N keys` plus, when relevant, skipped lines or `NO #end line (cut
  short?)` (a power cut during the write). Such a file is used as far as it goes and is rewritten complete at the next save.
* Saving writes only when something changed (`[cfg] saved yos.conf (N bytes)`).
* **Migration:** if `yos.conf` does not exist but the old binary `yos.cfg` does, its accent, clock, icon positions and
  wallpaper on/off are imported once (`[cfg] migrated yos.cfg to yos.conf`). `yos.cfg` is left untouched.
* **Time zone (v42):** `tz_offset_min` = minutes added to UTC when a time is shown (-720 .. 840; missing, unreadable or out of
  range means UTC). See `docs/time_zones.md`.
* **File-size units (v40):** the key `units=dec|bin` (any letter case; anything else means decimal and is repaired at the next
  save). Changing it in Settings -> Files or with the `units` command saves `yos.conf` (one write, only when it changed).
  If `yos.conf` has no `units` key yet, the old one-byte file `/ycfs/yos.units` is read **once** (log line
  `[cfg] migrated yos.units to yos.conf`) and left untouched; it is never written again, and once the key exists it is ignored.

## Wallpaper

Any BMP, PNG or JPEG on the YCFS disk (anywhere under `/ycfs`), found by its first bytes, not its name. Scaled to fill
the screen ("cover": uniform scale, centred, overflow cropped, bilinear). Transparency in a PNG is ignored.

| Limit | Value |
|---|---|
| Picture size | at most 1920 x 1080 pixels (the largest framebuffer) |
| PNG / JPEG file size | at most 6 MiB (a BMP is read row by row: no file limit) |
| Supported | baseline JPEG (4:2:0, 4:2:2, 4:4:4, grayscale); PNG 8-bit RGB / RGBA, not interlaced; BMP 24-bit, uncompressed, bottom-up |

A refused picture never changes the current wallpaper: decoding happens in the frame back buffer plus a private scratch
area, and only the last step writes the wallpaper. The reason is shown as a notification and in the serial log:

    [wall] /ycfs/lake.jpg: applied in 310 ms (1920x1080)
    [wall] /ycfs/big.png: FAILED (picture is larger than 1920 x 1080 pixels) after 40 ms

How to set one: File Manager, right-click a picture, **Set as wallpaper**; or in the built-in terminal
`wallpaper /ycfs/pictures/lake.jpg` (a name without `/` is relative to `/ycfs`), `wallpaper` (show), `wallpaper none`
(back to the built-in one). Settings has a "Reset wallpaper" button. If the chosen file cannot be loaded at start-up
(missing, damaged) the default is shown with a notification and the **choice is kept**.

Memory: the desktop process grew by about 15.8 MB of BSS (file buffer 6 MiB + decoder scratch 9.4 MB + the settings
store); the kernel allocates and zeroes all of it at spawn. A larger cap would cost more; a 4K picture needs downscaling
while decoding (not implemented).

BMP files are read through a 1 MiB buffer (about 4 read calls for a 2 MB picture); PNG and JPEG are read whole.
Notification text that does not fit one line wraps onto a second line (`textwrap.h`; toast 30 columns, panel card 34).

Decoder changes behind it: `png_decode_ex` / `jpeg_decode_ex` take the size limits from the caller (the old
`png_decode` / `jpeg_decode` keep 1024 x 768 for the viewer and video, so their buffers stay safe). The PNG decoder no
longer keeps two row buffers on the 64 KB user stack; it un-filters in place.
