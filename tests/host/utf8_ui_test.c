/* UTF-8 and Arabic in the real desktop.c: what reaches the screen. One cell per character (a box where there is no
 * glyph), joined right-to-left Arabic, widths and cuts in cells, Notepad's cursor and mouse on mixed lines, terminals
 * unchanged (one cell per byte). */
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
#define U "\xE4\xB8\x80"          /* a character the font does not have: a box */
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
static u32 at_px(int x, int y) { return buf[y * (int)FB_W + x]; }
static const char* row(int x, int y, int n) { static char s[64]; for (int i = 0; i < n; i++) s[i] = ".#a"[cell(x, y, i)]; s[n] = 0; return s; }

int main(void) {
    FB_W = 800; FB_H = 600;
    wipe(); text(80, 80, "a" U "b\xFF", FG, BG); expect(!strcmp(row(80, 80, 6), "a#a#.."), "text(): one cell per character; no glyph or a bad byte: one box");
    wipe(); text_center(200, 80, U U U U, FG, BG); expect(!strcmp(row(184, 80, 5), "####."), "text_center() centres by cells");
    wipe(); text_bytes(80, 80, "a" B "b", FG, BG); expect(!strcmp(row(80, 80, 5), "a..a."), "terminals: one cell per byte, as before");
    wipe(); fm_text_fit(80, 80, U U U U U U, 32, FG, BG); expect(!strcmp(row(80, 80, 5), "###a."), "a long name is cut by characters and ends in ~");
    wipe(); fm_text_fit(80, 80, U U U U, 32, FG, BG); expect(!strcmp(row(80, 80, 5), "####."), "a name that fits is not cut");
    wipe(); fm_text_right(200, 80, U U, FG, BG); expect(!strcmp(row(184, 80, 3), "##."), "right-aligned text ends where asked");
    { static char nm[64]; LineEdit e; le_init(&e, nm, sizeof nm, 0); le_set(&e, "x" U "y");
      wipe(); fld_draw(100, 100, 200, &e, 0); CBG = 0x0D1117; expect(!strcmp(row(104, 102, 4), "a#a."), "a dialog field draws one cell per character"); CBG = BG; }
    notif_count = 0;
    { char t[80] = "", m[90] = ""; for (int i = 0; i < 20; i++) strcat(t, B); for (int i = 0; i < 40; i++) strcat(m, B); notif_add(t, m);
      expect(strlen(notif_title[0]) == 30 && strlen(notif_msg[0]) == 62 && u8_chars(notif_msg[0]) == 31, "notification texts are cut between characters"); }
    wipe(); glyph_bold(80, 80, 0x4E00, FG, BG); glyph2x(160, 80, 0x4E00, FG, BG); expect(cell(80, 80, 0) != 0 && buf[(80 + 8) * 800 + 162] == FG, "bold and large text draw the box too");

    /* ---- Arabic ---- */
    { u32 ab = 0x0628; wipe(); text(80, 80, "x " B B, FG, BG);                 /* x, space, final beh, initial beh */
      expect(line_glyphs("x " B B) == 4 && line_v[2] == 0xFE90 && line_v[3] == 0xFE91 && line_v[0] == 'x' && cell(80, 80, 2) == 2 && cell(80, 80, 3) == 2, "a label: joined forms, right to left, after the English word");
      expect(glyph_rows(0xFE90) != font_box && glyph_rows(ab) != font_box, "the Arabic glyphs are in the font"); }
    expect(line_glyphs(B ".txt") == 5 && line_v[1] == '.' && line_v[4] == 't', "an Arabic file name keeps its extension on the right");
    { int n = line_glyphs(B "\xD9\x8E"); const u8* base = glyph_rows(0xFE8F); const u8* m = glyph_rows(0x064E); const u8* got = glyph_rows(line_v[0]);
      int ok = n == 1 && line_v[0] >= BD_COMPOSED; for (int r = 0; r < 16; r++) if (got[r] != (base[r] | m[r])) ok = 0;
      expect(ok, "a fatha is drawn over its letter, in one cell"); }
    expect(bd_cells("\xD9\x84\xD8\xA7") == 1 && line_glyphs("\xD9\x84\xD8\xA7") == 1, "lam-alef is one cell");
    wipe(); fm_text_fit(80, 80, B B B B B B, 32, FG, BG);
    { int ok = 1; for (int r = 0; r < 16; r++) for (int k = 0; k < 8; k++) if ((buf[(80 + r) * 800 + 80 + k] != BG) != ((font['~' - 32][r] >> (7 - k)) & 1)) ok = 0;
      expect(ok, "cutting an Arabic name: the ~ is drawn in the leftmost cell"); }
    { static const char* t4 = B B B "~\xE2\x80\x8F"; int n = line_glyphs(t4); expect(n == 4 && line_v[0] == '~', "a cut Arabic name shows ~ on its left"); }
    wipe(); text_bytes(80, 80, B, FG, BG); expect(!strcmp(row(80, 80, 2), ".."), "terminals do not shape");

    /* ---- Notepad: an Arabic line, then an English one ---- */
    { open_notepad(0); int wi = -1; for (int i = 0; i < win_count; i++) if (wins[i].id == WIN_NOTEPAD) wi = i;
      wins[wi].x = 40; wins[wi].y = 40; wins[wi].w = 600; wins[wi].h = 400; focused = wi;
      TxDoc* d = &npx_tab(wi)->doc; const char* src = B B B "\n" "abc"; tx_load(d, src, (int)strlen(src));
      NpGeom g; npx_geom(&wins[wi], &g); cursor_blink = 0; wipe(); npx_draw(wi);
      int x0 = g.ta_x + (g.cols - 3) * 8, x, y = g.ta_y; CBG = NPX_BG;
      expect(cell(x0, y, 0) == 2 && cell(x0, y, 1) == 2 && cell(x0, y, 2) == 2 && cell(g.ta_x, y, 0) == 0 && cell(g.ta_x, y + 16, 0) == 2, "an Arabic line is aligned right, the English one left");
      x = g.ta_x + g.cols * 8; expect(at_px(x, y + 8) == cfg_accent, "cursor at the start of an Arabic line: at its right edge");
      tx_set_cursor(d, 2, 0); cursor_blink = 0; wipe(); npx_draw(wi); expect(at_px(x0 + 16, y + 8) == cfg_accent, "after one letter: one cell further left");
      npx_mouse_down(wi, x0 + 1, y + 4, 1); npx_mouse_up(wi); expect(d->cursor == 6, "a click on the left edge of the Arabic text puts the cursor at its end");
      g_now_ticks += 500; npx_mouse_down(wi, x0 + 22, y + 4, 1); npx_mouse_up(wi); expect(d->cursor == 0, "and on the right edge, at its start");
      g_now_ticks += 500; npx_mouse_down(wi, x0 + 23, y + 4, 1); npx_mouse_drag(wi, x0 + 9, y + 4); npx_mouse_up(wi);
      expect(d->anchor == 0 && d->cursor == 4, "dragging leftwards selects the first two letters");
      wipe(); cursor_blink = 60; npx_draw(wi);
      expect(at_px(x0 + 16, y) == NPX_SEL && at_px(x0 + 8, y) == NPX_SEL && at_px(x0, y) == NPX_BG, "and they are the ones highlighted");
      g_now_ticks += 500; npx_mouse_down(wi, g.ta_x + 9, y + 20, 1); npx_mouse_up(wi); expect(d->cursor == 8, "the English line clicks as before");
      expect(d->len == (int)strlen(src) && !memcmp(tx_data(d), src, d->len), "showing Arabic does not change the text"); CBG = BG; }
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
