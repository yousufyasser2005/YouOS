/* lineedit.h -- single-line text field engine: file name boxes, rename boxes, search boxes and
 * PASSWORD boxes (lock screen, youdo). Header-only, no drawing; compiled into the host test.
 *
 * Clipboard access goes through two macros the includer provides:
 *     LE_CLIP_SET(buf, len)     replace the system clipboard with len bytes
 *     LE_CLIP_GET(buf, max)     copy up to max bytes out, return the length copied (0 = empty)
 * so the same code runs against the kernel clipboard in the desktop and a fake one in the test.
 *
 * PASSWORD FIELDS (le->password != 0) NEVER put anything on the clipboard: copy and cut do nothing
 * (and cut does not delete either, so it cannot be used to peek at the text). Pasting INTO them
 * is allowed (password managers). The text is only ever drawn as bullets (le_display_char). */
#ifndef LINEEDIT_H
#define LINEEDIT_H
#include "utf8.h"
#include "bidi.h"

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif

typedef struct {
    char* buf; int cap;          /* caller's buffer; holds at most cap-1 characters plus the NUL */
    int len, cursor, anchor;     /* selection = [min(cursor,anchor), max) */
    int password;
    int ascii_only;              /* user names and passwords: nothing above ASCII goes in */
} LineEdit;

static void le_set(LineEdit* e, const char* s) {
    int n = s ? u8_fit(s, e->cap - 1) : 0;
    for (int i = 0; i < n; i++) e->buf[i] = s[i];
    e->buf[n] = 0; e->len = n; e->cursor = e->anchor = n;
}
static void le_init(LineEdit* e, char* buf, int cap, int password) {
    e->buf = buf; e->cap = cap; e->password = password; e->ascii_only = 0; e->len = 0; e->cursor = e->anchor = 0; if (cap > 0) buf[0] = 0;
}
static int le_has_sel(const LineEdit* e) { return e->cursor != e->anchor; }
static void le_sel(const LineEdit* e, int* a, int* b) {
    if (e->anchor < e->cursor) { *a = e->anchor; *b = e->cursor; } else { *a = e->cursor; *b = e->anchor; }
}
static void le_select_all(LineEdit* e) { e->anchor = 0; e->cursor = e->len; }

/* Replace the selection (or insert at the cursor) with the printable characters of s. Skipped: control characters,
 * newlines, invalid UTF-8, and anything above ASCII in a password, ascii_only or filtered (digits) field.
 * A character is inserted whole or not at all. Returns the number of bytes inserted. */
static int le_ok(const LineEdit* e, const char* s, int n, int i, int (*accept)(char)) {   /* bytes to take at s+i, or 0 */
    int w = u8_size(s, n, i);
    unsigned cp = u8_decode(s, n, i);
    if (cp < 128) return (cp >= 32 && cp < 127 && (!accept || accept((char)cp))) ? 1 : 0;
    if (w == 1 || cp < 0xA0 || e->password || e->ascii_only || accept) return 0;
    return w;
}
static int le_insert_f(LineEdit* e, const char* s, int n, int (*accept)(char)) {
    if (n > 0) {                                     /* nothing acceptable: leave the field (and its selection) alone */
        int any = 0;
        for (int i = 0; i < n && !any; i = u8_next(s, n, i)) any = le_ok(e, s, n, i, accept);
        if (!any) return 0;
    }
    int a, b; le_sel(e, &a, &b);
    int room = (e->cap - 1) - (e->len - (b - a));
    int ins = 0, full = 0;
    char tmp[256];                                   /* filter in chunks so no large temporary is needed */
    int pos = a;
    if (b > a) {                                     /* remove the selection first */
        for (int i = b; i <= e->len; i++) e->buf[i - (b - a)] = e->buf[i];
        e->len -= (b - a);
    }
    for (int i = 0; i < n && !full; ) {
        int k = 0;
        while (i < n && k + 4 <= (int)sizeof tmp) {
            int w = le_ok(e, s, n, i, accept);
            if (w) {
                if (ins + k + w > room) { full = 1; break; }
                for (int j = 0; j < w; j++) tmp[k++] = s[i + j];
            }
            i = u8_next(s, n, i);
        }
        if (k == 0) break;
        for (int j = e->len; j >= pos; j--) e->buf[j + k] = e->buf[j];     /* open a gap incl. the NUL */
        for (int j = 0; j < k; j++) e->buf[pos + j] = tmp[j];
        e->len += k; pos += k; ins += k;
    }
    e->cursor = e->anchor = pos;
    return ins;
}
static int le_insert(LineEdit* e, const char* s, int n) { return le_insert_f(e, s, n, 0); }
static int le_type(LineEdit* e, char c) { return le_insert(e, &c, 1); }
static void le_backspace(LineEdit* e) {
    if (le_has_sel(e)) { le_insert(e, "", 0); return; }
    if (e->cursor <= 0) return;
    int w = e->cursor - u8_prev(e->buf, e->len, e->cursor);
    for (int i = e->cursor; i <= e->len; i++) e->buf[i - w] = e->buf[i];
    e->len -= w; e->cursor -= w; e->anchor = e->cursor;
}
static void le_delete(LineEdit* e) {
    if (le_has_sel(e)) { le_insert(e, "", 0); return; }
    if (e->cursor >= e->len) return;
    int w = u8_size(e->buf, e->len, e->cursor);
    for (int i = e->cursor + w; i <= e->len; i++) e->buf[i - w] = e->buf[i];
    e->len -= w;
}
static void le_goto(LineEdit* e, int pos, int extend) {
    pos = u8_snap(e->buf, e->len, pos);
    e->cursor = pos; if (!extend) e->anchor = pos;
}
static void le_left(LineEdit* e, int extend)  { if (!extend && le_has_sel(e)) { int a, b; le_sel(e, &a, &b); le_goto(e, a, 0); } else le_goto(e, u8_prev(e->buf, e->len, e->cursor), extend); }
static void le_right(LineEdit* e, int extend) { if (!extend && le_has_sel(e)) { int a, b; le_sel(e, &a, &b); le_goto(e, b, 0); } else le_goto(e, u8_next(e->buf, e->len, e->cursor), extend); }
static void le_home(LineEdit* e, int extend) { le_goto(e, 0, extend); }
static void le_end(LineEdit* e, int extend)  { le_goto(e, e->len, extend); }
static int le_wcls(char c) { return c == ' ' ? 0 : ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || (unsigned char)c >= 128) ? 1 : 2; }
static void le_word_left(LineEdit* e, int extend) {
    int i = e->cursor; while (i > 0 && e->buf[i - 1] == ' ') i--;
    if (i > 0) { int c = le_wcls(e->buf[i - 1]); while (i > 0 && le_wcls(e->buf[i - 1]) == c) i--; }
    le_goto(e, i, extend);
}
static void le_word_right(LineEdit* e, int extend) {
    int i = e->cursor;
    if (i < e->len && e->buf[i] != ' ') { int c = le_wcls(e->buf[i]); while (i < e->len && le_wcls(e->buf[i]) == c) i++; }
    while (i < e->len && e->buf[i] == ' ') i++;
    le_goto(e, i, extend);
}
static void le_click(LineEdit* e, int col, int extend) { le_goto(e, col, extend); }   /* col = byte offset of the boundary under the mouse */

/* ---- clipboard (the includer supplies LE_CLIP_SET / LE_CLIP_GET) ---- */
static int le_copy(LineEdit* e) {                    /* returns 1 if text was copied */
    if (e->password || !le_has_sel(e)) return 0;
    int a, b; le_sel(e, &a, &b);
    LE_CLIP_SET(e->buf + a, b - a);
    return 1;
}
static int le_cut(LineEdit* e) {
    if (!le_copy(e)) return 0;                       /* password fields: nothing copied, nothing deleted */
    le_insert(e, "", 0);
    return 1;
}
static int le_paste_f(LineEdit* e, int (*accept)(char)) {
    char tmp[256];
    int n = (int)LE_CLIP_GET(tmp, (int)sizeof tmp);
    if (n <= 0) return 0;
    if (n > (int)sizeof tmp) n = (int)sizeof tmp;
    return le_insert_f(e, tmp, n, accept);
}
static int le_paste(LineEdit* e) { return le_paste_f(e, 0); }
/* One key press, with modifiers. Returns 1 if the field used it. `ch` is the key code from
 * sys_keyev (ASCII, or 1001 up 1002 down 1003 left 1004 right 1005 home 1006 end 1007 delete). */
/* Is this key code a character to type? ASCII, or a code point from another keyboard layout (1001..1009 are the
 * arrow and paging keys). */
static int le_is_text(int ch) { return (ch >= 32 && ch < 127) || (ch >= 0xA0 && !(ch >= 1001 && ch <= 1009)); }
static int le_u8_put(char* d, int c) {                        /* code point (below U+10000) to UTF-8 */
    if (c < 0x80) { d[0] = (char)c; return 1; }
    if (c < 0x800) { d[0] = (char)(0xC0 | c >> 6); d[1] = (char)(0x80 | (c & 63)); return 2; }
    d[0] = (char)(0xE0 | c >> 12); d[1] = (char)(0x80 | (c >> 6 & 63)); d[2] = (char)(0x80 | (c & 63)); return 3;
}
static int le_key_f(LineEdit* e, int ch, int shift, int ctrl, int (*accept)(char)) {
    /* in right-to-left text the next character is on the LEFT, so Left and Right trade places */
    if ((ch == 1003 || ch == 1004) && !e->password && bd_first_rtl(e->buf, e->len)) ch = 2007 - ch;
    if (ctrl) {
        int l = (ch >= 'A' && ch <= 'Z') ? ch + 32 : ch;
        if (l == 'a') { le_select_all(e); return 1; }
        if (l == 'c') { le_copy(e); return 1; }
        if (l == 'x') { le_cut(e); return 1; }
        if (l == 'v') { le_paste_f(e, accept); return 1; }
        if (ch == 1003) { le_word_left(e, shift); return 1; }
        if (ch == 1004) { le_word_right(e, shift); return 1; }
        return 0;
    }
    if (ch == 1003) { le_left(e, shift); return 1; }
    if (ch == 1004) { le_right(e, shift); return 1; }
    if (ch == 1005) { le_home(e, shift); return 1; }
    if (ch == 1006) { le_end(e, shift); return 1; }
    if (ch == 1007) { le_delete(e); return 1; }
    if (ch == '\b' || ch == 127) { le_backspace(e); return 1; }
    if (le_is_text(ch)) { char c[4]; le_insert_f(e, c, le_u8_put(c, ch), accept); return 1; }
    return 0;
}
static int le_key(LineEdit* e, int ch, int shift, int ctrl) { return le_key_f(e, ch, shift, ctrl, 0); }

/* ---- where the text is drawn (the same numbers for drawing and for mouse clicks) ----
 * A field shows `maxc` characters of 8 px. The view is stateless: the text starts at 0 until the cursor would
 * pass the last column, then it scrolls so the cursor sits in the last column. */
static int le_first(const LineEdit* e, int maxc) {          /* byte offset of the first character shown */
    if (maxc <= 0) return 0;
    int cur = u8_count(e->buf, e->len, 0, e->cursor);
    return cur > maxc - 1 ? u8_skip(e->buf, e->len, 0, cur - (maxc - 1)) : 0;
}
/* A field holding Arabic (or marks) is laid out like any line: joined, right to left when its first letter is (then
 * also aligned right). Returns the number of cells in le_cells, -1 for an ordinary field. *shift: where cell 0 sits,
 * in pixels from the text's left edge (negative: scrolled), chosen so that the cursor is always inside the box. */
static BdCell le_cells[BD_MAX];
static int le_bidi(const LineEdit* e, int maxc, int* shift, int* rtl) {
    if (e->password || maxc <= 0 || !bd_needed(e->buf, e->len)) return -1;
    *rtl = bd_first_rtl(e->buf, e->len);
    int n = bd_line(e->buf, e->len, *rtl, 0, le_cells, BD_MAX);
    int col = bd_cursor_x(le_cells, n, e->cursor) / 8, start;
    if (n <= maxc) start = *rtl ? n - maxc : 0;
    else {
        start = *rtl ? col : col - (maxc - 1);
        if (start > n - maxc) start = n - maxc;
        if (start < 0) start = 0;
    }
    *shift = -start * 8;
    return n;
}
/* The character boundary (byte offset) nearest to a click `rel_px` pixels right of the text's left edge. */
static int le_col_at(const LineEdit* e, int rel_px, int maxc) {
    int shift, rtl, n = le_bidi(e, maxc, &shift, &rtl);
    if (n >= 0) return bd_off_at(le_cells, n, rel_px - shift, e->len, rtl);
    int c = rel_px < 0 ? 0 : (rel_px + 4) / 8;
    if (c > maxc) c = maxc;
    return u8_skip(e->buf, e->len, le_first(e, maxc), c);
}
/* What to draw for the character starting at byte i: the character itself, or a bullet in a password field. */
static unsigned le_display_char(const LineEdit* e, int i) { return e->password ? '*' : u8_decode(e->buf, e->len, i); }

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#endif
