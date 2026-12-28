# Apps lane: status (newest first)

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
