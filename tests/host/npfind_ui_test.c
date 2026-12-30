/* Notepad's find / replace / go to line in the REAL desktop.c (syscalls stubbed): keys, clicks, undo. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "include/kernel/fsent.h"
#include "include/kernel/fstime.h"
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) { (void)n; (void)a; (void)b; (void)c; (void)d; (void)e; return 0; }
#define main desktop_real_main
#include DESKTOP_SRC
#undef main
static int failures = 0, wi = -1;
#define expect(c, msg) do { if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
static void type(const char* s) { while (*s) npx_key(wi, (unsigned char)*s++, 0, 0); }
static void ctl(int ch) { npx_key(wi, ch, 0, 1); }
static void key(int ch) { npx_key(wi, ch, 0, 0); }
static int sel_at(int p, int n) { int a, b; tx_sel(&npx_tab(wi)->doc, &a, &b); return a == p && b - a == n; }
static void press(int id) { NpGeom g; npx_geom(&wins[wi], &g); NpfField f[2]; NpfBtn b[8]; int n = npf_layout(&npx[wi], &g, f, b);
    for (int i = 0; i < n; i++) if (b[i].id == id) { npx_mouse_down(wi, b[i].x + 4, b[i].y + 4, 1); return; } printf("  FAIL  no button %d\n", id); failures++; }
static void load(const char* s) { TxDoc* d = &npx_tab(wi)->doc; tx_load(d, s, (int)strlen(s)); tx_set_cursor(d, 0, 0); }
static int is(const char* s) { TxDoc* d = &npx_tab(wi)->doc; return d->len == (int)strlen(s) && !memcmp(tx_data(d), s, (size_t)d->len); }

int main(void) {
    setbuf(stdout, 0); FB_W = 1024; FB_H = 768; cfg_accent = 0x58A6FF;
    open_notepad(0); for (int i = 0; i < win_count; i++) if (wins[i].id == WIN_NOTEPAD) wi = i;
    wins[wi].x = 40; wins[wi].y = 40; wins[wi].w = 600; wins[wi].h = 400; focused = wi;
    NpGeom g0, g1; npx_geom(&wins[wi], &g0);
    load("one Two one\ntwo one\nlast");
    ctl('f'); npx_geom(&wins[wi], &g1);
    expect(npx[wi].fbar == NPF_FIND && g1.ta_h == g0.ta_h - 30, "Ctrl+F opens a bar and the text gives it room");
    type("one"); expect(sel_at(0, 3) && is("one Two one\ntwo one\nlast"), "typing searches, and types nothing into the document");
    key('\n'); expect(sel_at(8, 3), "Enter goes to the next");
    key('\n'); key('\n'); expect(sel_at(0, 3), "and round to the first");
    npx_key(wi, '\n', 1, 0); expect(sel_at(16, 3), "Shift+Enter goes back");
    press(NPF_PREV); expect(sel_at(8, 3), "Prev button");
    press(NPF_NEXT); expect(sel_at(16, 3), "Next button");
    for (int i = 0; i < 3; i++) key('\b'); type("two"); expect(sel_at(4, 3) || sel_at(12, 3), "case does not matter at first");
    press(NPF_CASE); npx_draw(wi); press(NPF_NEXT); expect(sel_at(12, 3), "Aa makes it matter");
    press(NPF_NEXT); expect(sel_at(12, 3), "only the lower-case one");
    press(NPF_CASE);
    for (int i = 0; i < 3; i++) key('\b'); type("zzz"); expect(!tx_has_sel(&npx_tab(wi)->doc) && !strcmp(npx[wi].status, "Not found"), "Not found is said");
    key(27); npx_geom(&wins[wi], &g1); expect(!npx[wi].fbar && g1.ta_h == g0.ta_h, "Esc closes it");

    load("one Two one\ntwo one\nlast");
    ctl('h'); for (int i = 0; i < 8; i++) key('\b'); type("one"); key('\t'); type("1111");
    press(NPF_ONE); expect(is("1111 Two one\ntwo one\nlast") && sel_at(9, 3), "Replace changes the match and moves on");
    press(NPF_ALL); expect(is("1111 Two 1111\ntwo 1111\nlast") && !strcmp(npx[wi].status, "Replaced 2"), "All replaces the rest");
    ctl('z'); expect(is("1111 Two one\ntwo one\nlast"), "one Undo takes back the whole of Replace All");
    ctl('z'); expect(is("one Two one\ntwo one\nlast"), "and another the single one");
    for (int i = 0; i < 4; i++) key('\b'); press(NPF_ALL); expect(is(" Two \ntwo \nlast"), "replacing with nothing removes");
    ctl('z');
    { NpGeom g; npx_geom(&wins[wi], &g); npx_mouse_down(wi, g.ta_x + 1, g.ta_y + 2, 1); npx_mouse_up(wi); }
    type("X"); expect(is("Xone Two one\ntwo one\nlast") && npx[wi].fbar, "after a click in the text, typing goes to the text");
    press(NPF_CLOSE); expect(!npx[wi].fbar, "x closes it");

    load("a\nbb\nccc\ndddd");
    ctl('g'); type("3"); key('\n'); expect(npx_tab(wi)->doc.cursor == 5 && !npx[wi].fbar, "Ctrl+G goes to a line");
    ctl('g'); type("999"); press(NPF_GO); expect(npx_tab(wi)->doc.cursor == 9, "past the end goes to the last line");
    ctl('g'); type("ab"); key('\n'); expect(npx[wi].fbar == NPF_GOTO && npx_tab(wi)->doc.cursor == 9, "letters are not a line number");
    key(27);
    load("say hello twice: hello"); TxDoc* d = &npx_tab(wi)->doc; tx_set_cursor(d, 4, 0); tx_set_cursor(d, 9, 1);
    ctl('f'); expect(!strcmp(npx[wi].fq.buf, "hello"), "a selected word is filled in");
    key('\n'); expect(sel_at(17, 5), "and Enter finds the next one");
    return failures != 0;
}
