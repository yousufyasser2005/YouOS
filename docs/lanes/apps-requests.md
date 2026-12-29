# What the Apps lane needs from the System lane (newest first)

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
