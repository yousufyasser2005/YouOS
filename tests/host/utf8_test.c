/* UTF-8 stage 1: utf8.h itself, and the line editor, Notepad engine, word wrap, previews and tab labels on text that
 * is not ASCII. Build: gcc -I include tests/host/utf8_test.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../user/src/utf8.h"
static char clip[1024]; static int clip_len;
static void cset(const char* b, int n) { memcpy(clip, b, n); clip_len = n; }
static int cget(char* b, int max) { int n = clip_len < max ? clip_len : max; memcpy(b, clip, n); return n; }
#define LE_CLIP_SET(b, n) cset(b, n)
#define LE_CLIP_GET(b, m) cget(b, m)
#include "../../user/src/lineedit.h"
#include "../../user/src/textedit.h"
#include "../../user/src/textwrap.h"
#include "../../user/src/cliphist.h"
typedef struct { char name[32]; int is_dir; unsigned size; } Dirent;
#include "../../user/src/npcore.h"
static void* ta_alloc(unsigned long n) { return malloc(n); }

static int checks, fails;
#define expect(c, m) do { checks++; if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); fails++; } } while (0)
#define B "\xD8\xA8"            /* Arabic beh, 2 bytes */
#define E "\xE2\x82\xAC"        /* euro sign, 3 bytes */
#define F "\xF0\x9F\x98\x80"    /* 4 bytes */

/* a plain second implementation to compare with */
static int ref_size(const unsigned char* s, int len, int i) {
    unsigned c = s[i]; int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
    if (n == 1 || i + n > len) return 1;
    unsigned v = c & (0x7F >> n);
    for (int k = 1; k < n; k++) { if ((s[i + k] & 0xC0) != 0x80) return 1; v = v << 6 | (s[i + k] & 0x3F); }
    if (v < (n == 2 ? 0x80u : n == 3 ? 0x800u : 0x10000u) || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF)) return 1;
    return n;
}
static const unsigned char ALPHA[] = { 'a', ' ', '\n', '\t', 0xD8, 0xA8, 0xE2, 0x82, 0xAC, 0xF0, 0x9F, 0x98, 0x80, 0xC0, 0xC2, 0xE0, 0xED, 0xF4, 0xF5, 0xFF, 0xA0, 0x90, 0x8F, 0xBF };
static int is_boundary(const char* s, int len, int off) { int i = 0; while (i < off) i = u8_next(s, len, i); return i == off; }

static void core(void) {
    expect(u8_chars("ab" B E F) == 5 && u8_fit("a" B "c", 2) == 1 && u8_fit("a" B "c", 3) == 3, "characters are counted, and a byte limit never splits one");
    char d[16]; expect(u8_copy(d, 16, B B B, 2) == 4 && !strcmp(d, B B) && u8_copy(d, 4, B B, 9) == 2 && !strcmp(d, B) && u8_copy(d, 1, "x", 1) == 0 && !d[0], "u8_copy stops at whole characters, by count and by buffer size");
    expect(u8_decode(B, 2, 0) == 0x628 && u8_decode(E, 3, 0) == 0x20AC && u8_decode(F, 4, 0) == 0x1F600 && u8_decode("A", 1, 0) == 'A', "code points");
    expect(u8_size("\xC0\xAF", 2, 0) == 1 && u8_size("\xE0\x80\x80", 3, 0) == 1 && u8_size("\xED\xA0\x80", 3, 0) == 1 && u8_size("\xF4\x90\x80\x80", 4, 0) == 1 && u8_size(E, 2, 0) == 1 && u8_decode("\xFF", 1, 0) == U8_BAD, "overlong, surrogate, too large, cut short: one bad byte each");
    srand(1); int good = 1;
    for (int r = 0; r < 200000 && good; r++) {
        int len = rand() % 12; char* s = malloc(len + 1);
        for (int i = 0; i < len; i++) s[i] = (char)ALPHA[rand() % sizeof ALPHA];
        s[len] = 0;
        int b[16], n = 0, i = 0;
        while (i < len) { b[n++] = i; int w = ref_size((unsigned char*)s, len, i); if (u8_size(s, len, i) != w) good = 0; i += w; }
        b[n] = len;
        for (int k = 0; k <= n; k++) {
            if (k && u8_prev(s, len, b[k]) != b[k - 1]) good = 0;
            for (int p = b[k]; p < (k < n ? b[k + 1] : len + 1); p++) if (u8_snap(s, len, p) != b[k]) good = 0;
        }
        if (u8_chars(s) != n || u8_count(s, len, 0, len) != n) good = 0;
        free(s);
    }
    expect(good, "200000 random byte strings: size, prev, snap and count agree with a second decoder");
}
static void fields(void) {
    char buf[12]; LineEdit e; int a, b;
    le_init(&e, buf, sizeof buf, 0);
    expect(le_insert(&e, "a" B E "z", 7) == 7 && e.cursor == 7, "text above ASCII goes into a normal field");
    le_left(&e, 0); le_left(&e, 0); expect(e.cursor == 3, "Left steps over a whole character");
    le_backspace(&e); expect(!strcmp(buf, "a" E "z") && e.cursor == 1, "Backspace removes a whole character");
    le_delete(&e); expect(!strcmp(buf, "az") && e.cursor == 1, "Delete too");
    le_set(&e, "abcdefgh"); expect(le_insert(&e, B "xy", 4) == 3 && !strcmp(buf, "abcdefgh" B "x"), "full: stops at the last character that fits");
    le_set(&e, "abcdefghij"); expect(le_insert(&e, B "x", 3) == 0 && !strcmp(buf, "abcdefghij"), "full: half a character is never inserted, nor a later one in its place");
    le_set(&e, "abcdefghij" B); expect(!strcmp(buf, "abcdefghij"), "le_set cuts on a boundary");
    le_set(&e, ""); le_insert(&e, "x\xD8y\xC2\x85\x01", 6); expect(!strcmp(buf, "xy"), "invalid bytes and control characters are skipped");
    le_set(&e, E E); le_home(&e, 0);
    expect(le_col_at(&e, 9, 20) == 3 && le_col_at(&e, 100, 20) == 6 && le_col_at(&e, -5, 20) == 0, "a click maps a column to a byte offset");
    le_set(&e, B B B B); le_home(&e, 0);
    expect(le_col_at(&e, 17 * 8 - 1, 20) == 6 && le_col_at(&e, 16 * 8 + 1, 20) == 8 && le_col_at(&e, 19 * 8 + 6, 20) == 0 && le_col_at(&e, 3, 20) == 8, "an Arabic field is right-aligned: its start is at the right edge");
    le_click(&e, 3, 0); expect(e.cursor == 2, "a position inside a character moves to its start"); le_click(&e, 2, 0); le_click(&e, 6, 1);
    le_copy(&e); expect(clip_len == 4 && !memcmp(clip, B B, 4), "copy takes those bytes");
    le_end(&e, 0); expect(le_first(&e, 3) == 4, "a scrolled field starts on a boundary");
    expect(le_display_char(&e, 2) == 0x628, "drawn as one character");
    le_init(&e, buf, sizeof buf, 1); expect(le_insert(&e, "p" B "w", 4) == 2 && !strcmp(buf, "pw") && le_display_char(&e, 0) == '*', "a password field takes ASCII only");
    le_init(&e, buf, sizeof buf, 0); e.ascii_only = 1; le_insert(&e, "u" B, 3); expect(!strcmp(buf, "u"), "so does a user name field");
    e.ascii_only = 0; le_set(&e, "one " B B " two"); le_end(&e, 0); le_word_left(&e, 0); le_word_left(&e, 0); expect(e.cursor == 4, "a run of Arabic letters is one word");
}
static void rtl_fields(void) {
    char buf[64]; LineEdit e; int shift, rtl, n;
    le_init(&e, buf, sizeof buf, 0);
    le_set(&e, B B B); le_end(&e, 0);
    le_key(&e, 1004, 0, 0); expect(e.cursor == 4, "in Arabic, Right goes back towards the start");
    le_key(&e, 1003, 0, 0); expect(e.cursor == 6, "and Left forward");
    le_key(&e, 1004, 1, 0); expect(e.cursor == 4 && e.anchor == 6, "with Shift it selects");
    le_set(&e, "ab " B); le_end(&e, 0); le_key(&e, 1003, 0, 0); expect(e.cursor == 3, "a field that starts in English keeps Left and Right");
    int inside = 1;
    for (int len = 1; len <= 20; len++) {                /* every length and cursor position: the cursor stays in the box */
        for (int kind = 0; kind < 2; kind++) {
            le_set(&e, ""); for (int i = 0; i < len; i++) le_insert(&e, kind && i % 3 == 0 ? "x" : B, kind && i % 3 == 0 ? 1 : 2);
            for (int c = 0; c <= e.len; c = c == e.len ? c + 1 : u8_next(e.buf, e.len, c)) {
                e.cursor = e.anchor = c;
                n = le_bidi(&e, 8, &shift, &rtl);
                int x = bd_cursor_x(le_cells, n, c) + shift;
                if ((n < 0) != !bd_needed(e.buf, e.len) || (n >= 0 && (x < 0 || x > 64))) inside = 0;
            }
        }
    }
    expect(inside, "a long Arabic or mixed field scrolls so that the cursor is always inside it");
    le_init(&e, buf, sizeof buf, 1); le_set(&e, "secret"); expect(le_bidi(&e, 8, &shift, &rtl) == -1, "password fields are never laid out");
}
static void notepad(void) {
    static TxDoc d; const char* src = "a" B E "\nx\xFFy";
    tx_init(&d); tx_load(&d, src, (int)strlen(src)); tx_layout(&d, 80);
    expect(d.len == (int)strlen(src) && !memcmp(tx_data(&d), src, d.len), "loading keeps every byte, invalid ones included");
    tx_move_end(&d, 0); int line, col; tx_logical_pos(&d, d.cursor, &line, &col);
    expect(d.cursor == 6 && col == 4 && tx_col_of(&d, 0, 6) == 3, "columns count characters");
    tx_backspace(&d); expect(d.cursor == 3, "Backspace removes the euro sign whole");
    tx_move_left(&d, 0); expect(d.cursor == 1, "Left steps over the letter");
    tx_delete_fwd(&d); expect(!strncmp(tx_data(&d), "a\n", 2), "Delete removes it whole");
    tx_undo(&d); tx_undo(&d); expect(!memcmp(tx_data(&d), src, strlen(src)) && d.len == (int)strlen(src), "undo restores the bytes exactly");
    tx_load(&d, B B B B B, 10); tx_layout(&d, 2); expect(tx_rows(&d) == 3 && tx_row_start(&d, 1) == 4 && tx_row_start(&d, 2) == 8, "wrapping counts characters, not bytes");
    tx_move_end(&d, 0); expect(d.cursor == 2, "End on a wrapped row stays before its last character");
    tx_click(&d, 1, 1, 0); expect(d.cursor == 6, "a click lands on a boundary");
    tx_set_cursor(&d, 3, 0); expect(d.cursor == 2, "a position inside a character moves to its start");
    static char big[TX_MAX_DOC]; memset(big, 'z', TX_MAX_DOC - 1); tx_load(&d, big, TX_MAX_DOC - 1); d.cursor = d.anchor = d.len;
    tx_insert(&d, B, 2, TXK_OTHER); expect(d.len == TX_MAX_DOC - 1 && (d.flags & TXF_TRUNC), "at the size limit half a character is not inserted");
    srand(5); int good = 1;
    static const char* bits[] = { "a", " ", "\n", "\t", B, E, F, "word ", B B " " };
    tx_load(&d, "", 0);
    for (int r = 0; r < 20000 && good; r++) {
        int op = rand() % 14, ext = rand() % 2; tx_layout(&d, 7);
        const char* s = bits[rand() % 9];
        if (op < 4) tx_insert(&d, s, (int)strlen(s), strlen(s) == 1 ? TXK_TYPE : TXK_OTHER);
        else if (op == 4) tx_backspace(&d); else if (op == 5) tx_delete_fwd(&d);
        else if (op == 6) tx_move_left(&d, ext); else if (op == 7) tx_move_right(&d, ext);
        else if (op == 8) tx_move_rows(&d, ext ? 1 : -1, rand() % 2); else if (op == 9) tx_move_end(&d, ext);
        else if (op == 10) tx_click(&d, rand() % 20, rand() % 9, ext);
        else if (op == 11) { if (ext) tx_move_word_left(&d, 0); else tx_move_word_right(&d, 0); }
        else if (op == 12) tx_undo(&d); else tx_redo(&d);
        tx_layout(&d, 7);
        const char* t = tx_data(&d);
        for (int i = 0; i < d.len; i = u8_next(t, d.len, i)) if (u8_decode(t, d.len, i) == U8_BAD) good = 0;   /* valid text stays valid */
        if (!is_boundary(t, d.len, d.cursor) || !is_boundary(t, d.len, d.anchor)) good = 0;
        for (int k = 0; k < tx_rows(&d); k++) if (!is_boundary(t, d.len, tx_row_start(&d, k)) || tx_col_of(&d, k, tx_row_end(&d, k)) > 7 + 4) good = 0;
        if (d.len > 3000) tx_load(&d, "", 0);
    }
    expect(good, "20000 random edits, moves, undos: text stays valid UTF-8, cursor, anchor and rows on boundaries");
}
static void others(void) {
    TwOut o;
    tw_wrap(&o, B B B B " " B B B B, 4, 2); expect(o.n == 2 && !o.truncated && !strcmp(o.line[0], B B B B) && !strcmp(o.line[1], B B B B), "notification wrap counts characters");
    tw_wrap(&o, B B " " B B, 5, 2); expect(o.n == 1 && !strcmp(o.line[0], B B " " B B), "two short words share a line");
    tw_wrap(&o, B B B B B B B, 5, 1); expect(o.truncated && !strcmp(o.line[0], B B "..."), "the dots replace whole characters");
    tw_wrap(&o, E E E E E E, 4, 2); expect(!strcmp(o.line[0], E E E E) && !strcmp(o.line[1], E E), "a long word breaks between characters");
    char p[64]; cbh_preview(B B B B B B B B, 16, p, sizeof p, 6); expect(!strcmp(p, B B B "..."), "clipboard preview cuts between characters");
    char q[8]; cbh_preview(B B B B B B, 12, q, sizeof q, 46); expect(!strcmp(q, B B "..."), "and fits a small buffer without splitting one");
    np_tab_label(p, sizeof p, B B B B B B B B, 1, 6); expect(!strcmp(p, B B B "..*"), "Notepad tab label too");
}
int main(void) {
    core(); fields(); rtl_fields(); notepad(); others();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
