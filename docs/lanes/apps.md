# Apps lane: status (newest first)

## A4: wave 0 done on the apps side
* In `user/src/media/`: ZIP, GIF (animated), all PNG formats, progressive JPEG, lossless WebP. Not yet used
  by the desktop. Lossy and animated WebP are not supported.
* Their tests now run in the `apps` group (`tests/host/run.d/apps-50-media.sh`), as S1 asked.
* Fixed: `jpeg_decoder.h` read outside its tables on a damaged file.
