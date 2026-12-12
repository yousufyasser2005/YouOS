/* Host test for user/src/fmview.h: the file manager's geometry, hit testing, scrolling, history, breadcrumb, menu. */
#include <stdio.h>
#include <string.h>
#include "user/src/fmview.h"
static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
static int inside(const FmRect* r, int cw, int ch) { return r->x >= 0 && r->y >= 0 && r->x + r->w <= cw && r->y + r->h <= ch && r->w >= 0 && r->h >= 0; }
static int overlap(const FmRect* a, const FmRect* b) { return a->w > 0 && a->h > 0 && b->w > 0 && b->h > 0 && a->x < b->x + b->w && b->x < a->x + a->w && a->y < b->y + b->h && b->y < a->y + a->h; }

int main(void) {
    setbuf(stdout, 0);
    printf("== rectangles\n");
    { FmRect r = { 10, 20, 30, 40 };
      expect(fmv_in(&r, 10, 20) && fmv_in(&r, 39, 59), "the first and the last pixel inside a rectangle");
      expect(!fmv_in(&r, 40, 20) && !fmv_in(&r, 10, 60) && !fmv_in(&r, 9, 20) && !fmv_in(&r, 10, 19), "one pixel outside on every side is not inside"); }
    { FmLayout B; fmv_layout(&B, 900, 560, FMV_LIST, 1);
      expect(fmv_in(&B.back, 35, 20) && !fmv_in(&B.back, 36, 20) && fmv_in(&B.back, 8, 6) && !fmv_in(&B.back, 7, 6), "the Back button covers x 8..35 exactly (28 pixels)"); }
    printf("== layout, one known window (900 x 560, list view, details on)\n");
    FmLayout L; fmv_layout(&L, 900, 560, FMV_LIST, 1);
    expect(L.side_on && L.det_on && L.side.w == 184 && L.det.w == 232 && L.main.w == 900 - 184 - 232, "sidebar 184, details 232, the list gets the rest (484)");
    expect(L.toolbar.h == 40 && L.main.y == 40 && L.status.y == 560 - 22 && L.status.h == 22, "toolbar 40 high at the top, status bar 22 at the bottom");
    expect(L.head.y == 40 && L.head.h == 24 && L.body.y == 64 && L.body.h == 560 - 40 - 22 - 24, "column header 24 high, then the body");
    expect(L.det.x == 900 - 232 && L.main.x == 184, "details panel at the right edge, list right of the sidebar");
    expect(L.back.x == 8 && L.fwd.x == 40 && L.up.x == 72 && L.reload.x == 104 && L.back.w == 28 && L.back.y == 6, "toolbar buttons 28 wide, 32 apart");
    expect(L.detbtn.x == 900 - 8 - 28 && L.viewgrid.x == L.detbtn.x - 32 && L.viewlist.x == L.viewgrid.x - 32 && L.search.x + L.search.w + 8 == L.viewlist.x && L.search.w == 220, "list / grid / details buttons at the far right (32 apart), the search box (220 wide at this size) beside them");
    expect(L.addr.x == 140 && L.addr.x + L.addr.w + 8 == L.search.x, "the address bar fills the space between the buttons and the search box");
    fmv_layout(&L, 900, 560, FMV_GRID, 1);
    expect(L.head.h == 0 && L.body.y == 40 && L.body.h == 560 - 62, "grid view has no column header: the body starts right under the toolbar");
    fmv_layout(&L, 900, 560, FMV_LIST, 0);
    expect(!L.det_on && L.det.w == 0 && L.main.w == 900 - 184, "details panel switched off gives its width back");
    fmv_layout(&L, 799, 560, FMV_LIST, 1); expect(!L.det_on, "799 wide: too narrow for the details panel");
    fmv_layout(&L, 800, 560, FMV_LIST, 1); expect(L.det_on, "800 wide: the details panel fits");
    fmv_layout(&L, 559, 560, FMV_LIST, 1); expect(!L.side_on && L.side.w == 0 && L.main.x == 0, "559 wide: no sidebar, the list starts at the left edge");
    fmv_layout(&L, 560, 560, FMV_LIST, 0); expect(L.side_on, "560 wide: the sidebar fits");
    {   int bad = 0, n = 0;
        for (int cw = 300; cw <= 1900; cw += 7) for (int ch = 120; ch <= 1000; ch += 13) for (int lm = 0; lm < 2; lm++) for (int det = 0; det < 2; det++) {
            FmLayout Q; fmv_layout(&Q, cw, ch, lm, det); n++;
            const FmRect* all[] = { &Q.toolbar, &Q.back, &Q.fwd, &Q.up, &Q.reload, &Q.addr, &Q.search, &Q.viewlist, &Q.viewgrid, &Q.detbtn, &Q.side, &Q.main, &Q.head, &Q.body, &Q.det, &Q.status };
            for (int i = 0; i < 16; i++) if (!inside(all[i], cw, ch)) bad++;
            const FmRect* tb[] = { &Q.back, &Q.fwd, &Q.up, &Q.reload, &Q.addr, &Q.search, &Q.viewlist, &Q.viewgrid, &Q.detbtn };
            for (int i = 0; i < 9; i++) for (int j = i + 1; j < 9; j++) if (overlap(tb[i], tb[j])) bad++;
            if (Q.side.w + Q.main.w + Q.det.w != cw) bad++;
            if (Q.head.h + Q.body.h != Q.main.h) bad++;
            if (overlap(&Q.side, &Q.main) || overlap(&Q.main, &Q.det) || overlap(&Q.side, &Q.det)) bad++;
            if (overlap(&Q.toolbar, &Q.main) || overlap(&Q.main, &Q.status) || overlap(&Q.toolbar, &Q.status)) bad++;
            if (Q.side_on != (cw >= 560) || Q.det_on != (det && cw >= 800)) bad++;
            if (Q.main.y + Q.main.h + FMV_STATUS_H != ch) bad++;
        }
        expect(bad == 0 && n > 20000, "20000+ window sizes: every rectangle inside the window, none overlapping, columns tile exactly");
    }

    printf("== sidebar\n");
    fmv_layout(&L, 900, 560, FMV_LIST, 1);
    { FmRect r; fmv_side_rect(&L, FMV_SIDE_DISK, &r); expect(r.y == 70 && r.x == 6 && r.w == 172 && r.h == 28, "the Disk entry sits at y 70 (heading at 48)");
      fmv_side_rect(&L, FMV_SIDE_LIB(LIB_PICTURES), &r); expect(r.y == 128 && fmv_side_hdr_y(&L, 1) == 106, "Pictures at y 128 under the Libraries heading at 106");
      fmv_side_rect(&L, FMV_SIDE_LIB(LIB_RECENT), &r); expect(r.y == 128 + 6 * 28 && r.y + r.h <= L.side.y + L.side.h, "Recent is the seventh library and still inside the sidebar"); }
    expect(fmv_side_at(&L, 20, 80) == FMV_SIDE_DISK && fmv_side_at(&L, 20, 70) == FMV_SIDE_DISK && fmv_side_at(&L, 20, 97) == FMV_SIDE_DISK, "clicks inside the Disk row hit it (first and last pixel row too)");
    expect(fmv_side_at(&L, 20, 98) == -1 && fmv_side_at(&L, 20, 69) == -1, "just outside the Disk row: nothing");
    expect(fmv_side_at(&L, 20, 128) == FMV_SIDE_LIB(LIB_PICTURES) && fmv_side_at(&L, 20, 128 + 28) == FMV_SIDE_LIB(LIB_MUSIC) && fmv_side_at(&L, 20, 128 + 6 * 28 + 5) == FMV_SIDE_LIB(LIB_RECENT), "each library row is its own target");
    expect(fmv_side_at(&L, 20, 110) == -1, "the Libraries heading is not clickable");
    expect(fmv_side_at(&L, 2, 80) == -1 && fmv_side_at(&L, 180, 80) == -1 && fmv_side_at(&L, 190, 80) == -1, "the 6 pixel margins and the area right of the sidebar are not targets");
    { FmLayout N; fmv_layout(&N, 500, 400, FMV_LIST, 1); expect(fmv_side_at(&N, 20, 80) == -1, "no sidebar in a narrow window, so no target"); }
    expect(FMV_SIDE_COUNT == 8 && FMV_SIDE_LIB(LIB_PICTURES) == 1 && FMV_SIDE_LIB(LIB_RECENT) == 7, "eight entries: the disk and seven libraries");

    printf("== list columns\n");
    FmCol c[8]; int n;
    n = fmv_columns(484, 0, c); expect(n == 3 && c[0].id == FMC_NAME && c[1].id == FMC_CREATED && c[2].id == FMC_SIZE, "484 wide: Name, Created, Size (the three you asked for)");
    expect(c[0].w == 472 - 88 - 136 && c[1].w == 136 && c[2].w == 88 && c[0].x == 0 && c[1].x == c[0].w && c[2].x == c[1].x + 136, "their widths and positions");
    n = fmv_columns(700, 0, c); expect(n == 4 && c[1].id == FMC_CREATED && c[2].id == FMC_MODIFIED && c[3].id == FMC_SIZE, "700 wide: Modified appears too");
    n = fmv_columns(700, 1, c); expect(n == 4 && c[1].id == FMC_LOCATION && c[2].id == FMC_CREATED && c[3].id == FMC_SIZE, "library / search results: a Location column comes first");
    n = fmv_columns(300, 0, c); expect(n == 2 && c[0].id == FMC_NAME && c[1].id == FMC_SIZE, "a narrow list keeps Name and Size only");
    n = fmv_columns(200, 1, c); expect(n == 2 && c[0].w >= 60, "very narrow: still Name and Size, Name never below 60");
    {   int bad = 0;
        for (int bw = 150; bw <= 1800; bw += 3) for (int rm = 0; rm < 2; rm++) {
            n = fmv_columns(bw, rm, c); int sum = 0, x = 0;
            if (c[0].id != FMC_NAME || c[n - 1].id != FMC_SIZE) bad++;
            for (int i = 0; i < n; i++) { if (c[i].x != x) bad++; x += c[i].w; sum += c[i].w; }
            if (bw - FMV_SCROLL_W >= 60 + 88 && sum != bw - FMV_SCROLL_W) bad++;
            if (bw >= 500 && c[0].w < FMV_NAME_MIN) bad++;
        }
        expect(bad == 0, "for every width: Name first, Size last, columns touch, the widths add up to the body minus the scrollbar");
    }
    n = fmv_columns(700, 0, c); fmv_layout(&L, 900, 560, FMV_LIST, 0);
    { int hx = L.head.x; n = fmv_columns(L.body.w, 0, c);
      expect(fmv_head_at(&L, c, n, hx + 5, L.head.y + 5) == FMC_NAME, "a click at the start of the header is Name");
      expect(fmv_head_at(&L, c, n, hx + c[1].x, L.head.y + 5) == c[1].id && fmv_head_at(&L, c, n, hx + c[1].x - 1, L.head.y + 5) == FMC_NAME, "the boundary pixel belongs to the next column");
      expect(fmv_head_at(&L, c, n, hx + c[n - 1].x + 3, L.head.y + 23) == FMC_SIZE, "the last header pixel row still hits");
      expect(fmv_head_at(&L, c, n, hx + 5, L.head.y + 24) == -1 && fmv_head_at(&L, c, n, hx + 5, L.head.y - 1) == -1, "above and below the header: nothing");
      FmLayout G; fmv_layout(&G, 900, 560, FMV_GRID, 0); expect(fmv_head_at(&G, c, n, hx + 5, 45) == -1, "the grid has no header to click"); }
    expect(fmv_col_sort_key(FMC_NAME) == FMS_NAME && fmv_col_sort_key(FMC_SIZE) == FMS_SIZE && fmv_col_sort_key(FMC_CREATED) == FMS_CREATED && fmv_col_sort_key(FMC_MODIFIED) == FMS_MODIFIED && fmv_col_sort_key(FMC_LOCATION) == -1, "header clicks map to the sort keys (Location cannot be sorted)");
    expect(!strcmp(fmv_col_title(FMC_NAME), "Name") && !strcmp(fmv_col_title(FMC_CREATED), "Created") && !strcmp(fmv_col_title(FMC_SIZE), "Size"), "column titles");

    printf("== list: which row is under the pointer\n");
    fmv_layout(&L, 900, 560, FMV_LIST, 1);       /* body.y = 64, body.h = 474, so 18 whole rows (468 px) */
    expect(fmv_list_vis(&L) == 18, "18 whole rows fit in a 474 pixel body");
    expect(fmv_item_at(&L, 40, 0, 300, 64) == 0 && fmv_item_at(&L, 40, 0, 300, 89) == 0 && fmv_item_at(&L, 40, 0, 300, 90) == 1, "row 0 covers y 64..89, row 1 starts at 90");
    expect(fmv_item_at(&L, 40, 5, 300, 64) == 5 && fmv_item_at(&L, 40, 5, 300, 64 + 26 * 3 + 2) == 8, "scrolled by 5: the first visible row is item 5");
    expect(fmv_item_at(&L, 3, 0, 300, 64 + 26 * 3) == -1 && fmv_item_at(&L, 3, 0, 300, 64 + 26 * 2 + 25) == 2, "below the last item: nothing");
    expect(fmv_item_at(&L, 40, 0, 300, 64 + 18 * 26 - 1) == 17 && fmv_item_at(&L, 40, 0, 300, 64 + 18 * 26) == -1, "the 6 pixel sliver under the last whole row cannot be hit");
    expect(fmv_item_at(&L, 40, 0, 184 + 484 - 12, 70) == -1 && fmv_item_at(&L, 40, 0, 184 + 484 - 13, 70) == 0, "the scrollbar strip is not an item");
    expect(fmv_item_at(&L, 40, 0, 183, 70) == -1 && fmv_item_at(&L, 40, 0, 300, 63) == -1, "left of the list and in the header: nothing");

    printf("== grid: which cell is under the pointer\n");
    fmv_layout(&L, 900, 560, FMV_GRID, 1);       /* body.w = 484 -> 4 columns; body.y = 40, h = 498 -> 4 rows */
    expect(fmv_grid_cols(&L) == 4 && fmv_grid_vis(&L) == 4, "484 wide gives 4 columns, 498 high gives 4 whole rows");
    { FmRect r; expect(fmv_item_rect(&L, 30, 0, 5, &r) && r.x == 184 + 8 + 112 && r.y == 40 + 112 && r.w == 112 && r.h == 112, "item 5 is column 1, row 1");
      expect(fmv_item_at(&L, 30, 0, r.x, r.y) == 5 && fmv_item_at(&L, 30, 0, r.x + 111, r.y + 111) == 5 && fmv_item_at(&L, 30, 0, r.x + 112, r.y) == 6, "first and last pixel of the cell, then the next cell");
      expect(fmv_item_at(&L, 30, 0, 184 + 7, 60) == -1, "the 8 pixel left margin is not a cell");
      expect(fmv_item_at(&L, 30, 2, 184 + 10, 45) == 8, "scrolled two rows: the top-left cell is item 8");
      expect(fmv_item_at(&L, 6, 0, 184 + 10, 40 + 112 + 5) == 4 && fmv_item_at(&L, 6, 0, 184 + 8 + 2 * 112 + 5, 40 + 112 + 5) == -1, "empty cells after the last item are not hits");
      expect(!fmv_item_rect(&L, 30, 0, 20, &r) && fmv_item_rect(&L, 30, 4, 20, &r), "an item below the visible rows has no rectangle until it is scrolled into view"); }

    printf("== scrolling\n");
    fmv_layout(&L, 900, 560, FMV_LIST, 1);
    expect(fmv_max_scroll(&L, 18) == 0 && fmv_max_scroll(&L, 19) == 1 && fmv_max_scroll(&L, 100) == 82 && fmv_max_scroll(&L, 0) == 0, "list: scroll range = items - 18, never negative");
    expect(fmv_scroll_clamp(&L, 100, -5) == 0 && fmv_scroll_clamp(&L, 100, 90) == 82 && fmv_scroll_clamp(&L, 100, 12) == 12, "clamping");
    expect(fmv_reveal(&L, 100, 0, 5) == 0 && fmv_reveal(&L, 100, 10, 4) == 4 && fmv_reveal(&L, 100, 0, 18) == 1 && fmv_reveal(&L, 100, 0, 17) == 0, "reveal: nothing moves when visible; scroll up to a row above; down only as far as needed");
    expect(fmv_reveal(&L, 100, 50, 99) == 82 && fmv_reveal(&L, 100, 7, -1) == 7 && fmv_reveal(&L, 100, 7, 100) == 7, "reveal the last item; out of range changes nothing");
    expect(fmv_wheel(&L, 100, 10, 1) == 7 && fmv_wheel(&L, 100, 10, -1) == 13 && fmv_wheel(&L, 100, 1, 1) == 0 && fmv_wheel(&L, 100, 81, -1) == 82, "wheel: 3 rows a notch, up is towards the top, stops at both ends");
    fmv_layout(&L, 900, 560, FMV_GRID, 1);
    expect(fmv_total_rows(&L, 30) == 8 && fmv_total_rows(&L, 28) == 7 && fmv_total_rows(&L, 29) == 8 && fmv_max_scroll(&L, 30) == 4, "grid: 30 items in 4 columns are 8 rows, 4 of them visible");
    expect(fmv_reveal(&L, 30, 0, 29) == 4 && fmv_reveal(&L, 30, 4, 0) == 0, "grid reveal works in rows");
    { int ty, th; fmv_sb_thumb(400, 100, 10, 0, &ty, &th); expect(th == 40 && ty == 0, "scrollbar: 10 of 100 rows in a 400 track is a 40 pixel thumb at the top");
      fmv_sb_thumb(400, 100, 10, 90, &ty, &th); expect(ty == 360 && th == 40, "...and at the bottom for the last position");
      fmv_sb_thumb(400, 100, 10, 45, &ty, &th); expect(ty == 180, "...in the middle for the middle position");
      fmv_sb_thumb(400, 10, 10, 0, &ty, &th); expect(th == 0, "everything fits: no thumb");
      fmv_sb_thumb(400, 100000, 10, 0, &ty, &th); expect(th == 24, "a huge list still has a 24 pixel thumb to grab");
      fmv_sb_thumb(20, 100, 10, 0, &ty, &th); expect(th <= 20, "a thumb never exceeds a tiny track");
      expect(fmv_sb_scroll_at(400, 100, 10, 0) == 0 && fmv_sb_scroll_at(400, 100, 10, 399) == 90 && fmv_sb_scroll_at(400, 100, 10, 200) >= 44 && fmv_sb_scroll_at(400, 100, 10, 200) <= 46, "pointer at the top = 0, at the bottom = last, middle = middle");
      int ok = 1, prev = -1; for (int y = 0; y < 400; y++) { int s = fmv_sb_scroll_at(400, 100, 10, y); if (s < prev || s < 0 || s > 90) ok = 0; prev = s; }
      expect(ok, "dragging down never scrolls up (monotonic) and stays in range");
      ok = 1; for (int s = 0; s <= 20; s++) { fmv_sb_thumb(400, 30, 10, s, &ty, &th); if (fmv_sb_scroll_at(400, 30, 10, ty + th / 2) != s) ok = 0; }
      expect(ok, "grabbing a thumb exactly where it is returns the same scroll position (no jump when the drag starts)");
      expect(fmv_sb_scroll_at(400, 5, 10, 100) == 0, "no scrolling when everything fits"); }

    printf("== keyboard\n");
    fmv_layout(&L, 900, 560, FMV_LIST, 1);       /* 18 visible rows */
    expect(fmv_nav(&L, 50, 10, FMK_DOWN) == 11 && fmv_nav(&L, 50, 10, FMK_UP) == 9 && fmv_nav(&L, 50, 0, FMK_UP) == 0 && fmv_nav(&L, 50, 49, FMK_DOWN) == 49, "list: up and down move one and stop at the ends");
    expect(fmv_nav(&L, 50, 10, FMK_LEFT) == 10 && fmv_nav(&L, 50, 10, FMK_RIGHT) == 10, "list: left and right do nothing");
    expect(fmv_nav(&L, 50, 20, FMK_HOME) == 0 && fmv_nav(&L, 50, 20, FMK_END) == 49 && fmv_nav(&L, 50, -1, FMK_HOME) == 0, "Home and End");
    expect(fmv_nav(&L, 50, 20, FMK_PGDN) == 38 && fmv_nav(&L, 50, 20, FMK_PGUP) == 2 && fmv_nav(&L, 50, 40, FMK_PGDN) == 49 && fmv_nav(&L, 50, 5, FMK_PGUP) == 0, "page keys move a page of 18 and stop at the ends");
    expect(fmv_nav(&L, 50, -1, FMK_DOWN) == 0 && fmv_nav(&L, 50, -1, FMK_UP) == 49 && fmv_nav(&L, 50, -1, FMK_END) == 49, "nothing selected: Down starts at the first, Up at the last");
    expect(fmv_nav(&L, 0, -1, FMK_DOWN) == -1 && fmv_nav(&L, 0, 3, FMK_END) == -1, "an empty folder selects nothing");
    expect(fmv_nav(&L, 50, 7, 'a') == 7 && fmv_nav(&L, 50, 7, FMK_DELETE) == 7, "other keys leave the selection alone");
    fmv_layout(&L, 900, 560, FMV_GRID, 1);       /* 4 columns, 4 visible rows */
    expect(fmv_nav(&L, 30, 5, FMK_DOWN) == 9 && fmv_nav(&L, 30, 5, FMK_UP) == 1 && fmv_nav(&L, 30, 1, FMK_UP) == 0 && fmv_nav(&L, 30, 28, FMK_DOWN) == 29, "grid: up and down move a whole row, clamped to the ends");
    expect(fmv_nav(&L, 30, 5, FMK_RIGHT) == 6 && fmv_nav(&L, 30, 5, FMK_LEFT) == 4 && fmv_nav(&L, 30, 0, FMK_LEFT) == 0 && fmv_nav(&L, 30, 29, FMK_RIGHT) == 29, "grid: left and right move one cell");
    expect(fmv_nav(&L, 60, 5, FMK_PGDN) == 21 && fmv_nav(&L, 60, 30, FMK_PGUP) == 14, "grid: a page is 4 rows of 4");

    printf("== back / forward history\n");
    FmHist H; FmPlace A, B, C, D; fmh_init(&H);
    fmv_place_set(&A, FMV_FOLDER, 0, ""); fmv_place_set(&B, FMV_FOLDER, 0, "docs"); fmv_place_set(&C, FMV_LIBRARY, LIB_PICTURES, ""); fmv_place_set(&D, FMV_FOLDER, 0, "docs/test");
    expect(!fmh_can_back(&H) && !fmh_can_fwd(&H) && fmh_cur(&H) == 0 && fmh_back(&H) == 0 && fmh_fwd(&H) == 0, "an empty history goes nowhere");
    fmh_push(&H, &A); expect(fmh_cur(&H) && !fmh_can_back(&H), "the first place has nowhere to go back to");
    fmh_push(&H, &B); fmh_push(&H, &C); expect(H.n == 3 && H.pos == 2 && fmh_can_back(&H) && !fmh_can_fwd(&H), "three places recorded");
    fmh_push(&H, &C); expect(H.n == 3, "going to where you already are changes nothing");
    { FmPlace C2; fmv_place_set(&C2, FMV_LIBRARY, LIB_PICTURES, "ignored"); fmh_push(&H, &C2); expect(H.n == 3, "a library place is the same place whatever path it carries"); }
    { const FmPlace* p = fmh_back(&H); expect(p && p->mode == FMV_FOLDER && !strcmp(p->path, "docs") && fmh_can_fwd(&H), "back goes to docs"); }
    { const FmPlace* p = fmh_back(&H); expect(p && !strcmp(p->path, "") && !fmh_can_back(&H) && fmh_back(&H) == 0, "back again reaches the disk, then stops"); }
    { const FmPlace* p = fmh_fwd(&H); expect(p && !strcmp(p->path, "docs"), "forward returns to docs"); }
    fmh_push(&H, &D); expect(H.n == 3 && !fmh_can_fwd(&H) && !strcmp(fmh_cur(&H)->path, "docs/test"), "going somewhere new from the middle drops the forward list");
    { FmHist G; fmh_init(&G); int ok = 1; for (int i = 0; i < 30; i++) { FmPlace P; char nm[16]; snprintf(nm, sizeof nm, "d%d", i); fmv_place_set(&P, FMV_FOLDER, 0, nm); fmh_push(&G, &P); }
      expect(G.n == FMV_HIST && G.pos == FMV_HIST - 1 && !strcmp(fmh_cur(&G)->path, "d29"), "a full history keeps the newest 24 places");
      int steps = 0; while (fmh_can_back(&G)) { fmh_back(&G); steps++; } expect(steps == FMV_HIST - 1 && !strcmp(fmh_cur(&G)->path, "d6"), "...and the oldest kept is d6 (the first six were forgotten)");
      (void)ok; }
    { char out[32]; expect(fmv_parent("a/b/c", out, 32) == 1 && !strcmp(out, "a/b"), "parent of a/b/c is a/b");
      expect(fmv_parent("a", out, 32) == 1 && !strcmp(out, ""), "parent of a is the disk");
      expect(fmv_parent("", out, 32) == 0 && !strcmp(out, ""), "the disk has no parent");
      fmv_rel("/ycfs/a/b/", out, 32); expect(!strcmp(out, "a/b"), "/ycfs/a/b/ -> a/b");
      fmv_rel("/ycfs", out, 32); expect(!strcmp(out, ""), "/ycfs -> the disk");
      fmv_rel("a/b", out, 32); expect(!strcmp(out, "a/b"), "an already relative path stays");
      fmv_rel("/ycfsx/foo", out, 32); expect(!strcmp(out, "ycfsx/foo"), "/ycfsx is not /ycfs"); }

    printf("== breadcrumb\n");
    FmCrumb cr[FMV_CRUMB_MAX]; n = fmv_crumbs("", 400, cr, FMV_CRUMB_MAX);
    expect(n == 1 && !strcmp(cr[0].label, "Disk") && cr[0].x == 0 && cr[0].w == 48 && cr[0].plen == 0, "the disk alone: one piece, 48 wide");
    n = fmv_crumbs("a/bb", 400, cr, FMV_CRUMB_MAX);
    expect(n == 3 && !strcmp(cr[1].label, "a") && cr[1].x == 48 + 16 && cr[1].w == 24 && cr[1].plen == 1 && !strcmp(cr[2].label, "bb") && cr[2].x == 64 + 24 + 16 && cr[2].plen == 4, "Disk > a > bb with 16 pixel separators and prefix lengths 0, 1, 4");
    expect(fmv_crumb_at(cr, n, 0) == 0 && fmv_crumb_at(cr, n, 47) == 0 && fmv_crumb_at(cr, n, 48) == -1 && fmv_crumb_at(cr, n, 64) == 1 && fmv_crumb_at(cr, n, 104) == 2 && fmv_crumb_at(cr, n, 104 + 32) == -1, "hits: the pieces, not the separators");
    n = fmv_crumbs("abcdefghijklmnopqrst/abcdefghijklmnopqrstu", 800, cr, FMV_CRUMB_MAX);
    expect(n == 3 && strlen(cr[1].label) == 20 && !strcmp(cr[1].label, "abcdefghijklmnopqrst"), "a 20 character name is shown whole");
    expect(strlen(cr[2].label) == 20 && cr[2].label[19] == '~' && cr[2].plen == 42, "a 21 character name is cut to 19 characters and a ~ (and still opens the right folder)");
    n = fmv_crumbs("averyveryverylongfoldername/x", 800, cr, FMV_CRUMB_MAX); expect(strlen(cr[1].label) == 20 && cr[1].label[19] == '~', "a 28 character folder name is cut to 19 characters and a ~");
    {   int bad = 0;
        const char* paths[] = { "", "a", "docs/test", "alpha/beta/gamma/delta/epsilon/zeta/eta/theta", "folder001/folder002/folder003/folder004/folder005/folder006", "x/y/z/w/v/u/t/s/r/q/p/o/n/m" };
        for (int p = 0; p < 6; p++) for (int avail = 40; avail <= 700; avail += 11) {
            n = fmv_crumbs(paths[p], avail, cr, FMV_CRUMB_MAX); int len = (int)strlen(paths[p]);
            if (n < 1 || cr[n - 1].plen != len) bad++;              /* the last piece is always where you are */
            if (n > 1) { int total = cr[n - 1].x + cr[n - 1].w; if (total > avail && n > 2) bad++; }  /* fits (unless only one piece is left) */
            for (int i = 1; i < n; i++) if (cr[i].x != cr[i - 1].x + cr[i - 1].w + FMV_CRUMB_SEP) bad++;
            if (n > 1 && !strcmp(cr[0].label, "...") && cr[0].plen >= cr[1].plen) bad++;               /* the "..." opens a folder above the first piece shown */
        }
        expect(bad == 0, "for 6 paths x 60 widths: the last piece is the current folder, pieces are 16 apart, the result fits, '...' opens the folder above");
    }
    n = fmv_crumbs("alpha/beta/gamma/delta", 150, cr, FMV_CRUMB_MAX); expect(n >= 2 && !strcmp(cr[0].label, "...") && cr[n - 1].plen == (int)strlen("alpha/beta/gamma/delta"), "a long path in a small bar starts with '...'");
    n = fmv_crumbs("a/b/c/d", 800, cr, 2); expect(n == 2, "never writes more pieces than the caller has room for");

    printf("== kinds and labels\n");
    expect(fmv_icon_kind("x", 1) == FMI_FOLDER && fmv_icon_kind("a.PNG", 0) == FMI_PICTURE && fmv_icon_kind("a.mp3", 0) == FMI_MUSIC && fmv_icon_kind("a.mkv", 0) == FMI_VIDEO, "icon kinds: folder, picture, music, video");
    expect(fmv_icon_kind("a.zip", 0) == FMI_ARCHIVE && fmv_icon_kind("a.txt", 0) == FMI_DOC && fmv_icon_kind("a.c", 0) == FMI_CODE && fmv_icon_kind("README", 0) == FMI_FILE && fmv_icon_kind("a.xyz", 0) == FMI_FILE, "archive, document, code, and unknown");
    expect(fmv_icon_kind("a.json", 0) == FMI_DOC && fmv_icon_kind("a.html", 0) == FMI_DOC, "json and html (in Documents and Code) show the document icon");
    expect(fmv_icon_kind("folder.png", 1) == FMI_FOLDER, "a folder named folder.png is still a folder");
    { char k[40];
      fmv_kind_label("d", 1, k, 40); expect(!strcmp(k, "Folder"), "Folder");
      fmv_kind_label("pic.png", 0, k, 40); expect(!strcmp(k, "PNG picture"), "PNG picture");
      fmv_kind_label("a.Mp3", 0, k, 40); expect(!strcmp(k, "MP3 audio"), "MP3 audio");
      fmv_kind_label("a.mp4", 0, k, 40); expect(!strcmp(k, "MP4 video"), "MP4 video");
      fmv_kind_label("a.txt", 0, k, 40); expect(!strcmp(k, "TXT document"), "TXT document");
      fmv_kind_label("a.zip", 0, k, 40); expect(!strcmp(k, "ZIP archive"), "ZIP archive");
      fmv_kind_label("main.c", 0, k, 40); expect(!strcmp(k, "C source"), "C source");
      fmv_kind_label("README", 0, k, 40); expect(!strcmp(k, "File"), "no extension: File");
      fmv_kind_label("a.xyz", 0, k, 40); expect(!strcmp(k, "XYZ file"), "unknown extension: XYZ file");
      fmv_kind_label("pic.png", 0, k, 5); expect(!strcmp(k, "PNG ") && k[4] == 0, "a small buffer is cut and still terminated"); }

    printf("== status bar\n");
    { char s[100];
      fmv_status(s, 100, 31, 0, -1, 0, 0); expect(!strcmp(s, "31 items"), "31 items");
      fmv_status(s, 100, 1, 0, -1, 0, 0); expect(!strcmp(s, "1 item"), "1 item (singular)");
      fmv_status(s, 100, 0, 0, -1, 0, 0); expect(!strcmp(s, "0 items"), "an empty folder");
      fmv_status(s, 100, 31, 1, 20000000LL, 0, 0); expect(!strcmp(s, "31 items   |   1 selected, 20.0 MB"), "a selected 20 MB file");
      fmv_status(s, 100, 31, 1, -1, 0, 0); expect(!strcmp(s, "31 items   |   1 selected"), "a selected folder has no size");
      fmv_status(s, 100, 31, 0, -1, 1, 76); expect(!strcmp(s, "31 items   |   indexing: 76 files"), "while the library index is still being built");
      fmv_status(s, 100, 5, 1, 0, 1, 3); expect(!strcmp(s, "5 items   |   1 selected, 0 B   |   indexing: 3 files"), "an empty file selected while indexing");
      fmv_status(s, 10, 123456, 1, 1000, 1, 5); expect(strlen(s) == 9, "a tiny buffer is cut safely and terminated"); }

    printf("== right-click menu\n");
    { FmMenuItem m[FMV_MENU_MAX]; int mn = fmv_menu_build(m, 0, 0, 0);
      expect(mn == 10 && m[0].id == FMX_OPEN && m[1].id == FMX_NEWFOLDER && m[2].id == FMX_SEP && m[3].id == FMX_COPY && m[6].id == FMX_RENAME && m[8].id == FMX_SEP && m[9].id == FMX_PROPS, "a folder: Open, New Folder, -, Copy, Cut, Paste, Rename, Delete, -, Properties");
      expect(!m[0].enabled && m[1].enabled && !m[3].enabled && !m[4].enabled && !m[5].enabled && !m[6].enabled && !m[7].enabled && !m[9].enabled, "nothing selected, nothing copied: only New Folder works");
      mn = fmv_menu_build(m, 0, 1, 1); expect(m[0].enabled && m[3].enabled && m[4].enabled && m[5].enabled && m[6].enabled && m[7].enabled && m[9].enabled, "something selected and copied: everything works");
      mn = fmv_menu_build(m, 0, 0, 1); expect(m[5].enabled && !m[3].enabled, "nothing selected but something copied: Paste works, Copy does not");
      mn = fmv_menu_build(m, 1, 1, 1);
      expect(mn == 10 && m[1].id == FMX_OPENLOC && m[1].enabled && !m[5].enabled && m[5].id == FMX_PASTE, "library / search results: 'Open file location' replaces New Folder, and Paste is off even with something copied");
      { int has_new = 0; for (int i = 0; i < mn; i++) if (m[i].id == FMX_NEWFOLDER) has_new = 1; expect(!has_new, "no New Folder in a library"); }
      { FmMenuItem b[FMV_MENU_MAX], e[FMV_MENU_MAX]; int bn = fmv_menu_build(b, 0, 1, 1), en = fmv_menu_build_ex(e, 0, 1, 1, 1);
        expect(en == bn + 1 && en <= FMV_MENU_MAX && e[0].id == FMX_OPEN && e[1].id == FMX_WALLPAPER && e[1].enabled && e[2].id == FMX_NEWFOLDER, "a selected picture: 'Set as wallpaper' sits right under Open, before New Folder, and the menu still fits FMV_MENU_MAX");
        int same = 1; for (int i = 1; i < bn; i++) if (e[i + 1].id != b[i].id || e[i + 1].enabled != b[i].enabled) same = 0; expect(same && e[0].enabled == b[0].enabled, "everything else keeps its order and its enabled state");
        expect(fmv_menu_build_ex(e, 0, 1, 1, 0) == bn, "a selected non-picture: the normal menu");
        expect(fmv_menu_build_ex(e, 0, 0, 0, 1) == bn && e[1].id != FMX_WALLPAPER, "nothing selected: the normal menu, even if the picture flag is set");
        en = fmv_menu_build_ex(e, 1, 1, 0, 1); expect(en == 11 && e[1].id == FMX_WALLPAPER && e[2].id == FMX_OPENLOC, "in library / search results a picture also gets it (before 'Open file location')");
        expect(!strcmp(fmv_menu_label(FMX_WALLPAPER), "Set as wallpaper") && FMX_WALLPAPER != FMX_SEP, "its label"); }
      mn = fmv_menu_build(m, 0, 1, 1);
      expect(fmv_menu_h(m, mn) == 8 * 24 + 2 * 8 + 2, "menu height: 8 items of 24, 2 separators of 8, 2 border");
      expect(fmv_menu_y(m, 0) == 1 && fmv_menu_y(m, 2) == 1 + 48 && fmv_menu_y(m, 3) == 1 + 48 + 8, "entry offsets");
      int mx = 100, my = 100;
      expect(fmv_menu_at(m, mn, mx, my, mx + 5, my + 1) == 0 && fmv_menu_at(m, mn, mx, my, mx + 5, my + 24) == 0 && fmv_menu_at(m, mn, mx, my, mx + 5, my + 25) == 1, "first pixel and last pixel of an entry, then the next entry");
      expect(fmv_menu_at(m, mn, mx, my, mx + 5, my + 1 + 48 + 3) == -1, "a separator is not an entry");
      expect(fmv_menu_at(m, mn, mx, my, mx - 1, my + 5) == -1 && fmv_menu_at(m, mn, mx, my, mx + 184, my + 5) == -1 && fmv_menu_at(m, mn, mx, my, mx + 5, my - 1) == -1, "outside the menu: nothing");
      expect(fmv_menu_at(m, mn, mx, my, mx + 5, my + fmv_menu_h(m, mn) + 2) == -1, "below the menu: nothing");
      int ox, oy; fmv_menu_place(500, 400, 184, 210, 0, 0, 600, 500, &ox, &oy); expect(ox == 416 && oy == 290, "a menu near the bottom right is pulled back inside the window");
      fmv_menu_place(50, 60, 184, 210, 0, 0, 600, 500, &ox, &oy); expect(ox == 50 && oy == 60, "a menu that fits stays where it was asked for");
      fmv_menu_place(5, 5, 184, 210, 10, 20, 600, 500, &ox, &oy); expect(ox == 10 && oy == 20, "never above or left of the window");
      expect(!strcmp(fmv_menu_label(FMX_OPENLOC), "Open file location") && !strcmp(fmv_menu_label(FMX_PROPS), "Properties") && fmv_menu_label(FMX_SEP)[0] == 0, "labels"); }

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
