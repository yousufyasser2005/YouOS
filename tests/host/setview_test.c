/* Host test for user/src/setview.h: the Settings window's layout, search, hit-testing, scrolling and keys. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static char fake_clip[256]; static int fake_len;
#define LE_CLIP_SET(b, n) do { memcpy(fake_clip, (b), (n)); fake_len = (n); } while (0)
#define LE_CLIP_GET(b, m) ((fake_len > (m) ? memcpy((b), fake_clip, (m)) : memcpy((b), fake_clip, fake_len)), (fake_len > (m) ? (m) : fake_len))
#include "user/src/setview.h"

static int fails = 0, checks = 0;
static void ck(int c, const char *m) { checks++; if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); fails++; } }
static SvState S; static SvLayout L; static SvResult R[SV_MAX_RES];
static const char *title_of(int i) { return SV_ITEMS[R[i].item].title; }
static void typ(const char *t) { for (; *t; t++) sv_key(&S, &L, (unsigned char)*t, 0, 0); }
static void reset(void) { sv_init(&S); sv_layout(SV_DEF_W, SV_DEF_H, &L); }
static int cx(const SvRect *r) { return r->x + r->w / 2; }
static int cy(const SvRect *r) { return r->y + r->h / 2; }

int main(void) {
    /* ---- pages and the table ---- */
    { int ok = 1; for (int p = 0; p < SV_P_COUNT; p++) if (!sv_slen(sv_page_label(p)) || !sv_slen(sv_page_blurb(p))) ok = 0;
      ck(ok && sv_page_label(SV_P_COUNT)[0] == 0 && sv_page_label(-1)[0] == 0 && sv_page_blurb(99)[0] == 0, "every page has a label and a description; out-of-range ones are empty");
      ck(SV_P_COUNT == 11, "11 pages");
      int seen[SV_P_COUNT] = { 0 }, valid = 1; for (int i = 0; i < SV_NITEMS; i++) { if (SV_ITEMS[i].page < 0 || SV_ITEMS[i].page >= SV_P_COUNT || !sv_slen(SV_ITEMS[i].title)) valid = 0; else seen[SV_ITEMS[i].page] = 1; }
      int all = 1; for (int p = 0; p < SV_P_COUNT; p++) if (!seen[p]) all = 0;
      ck(valid && all && SV_NITEMS >= 25, "every searchable item names a real page, and every page can be reached by search"); }

    /* ---- search ---- */
    ck(sv_search("", R, SV_MAX_RES) == 0 && sv_search("   ", R, SV_MAX_RES) == 0, "an empty or blank query matches nothing");
    { int n = sv_search("wall", R, SV_MAX_RES); ck(n >= 1 && !strcmp(title_of(0), "Wallpaper") && R[0].page == SV_P_PERSONAL, "'wall' finds Wallpaper first, on the Personalization page"); }
    { int a = sv_search("WALL", R, SV_MAX_RES); SvResult r0 = R[0]; int b = sv_search("wAlL", R, SV_MAX_RES); ck(a == b && r0.item == R[0].item && a >= 1, "search ignores case"); }
    { int n = sv_search("colour", R, SV_MAX_RES); ck(n == 1 && !strcmp(title_of(0), "Accent color"), "'colour' finds Accent color through its keywords"); }
    { int n = sv_search("network", R, SV_MAX_RES); int pg = 0; for (int i = 0; i < n; i++) if (R[i].page == SV_P_NETWORK) pg++;
      ck(n >= 4 && pg >= 4, "'network' finds the Network items (Wi-Fi, Bluetooth, Ethernet, VPN) through the page name"); }
    { int n = sv_search("wi", R, SV_MAX_RES); ck(n >= 1 && !strcmp(title_of(0), "Wi-Fi"), "title matches rank before keyword matches ('wi' -> Wi-Fi first)"); }
    { int n = sv_search("time", R, SV_MAX_RES); ck(n == 5 && !strcmp(title_of(0), "Set date and time") && !strcmp(title_of(1), "Set time automatically") && !strcmp(title_of(2), "Time zone") && !strcmp(title_of(3), "Clock format") && !strcmp(title_of(4), "Show seconds"),
        "'time': items with 'time' in the title first (table order), then the other Date & time items"); }
    { int n = sv_search("clock seconds", R, SV_MAX_RES); ck(n == 1 && !strcmp(title_of(0), "Show seconds"), "several words must ALL match ('clock seconds' -> Show seconds only)"); }
    { int n = sv_search("time zone", R, SV_MAX_RES); ck(n == 1 && !strcmp(title_of(0), "Time zone"), "'time zone' -> exactly Time zone"); }
    ck(sv_search("zzzzqq", R, SV_MAX_RES) == 0, "nothing matches nonsense");
    { int n = sv_search("e", R, 3); ck(n == 3, "the result list is capped at max"); }
    { SvResult big[SV_MAX_RES + 4]; memset(big, 0x5A, sizeof big); int n = sv_search("e", big, SV_MAX_RES); int sentinel = 1; for (int i = SV_MAX_RES; i < SV_MAX_RES + 4; i++) if (((unsigned char*)&big[i])[0] != 0x5A) sentinel = 0; ck(n == SV_MAX_RES && sentinel, "'e' fills exactly SV_MAX_RES results and writes nothing beyond"); }
    { char longw[100]; memset(longw, 'a', 99); longw[99] = 0; ck(sv_search(longw, R, SV_MAX_RES) == 0, "a 99-letter word is handled (no overflow, no match)"); }
    ck(sv_search("a b c d e f g", R, SV_MAX_RES) >= 0, "more than four words: the extra ones are ignored, no crash");
    { int n1 = sv_search("  wall  ", R, SV_MAX_RES), n2 = sv_search("wall", R, SV_MAX_RES); ck(n1 == n2 && n1 >= 1, "extra blanks around words do not matter"); }

    /* ---- layout ---- */
    reset();
    ck(L.cw == 760 && L.ch == 520 && L.side.w == SV_SIDE_W && L.head.x == SV_SIDE_W && L.head.w == 760 - SV_SIDE_W && L.body.x == SV_SIDE_W && L.body.y == SV_HEAD_H, "default 760x520: sidebar, header and body are where they should be");
    ck(L.body.w + SV_SCROLL_W + SV_SIDE_W == 760 && L.track.x == L.body.x + L.body.w && L.track.h == L.body.h && L.body.h == 520 - SV_HEAD_H, "body + scrollbar + sidebar fill the width; the track is as tall as the body");
    ck(L.search.x >= 0 && L.search.x + L.search.w <= SV_SIDE_W && L.clear.x >= L.search.x && L.clear.x + L.clear.w <= L.search.x + L.search.w && L.clear.y >= L.search.y && L.clear.y + L.clear.h <= L.search.y + L.search.h, "the search box is inside the sidebar and its x button inside the box");
    sv_layout(100, 100, &L); ck(L.cw == SV_MIN_W && L.ch == SV_MIN_H, "a window smaller than the minimum is laid out at the minimum");
    { int fits = 1, disjoint = 1; for (int i = 0; i < SV_P_COUNT; i++) { SvRect r = sv_page_rect(&L, i); if (r.y < L.list.y || r.y + r.h > L.ch || r.x < 0 || r.x + r.w > SV_SIDE_W) fits = 0; if (i) { SvRect q = sv_page_rect(&L, i - 1); if (q.y + q.h > r.y) disjoint = 0; } }
      ck(fits && disjoint, "at the MINIMUM size all 11 page rows fit in the sidebar and do not overlap"); }

    /* ---- hit testing ---- */
    reset();
    for (int p = 0; p < SV_P_COUNT; p++) { SvRect r = sv_page_rect(&L, p); SvHit h = sv_hit(&L, &S, 1000, cx(&r), cy(&r)); if (h.kind != SV_H_PAGE || h.idx != p) { ck(0, "page row hit"); break; } if (p == SV_P_COUNT - 1) ck(1, "the centre of every page row hits that page"); }
    { SvRect r = sv_page_rect(&L, 0); SvHit h = sv_hit(&L, &S, 1000, r.x + r.w, cy(&r)); ck(h.kind != SV_H_PAGE, "just right of a page row is not that page"); h = sv_hit(&L, &S, 1000, r.x - 1, cy(&r)); ck(h.kind != SV_H_PAGE, "just left of a page row is not that page"); }
    { SvHit h = sv_hit(&L, &S, 1000, cx(&L.search), cy(&L.search)); ck(h.kind == SV_H_SEARCH, "the search box");
      h = sv_hit(&L, &S, 1000, cx(&L.clear), cy(&L.clear)); ck(h.kind == SV_H_SEARCH, "the x button does not exist while the box is empty (it is part of the box)"); }
    typ("w"); { SvHit h = sv_hit(&L, &S, 1000, cx(&L.clear), cy(&L.clear)); ck(h.kind == SV_H_CLEAR, "...but hits as 'clear' once there is text"); h = sv_hit(&L, &S, 1000, L.search.x + 4, cy(&L.search)); ck(h.kind == SV_H_SEARCH, "the rest of the box is still the box"); }
    reset();
    { SvHit h = sv_hit(&L, &S, 1000, SV_SIDE_W + 50, 20); ck(h.kind == SV_H_HEAD, "the header"); h = sv_hit(&L, &S, 1000, SV_SIDE_W + 50, 200); ck(h.kind == SV_H_BODY, "the body");
      h = sv_hit(&L, &S, 200, L.track.x + 2, L.track.y + 10); ck(h.kind == SV_H_TRACK, "the scrollbar track when everything fits (no thumb)");
      h = sv_hit(&L, &S, 2000, L.track.x + 2, L.track.y + 2); ck(h.kind == SV_H_THUMB, "the thumb at the top when the content is taller");
      h = sv_hit(&L, &S, 2000, L.track.x + 2, L.track.y + L.track.h - 2); ck(h.kind == SV_H_TRACK, "the track below the thumb");
      h = sv_hit(&L, &S, 2000, 2, L.ch - 2); ck(h.kind == SV_H_NONE, "empty sidebar space below the pages"); h = sv_hit(&L, &S, 2000, SV_SIDE_W - 1, 500); ck(h.kind != SV_H_BODY, "the last sidebar column is not the body"); }

    /* ---- scrolling ---- */
    ck(SV_RESULT_STEP > SV_RESULT_ROW && SV_WHEEL_PX > 0, "result rows have a gap between them; the wheel moves");
    ck(sv_results_height(0) == 0 && sv_results_height(3) == 12 + 3 * SV_RESULT_STEP + 4 && sv_results_height(-2) == 0, "results height: 0 for none, 12 above + n rows + 4 below");
    reset(); { int n = 10, need = sv_results_height(n), ms = sv_max_scroll(&L, need); SvRect last = sv_result_rect(&L, n - 1, ms);
      ck(last.y + last.h + 4 <= L.body.y + L.body.h && last.y + last.h + 4 > L.body.y + L.body.h - SV_RESULT_STEP, "scrolled to the end, the last result is fully visible with a margin below it"); }
    reset();
    ck(sv_max_scroll(&L, 100) == 0 && sv_max_scroll(&L, L.body.h) == 0 && sv_max_scroll(&L, L.body.h + 1) == 1, "max scroll: 0 when the content fits, content - body otherwise");
    sv_wheel(&S, &L, 1000, 1); ck(S.scroll[SV_P_PERSONAL] == SV_WHEEL_PX, "one wheel notch down scrolls SV_WHEEL_PX");
    sv_wheel(&S, &L, 1000, -5); ck(S.scroll[SV_P_PERSONAL] == 0, "scrolling past the top stops at 0");
    sv_wheel(&S, &L, 1000, 100); ck(S.scroll[SV_P_PERSONAL] == 1000 - L.body.h, "scrolling past the bottom stops at the maximum");
    sv_wheel(&S, &L, 100, 3); ck(S.scroll[SV_P_PERSONAL] == 0, "content that fits clamps the scroll back to 0");
    { SvRect t; ck(!sv_thumb(&L, 200, 0, &t) && t.h == 0, "no thumb when everything fits");
      ck(sv_thumb(&L, 2000, 0, &t) && t.y == L.track.y && t.h >= 24 && t.h < L.track.h, "thumb at the top for scroll 0");
      int ms = sv_max_scroll(&L, 2000); sv_thumb(&L, 2000, ms, &t); ck(t.y + t.h == L.track.y + L.track.h, "thumb touches the bottom at the maximum scroll");
      sv_thumb(&L, 2000, ms / 2, &t); int mid = L.track.y + (L.track.h - t.h) / 2; ck(abs(t.y - mid) <= 1, "thumb is in the middle at half scroll");
      sv_thumb(&L, 2000, ms + 5000, &t); ck(t.y + t.h == L.track.y + L.track.h, "a scroll beyond the end is shown as the end (thumb clamped)");
      sv_thumb(&L, 2000, -300, &t); ck(t.y == L.track.y, "a negative scroll is shown as the top");
      sv_thumb(&L, 1000000, 0, &t); ck(t.h == 24, "a very tall page keeps a thumb of at least 24 px");
      sv_thumb(&L, L.body.h + 1, 0, &t); ck(t.h <= L.track.h && t.h > L.track.h - 5, "a page one pixel too tall has an almost full-height thumb");
      int good = 1; for (int s0 = 0; s0 <= ms; s0 += 37) { sv_thumb(&L, 2000, s0, &t); int back = sv_scroll_from_y(&L, 2000, t.y + t.h / 2); if (abs(back - s0) > ms / (L.track.h - t.h) + 2) good = 0; }
      ck(good, "dragging the thumb is the inverse of showing it (within a pixel of rounding)");
      ck(sv_scroll_from_y(&L, 2000, -50) == 0 && sv_scroll_from_y(&L, 2000, 99999) == ms && sv_scroll_from_y(&L, 100, 100) == 0, "a drag above or below the track clamps; content that fits gives 0"); }
    reset(); sv_wheel(&S, &L, 1000, 3); sv_open_page(&S, SV_P_SOUND); sv_wheel(&S, &L, 1000, 2); sv_open_page(&S, SV_P_PERSONAL);
    ck(S.scroll[SV_P_PERSONAL] == 0 && S.page == SV_P_PERSONAL, "opening a page starts it at the top");

    /* ---- the keyboard and clicks ---- */
    reset();
    ck(sv_key(&S, &L, 'w', 0, 0) == SV_K_USED && S.q_focus && S.q.len == 1, "typing a letter with no search active starts a search and focuses the box");
    typ("all"); ck(!strcmp(S.qbuf, "wall") && sv_searching(&S) && S.nres >= 1 && !strcmp(SV_ITEMS[S.res[0].item].title, "Wallpaper"), "...the text 'wall' finds Wallpaper first");
    ck(sv_key(&S, &L, '\n', 0, 0) == SV_K_OPENED && S.page == SV_P_PERSONAL && !sv_searching(&S) && !S.q_focus && S.nres == 0, "Enter opens the highlighted result's page and clears the search");
    reset(); typ("wi-fi"); ck(sv_key(&S, &L, '\r', 0, 0) == SV_K_OPENED && S.page == SV_P_NETWORK, "'wi-fi' + Enter opens Network (Enter as CR works too)");
    reset(); typ("network"); ck(S.nres >= 4, "(network -> several results)"); ck(S.sel_res == 0, "the first result is highlighted");
    sv_key(&S, &L, SV_KEY_DOWN, 0, 0); sv_key(&S, &L, SV_KEY_DOWN, 0, 0); ck(S.sel_res == 2, "Down moves the highlight");
    for (int i = 0; i < 50; i++) sv_key(&S, &L, SV_KEY_DOWN, 0, 0); ck(S.sel_res == S.nres - 1, "Down stops at the last result");
    for (int i = 0; i < 50; i++) sv_key(&S, &L, SV_KEY_UP, 0, 0); ck(S.sel_res == 0, "Up stops at the first result");
    sv_key(&S, &L, SV_KEY_DOWN, 0, 0); sv_key(&S, &L, 1003, 0, 0); ck(S.sel_res == 1, "moving the caret (Left) does not reset the highlighted result");
    typ("x"); ck(S.sel_res == 0, "...but changing the text does");
    sv_key(&S, &L, '\b', 0, 0); ck(!strcmp(S.qbuf, "network") && S.nres >= 4, "Backspace edits and refreshes");
    sv_key(&S, &L, 1, 0, 1 /* ctrl */); sv_key(&S, &L, 'a', 0, 1); typ("vpn"); ck(!strcmp(S.qbuf, "vpn") && S.nres >= 1 && !strcmp(SV_ITEMS[S.res[0].item].title, "VPN"), "Ctrl+A then typing replaces the text");
    ck(sv_key(&S, &L, SV_KEY_ESC, 0, 0) == SV_K_USED && !sv_searching(&S) && !S.q_focus && S.nres == 0, "Esc clears the search and leaves the box");
    ck(sv_key(&S, &L, SV_KEY_ESC, 0, 0) == SV_K_NONE, "Esc with nothing to clear does nothing (the window can use it)");
    reset(); ck(sv_key(&S, &L, 'f', 0, 1) == SV_K_USED && S.q_focus && S.q.len == 0, "Ctrl+F focuses the empty search box");
    ck(sv_key(&S, &L, SV_KEY_ESC, 0, 0) == SV_K_USED && !S.q_focus, "Esc in the empty focused box leaves it");
    reset(); sv_key(&S, &L, 'f', 0, 1);
    ck(sv_key(&S, &L, '\n', 0, 0) == SV_K_USED && S.page == SV_P_PERSONAL, "Enter in an empty box does nothing");
    reset(); typ("zzzz"); ck(S.nres == 0 && sv_searching(&S), "a search with no match still counts as searching (the window shows 'no results')");
    ck(sv_key(&S, &L, '\n', 0, 0) == SV_K_USED && S.page == SV_P_PERSONAL && sv_searching(&S), "Enter with no results opens nothing and keeps the text");
    sv_key(&S, &L, SV_KEY_DOWN, 0, 0); ck(S.sel_res == 0, "arrows with no results are harmless");
    /* page switching with the arrows */
    reset(); ck(sv_key(&S, &L, SV_KEY_DOWN, 0, 0) == SV_K_OPENED && S.page == SV_P_DISPLAY, "Down with no search goes to the next page");
    ck(sv_key(&S, &L, SV_KEY_UP, 0, 0) == SV_K_OPENED && S.page == SV_P_PERSONAL, "Up goes back");
    ck(sv_key(&S, &L, SV_KEY_UP, 0, 0) == SV_K_USED && S.page == SV_P_PERSONAL, "Up on the first page stays");
    for (int i = 0; i < 20; i++) sv_key(&S, &L, SV_KEY_DOWN, 0, 0); ck(S.page == SV_P_COUNT - 1, "Down stops at the last page");
    ck(sv_key(&S, &L, SV_KEY_DOWN, 0, 0) == SV_K_USED && S.page == SV_P_COUNT - 1, "Down on the last page stays");
    reset(); typ("u"); { int k = -1; for (int i = 1; i < S.nres; i++) if (S.res[i].page != S.res[0].page) { k = i; break; }
      ck(k > 0, "(the query 'u' has results on different pages)"); for (int i = 0; i < k; i++) sv_key(&S, &L, SV_KEY_DOWN, 0, 0); int want = S.res[k].page;
      ck(sv_key(&S, &L, '\n', 0, 0) == SV_K_OPENED && S.page == want && want != S.res[0].page, "Enter opens the page of the HIGHLIGHTED result, not the first one");
      reset(); typ("u"); SvRect r = sv_result_rect(&L, k, 0); ck(sv_click(&S, &L, 1000, cx(&r), cy(&r)) == SV_K_OPENED && S.page == want, "clicking result number k opens ITS page (a different one from the first)"); }
    reset(); typ("e"); S.q_focus = 0; sv_key(&S, &L, SV_KEY_DOWN, 0, 0); ck(S.page == SV_P_PERSONAL && S.sel_res == 1, "with results showing, the arrows move through them even if the box lost focus (they do not change page)");
    { int want = S.res[1].page; ck(sv_key(&S, &L, '\n', 0, 0) == SV_K_OPENED && S.page == want && !sv_searching(&S), "Enter opens the HIGHLIGHTED result's page (the second one), also without box focus"); }
    reset(); ck(sv_key(&S, &L, 7, 0, 0) == SV_K_NONE && sv_key(&S, &L, ' ', 0, 0) == SV_K_NONE && !S.q_focus, "a control character or a bare space does not start a search");
    reset(); ck(sv_key(&S, &L, 'q', 0, 1) == SV_K_NONE && !S.q_focus, "Ctrl+Q is not a letter to type");
    { char all[SV_QMAX + 20]; reset(); for (int i = 0; i < SV_QMAX + 15; i++) all[i] = 'a'; all[SV_QMAX + 15] = 0; typ(all); ck(S.q.len == SV_QMAX && S.qbuf[SV_QMAX] == 0, "the search text stops at SV_QMAX characters"); }
    /* clicks */
    reset(); { SvRect r = sv_page_rect(&L, SV_P_NETWORK); ck(sv_click(&S, &L, 1000, cx(&r), cy(&r)) == SV_K_OPENED && S.page == SV_P_NETWORK, "clicking a page opens it"); }
    typ("blue"); ck(sv_searching(&S), "(typing from the keyboard starts a search again)");
    { SvRect r = sv_page_rect(&L, SV_P_SOUND); ck(sv_click(&S, &L, 1000, cx(&r), cy(&r)) == SV_K_OPENED && S.page == SV_P_SOUND && !sv_searching(&S), "clicking a page while searching opens it and clears the search"); }
    sv_click(&S, &L, 1000, cx(&L.search), cy(&L.search)); ck(S.q_focus, "clicking the search box focuses it");
    sv_click(&S, &L, 1000, SV_SIDE_W + 100, 300); ck(!S.q_focus, "clicking the page body takes the focus away from the box");
    reset(); typ("blue"); ck(sv_click(&S, &L, 1000, cx(&L.clear), cy(&L.clear)) == SV_K_USED && !sv_searching(&S) && !S.q_focus, "clicking the x button clears the search");
    reset(); typ("network"); { SvRect r = sv_result_rect(&L, 2, 0); int pg = S.res[2].page; ck(sv_click(&S, &L, 1000, cx(&r), cy(&r)) == SV_K_OPENED && S.page == pg && !sv_searching(&S), "clicking a search result opens its page"); }
    reset(); typ("network"); { SvRect a = sv_result_rect(&L, 0, 0), b = sv_result_rect(&L, 1, 0); ck(b.y - a.y == SV_RESULT_STEP && a.h == SV_RESULT_ROW && a.x >= L.body.x && a.x + a.w <= L.body.x + L.body.w, "result rows: SV_RESULT_STEP apart, inside the body");
      S.res_scroll = 30; SvRect c = sv_result_rect(&L, 0, S.res_scroll); ck(c.y == a.y - 30, "result rows move up with the scroll");
      SvHit h = sv_hit(&L, &S, 1000, a.x + 5, L.body.y - 4); ck(h.kind != SV_H_RESULT, "a result scrolled above the body cannot be hit"); }
    reset(); typ("e"); { int need = sv_results_height(S.nres), shown = 0; ck(need > L.body.h, "(the single letter 'e' gives more results than fit the body)");
      for (int i = 0; i < 20; i++) sv_key(&S, &L, SV_KEY_DOWN, 0, 0); int top = 12 + S.sel_res * SV_RESULT_STEP; shown = top >= S.res_scroll && top + SV_RESULT_ROW <= S.res_scroll + L.body.h;
      ck(shown && S.res_scroll <= sv_max_scroll(&L, need), "keeping the highlighted result in view scrolls the results");
      for (int i = 0; i < 30; i++) sv_key(&S, &L, SV_KEY_UP, 0, 0); ck(S.sel_res == 0 && S.res_scroll == 0, "...and back to the top again");
      sv_wheel(&S, &L, 0, 2); ck(S.res_scroll == sv_clamp_scroll(&L, need, 2 * SV_WHEEL_PX) && S.res_scroll > 0 && S.scroll[S.page] == 0, "while searching, the wheel scrolls the results, not the page"); }

    /* ---- random use never breaks an invariant ---- */
    { unsigned seed = 11; int good = 1; reset();
      for (int step = 0; step < 20000 && good; step++) {
          seed = seed * 1103515245u + 12345u; unsigned r = seed >> 8;
          int w = SV_MIN_W + (int)(r % 400), h = SV_MIN_H + (int)((r >> 9) % 300); sv_layout(w, h, &L);
          int ch = (int)((r >> 4) % 9), content_h = (int)((r >> 6) % 3000);
          if (ch == 0) sv_key(&S, &L, 'a' + (int)(r >> 12) % 26, 0, 0);
          else if (ch == 1) sv_key(&S, &L, (int[]){ '\b', 127, 1003, 1004, 1005, 1006, 1007, '\n', 27, SV_KEY_UP, SV_KEY_DOWN, ' ' }[(r >> 12) % 12], (int)(r >> 20) & 1, 0);
          else if (ch == 2) sv_key(&S, &L, "acvxf"[(r >> 12) % 5], 0, 1);
          else if (ch == 3) sv_click(&S, &L, content_h, (int)((r >> 10) % (unsigned)w), (int)((r >> 3) % (unsigned)h));
          else if (ch == 4) sv_wheel(&S, &L, content_h, (int)((r >> 12) % 9) - 4);
          else if (ch == 5) sv_set_scroll(&S, sv_scroll_from_y(&L, sv_cur_content_h(&S, content_h), (int)((r >> 12) % 600) - 20));
          else if (ch == 6) sv_open_page(&S, (int)((r >> 12) % 14) - 1);
          else if (ch == 7) { SvHit hh = sv_hit(&L, &S, content_h, (int)((r >> 10) % (unsigned)w), (int)((r >> 3) % (unsigned)h)); if (hh.kind == SV_H_PAGE && (hh.idx < 0 || hh.idx >= SV_P_COUNT)) good = 0; if (hh.kind == SV_H_RESULT && (hh.idx < 0 || hh.idx >= S.nres)) good = 0; }
          else typ("e");
          if (S.page < 0 || S.page >= SV_P_COUNT) good = 0;
          if (S.q.len < 0 || S.q.len > SV_QMAX || S.q.buf[S.q.len] != 0) good = 0;
          if (S.nres < 0 || S.nres > SV_MAX_RES || S.sel_res < 0 || (S.nres > 0 && S.sel_res >= S.nres) || (S.nres == 0 && S.sel_res != 0)) good = 0;
          if (S.res_scroll < 0 || S.res_scroll > sv_imax(0, sv_results_height(S.nres))) good = 0;
          for (int i = 0; i < SV_P_COUNT; i++) if (S.scroll[i] < 0 || S.scroll[i] > 100000) good = 0;
          if (sv_searching(&S) == 0 && S.nres != 0) good = 0;
      }
      ck(good, "20000 random keys, clicks, wheels, drags and layouts: page, text, results, highlight and scroll always stay in range"); }
    printf("%d checks\n", checks);
    return fails != 0;
}
