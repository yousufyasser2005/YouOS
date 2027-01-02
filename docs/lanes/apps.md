# Apps lane: status (newest first)

## A24: wallpaper checks ready for S18's swap
* `wall_cfg_test.c` accepts the old loader and `wall_decode_any` (`HAVE_WALL_DECODE_ANY`); passed both ways here.
  **System: you can swap the call in.** Then Apps adds `.gif` / `.webp` to the chooser.
* Double-click during a copy (your request): fixed in A7, he confirms it is gone.

## A23: FFmpeg builds against the YouOS C library
* `user/src/media/ffmpeg/build.sh <ffmpeg-source>` (FFmpeg is not in the repo) gives `videoprobe`; linked on his
  machine with x86_64-elf-gcc. Waiting to load it from the disk: see `apps-requests.md`.

## A22: rename box fits the name; the view is remembered
* The box sits on the name and is only as wide as it (40 to 304 px).
* List / grid is saved as `fm_view` in `yos.conf`. Choosers do not change it.
* His A21 `[thumb]` lines: decoding 0 to 350 ms each, 50 to 110 ms apart; one unexplained 2000 ms gap.

## A21: rename in place; thumbnail timing
* Rename edits the name on the item (dialog 2, same checks). Enter keeps, Esc cancels, a click elsewhere keeps it
  (drops it if refused); scrolling the item away cancels. New Folder is still a dialog.
* One `[thumb]` line per thumbnail in the serial log (decode ms, size, wait since the last), to find why they take
  about 2 s on his machine.

## A20: new image formats in thumbnails
* Grid thumbnails use the viewer's decoders (progressive JPEG, any PNG, GIF first frame, lossless WebP); files up to
  6 MiB as before. Wallpaper and chooser wait for the request in `apps-requests.md`.

## A19: free-space check before a copy
* Paste of a copy is refused with a message if it will not fit (whole blocks per file, plus a small margin). Moves are
  not checked. ZIP extraction is not covered.
* `system-requests.md`, double-click during a copy: already fixed in A7 (`fm_fill`), test in `fm_render_test.c`;
  the user confirms it is gone.

## A18: Notepad find / replace / go to line; media player keys
* Ctrl+F, Ctrl+H, Ctrl+G (`npfind.h`). Enter / Shift+Enter next / previous, `Aa` match case (A-Z only), Replace
  All is one Undo step. No toolbar button or menu entry yet (the right-click menu is in `desktop.c`).
* `media_key()` written (S13): Space; Left / Right 5 s; Up / Down volume.

## A16: Trash
* **Delete** moves to `/ycfs/.trash` (a rename; hidden from the File Manager, libraries and Notepad's dialog).
  **Shift+Delete** and Delete inside Trash are permanent. Restore, Empty Trash (right-click).
* At most 15% of the disk; an item or selection that does not fit is refused with a dialog.
* Auto-delete is off by default; days (1 to 3650) are in **Trash settings**.
* A17: the sidebar row shows the item count and a fill bar (orange from 75%, red from 90%); right-click it for Empty
  Trash / Trash settings. Items in Trash offer only Restore / Delete. The view has an Empty Trash button.
* One Trash for all accounts. The terminal's `rm` does not use it.
* During a transfer an open folder is re-read every 2 s, not 0.3 s: his log had many `[slow] syscall 62` (readdir3)
  lines in a long copy. Likely cause of the stutter, not measured.

## A15: selection button and disk space in the File Manager
* **+ / -** on the corner of the item under the pointer (list and grid): the same as Ctrl+click. Not in choosers.
* The status bar shows free and total disk space with a bar (yellow at 90% full, red at 97%). Next: Trash (A16).

## A14: video plan (docs only)
FFmpeg for decoding, all formats enabled (non-commercial; see `docs/licenses/before-commercial.md`). Waiting on
the C library request. Then: sound first, then pictures synced to it.

## A13: video sound at the right speed
* `.ymjp` sound is converted to 48 kHz stereo and streamed with `audio_write`. Pause / Replay now work for clips
  with sound. Next for video: MP4 (M4A with AAC, then H.264).

## A12: seeking and volume in the media player
* Click or drag the position bar (WAV and FLAC land on the exact time; MP3 is estimated, so a variable bit rate
  can be some seconds off). A far jump loads the file a piece per frame. A paused song stays paused.
* A volume bar (`audio_volume`, for all sound, not saved over a restart). Mouse only: see `apps-requests.md`.

## A4: wave 0 done on the apps side
* In `user/src/media/`: ZIP, GIF (animated), all PNG formats, progressive JPEG, lossless WebP. Not yet used
  by the desktop. Lossy and animated WebP are not supported.
* Their tests now run in the `apps` group (`tests/host/run.d/apps-50-media.sh`), as S1 asked.
* Fixed: `jpeg_decoder.h` read outside its tables on a damaged file.

## A5: ZIP "Extract here" in the File Manager
* Right-click a `.zip`: it unpacks into a new folder beside it, as a third transfer job kind (`FTK_UNZIP`),
  in `copyd` with progress and Cancel. A refused or failed archive leaves nothing behind.
* Streaming inflate, so file size is not limited by memory. Not yet: creating ZIPs, browsing inside one.
* S2 seen: MP3 and FLAC are unblocked on this side.

## A6: the image viewer opens large pictures
* Up to 4096x3072 and 16 MiB (was 1024x768 and 2 MiB). Fitted to the window;
  progressive JPEG and every PNG format now open.
* First use of `malloc` in the desktop (S3); the viewer's 9 MiB of static buffers is gone.
* Fixed: a damaged Huffman table made `jpeg_decoder.h` shift by a negative amount.

## A7: double-click works while a copy runs (the request after S5)
* `fm_fill(1)` now keeps the first click across a reload, matched by `fm_entry_key`. Covers folders, libraries,
  search results and the picture chooser. Notepad's dialogs do not reload this way. Request can be closed.

## A9: FLAC and MP3 decoders (not connected to sound yet)
* `media/flac.h` (own, integer) and `media/mp3.h` + `mp3_fp.c` (minimp3, CC0, `docs/licenses/minimp3.txt`),
  both streamed. Waiting for streaming audio (`apps-requests.md`) to be heard.
* `mp3_fp.o` is now in the desktop; `mp3_next` needs about 17 KB of stack. Rate conversion to 48 kHz is still to do.

## A10: GIF and lossless WebP in the image viewer
* Both open from the File Manager; animated GIFs play (driven by `wav_poll`, so no `desktop.c` change) and
  stop when the window closes. Lossy and animated WebP are reported as unsupported.
* Wallpaper, the picture chooser and thumbnails still know only BMP / PNG / JPEG.

## A11: the media player plays WAV, FLAC and MP3 (uses S7)
* Any length up to 64 MiB, converted to 48 kHz stereo, fed to `audio_write` from `wav_poll`; Play / Pause,
  position bar, Replay. No seeking yet. The video player's sound still goes through `sys_play_stream`.
* The desktop test builds now link `mp3_fp.c` (`apps-40-desktop.sh`). S7 seen; the request is answered.
