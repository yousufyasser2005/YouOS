/* UTF-8 stage 1 in the real desktop.c: what reaches the screen. One box per non-ASCII character, widths and cuts in
 * characters, terminals unchanged (one cell per byte). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "include/kernel/fsent.h"
#include "include/kernel/fstime.h"

typedef struct { char path[160]; unsigned char* data; int len; } MemFile;
static MemFile MF[64]; static int NMF;
typedef struct { int f, pos, used; } Fd;
static Fd FDS[8];
static uint64_t fake_ticks = 1000; static int n_saved; static int fake_chunk = 65536; static int n_reads;
static char dbg_all[16384]; static int dbg_len;
static void put(const char* path, const void* data, int len) {
    int slot = -1;
    for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) { slot = i; break; }
    if (slot < 0) for (int i = 0; i < NMF; i++) if (!MF[i].path[0]) { slot = i; break; }          /* reuse a dropped slot */
    if (slot < 0) { if (NMF >= (int)(sizeof MF / sizeof MF[0])) { printf("  FAIL  (test setup) fake disk full\n"); exit(2); } slot = NMF++; MF[slot].data = 0; }
    free(MF[slot].data); MF[slot].data = malloc((size_t)len + 1); memcpy(MF[slot].data, data, (size_t)len); MF[slot].len = len;
    snprintf(MF[slot].path, sizeof MF[slot].path, "%s", path);
}
static MemFile* get(const char* path) { for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) return &MF[i]; return 0; }
static void drop(const char* path) { for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) { MF[i].path[0] = 0; } }
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)a; (void)b; (void)c; (void)d; (void)e; return n == 15 ? fake_ticks : 0;
}
#define main desktop_real_main
#include DESKTOP_SRC
#undef main

static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
#define B "\xD8\xA8"
#define BG 0x000000u
#define FG 0xFFFFFFu
static u32 CBG = BG;
static void wipe(void) { for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = BG; }
/* what is in the 8x16 cell at column c: 0 blank, 1 the box, 2 something else */
static int cell(int x, int y, int c) {
    int box = 1, blank = 1;
    for (int r = 0; r < 16; r++) for (int k = 0; k < 8; k++) {
        int on = buf[(y + r) * (int)FB_W + x + c * 8 + k] != CBG, want = (font_box[r] >> (7 - k)) & 1;
        if (on) blank = 0;
        if (on != want) box = 0;
    }
    return blank ? 0 : box ? 1 : 2;
}
static const char* row(int x, int y, int n) { static char s[64]; for (int i = 0; i < n; i++) s[i] = ".#a"[cell(x, y, i)]; s[n] = 0; return s; }

int main(void) {
    FB_W = 800; FB_H = 600;
    wipe(); text(80, 80, "a" B "b\xFF", FG, BG); expect(!strcmp(row(80, 80, 6), "a#a#.."), "text(): one cell per character, a bad byte is one box");
    wipe(); text_center(200, 80, B B B B, FG, BG); expect(!strcmp(row(184, 80, 5), "####."), "text_center() centres by characters");
    wipe(); text_bytes(80, 80, "a" B "b", FG, BG); expect(!strcmp(row(80, 80, 5), "a..a."), "terminals: one cell per byte, as before");
    wipe(); fm_text_fit(80, 80, B B B B B B, 32, FG, BG); expect(!strcmp(row(80, 80, 5), "###a."), "a long name is cut by characters and ends in ~");
    wipe(); fm_text_fit(80, 80, B B B B, 32, FG, BG); expect(!strcmp(row(80, 80, 5), "####."), "a name that fits is not cut");
    wipe(); fm_text_right(200, 80, B B, FG, BG); expect(!strcmp(row(184, 80, 3), "##."), "right-aligned text ends where asked");
    { static char nm[64]; LineEdit e; le_init(&e, nm, sizeof nm, 0); le_set(&e, "x" B "y");
      wipe(); fld_draw(100, 100, 200, &e, 0); CBG = 0x0D1117; expect(!strcmp(row(104, 102, 4), "a#a."), "a dialog field draws one cell per character"); CBG = BG; }
    notif_count = 0;
    { char t[80] = "", m[90] = ""; for (int i = 0; i < 20; i++) strcat(t, B); for (int i = 0; i < 40; i++) strcat(m, B); notif_add(t, m);
      expect(strlen(notif_title[0]) == 30 && strlen(notif_msg[0]) == 62 && u8_chars(notif_msg[0]) == 31, "notification texts are cut between characters"); }
    wipe(); glyph_bold(80, 80, 0x628, FG, BG); glyph2x(160, 80, 0x628, FG, BG); expect(cell(80, 80, 0) != 0 && buf[(80 + 8) * 800 + 162] == FG, "bold and large text draw the box too");
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
