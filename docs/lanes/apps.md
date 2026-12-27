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
