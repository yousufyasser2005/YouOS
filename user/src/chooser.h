/* chooser.h - view model of the "choose a file" mode of the File Manager (v39).
 *
 * A chooser is an ordinary File Manager window with three differences, all decided here so they can be tested on the host:
 *   1. a footer band at the bottom (what is selected, a Select button, a Cancel button);
 *   2. a FILTER: folders always, files only when the filter accepts the name (CH_F_IMAGE = bmp/png/jpg/jpeg);
 *   3. only navigation: no menu, no rename / delete / copy / paste.
 * Pure integer code, no libc.  The desktop glue (FMState.chooser, drawing, clicks, keys) lives in desktop.c; Notepad's
 * Open / Save dialogs can move onto this later by adding a filter value and a purpose. */
#ifndef CHOOSER_H
#define CHOOSER_H

#define CH_FOOTER_H   48
#define CH_BTN_W      96
#define CH_BTN_H      30
#define CH_PAD        12
#define CH_GAP         8
#define CH_LABEL_MAX  64

/* filters */
#define CH_F_NONE   0            /* not a chooser */
#define CH_F_IMAGE  1

/* what a click or key means */
#define CH_H_NONE    0
#define CH_H_FOOTER  1           /* on the footer but not on a button: swallowed, so it never reaches the file list */
#define CH_H_PICK    2
#define CH_H_CANCEL  3

#define CH_A_PASS    0           /* not ours: the File Manager handles the key as usual */
#define CH_A_PICK    1
#define CH_A_CANCEL  2
#define CH_A_SWALLOW 3           /* ours to ignore (a key that would change files) */

typedef struct { int x, y, w, h; } ChRect;
typedef struct { ChRect footer, label, pick, cancel; int label_cols; } ChLayout;

static inline int ch_in(const ChRect *r, int x, int y) { return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h; }

/* The window's content area (cw x ch) splits into the File Manager part (height ch_body_h) and the footer below it. */
static inline int ch_body_h(int ch) { int h = ch - CH_FOOTER_H; return h < 0 ? 0 : h; }

static inline void ch_layout(int cw, int ch, ChLayout *L) {
    int fy = ch_body_h(ch);
    L->footer.x = 0; L->footer.y = fy; L->footer.w = cw; L->footer.h = ch - fy;
    int by = fy + (CH_FOOTER_H - CH_BTN_H) / 2;
    L->cancel.w = CH_BTN_W; L->cancel.h = CH_BTN_H; L->cancel.y = by; L->cancel.x = cw - CH_PAD - CH_BTN_W;
    L->pick.w = CH_BTN_W;   L->pick.h = CH_BTN_H;   L->pick.y = by;   L->pick.x = L->cancel.x - CH_GAP - CH_BTN_W;
    L->label.x = CH_PAD; L->label.y = fy; L->label.h = CH_FOOTER_H;
    L->label.w = L->pick.x - CH_GAP - CH_PAD; if (L->label.w < 0) L->label.w = 0;
    L->label_cols = L->label.w / 8;
}

static inline int ch_hit(const ChLayout *L, int x, int y) {
    if (ch_in(&L->pick, x, y)) return CH_H_PICK;
    if (ch_in(&L->cancel, x, y)) return CH_H_CANCEL;
    if (ch_in(&L->footer, x, y)) return CH_H_FOOTER;
    return CH_H_NONE;
}

/* ---- the filter ---- */
static inline int ch_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
/* The extension after the LAST dot, lower-cased, compared with ext; a leading-dot-only or trailing-dot name has none. */
static inline int ch_has_ext(const char *name, const char *ext) {
    int len = 0, dot = -1;
    while (name[len]) { if (name[len] == '.') dot = len; len++; }
    if (dot <= 0 || dot == len - 1) return 0;
    int i = 0;
    while (ext[i]) { if (dot + 1 + i >= len || ch_lower((unsigned char)name[dot + 1 + i]) != ext[i]) return 0; i++; }
    return dot + 1 + i == len;
}
static inline int ch_is_image_name(const char *n) {
    return ch_has_ext(n, "bmp") || ch_has_ext(n, "png") || ch_has_ext(n, "jpg") || ch_has_ext(n, "jpeg");
}
/* What gets a thumbnail. GIF and WebP join the chooser only once the wallpaper can load them. */
static inline int ch_has_thumb(const char *n) { return ch_is_image_name(n) || ch_has_ext(n, "gif") || ch_has_ext(n, "webp"); }
static inline int ch_name_ok(int filter, const char *name) {
    if (filter == CH_F_IMAGE) return ch_is_image_name(name);
    return 1;
}
/* Does the list show this entry?  Folders always (so every folder can be browsed), files by the filter. */
static inline int ch_keep(int filter, int is_dir, const char *name) {
    if (filter == CH_F_NONE || is_dir) return 1;
    return ch_name_ok(filter, name);
}
/* Can the Select button / Enter pick this entry? Only a file the filter accepts. */
static inline int ch_can_pick(int filter, int has_sel, int is_dir, const char *name) {
    return filter != CH_F_NONE && has_sel && !is_dir && ch_name_ok(filter, name);
}

/* ---- footer text: "Selected: name" (the name shortened with "..." in the middle if it does not fit) or a hint ---- */
static inline int ch_put(char *o, int p, int cap, const char *s) { while (*s && p < cap - 1) o[p++] = *s++; o[p] = 0; return p; }
static inline void ch_label(char *out, int cap, int filter, int has_sel, int is_dir, const char *name, int cols) {
    if (cap < 1) return;
    out[0] = 0;
    if (cols < 4) return;
    if (cols > cap - 1) cols = cap - 1;
    if (!has_sel) { ch_put(out, 0, cols + 1, filter == CH_F_IMAGE ? "Pick a picture (BMP, PNG or JPEG)" : "Pick a file"); return; }
    if (is_dir) { ch_put(out, 0, cols + 1, "Double-click a folder to open it"); return; }
    if (!ch_name_ok(filter, name)) { ch_put(out, 0, cols + 1, "This file type cannot be chosen"); return; }
    static const char pre[] = "Selected: ";
    int pl = 10, nl = 0; while (name[nl]) nl++;
    if (pl + nl <= cols) { int p = ch_put(out, 0, cap, pre); ch_put(out, p, cap, name); return; }
    /* too long: keep the start and the end of the name (the end holds the extension) */
    int room = cols - pl - 3; if (room < 2) { ch_put(out, 0, cols + 1, "Selected"); return; }
    int tail = room / 2, head = room - tail, p = ch_put(out, 0, cap, pre);
    for (int i = 0; i < head; i++) out[p++] = name[i];
    out[p++] = '.'; out[p++] = '.'; out[p++] = '.';
    for (int i = 0; i < tail; i++) out[p++] = name[nl - tail + i];
    out[p] = 0;
}

/* ---- keys (searching is handled before this by the File Manager) ----
 * Enter picks when the selection can be picked (otherwise the File Manager opens the folder as usual), Esc cancels, and
 * the keys that would change files (Delete, Ctrl+C / X / V) are swallowed.  Navigation and typing pass through. */
static inline int ch_key(int filter, int ch, int ctrl, int can_pick, int delete_code) {
    if (filter == CH_F_NONE) return CH_A_PASS;
    if (ctrl) {
        if (ch == 'c' || ch == 'C' || ch == 'x' || ch == 'X' || ch == 'v' || ch == 'V') return CH_A_SWALLOW;
        return CH_A_PASS;
    }
    if (ch == 27) return CH_A_CANCEL;
    if (ch == '\n' || ch == '\r') return can_pick ? CH_A_PICK : CH_A_PASS;
    if (ch == delete_code) return CH_A_SWALLOW;
    return CH_A_PASS;
}
/* A double-click on an entry: pick it if it can be picked, otherwise do what the File Manager does (open a folder). */
static inline int ch_dblclick(int filter, int can_pick) { return filter != CH_F_NONE && can_pick ? CH_A_PICK : CH_A_PASS; }

/* The folder (relative to /ycfs, "" = the disk) the chooser opens in: the folder of the current wallpaper, or the disk. */
static inline void ch_start_dir(const char *wall_path, char *out, int cap) {
    static const char root[] = "/ycfs/";
    out[0] = 0;
    int i = 0; while (root[i]) { if (wall_path[i] != root[i]) return; i++; }
    int len = 0; while (wall_path[i + len]) len++;
    int last = -1; for (int k = 0; k < len; k++) if (wall_path[i + k] == '/') last = k;
    if (last <= 0 || last >= cap) return;                 /* a file directly on the disk: start at the disk */
    for (int k = 0; k < last; k++) out[k] = wall_path[i + k];
    out[last] = 0;
}

#endif
