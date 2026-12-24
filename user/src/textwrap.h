/*
 * textwrap.h -- word wrap for fixed-width text (pure logic, no libc, no syscalls).
 *
 * tw_wrap(o, s, cols, max_lines): splits `s` into at most `max_lines` lines of at most `cols` characters (UTF-8, utf8.h).
 *   - runs of blanks (space, tab, newline) count as one space; blanks at the start and end are dropped,
 *   - a word that fits goes on the current line, otherwise it starts the next line,
 *   - a word longer than `cols` is broken at `cols`,
 *   - when the text does not fit in max_lines the last line ends with "..." (still within `cols`) and o->truncated is 1.
 * Always produces at least one line (an empty text gives one empty line). Needs cols >= 4.
 * Used for notification toasts and cards; width in pixels is cols * 8 with the 8x16 font.
 */
#ifndef TEXTWRAP_H
#define TEXTWRAP_H
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#include "utf8.h"

#define TW_MAX_LINES 4
#define TW_COLS_MAX  95
#define TW_LINE_MAX  (TW_COLS_MAX * 4 + 1)    /* bytes: a character takes up to 4 */

typedef struct {
    char line[TW_MAX_LINES][TW_LINE_MAX];
    int  n;          /* number of lines used (>= 1) */
    int  truncated;  /* the text did not fit; the last line ends with "..." */
} TwOut;

static int tw__blank(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

static void tw__ellipsis(TwOut *o, int cols) {
    char *l = o->line[o->n - 1];
    int len = 0;                                   /* bytes kept: room for the three dots */
    for (int c = 0; l[len] && c < cols - 3; c++) len += u8_zsize(l + len);
    l[len] = '.'; l[len + 1] = '.'; l[len + 2] = '.'; l[len + 3] = 0;
    o->truncated = 1;
}

static void tw_wrap(TwOut *o, const char *s, int cols, int max_lines) {
    if (cols < 4) cols = 4;
    if (cols > TW_COLS_MAX) cols = TW_COLS_MAX;
    if (max_lines < 1) max_lines = 1;
    if (max_lines > TW_MAX_LINES) max_lines = TW_MAX_LINES;
    o->n = 1; o->truncated = 0; o->line[0][0] = 0;
    int len = 0, blen = 0;                         /* the current line: characters, bytes */
    int i = 0;
    for (;;) {
        while (tw__blank(s[i])) i++;
        if (!s[i]) return;
        int ws = i; while (s[i] && !tw__blank(s[i])) i++;
        int wb = i - ws;                           /* the word is s[ws .. ws+wb) */
        int wl = u8_count(s + ws, wb, 0, wb);      /* ... and wl characters long */
        int pos = 0, at = 0;                       /* characters and bytes of the word already placed */
        while (pos < wl) {
            int rest = wl - pos;
            int need = (len ? 1 : 0) + (rest < cols ? rest : cols);
            /* a word that does not fit after what is already on the line starts the next line (a long word is
               never started on a used line either: it needs 1 + cols characters there) */
            if (len && len + need > cols) {
                if (o->n >= max_lines) { tw__ellipsis(o, cols); return; }
                o->n++; o->line[o->n - 1][0] = 0; len = 0; blen = 0;
                continue;
            }
            if (len) { o->line[o->n - 1][blen++] = ' '; len++; }
            int take = rest < cols - len ? rest : cols - len;
            int tb = u8_skip(s + ws, wb, at, take) - at;
            for (int k = 0; k < tb; k++) o->line[o->n - 1][blen + k] = s[ws + at + k];
            len += take; pos += take; blen += tb; at += tb;
            o->line[o->n - 1][blen] = 0;
            if (pos < wl) {                        /* the word continues: next line */
                if (o->n >= max_lines) { tw__ellipsis(o, cols); return; }
                o->n++; o->line[o->n - 1][0] = 0; len = 0; blen = 0;
            }
        }
    }
}

#endif /* TEXTWRAP_H */
