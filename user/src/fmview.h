/* fmview.h -- the file manager's window as pure geometry and logic: where everything is, what a click hits, how the
 * list scrolls, which keys move the selection, the breadcrumb bar, back / forward history, the right-click menu and
 * the words shown for a file. No drawing, no system calls, no libc (userspace has none), so tests/host/fmview_test.c
 * and the desktop compile the same code.
 *
 * All coordinates are RELATIVE to the window's content area (the part under the title bar); the desktop adds the
 * window's position. Layout (wide window):
 *
 *   +------------------------------------------------------------------------------+
 *   | < > ^ R |  Disk > docs > test                          | [search      ] |[=][#][i]|  toolbar  (FMV_TOOLBAR_H)
 *   +---------+-----------------------------------------------+-------------------+
 *   | Places  | Name           Created        Modified  Size  |  (file icon)      |
 *   |  Disk   | [i] a.png      2026-11-22     ...       4 KB  |  a.png            |
 *   | Libraries|                                              |  PNG picture      |
 *   |  Pictures|          list or grid                        |  Size  Created ...|
 *   +---------+-----------------------------------------------+-------------------+
 *   | 31 items    1 selected  20.0 MB                                               |  status bar
 *   +------------------------------------------------------------------------------+
 *
 * The sidebar disappears in narrow windows (< FMV_SIDE_MIN_CW) and the details panel too (< FMV_DET_MIN_CW). */
#ifndef FMVIEW_H
#define FMVIEW_H

#include "fmtsize.h"
#include "libclass.h"
#include "fmsort.h"

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif

/* ---------------------------------------------------------------- geometry constants */
#define FMV_TOOLBAR_H   40
#define FMV_STATUS_H    22
#define FMV_SIDE_W      184
#define FMV_DET_W       232
#define FMV_SIDE_MIN_CW 560            /* narrower than this: no sidebar */
#define FMV_DET_MIN_CW  800            /* narrower than this: no details panel */
#define FMV_HEAD_H      24             /* list column header */
#define FMV_ROW_H       26             /* list row */
#define FMV_CELL_W      112            /* grid cell */
#define FMV_CELL_H      112
#define FMV_SCROLL_W    12
#define FMV_BTN         28
#define FMV_SIDE_ROW    28
#define FMV_SIDE_HDR    22
#define FMV_CHAR_W      8

typedef struct { int x, y, w, h; } FmRect;
static inline int fmv_in(const FmRect* r, int x, int y) { return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h; }
static inline int fmv_imin(int a, int b) { return a < b ? a : b; }
static inline int fmv_imax(int a, int b) { return a > b ? a : b; }
static inline int fmv_iclamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline int fmv_slen(const char* s) { int n = 0; while (s[n]) n++; return n; }

enum { FMV_FOLDER = 0, FMV_LIBRARY = 1, FMV_TRASH = 2 };      /* what the window is showing */
enum { FMV_LIST = 0, FMV_GRID = 1 };           /* how it is shown */

typedef struct {
    int cw, ch;                                /* content area size */
    int list_mode, side_on, det_on;
    FmRect toolbar, back, fwd, up, reload, addr, search, viewlist, viewgrid, detbtn;
    FmRect side, main, head, body, det, status;
} FmLayout;

/* Computes every rectangle for a content area of cw x ch. `view` is FMV_LIST or FMV_GRID. */
static inline void fmv_layout(FmLayout* L, int cw, int ch, int view, int want_details) {
    int list_mode = (view == FMV_LIST);
    L->cw = cw; L->ch = ch; L->list_mode = list_mode;
    L->side_on = cw >= FMV_SIDE_MIN_CW;
    L->det_on = want_details && cw >= FMV_DET_MIN_CW;
    L->toolbar.x = 0; L->toolbar.y = 0; L->toolbar.w = cw; L->toolbar.h = FMV_TOOLBAR_H;
    L->back.x = 8;   L->back.y = 6;   L->back.w = FMV_BTN;   L->back.h = FMV_BTN;
    L->fwd.x = 40;   L->fwd.y = 6;    L->fwd.w = FMV_BTN;    L->fwd.h = FMV_BTN;
    L->up.x = 72;    L->up.y = 6;     L->up.w = FMV_BTN;     L->up.h = FMV_BTN;
    L->reload.x = 104; L->reload.y = 6; L->reload.w = FMV_BTN; L->reload.h = FMV_BTN;
    L->detbtn.w = FMV_BTN;   L->detbtn.h = FMV_BTN;   L->detbtn.y = 6;   L->detbtn.x = cw - 8 - FMV_BTN;
    L->viewgrid.w = FMV_BTN; L->viewgrid.h = FMV_BTN; L->viewgrid.y = 6; L->viewgrid.x = L->detbtn.x - 4 - FMV_BTN;
    L->viewlist.w = FMV_BTN; L->viewlist.h = FMV_BTN; L->viewlist.y = 6; L->viewlist.x = L->viewgrid.x - 4 - FMV_BTN;
    int sw = fmv_iclamp(cw / 4, 120, 220);
    int room = L->viewlist.x - 8 - 140;                            /* what is left of the view buttons after the four buttons */
    if (room - sw - 8 < 80) sw = room - 8 - 80;                    /* keep at least 80 px of address bar ... */
    if (sw < 60) sw = 0;                                           /* ... and drop the search box when it cannot be usable */
    L->search.w = sw; L->search.h = 24; L->search.y = 8; L->search.x = L->viewlist.x - 8 - sw;
    L->addr.x = 140; L->addr.y = 6; L->addr.h = FMV_BTN;
    L->addr.w = fmv_imax(0, (sw > 0 ? L->search.x - 8 : L->viewlist.x - 8) - 140);
    int top = FMV_TOOLBAR_H, mh = ch - FMV_TOOLBAR_H - FMV_STATUS_H; if (mh < 0) mh = 0;
    L->side.x = 0; L->side.y = top; L->side.w = L->side_on ? FMV_SIDE_W : 0; L->side.h = mh;
    L->det.w = L->det_on ? FMV_DET_W : 0; L->det.h = mh; L->det.y = top; L->det.x = cw - L->det.w;
    L->main.x = L->side.w; L->main.y = top; L->main.w = cw - L->side.w - L->det.w; L->main.h = mh;
    if (L->main.w < 0) L->main.w = 0;
    if (list_mode) { L->head.x = L->main.x; L->head.y = top; L->head.w = L->main.w; L->head.h = FMV_HEAD_H; }
    else           { L->head.x = L->main.x; L->head.y = top; L->head.w = 0; L->head.h = 0; }
    L->body.x = L->main.x; L->body.y = top + L->head.h; L->body.w = L->main.w; L->body.h = mh - L->head.h;
    if (L->body.h < 0) L->body.h = 0;
    L->status.x = 0; L->status.y = ch - FMV_STATUS_H; L->status.w = cw; L->status.h = FMV_STATUS_H;
}

/* ---------------------------------------------------------------- sidebar */
/* ids: 0 = the disk, 1 + LIB_xxx = a library (Pictures, Music, Videos, Documents, Archives, Code, Recent) */
#define FMV_SIDE_DISK   0
#define FMV_SIDE_COUNT  (1 + LIB_COUNT)
#define FMV_SIDE_TRASH  FMV_SIDE_COUNT          /* a last row of its own: not in choosers, so not counted */
#define FMV_SIDE_LIB(l) (1 + (l))

static inline int fmv_side_hdr_y(const FmLayout* L, int which) {      /* top of the "Places" (0) / "Libraries" (1) heading */
    int y0 = L->side.y + 8;
    return which == 0 ? y0 : y0 + FMV_SIDE_HDR + FMV_SIDE_ROW + 8;
}
static inline void fmv_side_rect(const FmLayout* L, int id, FmRect* r) {
    r->x = L->side.x + 6; r->w = L->side.w - 12; r->h = FMV_SIDE_ROW;
    if (id == FMV_SIDE_DISK) r->y = fmv_side_hdr_y(L, 0) + FMV_SIDE_HDR;
    else r->y = fmv_side_hdr_y(L, 1) + FMV_SIDE_HDR + (id - 1) * FMV_SIDE_ROW + (id == FMV_SIDE_TRASH ? 12 : 0);
}
/* Which sidebar entry is under (x, y); -1 for none or no sidebar. */
static inline int fmv_side_at(const FmLayout* L, int x, int y) {
    if (!L->side_on) return -1;
    for (int id = 0; id <= FMV_SIDE_TRASH; id++) {
        FmRect r; fmv_side_rect(L, id, &r);
        if (id == FMV_SIDE_TRASH && r.y + r.h > L->side.y + L->side.h) break;     /* no room: not drawn either */
        if (fmv_in(&r, x, y)) return id;
    }
    return -1;
}

/* ---------------------------------------------------------------- list columns */
enum { FMC_NAME = 0, FMC_CREATED, FMC_MODIFIED, FMC_LOCATION, FMC_SIZE };
typedef struct { int id, x, w; } FmCol;      /* x relative to the main area's left edge */

#define FMV_COL_SIZE_W 88
#define FMV_COL_DATE_W 136
#define FMV_COL_LOC_W  168
#define FMV_NAME_MIN   140

/* Which columns fit in a body of width bw. Name takes what is left. Normal folder: Name | Created | Modified | Size.
 * Library / search results add a Location column. Returns the number of columns; out[0] is always Name. */
static inline int fmv_columns(int bw, int result_mode, FmCol* out) {
    int avail = bw - FMV_SCROLL_W;
    int want_size = 1, want_created = 0, want_mod = 0, want_loc = 0;
    int used = FMV_COL_SIZE_W;
    if (result_mode && avail - used - FMV_COL_LOC_W >= FMV_NAME_MIN) { want_loc = 1; used += FMV_COL_LOC_W; }
    if (avail - used - FMV_COL_DATE_W >= FMV_NAME_MIN) { want_created = 1; used += FMV_COL_DATE_W; }
    if (avail - used - FMV_COL_DATE_W >= FMV_NAME_MIN + 60) { want_mod = 1; used += FMV_COL_DATE_W; }
    int n = 0, x = 0;
    out[n].id = FMC_NAME; out[n].x = 0; out[n].w = avail - used; if (out[n].w < 60) out[n].w = 60; x = out[n].w; n++;
    if (want_loc)     { out[n].id = FMC_LOCATION; out[n].x = x; out[n].w = FMV_COL_LOC_W; x += FMV_COL_LOC_W; n++; }
    if (want_created) { out[n].id = FMC_CREATED;  out[n].x = x; out[n].w = FMV_COL_DATE_W; x += FMV_COL_DATE_W; n++; }
    if (want_mod)     { out[n].id = FMC_MODIFIED; out[n].x = x; out[n].w = FMV_COL_DATE_W; x += FMV_COL_DATE_W; n++; }
    if (want_size)    { out[n].id = FMC_SIZE;     out[n].x = x; out[n].w = FMV_COL_SIZE_W; n++; }
    return n;
}
static inline const char* fmv_col_title(int id) {
    switch (id) { case FMC_NAME: return "Name"; case FMC_CREATED: return "Created"; case FMC_MODIFIED: return "Modified";
                  case FMC_LOCATION: return "Location"; default: return "Size"; }
}
/* the sort key a column header stands for; -1 when the column cannot be sorted */
static inline int fmv_col_sort_key(int id) {
    switch (id) { case FMC_NAME: return FMS_NAME; case FMC_CREATED: return FMS_CREATED; case FMC_MODIFIED: return FMS_MODIFIED;
                  case FMC_SIZE: return FMS_SIZE; default: return -1; }
}
/* The column header under (x, y) (content coordinates); -1 for none. */
static inline int fmv_head_at(const FmLayout* L, const FmCol* cols, int n, int x, int y) {
    if (!L->list_mode || !fmv_in(&L->head, x, y)) return -1;
    int rx = x - L->head.x;
    for (int i = 0; i < n; i++) if (rx >= cols[i].x && rx < cols[i].x + cols[i].w) return cols[i].id;
    return -1;
}

/* ---------------------------------------------------------------- list + grid hit testing, scrolling */
static inline int fmv_list_vis(const FmLayout* L) { int v = L->body.h / FMV_ROW_H; return v < 1 ? 1 : v; }
static inline int fmv_grid_cols(const FmLayout* L) { int c = (L->body.w - 16 - FMV_SCROLL_W) / FMV_CELL_W; return c < 1 ? 1 : c; }
static inline int fmv_grid_vis(const FmLayout* L) { int v = L->body.h / FMV_CELL_H; return v < 1 ? 1 : v; }
/* total rows and visible rows for the current view */
static inline int fmv_total_rows(const FmLayout* L, int count) {
    if (L->list_mode) return count;
    int c = fmv_grid_cols(L); return (count + c - 1) / c;
}
static inline int fmv_vis_rows(const FmLayout* L) { return L->list_mode ? fmv_list_vis(L) : fmv_grid_vis(L); }
static inline int fmv_max_scroll(const FmLayout* L, int count) { int m = fmv_total_rows(L, count) - fmv_vis_rows(L); return m < 0 ? 0 : m; }
static inline int fmv_scroll_clamp(const FmLayout* L, int count, int scroll) { return fmv_iclamp(scroll, 0, fmv_max_scroll(L, count)); }
/* the row an item sits in */
static inline int fmv_row_of(const FmLayout* L, int idx) { return L->list_mode ? idx : idx / fmv_grid_cols(L); }
/* the scroll position that shows item idx, changing `scroll` as little as possible */
static inline int fmv_reveal(const FmLayout* L, int count, int scroll, int idx) {
    if (idx < 0 || idx >= count) return fmv_scroll_clamp(L, count, scroll);
    int row = fmv_row_of(L, idx), vis = fmv_vis_rows(L);
    if (row < scroll) scroll = row; else if (row >= scroll + vis) scroll = row - vis + 1;
    return fmv_scroll_clamp(L, count, scroll);
}
/* wheel: delta > 0 = wheel up (towards the top); three rows per notch */
static inline int fmv_wheel(const FmLayout* L, int count, int scroll, int delta) { return fmv_scroll_clamp(L, count, scroll - delta * 3); }

/* Rectangle of item idx in the current view, or 0 when it is scrolled out of sight. */
static inline int fmv_item_rect(const FmLayout* L, int count, int scroll, int idx, FmRect* r) {
    if (idx < 0 || idx >= count) return 0;
    if (L->list_mode) {
        int row = idx - scroll; if (row < 0 || row >= fmv_list_vis(L) + 1) return 0;
        r->x = L->body.x; r->y = L->body.y + row * FMV_ROW_H; r->w = L->body.w - FMV_SCROLL_W; r->h = FMV_ROW_H;
        if (r->y + r->h > L->body.y + L->body.h) return 0;
        return 1;
    }
    int cols = fmv_grid_cols(L), row = idx / cols - scroll, col = idx % cols;
    if (row < 0 || row >= fmv_grid_vis(L)) return 0;
    r->x = L->body.x + 8 + col * FMV_CELL_W; r->y = L->body.y + row * FMV_CELL_H; r->w = FMV_CELL_W; r->h = FMV_CELL_H;
    if (r->y + r->h > L->body.y + L->body.h) return 0;
    return 1;
}
/* The + / - button on an item's corner: adds it to the selection or takes it out, like Ctrl+click. */
#define FMV_PICK 18
static inline int fmv_pick_rect(const FmLayout* L, int count, int scroll, int idx, FmRect* r) {
    FmRect it;
    if (!fmv_item_rect(L, count, scroll, idx, &it)) return 0;
    r->x = it.x + 6;
    r->y = it.y + (L->list_mode ? 4 : 6);
    r->w = r->h = FMV_PICK;
    return 1;
}

/* The item under (x, y) in the body, or -1 (empty space, the scrollbar, outside). */
static inline int fmv_item_at(const FmLayout* L, int count, int scroll, int x, int y) {
    if (!fmv_in(&L->body, x, y) || x >= L->body.x + L->body.w - FMV_SCROLL_W) return -1;
    if (L->list_mode) {
        int row = (y - L->body.y) / FMV_ROW_H, idx = scroll + row;
        if (idx < 0 || idx >= count) return -1;
        FmRect r; return fmv_item_rect(L, count, scroll, idx, &r) ? idx : -1;
    }
    int cols = fmv_grid_cols(L), cx = x - (L->body.x + 8);
    if (cx < 0 || cx >= cols * FMV_CELL_W) return -1;
    int idx = (scroll + (y - L->body.y) / FMV_CELL_H) * cols + cx / FMV_CELL_W;
    if (idx < 0 || idx >= count) return -1;
    FmRect r; return fmv_item_rect(L, count, scroll, idx, &r) ? idx : -1;
}

/* ---------------------------------------------------------------- scrollbar */
static inline void fmv_sb_rect(const FmLayout* L, FmRect* r) { r->x = L->body.x + L->body.w - FMV_SCROLL_W; r->y = L->body.y; r->w = FMV_SCROLL_W; r->h = L->body.h; }
/* The thumb inside a track of height `track`; th = 0 when everything fits (no scrollbar). */
static inline void fmv_sb_thumb(int track, int total, int vis, int scroll, int* ty, int* th) {
    if (total <= vis || track <= 0) { *ty = 0; *th = 0; return; }
    int h = (int)((long long)track * vis / total); if (h < 24) h = 24; if (h > track) h = track;
    int maxs = total - vis, room = track - h;
    scroll = fmv_iclamp(scroll, 0, maxs);
    *th = h; *ty = maxs > 0 ? (int)((long long)room * scroll / maxs) : 0;
}
/* The scroll position for a pointer at y (relative to the track top): the thumb centres on the pointer. */
static inline int fmv_sb_scroll_at(int track, int total, int vis, int y) {
    int ty, th; fmv_sb_thumb(track, total, vis, 0, &ty, &th);
    if (th == 0) return 0;
    int room = track - th, maxs = total - vis, pos = fmv_iclamp(y - th / 2, 0, room);
    if (room <= 0) return 0;
    return fmv_iclamp((int)(((long long)pos * maxs + room / 2) / room), 0, maxs);
}

/* ---------------------------------------------------------------- keyboard selection */
#define FMK_UP 1001
#define FMK_DOWN 1002
#define FMK_LEFT 1003
#define FMK_RIGHT 1004
#define FMK_HOME 1005
#define FMK_END 1006
#define FMK_DELETE 1007
#define FMK_PGUP 1008
#define FMK_PGDN 1009
/* The selection after a navigation key; sel < 0 means nothing is selected. Returns sel unchanged for other keys. */
static inline int fmv_nav(const FmLayout* L, int count, int sel, int key) {
    if (count <= 0) return -1;
    int cols = L->list_mode ? 1 : fmv_grid_cols(L), vis = fmv_vis_rows(L), step = 0;
    switch (key) {
        case FMK_UP: step = -cols; break;
        case FMK_DOWN: step = cols; break;
        case FMK_LEFT: if (L->list_mode) return sel; step = -1; break;
        case FMK_RIGHT: if (L->list_mode) return sel; step = 1; break;
        case FMK_PGUP: step = -vis * cols; break;
        case FMK_PGDN: step = vis * cols; break;
        case FMK_HOME: return 0;
        case FMK_END: return count - 1;
        default: return sel;
    }
    if (sel < 0) return key == FMK_UP || key == FMK_LEFT || key == FMK_PGUP ? count - 1 : 0;
    return fmv_iclamp(sel + step, 0, count - 1);
}

/* ---------------------------------------------------------------- where the window is (and back / forward) */
#define FMV_PATH_MAX 200
#define FMV_HIST 24
typedef struct { int mode, lib; char path[FMV_PATH_MAX]; } FmPlace;        /* path is relative to /ycfs: "" or "a/b" */
typedef struct { FmPlace st[FMV_HIST]; int n, pos; } FmHist;

static inline void fmv_pcopy(char* d, const char* s, int cap) { int i = 0; while (s[i] && i < cap - 1) { d[i] = s[i]; i++; } d[i] = 0; }
static inline int fmv_pstreq(const char* a, const char* b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static inline int fmv_place_eq(const FmPlace* a, const FmPlace* b) {
    return a->mode == b->mode && (a->mode == FMV_LIBRARY ? a->lib == b->lib : fmv_pstreq(a->path, b->path));
}
static inline void fmv_place_set(FmPlace* p, int mode, int lib, const char* path) { p->mode = mode; p->lib = lib; fmv_pcopy(p->path, path ? path : "", FMV_PATH_MAX); }
static inline void fmh_init(FmHist* h) { h->n = 0; h->pos = -1; }
static inline const FmPlace* fmh_cur(const FmHist* h) { return h->pos >= 0 ? &h->st[h->pos] : 0; }
/* Records a new place. Going to where you already are changes nothing; going somewhere new drops the forward list. */
static inline void fmh_push(FmHist* h, const FmPlace* p) {
    if (h->pos >= 0 && fmv_place_eq(&h->st[h->pos], p)) return;
    h->n = h->pos + 1;
    if (h->n == FMV_HIST) {                                           /* full: forget the oldest */
        for (int i = 1; i < h->n; i++) { h->st[i - 1].mode = h->st[i].mode; h->st[i - 1].lib = h->st[i].lib; fmv_pcopy(h->st[i - 1].path, h->st[i].path, FMV_PATH_MAX); }
        h->n--;
    }
    h->st[h->n].mode = p->mode; h->st[h->n].lib = p->lib; fmv_pcopy(h->st[h->n].path, p->path, FMV_PATH_MAX);
    h->n++; h->pos = h->n - 1;
}
static inline int fmh_can_back(const FmHist* h) { return h->pos > 0; }
static inline int fmh_can_fwd(const FmHist* h) { return h->pos >= 0 && h->pos < h->n - 1; }
static inline const FmPlace* fmh_back(FmHist* h) { if (!fmh_can_back(h)) return 0; h->pos--; return &h->st[h->pos]; }
static inline const FmPlace* fmh_fwd(FmHist* h) { if (!fmh_can_fwd(h)) return 0; h->pos++; return &h->st[h->pos]; }

/* The parent of a relative path: "a/b" -> "a", "a" -> "" (the disk); returns 0 when already at the disk. */
static inline int fmv_parent(const char* path, char* out, int cap) {
    int n = fmv_slen(path), last = -1;
    if (n == 0) { if (cap > 0) out[0] = 0; return 0; }
    for (int i = 0; i < n; i++) if (path[i] == '/') last = i;
    int keep = last < 0 ? 0 : last;
    int i = 0; while (i < keep && i < cap - 1) { out[i] = path[i]; i++; }
    out[i] = 0; return 1;
}
/* "/ycfs/a/b" or "a/b" style absolute path to the relative form: strips a leading "/ycfs" and slashes. */
static inline void fmv_rel(const char* abs, char* out, int cap) {
    const char* p = abs;
    if (p[0] == '/' && p[1] == 'y' && p[2] == 'c' && p[3] == 'f' && p[4] == 's' && (p[5] == '/' || p[5] == 0)) p += 5;
    while (*p == '/') p++;
    fmv_pcopy(out, p, cap);
    int n = fmv_slen(out); while (n > 0 && out[n - 1] == '/') out[--n] = 0;
}

/* ---------------------------------------------------------------- breadcrumb */
#define FMV_CRUMB_MAX 12            /* pieces the caller can be given */
#define FMV_CRUMB_ALL 104           /* every segment of the longest possible path (200 characters) plus the disk */
typedef struct {
    int x, w;                  /* relative to the address bar's left edge */
    char label[24];
    int plen;                  /* the crumb opens the first plen characters of the path (0 = the disk) */
} FmCrumb;
#define FMV_CRUMB_PAD 8
#define FMV_CRUMB_SEP 16

/* The clickable pieces of "Disk > a > b" that fit into `avail` pixels. When the path is too long the front is
 * folded into one "..." piece that opens the folder just before the first piece shown. Returns the piece count. */
static inline int fmv_crumbs(const char* path, int avail, FmCrumb* out, int max) {
    FmCrumb all[FMV_CRUMB_ALL]; int n = 0;
    fmv_pcopy(all[0].label, "Disk", 24); all[0].plen = 0; n = 1;
    int i = 0, len = fmv_slen(path);
    while (i < len && n < FMV_CRUMB_ALL) {
        int j = i; while (j < len && path[j] != '/') j++;
        int L = j - i, k = 0;
        if (L > 20) { for (; k < 19; k++) all[n].label[k] = path[i + k]; all[n].label[k++] = '~'; }
        else for (; k < L; k++) all[n].label[k] = path[i + k];
        all[n].label[k] = 0; all[n].plen = j; n++;
        i = j + 1;
    }
    int widths[FMV_CRUMB_ALL], first = 0;
    for (int c = 0; c < n; c++) widths[c] = fmv_slen(all[c].label) * FMV_CHAR_W + 2 * FMV_CRUMB_PAD;
    for (;;) {
        int pieces = (n - first) + (first > 0 ? 1 : 0), total = 0;
        for (int c = first; c < n; c++) total += widths[c] + (c > first ? FMV_CRUMB_SEP : 0);
        if (first > 0) total += 3 * FMV_CHAR_W + 2 * FMV_CRUMB_PAD + FMV_CRUMB_SEP;
        if ((total <= avail && pieces <= max) || first >= n - 1) break;   /* fits, or only the current folder is left */
        first++;
    }
    int m = 0, x = 0;
    if (first > 0 && m < max) {
        fmv_pcopy(out[m].label, "...", 24); out[m].plen = all[first - 1].plen;
        out[m].x = x; out[m].w = 3 * FMV_CHAR_W + 2 * FMV_CRUMB_PAD; x += out[m].w + FMV_CRUMB_SEP; m++;
    }
    for (int c = first; c < n && m < max; c++) {
        fmv_pcopy(out[m].label, all[c].label, 24); out[m].plen = all[c].plen;
        out[m].x = x; out[m].w = widths[c]; x += widths[c] + FMV_CRUMB_SEP; m++;
    }
    return m;
}
/* The crumb under x (relative to the bar's left edge); -1 for none. */
static inline int fmv_crumb_at(const FmCrumb* c, int n, int x) {
    for (int i = 0; i < n; i++) if (x >= c[i].x && x < c[i].x + c[i].w) return i;
    return -1;
}

/* ---------------------------------------------------------------- what kind of thing a file is */
enum { FMI_FOLDER = 0, FMI_PICTURE, FMI_MUSIC, FMI_VIDEO, FMI_DOC, FMI_ARCHIVE, FMI_CODE, FMI_FILE };
static inline int fmv_icon_kind(const char* name, int is_dir) {
    if (is_dir) return FMI_FOLDER;
    unsigned m = lib_classify(name);
    if (m & (1u << LIB_PICTURES)) return FMI_PICTURE;
    if (m & (1u << LIB_MUSIC)) return FMI_MUSIC;
    if (m & (1u << LIB_VIDEOS)) return FMI_VIDEO;
    if (m & (1u << LIB_ARCHIVES)) return FMI_ARCHIVE;
    if (m & (1u << LIB_DOCUMENTS)) return FMI_DOC;
    if (m & (1u << LIB_CODE)) return FMI_CODE;
    return FMI_FILE;
}
/* "Folder", "PNG picture", "MP3 audio", "TXT document", "ZIP archive", "C source", "File", "XYZ file" */
static inline void fmv_kind_label(const char* name, int is_dir, char* out, int cap) {
    int pos = 0;
    #define FMV_PUT(s) do { const char* _s = (s); while (*_s && pos < cap - 1) out[pos++] = *_s++; } while (0)
    if (is_dir) { FMV_PUT("Folder"); out[pos] = 0; return; }
    char ext[LIB_EXT_MAX + 1]; int e = lib_extension(name, ext);
    int k = fmv_icon_kind(name, 0);
    if (e == 0) { FMV_PUT("File"); out[pos] = 0; return; }
    for (int i = 0; i < e; i++) { char c = ext[i]; if (c >= 'a' && c <= 'z') c = (char)(c - 32); if (pos < cap - 1) out[pos++] = c; }
    FMV_PUT(" ");
    switch (k) {
        case FMI_PICTURE: FMV_PUT("picture"); break; case FMI_MUSIC: FMV_PUT("audio"); break; case FMI_VIDEO: FMV_PUT("video"); break;
        case FMI_DOC: FMV_PUT("document"); break; case FMI_ARCHIVE: FMV_PUT("archive"); break; case FMI_CODE: FMV_PUT("source"); break;
        default: FMV_PUT("file"); break;
    }
    out[pos] = 0;
    #undef FMV_PUT
}

/* ---------------------------------------------------------------- the status bar */
/* "31 items", "1 item", plus "  |  1 selected, 20.0 MB" and, while the library index is still being built,
 * "  |  indexing: 76 files". sel_size < 0 for a folder or nothing. */
static inline void fmv_status(char* out, int cap, int count, int nsel, long long sel_size, int scanning, int scan_files) {
    int pos = 0;
    #define FMV_PUT(s) do { const char* _s = (s); while (*_s && pos < cap - 1) out[pos++] = *_s++; } while (0)
    #define FMV_NUM(v) do { char _t[24]; int _n = fmz_put_u64(_t, 0, (unsigned long long)(v)); _t[_n] = 0; FMV_PUT(_t); } while (0)
    FMV_NUM(count); FMV_PUT(count == 1 ? " item" : " items");
    if (nsel > 0) {
        FMV_PUT("   |   "); FMV_NUM(nsel); FMV_PUT(" selected");
        if (sel_size >= 0) { char sz[24]; fmz_size((unsigned long long)sel_size, sz); FMV_PUT(", "); FMV_PUT(sz); }
    }
    if (scanning) { FMV_PUT("   |   indexing: "); FMV_NUM(scan_files); FMV_PUT(" files"); }
    out[pos] = 0;
    #undef FMV_PUT
    #undef FMV_NUM
}

/* ---------------------------------------------------------------- right-click menu */
enum { FMX_OPEN = 1, FMX_OPENLOC, FMX_NEWFOLDER, FMX_COPY, FMX_CUT, FMX_PASTE, FMX_RENAME, FMX_DELETE, FMX_PROPS, FMX_WALLPAPER, FMX_EXTRACT, FMX_RESTORE, FMX_EMPTY, FMX_AUTODEL, FMX_SEP = 99 };   /* FMX_AUTODEL: the Trash settings */
typedef struct { int id, enabled; } FmMenuItem;
#define FMV_MENU_MAX 12
#define FMV_MENU_W 184
#define FMV_MENU_ITEM_H 24
#define FMV_MENU_SEP_H 8
static inline const char* fmv_menu_label(int id) {
    switch (id) {
        case FMX_OPEN: return "Open"; case FMX_OPENLOC: return "Open file location"; case FMX_NEWFOLDER: return "New Folder";
        case FMX_COPY: return "Copy"; case FMX_CUT: return "Cut"; case FMX_PASTE: return "Paste"; case FMX_RENAME: return "Rename";
        case FMX_DELETE: return "Delete"; case FMX_PROPS: return "Properties"; case FMX_WALLPAPER: return "Set as wallpaper"; case FMX_EXTRACT: return "Extract here";
        case FMX_RESTORE: return "Restore"; case FMX_EMPTY: return "Empty Trash"; case FMX_AUTODEL: return "Trash settings"; default: return "";
    }
}
/* The entries for the current situation. In library / search results there is no folder to create things in or paste
 * into, and "Open file location" appears instead of "New Folder". */
static inline int fmv_menu_build(FmMenuItem* m, int result_mode, int has_sel, int has_clip) {
    int n = 0;
    m[n].id = FMX_OPEN; m[n].enabled = has_sel; n++;
    if (result_mode) { m[n].id = FMX_OPENLOC; m[n].enabled = has_sel; n++; }
    else             { m[n].id = FMX_NEWFOLDER; m[n].enabled = 1; n++; }
    m[n].id = FMX_SEP; m[n].enabled = 0; n++;
    m[n].id = FMX_COPY; m[n].enabled = has_sel; n++;
    m[n].id = FMX_CUT; m[n].enabled = has_sel; n++;
    m[n].id = FMX_PASTE; m[n].enabled = has_clip && !result_mode; n++;
    m[n].id = FMX_RENAME; m[n].enabled = has_sel; n++;
    m[n].id = FMX_DELETE; m[n].enabled = has_sel; n++;
    m[n].id = FMX_SEP; m[n].enabled = 0; n++;
    m[n].id = FMX_PROPS; m[n].enabled = has_sel; n++;
    return n;
}
/* Same, plus "Set as wallpaper" right under "Open" when the selected item is a picture (BMP / PNG / JPEG). */
static inline int fmv_menu_build_ex(FmMenuItem* m, int result_mode, int has_sel, int has_clip, int sel_is_image) {
    int n = fmv_menu_build(m, result_mode, has_sel, has_clip);
    if (!(has_sel && sel_is_image)) return n;
    for (int i = n; i > 1; i--) m[i] = m[i - 1];
    m[1].id = FMX_WALLPAPER; m[1].enabled = 1;
    return n + 1;
}
static inline int fmv_menu_h(const FmMenuItem* m, int n) { int h = 2; for (int i = 0; i < n; i++) h += m[i].id == FMX_SEP ? FMV_MENU_SEP_H : FMV_MENU_ITEM_H; return h; }
/* y offset of entry i inside the menu */
static inline int fmv_menu_y(const FmMenuItem* m, int i) { int y = 1; for (int k = 0; k < i; k++) y += m[k].id == FMX_SEP ? FMV_MENU_SEP_H : FMV_MENU_ITEM_H; return y; }
/* The entry under (px, py) for a menu whose top-left is (mx, my); -1 for none or a separator. */
static inline int fmv_menu_at(const FmMenuItem* m, int n, int mx, int my, int px, int py) {
    if (px < mx || px >= mx + FMV_MENU_W || py < my) return -1;
    for (int i = 0; i < n; i++) {
        int y = my + fmv_menu_y(m, i);
        if (m[i].id == FMX_SEP) continue;
        if (py >= y && py < y + FMV_MENU_ITEM_H) return i;
    }
    return -1;
}
/* Keeps a menu of size (w, h), wanted at (x, y), inside the box (bx, by, bw, bh). */
static inline void fmv_menu_place(int x, int y, int w, int h, int bx, int by, int bw, int bh, int* ox, int* oy) {
    if (x + w > bx + bw) x = bx + bw - w;
    if (y + h > by + bh) y = by + bh - h;
    if (x < bx) x = bx;
    if (y < by) y = by;
    *ox = x; *oy = y;
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#endif
