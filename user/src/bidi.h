/* bidi.h -- how a line of UTF-8 text is laid out on screen (pure logic, no libc; docs/utf8.md).
 * Arabic letters take their joined forms, right-to-left runs are reordered, marks (harakat) sit on the letter before
 * them. This happens ONLY when drawing: text is stored and edited in typing order.
 *
 * A subset of the Unicode Bidirectional Algorithm: no explicit embeddings, overrides or isolates (those controls are
 * not drawn and have no effect, except that RLM and LRM count as a strong letter). Checked against python-bidi.
 * One cell is 8 px. A wrapped Notepad row is resolved on its own, with the direction of its whole line. */
#ifndef BIDI_H
#define BIDI_H
#include "utf8.h"
#include "arshape.h"

#define BD_MAX 512

typedef struct {
    unsigned cp;               /* what to draw: a joined form, a mirrored bracket, ... */
    unsigned short mark[2];    /* marks drawn over it (0: none) */
    int off, len;              /* the bytes of the text this cell stands for, marks included */
    unsigned char rtl;         /* runs right to left: its logical start is its right edge */
} BdCell;

enum { BD_L, BD_R, BD_AL, BD_EN, BD_AN, BD_ES, BD_ET, BD_CS, BD_WS, BD_ON, BD_NSM };

static int bd_is_mark(unsigned c) {
    return (c >= 0x300 && c <= 0x36F) || (c >= 0x591 && c <= 0x5C7 && c != 0x5BE && c != 0x5C0 && c != 0x5C3 && c != 0x5C6) ||
           (c >= 0x610 && c <= 0x61A) || (c >= 0x64B && c <= 0x65F) || c == 0x670 || (c >= 0x6D6 && c <= 0x6DC) ||
           (c >= 0x6DF && c <= 0x6E4) || c == 0x6E7 || c == 0x6E8 || (c >= 0x6EA && c <= 0x6ED);
}
static int bd_is_control(unsigned c) { return c == 0x61C || (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x2069) || c == 0xFEFF; }
static int bd_type(unsigned c) {
    if (c < 128) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) return BD_L;
        if (c >= '0' && c <= '9') return BD_EN;
        if (c == '+' || c == '-') return BD_ES;
        if (c == '#' || c == '$' || c == '%') return BD_ET;
        if (c == ',' || c == '.' || c == '/' || c == ':') return BD_CS;
        if (c == ' ' || c == '\t') return BD_WS;
        return BD_ON;
    }
    if (bd_is_mark(c)) return BD_NSM;
    if (c == 0x200E) return BD_L;
    if (c == 0x200F) return BD_R;
    if (c == 0xA0 || c == 0x60C) return BD_CS;
    if ((c >= 0xA2 && c <= 0xA5) || c == 0xB0 || c == 0xB1 || c == 0x20AC || c == 0x609 || c == 0x60A || c == 0x66A) return BD_ET;
    if (c == 0xB2 || c == 0xB3 || c == 0xB9 || (c >= 0x6F0 && c <= 0x6F9)) return BD_EN;
    if (c < 0xC0) return (c == 0xAA || c == 0xB5 || c == 0xBA) ? BD_L : BD_ON;
    if (c == 0xD7 || c == 0xF7 || c == 0x606 || c == 0x607 || c == 0x60E || c == 0x60F || c == 0x6DE || c == 0x6E9) return BD_ON;
    if (c >= 0x590 && c <= 0x5FF) return BD_R;
    if ((c >= 0x600 && c <= 0x605) || (c >= 0x660 && c <= 0x669) || c == 0x66B || c == 0x66C || c == 0x6DD) return BD_AN;
    if ((c >= 0x600 && c <= 0x6FF) || (c >= 0x750 && c <= 0x77F) || (c >= 0x8A0 && c <= 0x8FF) || (c >= 0xFB50 && c <= 0xFDFF) || (c >= 0xFE70 && c <= 0xFEFC)) return BD_AL;
    if (c >= 0x2000 && c <= 0x200A) return BD_WS;
    if (c >= 0x2010 && c <= 0x206F) return BD_ON;
    return BD_L;
}
/* does the line need any of this? (Plain English and other left-to-right text is drawn one character per cell.) */
static int bd_needed(const char* s, int len) {
    for (int i = 0; i < len && s[i]; i = u8_next(s, len, i)) {
        if ((unsigned char)s[i] < 0xCC) continue;
        unsigned c = u8_decode(s, len, i);
        if (bd_is_mark(c) || bd_is_control(c)) return 1;
        int t = bd_type(c); if (t == BD_R || t == BD_AL || t == BD_AN) return 1;
    }
    return 0;
}
/* 1 if the first letter of the line runs right to left */
static int bd_first_rtl(const char* s, int len) {
    for (int i = 0; i < len && s[i] && s[i] != '\n'; i = u8_next(s, len, i)) {
        int t = bd_type(u8_decode(s, len, i));
        if (t == BD_L) return 0;
        if (t == BD_R || t == BD_AL) return 1;
    }
    return 0;
}

static const unsigned short* bd_forms(unsigned c) {
    for (unsigned i = 0; i < sizeof ar_forms / sizeof ar_forms[0]; i++) if (ar_forms[i][0] == c) return ar_forms[i];
    return 0;
}
static int bd_joins_next(unsigned c) { const unsigned short* f = bd_forms(c); return c == 0x640 || (f && f[3]); }  /* has an initial form */
static int bd_joins_prev(unsigned c) { const unsigned short* f = bd_forms(c); return c == 0x640 || (f && f[2]); }  /* has a final form */
static unsigned bd_mirror(unsigned c) {
    switch (c) {
        case '(': return ')'; case ')': return '('; case '[': return ']'; case ']': return '['; case '{': return '}'; case '}': return '{';
        case '<': return '>'; case '>': return '<'; case 0xAB: return 0xBB; case 0xBB: return 0xAB;
    }
    return c;
}

static struct {
    unsigned cp[BD_MAX]; int off[BD_MAX], len[BD_MAX];
    unsigned char type[BD_MAX], level[BD_MAX];
} bd_w;

/* bracket pairs take one direction together (rule N0) */
static void bd_brackets(int n, int base) {
    int open[32], depth = 0, match[BD_MAX];
    for (int i = 0; i < n; i++) {
        match[i] = -1;
        if (bd_w.type[i] != BD_ON) continue;
        unsigned c = bd_w.cp[i];
        if (c == '(' || c == '[' || c == '{') { if (depth < 32) open[depth++] = i; }
        else if (c == ')' || c == ']' || c == '}') {
            for (int k = depth - 1; k >= 0; k--) if (bd_mirror(bd_w.cp[open[k]]) == c) { match[open[k]] = i; depth = k; break; }
        }
    }
    int e = base ? BD_R : BD_L;
    for (int i = 0; i < n; i++) {
        int j = match[i]; if (j < 0) continue;
        int same = 0, other = 0;
        for (int k = i + 1; k < j; k++) {
            int t = bd_w.type[k]; if (t == BD_EN || t == BD_AN) t = BD_R;
            if (t == e) same = 1; else if (t == BD_L || t == BD_R) other = 1;
        }
        int d = e;
        if (!same) {
            if (!other) continue;
            int before = e;                                 /* the strong direction in front of the opening bracket */
            for (int k = i - 1; k >= 0; k--) {
                int t = bd_w.type[k]; if (t == BD_EN || t == BD_AN) t = BD_R;
                if (t == BD_L || t == BD_R) { before = t; break; }
            }
            if (before != e) d = before;
        }
        bd_w.type[i] = bd_w.type[j] = (unsigned char)d;
    }
}

/* resolve bd_w.type[0..n) into bd_w.level[] for a paragraph of direction base (0 left to right, 1 right to left) */
static void bd_resolve(int n, int base) {
    unsigned char* t = bd_w.type;
    static unsigned char orig[BD_MAX];
    for (int i = 0; i < n; i++) orig[i] = t[i];
    int sor = base ? BD_R : BD_L, prev = sor, strong = sor;
    for (int i = 0; i < n; i++) {                                                     /* W1, W2, W3 */
        if (t[i] == BD_NSM) t[i] = (unsigned char)prev;
        prev = t[i];
        if (t[i] == BD_L || t[i] == BD_R || t[i] == BD_AL) strong = t[i];
        else if (t[i] == BD_EN && strong == BD_AL) t[i] = BD_AN;
    }
    for (int i = 0; i < n; i++) if (t[i] == BD_AL) t[i] = BD_R;
    for (int i = 1; i + 1 < n; i++) {                                                 /* W4 */
        if (t[i] == BD_ES && t[i - 1] == BD_EN && t[i + 1] == BD_EN) t[i] = BD_EN;
        if (t[i] == BD_CS && t[i - 1] == t[i + 1] && (t[i - 1] == BD_EN || t[i - 1] == BD_AN)) t[i] = t[i - 1];
    }
    for (int i = 0; i < n; i++) if (t[i] == BD_ET) {                                  /* W5 */
        int j = i; while (j < n && t[j] == BD_ET) j++;
        if ((i > 0 && t[i - 1] == BD_EN) || (j < n && t[j] == BD_EN)) for (int k = i; k < j; k++) t[k] = BD_EN;
        i = j - 1;
    }
    strong = sor;
    for (int i = 0; i < n; i++) {                                                     /* W6, W7 */
        if (t[i] == BD_ES || t[i] == BD_ET || t[i] == BD_CS) t[i] = BD_ON;
        if (t[i] == BD_L || t[i] == BD_R) strong = t[i];
        else if (t[i] == BD_EN && strong == BD_L) t[i] = BD_L;
    }
    bd_brackets(n, base);                                                             /* N0 */
    for (int k = 1; k < n; k++)                                                       /* a mark follows its bracket */
        if (orig[k] == BD_NSM && (bd_w.cp[k - 1] == ')' || bd_w.cp[k - 1] == ']' || bd_w.cp[k - 1] == '}' || orig[k - 1] == BD_NSM)) t[k] = t[k - 1];
    for (int i = 0; i < n; i++) if (t[i] == BD_WS || t[i] == BD_ON) {                 /* N1, N2 */
        int j = i; while (j < n && (t[j] == BD_WS || t[j] == BD_ON)) j++;
        int a = i > 0 ? (t[i - 1] == BD_L ? BD_L : BD_R) : sor;
        int b = j < n ? (t[j] == BD_L ? BD_L : BD_R) : sor;
        int d = a == b ? a : sor;
        for (int k = i; k < j; k++) t[k] = (unsigned char)d;
        i = j - 1;
    }
    for (int i = 0; i < n; i++)                                                       /* I1, I2 */
        bd_w.level[i] = (unsigned char)(base ? (t[i] == BD_R ? 1 : 2) : (t[i] == BD_L ? 0 : t[i] == BD_R ? 1 : 2));
    for (int i = n - 1; i >= 0 && orig[i] == BD_WS; i--) bd_w.level[i] = (unsigned char)base;    /* L1 */
}

/* Lay out the line s[0..len) (no newlines) into out[] in screen order, left to right; returns the number of cells.
 * base: 0 left to right, 1 right to left. tab: columns per tab stop (0: a tab is one blank). Text past max characters
 * or cells is left out. */
static int bd_line(const char* s, int len, int base, int tab, BdCell* out, int max) {
    if (max > BD_MAX) max = BD_MAX;
    int n = 0, col = 0;
    for (int i = 0; i < len && s[i] && n < max; i = u8_next(s, len, i)) {
        unsigned c = u8_decode(s, len, i);
        int reps = (c == '\t' && tab > 0) ? tab - (col % tab) : 1;
        for (int r = 0; r < reps && n < max; r++) {
            bd_w.cp[n] = c == '\t' ? ' ' : c; bd_w.off[n] = i; bd_w.len[n] = u8_next(s, len, i) - i;
            bd_w.type[n] = (unsigned char)bd_type(c); n++;
            if (!bd_is_mark(c) && !bd_is_control(c)) col++;
        }
    }
    bd_resolve(n, base);

    int m = 0; unsigned prev = 0;                                  /* shape, in typing order */
    static unsigned char level[BD_MAX];
    for (int i = 0; i < n; i++) {
        unsigned c = bd_w.cp[i];
        if (bd_is_mark(c) || bd_is_control(c)) {                   /* no cell of its own: part of the one before */
            if (!m) continue;
            out[m - 1].len = bd_w.off[i] + bd_w.len[i] - out[m - 1].off;
            if (bd_is_mark(c)) { if (!out[m - 1].mark[0]) out[m - 1].mark[0] = (unsigned short)c; else if (!out[m - 1].mark[1]) out[m - 1].mark[1] = (unsigned short)c; }
            continue;
        }
        BdCell* o = &out[m]; level[m] = bd_w.level[i];
        o->off = bd_w.off[i]; o->len = bd_w.len[i]; o->mark[0] = o->mark[1] = 0; o->cp = c;
        const unsigned short* f = bd_forms(c);
        if (f) {
            int j = i + 1; while (j < n && (bd_is_mark(bd_w.cp[j]) || bd_is_control(bd_w.cp[j]))) j++;
            unsigned next = j < n ? bd_w.cp[j] : 0;
            int p = f[2] && bd_joins_next(prev);
            int lig = -1;
            if (c == 0x644) for (int k = 0; k < (int)(sizeof ar_lamalef / sizeof ar_lamalef[0]); k++) if (ar_lamalef[k][0] == next) lig = k;
            if (lig >= 0) {                                        /* lam + alef: one cell, with the marks between them */
                o->cp = ar_lamalef[lig][p ? 2 : 1];
                for (int k = i + 1; k < j; k++) if (bd_is_mark(bd_w.cp[k])) { if (!o->mark[0]) o->mark[0] = (unsigned short)bd_w.cp[k]; else o->mark[1] = (unsigned short)bd_w.cp[k]; }
                o->len = bd_w.off[j] + bd_w.len[j] - o->off;
                i = j; c = next;
            } else {
                int q = f[3] && bd_joins_prev(next);
                unsigned g = p && q ? f[4] : p ? f[2] : q ? f[3] : f[1];
                if (g) o->cp = g;
            }
        }
        prev = c; m++;
    }

    int top = 0;                                                   /* L2: reverse the runs, highest level first */
    for (int i = 0; i < m; i++) { out[i].rtl = level[i] & 1; if (out[i].rtl) out[i].cp = bd_mirror(out[i].cp); if (level[i] > top) top = level[i]; }
    for (int l = top; l >= 1; l--)
        for (int i = 0; i < m; i++) if (level[i] >= l) {
            int j = i; while (j < m && level[j] >= l) j++;
            for (int a = i, b = j - 1; a < b; a++, b--) {
                BdCell c = out[a]; out[a] = out[b]; out[b] = c;
                unsigned char v = level[a]; level[a] = level[b]; level[b] = v;
            }
            i = j - 1;
        }
    return m;
}

/* cells the NUL-terminated text takes on screen: marks and controls take none, lam + alef takes one */
static int bd_cells(const char* s) {
    int n = 0; unsigned prev = 0;
    while (*s) {
        unsigned c = u8_step(&s);
        if (bd_is_mark(c) || bd_is_control(c)) continue;
        if (!(prev == 0x644 && (c == 0x622 || c == 0x623 || c == 0x625 || c == 0x627))) n++;
        prev = (prev == 0x644 && c != 0x644) ? 0 : c;
    }
    return n;
}

/* ---- one laid-out line under the cursor and the mouse (pixels from the left edge of its first cell) ----
 * cur and the result of bd_off_at are byte offsets into the line; len is its length; rtl its direction. */
static int bd_cursor_x(const BdCell* c, int n, int cur) {
    int hit = -1, last = -1;
    for (int i = 0; i < n; i++) if (c[i].off == cur && (hit < 0 || c[i].rtl)) hit = i;          /* a tab is several cells */
    if (hit >= 0) return (hit + c[hit].rtl) * 8;                       /* in front of the character: its starting edge */
    for (int i = 0; i < n; i++) if (cur > c[i].off && cur < c[i].off + c[i].len) return i * 8 + 4;   /* inside lam + alef */
    for (int i = 0; i < n; i++) if (last < 0 || c[i].off > c[last].off || (c[i].off == c[last].off && !c[i].rtl)) last = i;
    return last < 0 ? 0 : (last + 1 - c[last].rtl) * 8;                /* at the end: after the last one typed */
}
static int bd_off_at(const BdCell* c, int n, int px, int len, int rtl) {
    if (n <= 0) return 0;
    if (px < 0) return rtl ? len : 0;
    if (px >= n * 8) return rtl ? 0 : len;
    const BdCell* k = &c[px / 8];
    int first_half = k->rtl ? (px % 8) >= 4 : (px % 8) < 4;
    return first_half ? k->off : k->off + k->len;
}

#endif /* BIDI_H */
