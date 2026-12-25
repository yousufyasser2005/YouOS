/* setview.h -- the Settings window as pure geometry and logic: the page list on the left, the search box, what a click
 * hits, scrolling, the search itself and the keys. No drawing, no system calls, no libc (userspace has none), so
 * tests/host/setview_test.c and the desktop compile the same code. Same approach as fmview.h.
 *
 * All coordinates are RELATIVE to the window's content area (the part under the title bar); the desktop adds the
 * window's position. Layout:
 *
 *   +----------------+----------------------------------------------------+
 *   | [search     x] |  Page title                                         |  header (SV_HEAD_H)
 *   |                |  one-line description                               |
 *   |  Personalization+----------------------------------------------------+
 *   |  Display       |                                                  ^  |
 *   |  Sound         |   page content (drawn by the desktop),           #  |  body, scrolls vertically
 *   |  Network       |   or, while a search is typed, the matching      #  |
 *   |  ...           |   settings as a list                             v  |
 *   +----------------+----------------------------------------------------+
 *
 * Needs lineedit.h (included below; the includer defines LE_CLIP_SET / LE_CLIP_GET before the first include). */
#ifndef SETVIEW_H
#define SETVIEW_H

#include "lineedit.h"

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif

/* ---------------------------------------------------------------- geometry constants */
#define SV_MIN_W       640
#define SV_MIN_H       420
#define SV_DEF_W       760
#define SV_DEF_H       520
#define SV_SIDE_W      210
#define SV_PAD         12
#define SV_SEARCH_H    30
#define SV_CLEAR_W     22              /* the x button inside the search box */
#define SV_PAGE_ROW    32              /* 11 pages from y=54 end at 406 < SV_MIN_H */
#define SV_HEAD_H      64
#define SV_SCROLL_W    10
#define SV_RESULT_ROW  48
#define SV_RESULT_STEP 56
#define SV_WHEEL_PX    48              /* pixels per wheel notch */
#define SV_QMAX        40              /* search text buffer */
#define SV_MAX_RES     24

typedef struct { int x, y, w, h; } SvRect;
static inline int sv_in(const SvRect* r, int x, int y) { return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h; }
static inline int sv_imin(int a, int b) { return a < b ? a : b; }
static inline int sv_imax(int a, int b) { return a > b ? a : b; }
static inline int sv_iclamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline int sv_slen(const char* s) { int n = 0; while (s[n]) n++; return n; }

/* ---------------------------------------------------------------- pages and searchable settings */
enum { SV_P_PERSONAL = 0, SV_P_DISPLAY, SV_P_SOUND, SV_P_NETWORK, SV_P_DATETIME, SV_P_LANGUAGE, SV_P_USERS,
       SV_P_STORAGE, SV_P_FILES, SV_P_UPDATES, SV_P_INFO, SV_P_COUNT };

static const char* sv_page_label(int p) {
    switch (p) {
        case SV_P_PERSONAL: return "Personalization";
        case SV_P_DISPLAY:  return "Display";
        case SV_P_SOUND:    return "Sound";
        case SV_P_NETWORK:  return "Network";
        case SV_P_DATETIME: return "Date & time";
        case SV_P_LANGUAGE: return "Language";
        case SV_P_USERS:    return "Users & accounts";
        case SV_P_STORAGE:  return "Storage";
        case SV_P_FILES:    return "Files";
        case SV_P_UPDATES:  return "Updates";
        case SV_P_INFO:     return "Info";
        default: return "";
    }
}
static const char* sv_page_blurb(int p) {
    switch (p) {
        case SV_P_PERSONAL: return "Accent color, wallpaper and fonts";
        case SV_P_DISPLAY:  return "Screen resolution and scale";
        case SV_P_SOUND:    return "Volume and audio devices";
        case SV_P_NETWORK:  return "Wi-Fi, Bluetooth, Ethernet and VPN";
        case SV_P_DATETIME: return "Date, time and time zone";
        case SV_P_LANGUAGE: return "System language, input languages and keyboard layout";
        case SV_P_USERS:    return "Accounts and passwords";
        case SV_P_STORAGE:  return "Disk usage";
        case SV_P_FILES:    return "How file sizes are shown";
        case SV_P_UPDATES:  return "YouOS and driver updates";
        case SV_P_INFO:     return "About this device and its hardware";
        default: return "";
    }
}

typedef struct { const char* title; int page; const char* keys; } SvItem;
static const SvItem SV_ITEMS[] = {
    { "Accent color",            SV_P_PERSONAL, "colour theme highlight blue green purple orange red gold" },
    { "Wallpaper",               SV_P_PERSONAL, "background picture image desktop photo choose" },
    { "Fonts",                   SV_P_PERSONAL, "typeface text size" },
    { "Clock format",            SV_P_DATETIME, "24-hour 12-hour am pm" },
    { "Show seconds",            SV_P_DATETIME, "clock seconds" },
    { "Set date and time",       SV_P_DATETIME, "manual clock calendar" },
    { "Set time automatically",  SV_P_DATETIME, "network ntp internet sync" },
    { "Time zone",               SV_P_DATETIME, "location region utc offset" },
    { "Resolution",              SV_P_DISPLAY,  "screen size pixels framebuffer" },
    { "Scale",                   SV_P_DISPLAY,  "zoom interface size ui" },
    { "Volume",                  SV_P_SOUND,    "loud quiet mute speaker audio" },
    { "Output device",           SV_P_SOUND,    "speaker headphones ac97 audio" },
    { "Wi-Fi",                   SV_P_NETWORK,  "wlan wireless internet" },
    { "Bluetooth",               SV_P_NETWORK,  "wireless devices pair" },
    { "Ethernet",                SV_P_NETWORK,  "lan cable wired internet" },
    { "VPN",                     SV_P_NETWORK,  "tunnel private network" },
    { "System language",         SV_P_LANGUAGE, "display language english arabic" },
    { "Input languages",         SV_P_LANGUAGE, "keyboard languages typing" },
    { "Keyboard layout",         SV_P_LANGUAGE, "keys us qwerty azerty arabic" },
    { "Account setup",           SV_P_USERS,    "user name login" },
    { "Password",                SV_P_USERS,    "youdo lock secret change" },
    { "Disk usage",              SV_P_STORAGE,  "space free used capacity ycfs drive" },
    { "File size units",         SV_P_FILES,    "decimal binary kb kib mb mib gb gib" },
    { "YouOS updates",           SV_P_UPDATES,  "upgrade version new release" },
    { "Driver updates",          SV_P_UPDATES,  "hardware devices" },
    { "About this device",       SV_P_INFO,     "version build youos name" },
    { "Processor",               SV_P_INFO,     "cpu cores model vendor cpuid" },
    { "Memory",                  SV_P_INFO,     "ram installed" },
    { "Graphics",                SV_P_INFO,     "display adapter framebuffer video" },
    { "Virtual machine",         SV_P_INFO,     "hypervisor qemu kvm vm" },
};
#define SV_NITEMS ((int)(sizeof SV_ITEMS / sizeof SV_ITEMS[0]))

static char sv__lc(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
/* is `term` (lower case, length tn) inside `hay` (any case)? */
static int sv__has(const char* hay, const char* term, int tn) {
    if (tn == 0) return 1;
    for (int i = 0; hay[i]; i++) {
        int k = 0;
        while (k < tn && hay[i + k] && sv__lc(hay[i + k]) == term[k]) k++;
        if (k == tn) return 1;
    }
    return 0;
}

typedef struct { int item, page; } SvResult;

/* Matches every blank-separated word of `q` (at most 4, any case) against "title", "title + keywords + page name".
 * Items whose TITLE contains every word come first, then the others, both in table order. Returns how many were
 * stored (at most `max`). An empty / blank query matches nothing. */
static int sv_search(const char* q, SvResult* out, int max) {
    char term[4][SV_QMAX + 1]; int tn[4]; int nt = 0;
    for (int i = 0; q[i] && nt < 4;) {
        while (q[i] == ' ') i++;
        if (!q[i]) break;
        int k = 0;
        while (q[i] && q[i] != ' ' && k < SV_QMAX) term[nt][k++] = sv__lc(q[i++]);
        while (q[i] && q[i] != ' ') i++;                    /* ignore the rest of an over-long word */
        term[nt][k] = 0; tn[nt++] = k;
    }
    if (nt == 0) return 0;
    int n = 0;
    for (int tier = 0; tier < 2; tier++) {
        for (int i = 0; i < SV_NITEMS && n < max; i++) {
            int all_title = 1, all_any = 1;
            for (int t = 0; t < nt; t++) {
                int in_title = sv__has(SV_ITEMS[i].title, term[t], tn[t]);
                int in_any = in_title || sv__has(SV_ITEMS[i].keys, term[t], tn[t]) || sv__has(sv_page_label(SV_ITEMS[i].page), term[t], tn[t]);
                if (!in_title) all_title = 0;
                if (!in_any) all_any = 0;
            }
            if (tier == 0 ? all_title : (all_any && !all_title)) { out[n].item = i; out[n].page = SV_ITEMS[i].page; n++; }
        }
    }
    return n;
}

/* ---------------------------------------------------------------- state */
typedef struct {
    int  page;                         /* the page shown (when no search is typed) */
    int  scroll[SV_P_COUNT];           /* body scroll per page, in pixels */
    char qbuf[SV_QMAX + 1];
    LineEdit q;                        /* the search box (points into qbuf: initialise in place with sv_init) */
    int  q_focus;                      /* the search box has the keyboard */
    SvResult res[SV_MAX_RES];
    int  nres, sel_res, res_scroll;    /* search results, the highlighted one, their scroll */
} SvState;

static void sv_refresh(SvState* s) {
    s->nres = sv_search(s->qbuf, s->res, SV_MAX_RES);
    s->sel_res = 0; s->res_scroll = 0;
}
static void sv_init(SvState* s) {
    s->page = SV_P_PERSONAL;
    for (int i = 0; i < SV_P_COUNT; i++) s->scroll[i] = 0;
    le_init(&s->q, s->qbuf, SV_QMAX + 1, 0);
    s->q_focus = 0; s->nres = 0; s->sel_res = 0; s->res_scroll = 0;
}
static int sv_searching(const SvState* s) { return s->q.len > 0; }
static void sv_clear_search(SvState* s) { le_set(&s->q, ""); s->q_focus = 0; sv_refresh(s); }
static void sv_open_page(SvState* s, int p) {
    if (p < 0 || p >= SV_P_COUNT) return;
    s->page = p; s->scroll[p] = 0; sv_clear_search(s);
}

/* ---------------------------------------------------------------- layout */
typedef struct {
    SvRect side, search, clear, list;  /* sidebar, search box, its x button, the page list area */
    SvRect head, body;                 /* content header, content body (without the scrollbar) */
    SvRect track;                      /* scrollbar track (always reserved at the body's right edge) */
    int cw, ch;
} SvLayout;

static void sv_layout(int cw, int ch, SvLayout* L) {
    if (cw < SV_MIN_W) cw = SV_MIN_W;
    if (ch < SV_MIN_H) ch = SV_MIN_H;
    L->cw = cw; L->ch = ch;
    L->side.x = 0; L->side.y = 0; L->side.w = SV_SIDE_W; L->side.h = ch;
    L->search.x = SV_PAD; L->search.y = SV_PAD; L->search.w = SV_SIDE_W - 2 * SV_PAD; L->search.h = SV_SEARCH_H;
    L->clear.w = SV_CLEAR_W; L->clear.h = SV_SEARCH_H - 8;
    L->clear.x = L->search.x + L->search.w - SV_CLEAR_W - 4; L->clear.y = L->search.y + 4;
    L->list.x = 0; L->list.y = SV_PAD + SV_SEARCH_H + SV_PAD; L->list.w = SV_SIDE_W; L->list.h = ch - L->list.y;
    L->head.x = SV_SIDE_W; L->head.y = 0; L->head.w = cw - SV_SIDE_W; L->head.h = SV_HEAD_H;
    L->body.x = SV_SIDE_W; L->body.y = SV_HEAD_H; L->body.w = cw - SV_SIDE_W - SV_SCROLL_W; L->body.h = ch - SV_HEAD_H;
    L->track.x = cw - SV_SCROLL_W; L->track.y = SV_HEAD_H; L->track.w = SV_SCROLL_W; L->track.h = ch - SV_HEAD_H;
}
static SvRect sv_page_rect(const SvLayout* L, int i) {
    SvRect r; r.x = 8; r.y = L->list.y + i * SV_PAGE_ROW; r.w = SV_SIDE_W - 16; r.h = SV_PAGE_ROW - 2; return r;
}
/* row i of the search results, `scroll` pixels scrolled */
static SvRect sv_result_rect(const SvLayout* L, int i, int scroll) {
    SvRect r; r.x = L->body.x + 16; r.y = L->body.y + 12 + i * SV_RESULT_STEP - scroll; r.w = L->body.w - 32; r.h = SV_RESULT_ROW; return r;
}
static int sv_results_height(int n) { return n <= 0 ? 0 : 12 + n * SV_RESULT_STEP + 4; }

/* ---------------------------------------------------------------- scrolling */
static int sv_max_scroll(const SvLayout* L, int content_h) { return sv_imax(0, content_h - L->body.h); }
static int sv_clamp_scroll(const SvLayout* L, int content_h, int scroll) { return sv_iclamp(scroll, 0, sv_max_scroll(L, content_h)); }
/* the scrollbar thumb; returns 0 (and an empty rect) when everything fits */
static int sv_thumb(const SvLayout* L, int content_h, int scroll, SvRect* t) {
    int ms = sv_max_scroll(L, content_h);
    t->x = L->track.x; t->w = L->track.w; t->y = L->track.y; t->h = 0;
    if (ms <= 0 || content_h <= 0) return 0;
    int th = sv_imax(24, (int)((long long)L->track.h * L->body.h / content_h));
    if (th > L->track.h) th = L->track.h;
    t->h = th;
    t->y = L->track.y + (int)((long long)(L->track.h - th) * sv_iclamp(scroll, 0, ms) / ms);
    return 1;
}
/* mouse y inside the track (centre of the thumb) -> scroll position */
static int sv_scroll_from_y(const SvLayout* L, int content_h, int y) {
    SvRect t; int ms = sv_max_scroll(L, content_h);
    if (!sv_thumb(L, content_h, 0, &t)) return 0;
    int span = L->track.h - t.h;
    if (span <= 0) return 0;
    int pos = y - L->track.y - t.h / 2;
    return sv_iclamp((int)((long long)ms * sv_iclamp(pos, 0, span) / span), 0, ms);
}
/* the scrollable height that applies now: the results' while searching, else the page's (`page_h`, from the desktop) */
static int sv_cur_content_h(const SvState* s, int page_h) { return sv_searching(s) ? sv_results_height(s->nres) : page_h; }
/* the scroll position that is shown now: the results' while searching, else the page's */
static int sv_cur_scroll(const SvState* s) { return sv_searching(s) ? s->res_scroll : s->scroll[s->page]; }
static void sv_set_scroll(SvState* s, int v) { if (sv_searching(s)) s->res_scroll = v; else s->scroll[s->page] = v; }
/* wheel: notches > 0 scrolls down */
static void sv_wheel(SvState* s, const SvLayout* L, int page_h, int notches) {
    sv_set_scroll(s, sv_clamp_scroll(L, sv_cur_content_h(s, page_h), sv_cur_scroll(s) + notches * SV_WHEEL_PX));
}

/* ---------------------------------------------------------------- hit testing */
enum { SV_H_NONE = 0, SV_H_SEARCH, SV_H_CLEAR, SV_H_PAGE, SV_H_RESULT, SV_H_THUMB, SV_H_TRACK, SV_H_BODY, SV_H_HEAD };
typedef struct { int kind, idx; } SvHit;

static SvHit sv_hit(const SvLayout* L, const SvState* s, int content_h, int x, int y) {
    SvHit h; h.kind = SV_H_NONE; h.idx = -1;
    if (sv_in(&L->search, x, y)) {
        if (s->q.len > 0 && sv_in(&L->clear, x, y)) h.kind = SV_H_CLEAR; else h.kind = SV_H_SEARCH;
        return h;
    }
    if (x < SV_SIDE_W) {
        for (int i = 0; i < SV_P_COUNT; i++) { SvRect r = sv_page_rect(L, i); if (sv_in(&r, x, y)) { h.kind = SV_H_PAGE; h.idx = i; return h; } }
        return h;
    }
    if (sv_in(&L->head, x, y)) { h.kind = SV_H_HEAD; return h; }
    if (sv_in(&L->track, x, y)) {
        SvRect t; int ch2 = sv_cur_content_h(s, content_h);
        if (sv_thumb(L, ch2, sv_cur_scroll(s), &t) && y >= t.y && y < t.y + t.h) h.kind = SV_H_THUMB; else h.kind = SV_H_TRACK;
        return h;
    }
    if (sv_in(&L->body, x, y)) {
        if (sv_searching(s)) {
            for (int i = 0; i < s->nres; i++) {
                SvRect r = sv_result_rect(L, i, s->res_scroll);
                if (r.y + r.h > L->body.y && r.y < L->body.y + L->body.h && sv_in(&r, x, y)) { h.kind = SV_H_RESULT; h.idx = i; return h; }
            }
        }
        h.kind = SV_H_BODY;
    }
    return h;
}

/* ---------------------------------------------------------------- keys */
enum { SV_K_NONE = 0, SV_K_USED, SV_K_OPENED };    /* what a key did: nothing, changed the view, opened a page (s->page) */
#define SV_KEY_UP   1001
#define SV_KEY_DOWN 1002
#define SV_KEY_ESC  27

static void sv__keep_sel_visible(SvState* s, const SvLayout* L) {
    int top = 12 + s->sel_res * SV_RESULT_STEP, bot = top + SV_RESULT_ROW;
    if (top < s->res_scroll) s->res_scroll = top - 12;
    if (bot > s->res_scroll + L->body.h) s->res_scroll = bot - L->body.h + 4;
    s->res_scroll = sv_clamp_scroll(L, sv_results_height(s->nres), s->res_scroll);
}

/* One key press with modifiers (codes as in lineedit.h / sys_keyev). Typing a printable character while the search box
 * does not have the keyboard starts a search; Ctrl+F focuses the box. */
static int sv_key(SvState* s, const SvLayout* L, int ch, int shift, int ctrl) {
    if (ctrl && (ch == 'f' || ch == 'F')) { s->q_focus = 1; return SV_K_USED; }
    if (ch == SV_KEY_ESC) {
        if (s->q.len > 0 || s->q_focus) { sv_clear_search(s); return SV_K_USED; }
        return SV_K_NONE;
    }
    if (!s->q_focus && !ctrl) {
        if ((ch == SV_KEY_UP || ch == SV_KEY_DOWN) && !sv_searching(s)) {   /* while results are shown the arrows move through them */
            int p = s->page + (ch == SV_KEY_DOWN ? 1 : -1);
            if (p < 0 || p >= SV_P_COUNT) return SV_K_USED;
            sv_open_page(s, p); return SV_K_OPENED;
        }
        if (ch > 32 && le_is_text(ch)) { s->q_focus = 1; }               /* fall through: the character goes into the box */
        else if (!((ch == SV_KEY_UP || ch == SV_KEY_DOWN || ch == '\n' || ch == '\r') && sv_searching(s))) return SV_K_NONE;
    }
    if (sv_searching(s) || s->q_focus) {
        if (ch == '\n' || ch == '\r') {
            if (sv_searching(s) && s->nres > 0) { int pg = s->res[s->sel_res].page; sv_open_page(s, pg); return SV_K_OPENED; }
            return SV_K_USED;
        }
        if (ch == SV_KEY_DOWN || ch == SV_KEY_UP) {
            if (s->nres > 0) { s->sel_res = sv_iclamp(s->sel_res + (ch == SV_KEY_DOWN ? 1 : -1), 0, s->nres - 1); sv__keep_sel_visible(s, L); }
            return SV_K_USED;
        }
    }
    char before[SV_QMAX + 1]; int bl = s->q.len;
    for (int i = 0; i <= bl; i++) before[i] = s->qbuf[i];
    if (le_key(&s->q, ch, shift, ctrl)) {
        int same = bl == s->q.len; for (int i = 0; same && i < bl; i++) if (before[i] != s->qbuf[i]) same = 0;
        if (!same) sv_refresh(s);                                  /* moving the caret must not reset the highlighted result */
        return SV_K_USED;
    }
    return SV_K_NONE;
}

/* A click. Returns SV_K_OPENED when it opened a page, SV_K_USED when it changed the view (focus, clear, scroll). */
static int sv_click(SvState* s, const SvLayout* L, int content_h, int x, int y) {
    SvHit h = sv_hit(L, s, content_h, x, y);
    switch (h.kind) {
        case SV_H_SEARCH: s->q_focus = 1; return SV_K_USED;
        case SV_H_CLEAR:  sv_clear_search(s); return SV_K_USED;
        case SV_H_PAGE:   sv_open_page(s, h.idx); return SV_K_OPENED;
        case SV_H_RESULT: { int pg = s->res[h.idx].page; sv_open_page(s, pg); return SV_K_OPENED; }
        case SV_H_TRACK: {                                         /* a click in the track jumps there */
            int ch2 = sv_cur_content_h(s, content_h);
            sv_set_scroll(s, sv_scroll_from_y(L, ch2, y)); return SV_K_USED; }
        case SV_H_BODY: case SV_H_HEAD: s->q_focus = 0; return SV_K_NONE;
        default: return SV_K_NONE;
    }
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#endif /* SETVIEW_H */
