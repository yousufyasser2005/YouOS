/* npfind.h -- Notepad's find / replace / go to line bar. Included by notepad.h.
 * The bar sits above the status line. The current match is simply the selection. */
#ifndef YOUOS_NPFIND_H
#define YOUOS_NPFIND_H

enum { NPF_OFF = 0, NPF_FIND, NPF_REPLACE, NPF_GOTO };

static int npf_height(int bar) { return bar == NPF_OFF ? 0 : bar == NPF_REPLACE ? 56 : 30; }

/* ---- searching: bytes of UTF-8, so a match can only start on a whole character; case is folded for A-Z ---- */
static int npf_at(const char* s, int len, int pos, const char* q, int n, int match_case) {
    if (pos < 0 || pos + n > len) return 0;
    for (int i = 0; i < n; i++) {
        char a = s[pos + i], b = q[i];
        if (!match_case) { a = np_lc(a); b = np_lc(b); }
        if (a != b) return 0;
    }
    return 1;
}
/* The first match starting at or after `from` (dir > 0), or at or before it (dir < 0), going round the end; -1 none. */
static int npf_search(const char* s, int len, const char* q, int n, int from, int dir, int match_case) {
    int last = len - n;
    if (n <= 0 || last < 0) return -1;
    if (from > last) from = dir > 0 ? 0 : last;
    if (from < 0) from = dir > 0 ? 0 : last;
    for (int k = 0, p = from; k <= last; k++) {
        if (npf_at(s, len, p, q, n, match_case)) return p;
        p += dir;
        if (p > last) p = 0;
        if (p < 0) p = last;
    }
    return -1;
}

/* ---- commands ---- */
static void npf_find(int wi, int from, int dir) {
    NpWin* n = &npx[wi]; TxDoc* d = &npx_tab(wi)->doc;
    if (!n->fq.len) return;
    int p = npf_search(tx_data(d), d->len, n->fq.buf, n->fq.len, from, dir, n->fcase);
    if (p < 0) { npx_status(wi, "Not found"); tx_set_cursor(d, d->cursor, 0); return; }
    tx_set_cursor(d, p, 0); tx_set_cursor(d, p + n->fq.len, 1);
    n->status[0] = 0;
    npx_reveal(wi);
}
static void npf_next(int wi, int dir) {
    TxDoc* d = &npx_tab(wi)->doc; int a, b; tx_sel(d, &a, &b);
    if (dir > 0) npf_find(wi, b, 1);
    else npf_find(wi, a > 0 ? a - 1 : d->len, -1);
}
static int npf_sel_is_match(int wi) {
    NpWin* n = &npx[wi]; TxDoc* d = &npx_tab(wi)->doc; int a, b; tx_sel(d, &a, &b);
    return n->fq.len && b - a == n->fq.len && npf_at(tx_data(d), d->len, a, n->fq.buf, n->fq.len, n->fcase);
}
static void npf_replace_one(int wi) {
    NpWin* n = &npx[wi]; TxDoc* d = &npx_tab(wi)->doc;
    if (npf_sel_is_match(wi)) {
        int a, b; tx_sel(d, &a, &b);
        if (d->len - (b - a) + n->rp.len > TX_MAX_DOC) { npx_status(wi, "Document limit reached (1 MB)."); return; }
        d->flags = 0; tx_edit(d, a, b - a, n->rp.buf, n->rp.len, TXK_OTHER); npx_after_edit(wi);
    }
    npf_next(wi, 1);
}
/* Every match, as ONE edit, so one Undo takes it all back. */
static void npf_replace_all(int wi) {
    NpWin* n = &npx[wi]; TxDoc* d = &npx_tab(wi)->doc; const char* s = tx_data(d);
    int q = n->fq.len, r = n->rp.len, count = 0, first = -1, end = 0;
    if (!q) return;
    for (int p = 0; p + q <= d->len;) {
        if (npf_at(s, d->len, p, n->fq.buf, q, n->fcase)) { if (first < 0) first = p; end = p + q; count++; p += q; }
        else p++;
    }
    if (!count) { npx_status(wi, "Not found"); return; }
    long long total = (long long)d->len + (long long)count * (r - q);
    if (total > TX_MAX_DOC) { npx_status(wi, "Too big: nothing was replaced (1 MB limit)."); return; }
    int span = end - first, out = span + count * (r - q);
    static void* buf; static unsigned long bytes;
    if (tx_grow(&buf, &bytes, (unsigned long)(out > 0 ? out : 1), 0) != 0) { npx_status(wi, "Out of memory"); return; }
    char* o = (char*)buf; int k = 0;
    for (int p = first; p < end;) {
        if (p + q <= end && npf_at(s, d->len, p, n->fq.buf, q, n->fcase)) { for (int i = 0; i < r; i++) o[k++] = n->rp.buf[i]; p += q; }
        else o[k++] = s[p++];
    }
    d->flags = 0; tx_break_undo(d); tx_edit(d, first, span, o, k, TXK_OTHER); tx_break_undo(d);
    npx_after_edit(wi);
    char m[64]; int j = npx_cat(m, 0, "Replaced ", sizeof m); j += npx_num(m + j, count);
    if (!tx_can_undo(d)) npx_cat(m, j, " (too large to undo)", sizeof m);
    npx_status(wi, m);
}
static void npf_goto(int wi) {
    NpWin* n = &npx[wi]; TxDoc* d = &npx_tab(wi)->doc; const char* s = tx_data(d);
    long long line = 0;
    for (int i = 0; i < n->fq.len; i++) {
        char c = n->fq.buf[i];
        if (c < '0' || c > '9') { npx_status(wi, "Type a line number"); return; }
        if (line < 100000000) line = line * 10 + (c - '0');
    }
    if (!n->fq.len) return;
    int p = 0;
    for (long long l = 1; l < line; l++) {
        int e = p; while (e < d->len && s[e] != '\n') e++;
        if (e >= d->len) break;                             /* past the end: the last line */
        p = e + 1;
    }
    tx_set_cursor(d, p, 0); n->fbar = NPF_OFF; npx_reveal(wi);
}

static void npf_open(int wi, int bar) {
    NpWin* n = &npx[wi]; TxDoc* d = &npx_tab(wi)->doc;
    if (!n->fq.buf || !n->rp.buf) { le_init(&n->fq, n->fqbuf, (int)sizeof n->fqbuf, 0); le_init(&n->rp, n->rpbuf, (int)sizeof n->rpbuf, 0); }
    if (bar == NPF_GOTO) le_set(&n->fq, "");
    else {
        if (n->fbar == NPF_GOTO) le_set(&n->fq, "");
        int a, b; tx_sel(d, &a, &b);                        /* a selected word is what to look for */
        if (b > a && b - a < (int)sizeof n->fqbuf) {
            char t[sizeof n->fqbuf]; int k = 0;
            for (int i = a; i < b && tx_data(d)[i] != '\n'; i++) t[k++] = tx_data(d)[i];
            t[k] = 0;
            if (k == b - a) le_set(&n->fq, t);
        }
    }
    le_select_all(&n->fq);
    n->fbar = bar; n->ffocus = 0;
}

/* ---- layout: drawing and clicking ask the same function ---- */
typedef struct { int x, y, w; } NpfField;
typedef struct { int id, x, y, w; const char* label; } NpfBtn;
enum { NPF_PREV = 1, NPF_NEXT, NPF_CASE, NPF_CLOSE, NPF_ONE, NPF_ALL, NPF_GO };
static int npf_layout(const NpWin* n, const NpGeom* g, NpfField* f, NpfBtn* b) {
    int top = g->sb_y - npf_height(n->fbar) + 4, fx = g->x + 80, nb = 0;
    int fw = g->w - 80 - 216; if (fw > 260) fw = 260; if (fw < 80) fw = 80;
    if (n->fbar == NPF_GOTO) fw = 100;
    f[0].x = fx; f[0].y = top; f[0].w = fw; f[1] = f[0]; f[1].y = top + 26;
    int x = fx + fw + 6;
#define NPF_B(i, row, wd, text_) do { b[nb].id = (i); b[nb].x = x; b[nb].y = top + (row) * 26; b[nb].w = (wd); b[nb].label = (text_); nb++; x += (wd) + 4; } while (0)
    if (n->fbar == NPF_GOTO) { NPF_B(NPF_GO, 0, 36, "Go"); NPF_B(NPF_CLOSE, 0, 24, "x"); return nb; }
    NPF_B(NPF_PREV, 0, 48, "Prev"); NPF_B(NPF_NEXT, 0, 48, "Next"); NPF_B(NPF_CASE, 0, 32, "Aa"); NPF_B(NPF_CLOSE, 0, 24, "x");
    if (n->fbar == NPF_REPLACE) { x = fx + fw + 6; NPF_B(NPF_ONE, 1, 72, "Replace"); NPF_B(NPF_ALL, 1, 40, "All"); }
#undef NPF_B
    return nb;
}
static void npf_do(int wi, int id) {
    NpWin* n = &npx[wi];
    switch (id) {
        case NPF_PREV: npf_next(wi, -1); break;
        case NPF_NEXT: npf_next(wi, 1); break;
        case NPF_CASE: n->fcase = !n->fcase; break;
        case NPF_CLOSE: n->fbar = NPF_OFF; break;
        case NPF_ONE: npf_replace_one(wi); break;
        case NPF_ALL: npf_replace_all(wi); break;
        case NPF_GO: npf_goto(wi); break;
    }
}
/* Typing in "Find" searches as you go, from where the selection starts. */
static void npf_typed(int wi) {
    TxDoc* d = &npx_tab(wi)->doc; int a, b; tx_sel(d, &a, &b);
    if (npx[wi].fq.len) npf_find(wi, a, 1); else tx_set_cursor(d, a, 0);
}
/* A key while the bar has the keyboard. 0 = not the bar's: Notepad's own shortcuts carry on. */
static int npf_key(int wi, int ch, int shift, int ctrl) {
    NpWin* n = &npx[wi]; LineEdit* e = n->ffocus == 1 ? &n->rp : &n->fq;
    int l = (ch >= 'A' && ch <= 'Z') ? ch + 32 : ch;
    if (ctrl && !(l == 'a' || l == 'c' || l == 'x' || l == 'v' || (ch >= 1003 && ch <= 1007))) return 0;
    if (ch == 27) { n->fbar = NPF_OFF; return 1; }
    if (ch == '\t') { if (n->fbar == NPF_REPLACE) n->ffocus = !n->ffocus; return 1; }
    if (ch == '\n' || ch == '\r') {
        if (n->fbar == NPF_GOTO) npf_goto(wi);
        else if (n->ffocus == 1) npf_replace_one(wi);
        else npf_next(wi, shift ? -1 : 1);
        return 1;
    }
    char before[sizeof n->fqbuf]; np_cpy(before, n->fq.buf, sizeof before);
    le_key(e, ch, shift, ctrl);
    if (n->fbar != NPF_GOTO && !np_eq(before, n->fq.buf)) npf_typed(wi);
    return 1;
}
/* A left press. Returns 0 if it was not on the bar (the text then has the keyboard again). */
static int npf_click(int wi, const NpGeom* g, int mx, int my) {
    NpWin* n = &npx[wi];
    if (n->fbar == NPF_OFF) return 0;
    if (my < g->sb_y - npf_height(n->fbar) || my >= g->sb_y) { n->ffocus = -1; return 0; }
    NpfField f[2]; NpfBtn b[8]; int nb = npf_layout(n, g, f, b);
    for (int i = 0; i < nb; i++) if (in_box(mx, my, b[i].x, b[i].y, b[i].w, 22)) { npf_do(wi, b[i].id); return 1; }
    for (int i = 0; i < (n->fbar == NPF_REPLACE ? 2 : 1); i++) if (in_box(mx, my, f[i].x, f[i].y, f[i].w, 22)) n->ffocus = i;
    return 1;
}
#endif
