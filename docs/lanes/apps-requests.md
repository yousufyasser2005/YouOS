# What the Apps lane needs from the System lane (newest first)

## FFmpeg links. Needed next: run a program from the disk (blocks the video player)
**Your list, answered.** FFmpeg n7.1 (decoders only) compiles against `libc/include` and links with `libyos.a`,
`libc/youos/crt.o`, `user.ld` and libgcc: `user/src/media/ffmpeg/build.sh`. Only `__sched_cpucount` was missing
(a one-line stub in `probe.c` for now; yours to add if you want it). Checked with a host gcc, not x86_64-elf, and
**not run** on YouOS.

1. **`run` / spawn must load an ELF from `/ycfs`** when the name is not in the initrd, e.g.
   `run /videoprobe /clip.mp4`. The program is 4.6 MB of code and 17 MB of bss: too big for the initrd inside the
   kernel. `videoprobe` decodes up to 300 pictures and prints the speed, which we need before designing the player.
2. **Then, for the player** (please suggest how): a separate process that decodes must hand pictures to a window of
   the desktop (shared memory and a "frame ready" signal, say) and play sound with `audio_write`.

## Rename box: `fm_dlg_field_at()` still knows the old place (not blocking)
Since A21 Rename (`fm_dialog==2`) is edited on the item, and the File Manager opens the field menu there itself.
`fm_dlg_field_at()` in `desktop.c` still answers for the old centred box: please return 0 when `fm_dialog==2`.

## Wallpaper: use the new decoders (not blocking)
In `wall_load()`, keep BMP as it is and replace the PNG / JPEG branch with a call to
`wall_decode_any(wall_file,got,buf,WALL_MAX_W,WALL_MAX_H,&w,&h)` (in `apps/media_playback.h`, included before it).
It takes PNG, JPEG (also progressive), GIF and lossless WebP, shrinks big pictures instead of refusing them, and
needs no RGBA-to-word pass. The magic test must let `GIF` and `RIFF` through. Then `#define HAVE_WALL_DECODE_ANY`
there and tell Apps: the chooser will add `.gif` / `.webp`.

## `user/bin` is tracked by git (not blocking)
Every build leaves ten modified files in his `git status`. Please untrack them and ignore `user/bin/`.

## C library and build rules for FFmpeg (A14; blocks the new video player)
Goal: the Apps lane links FFmpeg's decoders (`libavformat`, `libavcodec`, `libavutil`) for MP4, MKV, WebM, AVI.

**Trial** (host gcc, glibc, FFmpeg n7.1): `--disable-everything --disable-asm --disable-pthreads --disable-autodetect`
plus decoders h264, hevc, vp8, vp9, mpeg4, aac, mp3, opus, vorbis; demuxers mov, matroska, avi. About 4.5 MB of
code and 17 MB of bss. **Not yet compiled against YouOS**, so the list can change.

**Needed**
* The functions below, with headers (not all may be reached at run time). Also `errno`.
* A way to build and link these libraries: floating point and SSE2 allowed, not just `*_fp.c`; a large stack may
  be needed (today 64 KB).
* File reading with 64-bit seek: one of his videos is 3 GB. Please check the YCFS file size limit.

```
abort access acos asin atan atan2 atan2f atanf cbrt cbrtf clock clock_gettime close closedir cos cosh
exp exp2 fabs fclose fcntl64 fdopen floor fputs fread free frexp fstat64 getauxval getenv gettimeofday
gmtime_r hypot iconv iconv_close iconv_open isatty ldexpf localtime_r log log10 log2f lseek64 lstat64
memchr memcmp memcpy memmove memset mkdir mkstemp64 mktime nanosleep open64 opendir posix_memalign pow
powf printf qsort read readdir64 realloc rename rmdir round scalbn sched_getaffinity setvbuf sin sincos
sincosf sinf sinh snprintf stderr strchr strcmp strcspn strftime strlen strncmp strrchr strspn strstr
strtod strtol strtoll strtoul strtoull tan tanh unlink write
```

**Later, not needed for a first version:** threads for decoding on several cores; SIMD assembly (nasm) for speed;
running the player as its own process, so a decoder crash cannot take the desktop down.

## `tools/mkmjpeg.py`: drop the sound length cap (not blocking)
Since A13 the player streams a clip's sound, so `AC97_MAX_SAMPLES` (about 7 s at 16 kHz) is no longer needed. The
file is still read whole into 16 MB.

## ATA note in his boot log (for information)
Seen after A12 on 29 Dec: `[ata] note: live address lookup now gives data=0 prd=0 but the boot self-test verified
data=2162688 prd=2359296; using the verified ones. walk(pml4,pdp,pd,pt)=0,0,0,0`. Reads carried on normally.

## Keys for the media player (not blocking)
`desktop.c` routes the keyboard and gives the player window nothing. Wanted: while `WIN_MEDIAPLAYER` is focused
(and no menu or dialog takes the keys), call an Apps function `media_key(int ch, int shift, int ctrl)` so Space
can pause, Left / Right seek and Up / Down change the volume. Declare it as the other app key handlers are; the
Apps lane writes it.

## Streaming audio (blocks MP3, FLAC and any sound longer than about a second)
Found by reading `kernel/drivers/ac97.c`; not yet tried on the running system.
* `ac97_stream_start()` refuses more than `MAX_WAV_SAMPLES` = 122880 samples (1.3 s of 48 kHz stereo) and copies
  everything at once; nothing can be added later. `play_wav_file()` hands it up to 307200, so longer WAVs
  should fail.
* The sample rate argument is ignored, so 44.1 kHz files should play about 9% fast.

Wanted: one stream of **signed 16-bit, 48000 Hz, stereo**. The Apps lane converts rate and channels itself.
1. `audio_write(samples, count)`: does not block; copies what fits into a ring of at least 1 s (192 KB) and returns
   how many it took (0 = full). The first write starts playback.
2. Gapless while the ring has data (today each 4 KB page is a cold restart). Running empty is silence, and the next
   write carries on.
3. `audio_played()`: samples actually heard since the stream started, never going backwards (position display).
4. `audio_stop()` (drop what is queued), and pause / resume.
5. If cheap: volume, for Settings later.
The stream should stop when its program ends. `sys_play_stream` can stay as it is.
