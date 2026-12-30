/* The media player in the REAL desktop.c (syscalls stubbed, a fake sound card): the position bar, dragging it,
 * the volume bar, and that drawn controls are the clickable ones. Cannot prove how it sounds. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "include/kernel/fsent.h"
#include "include/kernel/fstime.h"

static unsigned char* file; static long flen, fpos; static int largest_read_frame;
static long read_this_frame;
static unsigned queued, played; static int paused, vol = 74, stops;
static short first[4]; static int have_first;
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)d; (void)e;
    if (n == 6) { fpos = 0; return 50; }
    if (n == 53) return (uint64_t)flen;
    if (n == 8) { long k = flen - fpos; if (k > (long)c) k = (long)c; memcpy((void*)b, file + fpos, (size_t)k); fpos += k; read_this_frame += k; return (uint64_t)k; }
    if (n == 69) {
        if (a == 0) { unsigned k = 124000 - (queued - played); if (k > c) k = (unsigned)c; k &= ~1u;
                      if (k && !have_first) { memcpy(first, (void*)b, sizeof first); have_first = 1; }
                      queued += k; return k; }
        if (a == 1) return played;
        if (a == 2) { queued = played = 0; paused = 0; have_first = 0; stops++; return 0; }
        if (a == 3) { paused = (int)b; return 0; }
        if (a == 4) { if ((int64_t)b >= 0) vol = (int)b > 100 ? 100 : (int)b; return (uint64_t)vol; }
    }
    if (n == 15) return 1000;
    return 0;
}
#define main desktop_real_main
#include DESKTOP_SRC
#undef main

static int failures = 0;
#define expect(c, msg) do { if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
static void frame(int mx, int my, int btn) { mouse_x = mx; mouse_y = my; mouse_btn = btn; read_this_frame = 0; wav_poll(); if (read_this_frame > largest_read_frame) largest_read_frame = (int)read_this_frame; }
static void click(int mx, int my) { frame(mx, my, 1); frame(mx, my, 0); }
static void settle(void) { for (int i = 0; i < 100 && ap.seeking; i++) frame(0, 0, 0); }
static void draw(void) { draw_media_audio_content(media_win); }
static u32 px_at(int x, int y) { return buf[y * (int)FB_W + x]; }
static void le(unsigned char* p, unsigned v, int n) { for (int i = 0; i < n; i++) p[i] = (unsigned char)(v >> (8 * i)); }

int main(void) {
    FB_W = 1024; FB_H = 768; cfg_accent = 0x58A6FF;
    /* 100 s of 48 kHz stereo (19 MB); the sample value says which second it is */
    unsigned frames = 48000 * 100; flen = 44 + (long)frames * 4; file = calloc((size_t)flen, 1);
    memcpy(file, "RIFF", 4); le(file + 4, (unsigned)flen - 8, 4); memcpy(file + 8, "WAVEfmt ", 8); le(file + 16, 16, 4);
    le(file + 20, 1, 2); le(file + 22, 2, 2); le(file + 24, 48000, 4); le(file + 28, 192000, 4); le(file + 32, 4, 2); le(file + 34, 16, 2);
    memcpy(file + 36, "data", 4); le(file + 40, frames * 4, 4);
    for (unsigned i = 0; i < frames; i++) { le(file + 44 + i * 4, i / 48000, 2); le(file + 46 + i * 4, i / 48000, 2); }

    play_wav_file("/ycfs/a.wav", "a.wav");
    expect(media_ok && ap.src && ap.src->length_ms == 100000 && media_win >= 0, "a long WAV opens");
    Win* w = &wins[media_win]; focused = media_win;
    int bx = w->x + AP_BAR_X, bw = w->w - 2 * AP_BAR_X, by = w->y + TITLEBAR_H + AP_BAR_Y + AP_BAR_H / 2;
    int vx = w->x + AP_VOL_X, vw = w->w - AP_VOL_X - AP_VOL_RIGHT, vy = w->y + w->h - AP_BTN_UP + AP_BTN_H / 2;
    int btn_x = w->x + AP_BTN_X + 10;

    draw();
    expect(px_at(bx + bw - 3, by) == 0x21262D && px_at(vx + 3, vy) == cfg_accent && px_at(vx + vw - 2, vy) == 0x21262D,
           "the bars are drawn where they are clicked, the volume filled to 74%");

    int stops0 = stops; largest_read_frame = 0;
    frame(bx + bw / 4, by, 1);
    frame(bx + bw / 2, by + 100, 1);                       /* the mouse may leave the bar while dragging */
    draw();
    expect(stops == stops0 && ap.drag == 1 && px_at(bx + bw / 2 - 4, by) == cfg_accent && px_at(bx + bw / 2 + 6, by) == 0x21262D,
           "while dragging the handle follows and the sound is left alone");
    frame(bx + bw / 2, by + 100, 0);
    settle();
    expect(!ap.seeking && ap.base_ms == 50000 && have_first && first[0] == 50 && first[1] == 50, "letting go jumps to that time");
    expect(largest_read_frame <= (int)AP_LOAD_STEP, "a far jump loads the file a piece per frame");
    played = 96000 * 3; expect(ap_time() == 53000, "the position counts from where it jumped");

    click(btn_x, vy);
    expect(ap.paused && paused, "Pause");
    click(bx + bw / 10, by); settle();
    expect(ap.paused && paused && ap.base_ms == 9756 && first[0] == 9 && ap_time() == 9756, "a jump while paused stays paused");
    click(btn_x, vy);
    expect(!ap.paused && !paused, "and Play carries on");

    click(bx + bw - 1, by); settle();
    click(bx + bw + 8, by); settle();                      /* right of the bar: not part of it */
    expect(ap.base_ms > 99000 && ap.base_ms < 100000, "the far end of the bar is the end of the song");
    for (int i = 0; i < 20 && wav_playing; i++) { played = queued; frame(0, 0, 0); }
    expect(!wav_playing && ap_time() == 100000, "which then finishes");
    click(bx + bw / 4, by); settle();
    expect(wav_playing && !ap.paused && ap.base_ms == 25000 && first[0] == 25, "a click on the bar of a finished song plays from there");

    frame(vx + vw / 2, vy, 1);
    expect(vol == 50, "a click on the volume bar sets it");
    frame(vx - 200, vy - 90, 1); expect(vol == 0, "dragging past the left end is silence");
    frame(vx + vw + 200, vy, 1); expect(vol == 100, "past the right end is full");
    frame(vx + vw / 2, vy, 0); frame(vx + vw / 4, vy, 0);
    expect(vol == 100, "and after letting go the pointer changes nothing");

    media_key(' ', 0, 0); expect(ap.paused && paused, "Space pauses a song");
    media_key(' ', 0, 0); expect(!ap.paused, "and Space plays it");
    played = 0; media_key(1004, 0, 0); settle(); expect(ap.base_ms == 30000, "Right jumps 5 seconds on");
    played = 0; media_key(1003, 0, 0); media_key(1003, 0, 0); settle(); expect(ap.base_ms == 20000, "Left twice jumps 10 back");
    media_key(1001, 0, 0); expect(vol == 100, "Up stops at full"); media_key(1002, 0, 0); expect(vol == 95, "Down lowers the volume");
    media_key(' ', 0, 1); expect(!ap.paused, "Ctrl combinations are left alone");

    u32 was = ap.base_ms; int v0 = vol;
    focused = -1; click(bx + bw / 2, by); click(vx + 5, vy); focused = media_win;
    expect(ap.base_ms == was && !ap.seeking && vol == v0, "a window without focus is not clicked");

    frame(bx + bw / 2, by, 1); w->visible = 0; frame(bx, by, 1);
    expect(!ap.file && !ap.drag && !wav_playing, "closing the window mid-drag stops everything");
    /* a video clip with sound: 20 s of 16 kHz mono, 200 pictures (their content is not decoded here) */
    unsigned ns = 320000; flen = 36 + (long)ns * 2 + 200 * 4; free(file); file = calloc((size_t)flen, 1);
    memcpy(file, "YMJP", 4); file[4] = 2; le(file + 8, 16, 4); le(file + 12, 16, 4); le(file + 16, 200, 4); le(file + 20, 100, 4);
    le(file + 24, 16000, 4); file[28] = 1; le(file + 32, ns, 4);
    for (unsigned i = 0; i < ns; i++) le(file + 36 + i * 2, i % 3000 * 3, 2);
    open_videoplayer("/ycfs/v.ymjp", "v.ymjp");
    w = &wins[media_win]; focused = media_win;
    int px_ = w->x + 20, py_ = w->y + w->h - 16;
    expect(vid_has_audio && va.total == 960000 && queued == 124000, "a clip's sound starts, 48 kHz stereo, a piece at a time");
    expect(first[0] == 0 && first[1] == 0 && first[2] == 1 && first[3] == 1, "mono on both sides, interpolated");
    for (int i = 0; i < 5; i++) { played = queued; frame(0, 0, 0); }
    expect(queued == 124000u * 6 && vid_pos() == 124000u * 5 / 2, "it is topped up, and the pictures follow what is heard");
    media_key(' ', 0, 0); expect(vid_paused && paused, "Space pauses a clip with sound"); media_key(' ', 0, 0);
    click(px_, py_); expect(vid_paused && paused, "Pause works on a clip with sound");
    click(px_, py_); expect(!vid_paused && !paused, "and Play");
    u32 at_ = vid_pos(); queued = played = 0; frame(0, 0, 0);
    expect(vid_pos() == at_ && queued > 0, "if the stream is reset it carries on from the same place");
    for (int i = 0; i < 40 && !vid_finished(); i++) { played = queued; frame(0, 0, 0); }
    expect(vid_finished() && vid_pos() == 960000, "it ends after 20 s, not sooner");
    click(px_, py_); expect(vid_pos() == 0 && queued > 0, "Replay starts again");
    int s0 = stops; w->visible = 0; frame(0, 0, 0);
    expect(!vid_has_audio && stops == s0 + 1, "closing the window stops the sound");
    le(file + 32, 0x80000004u, 4); mjpeg_info_t mi;
    expect(mjpeg_open(file, (u32)flen, &mi) == MJPEG_ERR_TRUNCATED, "an impossible sound length is refused");
    return failures != 0;
}
