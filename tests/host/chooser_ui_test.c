/* Host test for the picture chooser (the File Manager in chooser mode) inside the REAL desktop.c (syscalls stubbed):
 * the filter, the footer drawn where it is clickable, Select / Cancel / double-click / Enter / Esc, no file-changing
 * actions, and that a normal File Manager window is untouched. (Based on the fake disk of settings_ui_test.c.)
 * An in-memory disk serves files; the real decoders, the real cover-scaling, the real cfg_load / cfg_save and the real
 * File Manager menu run on top of it. Cannot prove how the pixels look on screen (use FM_DUMP_DIR) or kernel behaviour.
 * Usage: wall_cfg_test <data dir with the JPEG fixtures> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "include/kernel/fsent.h"
#include "include/kernel/fstime.h"

typedef struct { char path[160]; unsigned char* data; int len; } MemFile;
static MemFile MF[64]; static int NMF;
typedef struct { int f, pos, used; } Fd;
static Fd FDS[8];
static uint64_t fake_ticks = 1000; static int n_saved; static int fake_chunk = 65536; static int n_reads;
static char dbg_all[16384]; static int dbg_len;
static void put(const char* path, const void* data, int len) {
    int slot = -1;
    for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) { slot = i; break; }
    if (slot < 0) for (int i = 0; i < NMF; i++) if (!MF[i].path[0]) { slot = i; break; }          /* reuse a dropped slot */
    if (slot < 0) { if (NMF >= (int)(sizeof MF / sizeof MF[0])) { printf("  FAIL  (test setup) fake disk full\n"); exit(2); } slot = NMF++; MF[slot].data = 0; }
    free(MF[slot].data); MF[slot].data = malloc((size_t)len + 1); memcpy(MF[slot].data, data, (size_t)len); MF[slot].len = len;
    snprintf(MF[slot].path, sizeof MF[slot].path, "%s", path);
}
static MemFile* get(const char* path) { for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) return &MF[i]; return 0; }
static void drop(const char* path) { for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) { MF[i].path[0] = 0; } }
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)d; (void)e;
    if (n == 6) { const char* p = (const char*)a; for (int i = 0; i < NMF; i++) if (MF[i].path[0] && !strcmp(MF[i].path, p)) { for (int q = 0; q < 8; q++) if (!FDS[q].used) { FDS[q].used = 1; FDS[q].f = i; FDS[q].pos = 0; return (uint64_t)(50 + q); } } return (uint64_t)-1; }
    if (n == 7) { if (a >= 50 && a < 58) FDS[a - 50].used = 0; return 0; }
    if (n == 8) { if (a < 50 || a >= 58 || !FDS[a - 50].used) return 0; n_reads++; Fd* f = &FDS[a - 50]; MemFile* m = &MF[f->f]; int left = m->len - f->pos, c2 = (int)c < left ? (int)c : left; if (c2 > fake_chunk) c2 = fake_chunk; /* a real read may return less than asked */ if (c2 > 0) { memcpy((void*)b, m->data + f->pos, (size_t)c2); f->pos += c2; } fake_ticks += 1; return (uint64_t)c2; }
    if (n == 18) { put((const char*)a, (const void*)b, (int)c); n_saved++; return 0; }
    if (n == 15) return fake_ticks;
    if (n == 55) { int c2 = (int)b; if (dbg_len + c2 < (int)sizeof dbg_all - 1) { memcpy(dbg_all + dbg_len, (const char*)a, (size_t)c2); dbg_len += c2; dbg_all[dbg_len] = 0; } return 0; }
    if (n == 62) {                                   /* SYS_READDIR3: /ycfs holds one folder and three files */
        FsEnt* out = (FsEnt*)b; if ((int)d > 0) return 0;
        const char* nm[] = { "photo.PNG", "notes.txt", "folder.png", "lake.jpg", "pic.bmp" }; int isd[] = { 0, 0, 1, 0, 0 }; int cnt = 5;
        if (!strcmp((const char*)a, "/ycfs/folder.png")) { static const char* n2[] = { "inner.bmp", "inner.doc", "deep" }; static int d2[] = { 0, 0, 1 }; nm[0] = 0; for (int i = 0; i < 3; i++) { memset(&out[i], 0, sizeof(FsEnt)); strncpy(out[i].name, n2[i], 31); out[i].is_dir = (unsigned char)d2[i]; out[i].size = 100; } return 3; }
        if (strcmp((const char*)a, "/ycfs")) return 0;
        for (int i = 0; i < cnt; i++) { memset(&out[i], 0, sizeof(FsEnt)); strncpy(out[i].name, nm[i], 31); out[i].is_dir = (unsigned char)isd[i]; out[i].size = 100; }
        return cnt;
    }
    if (n == 63) return 1;
    if (n == 26) return (uint64_t)-1;
    return 0;
}
#define main desktop_real_main
#include DESKTOP_SRC
#undef main


static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
#define SENT 0x123456u
static const char* DUMP;
static void dump(const char* name) {
    if (!DUMP) return; char p[300]; snprintf(p, sizeof p, "%s/%s.ppm", DUMP, name); FILE* f = fopen(p, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", (int)FB_W, (int)FB_H); for (u64 i = 0; i < FB_W * FB_H; i++) { u32 c = buf[i]; fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); } fclose(f);
}
static u32 at(int x, int y) { return buf[y * (int)FB_W + x]; }
static unsigned char* mkbmp(int w, int h, int bpp, int* n) {
    int rb = (w * (bpp / 8) + 3) & ~3; int sz = 54 + rb * h; unsigned char* b = calloc(1, (size_t)sz); b[0] = 'B'; b[1] = 'M';
    *(uint32_t*)(b + 2) = (uint32_t)sz; *(uint32_t*)(b + 10) = 54; *(uint32_t*)(b + 14) = 40; *(int32_t*)(b + 18) = w; *(int32_t*)(b + 22) = h; *(uint16_t*)(b + 26) = 1; *(uint16_t*)(b + 28) = (uint16_t)bpp;
    for (int row = 0; row < h; row++) for (int x = 0; x < w; x++) { unsigned char* q = b + 54 + (size_t)row * rb + x * (bpp / 8); q[0] = 200; q[1] = 100; q[2] = 50; }
    *n = sz; return b;
}
static int CI;                                              /* the chooser window */
static int count_col(int x0, int y0, int w, int h, u32 col) { int n = 0; for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) if (at(x, y) == col) n++; return n; }
static void redraw(int wi) { for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = SENT; fm_current = wi; draw_files_content(wi); }
static int count_chooser_wins(void) { int n = 0; for (int k = 0; k < win_count; k++) if (wins[k].id == WIN_FILES && wins[k].visible && fm_states[k].chooser != CH_F_NONE) n++; return n; }
static int find_chooser(void) { for (int k = 0; k < win_count; k++) if (wins[k].id == WIN_FILES && wins[k].visible && fm_states[k].chooser != CH_F_NONE) return k; return -1; }
static int has_name(const char* n) { for (int i = 0; i < fm_count; i++) if (!strcmp(fm_entries[i].name, n)) return 1; return 0; }
static int idx_of(const char* n) { for (int i = 0; i < fm_count; i++) if (!strcmp(fm_entries[i].name, n)) return i; return -1; }
static void item_pos(int wi, int idx, int* sx, int* sy) { FmLayout L; fm_current = wi; fm_layout(wi, &L); FmRect r; fmv_item_rect(&L, fm_count, fm_scroll, idx, &r); *sx = wins[wi].x + r.x + r.w / 2; *sy = wins[wi].y + TITLEBAR_H + r.y + r.h / 2; }
static void click_at(int wi, int x, int y) { mouse_x = x; mouse_y = y; fm_current = wi; fm_click(wi); }
static void click_item(int wi, const char* n) { int sx, sy; fm_current = wi; item_pos(wi, idx_of(n), &sx, &sy); click_at(wi, sx, sy); }
static void dbl_item(int wi, const char* n) { click_item(wi, n); g_now_ticks += 10; click_item(wi, n); }
static ChLayout chl(int wi) { ChLayout L; ch_layout(wins[wi].w, wins[wi].h - TITLEBAR_H, &L); return L; }
static void click_btn(int wi, int which) { ChLayout L = chl(wi); ChRect* r = which ? &L.cancel : &L.pick; click_at(wi, wins[wi].x + r->x + r->w / 2, wins[wi].y + TITLEBAR_H + r->y + r->h / 2); }
static const char* conf(void) { MemFile* m = get("/ycfs/yos.conf"); static char t[CS_TEXT_MAX + 16]; if (!m) return ""; memcpy(t, m->data, (size_t)m->len); t[m->len] = 0; return t; }
static void reopen(void) { if (find_chooser() >= 0) wm_close(find_chooser()); open_picture_chooser(); CI = find_chooser(); fm_current = CI; fm_load(); }

int main(int argc, char** argv) {
    (void)argc; (void)argv; setbuf(stdout, 0); DUMP = getenv("FM_DUMP_DIR");
    FB_W = 1920; FB_H = 1080; g_now_ticks = 1000; cfg_accent = 0x58A6FF; cfg_24h = 1; cfg_showsecs = 1; cs_init(&g_cfg);
    { int bn; unsigned char* b = mkbmp(16, 9, 24, &bn); put("/ycfs/pic.bmp", b, bn); free(b); b = mkbmp(8, 6, 24, &bn); put("/ycfs/folder.png/inner.bmp", b, bn); free(b); }
    wall_path[0] = 0;

    /* ---- opening ---- */
    int w0 = win_count; open_picture_chooser(); CI = find_chooser();
    expect(CI >= 0 && win_count == w0 + 1 && !strcmp(wins[CI].title, "Choose a picture") && wins[CI].id == WIN_FILES, "the chooser is a File Manager window titled 'Choose a picture'");
    expect(wins[CI].w == 760 && wins[CI].h == 520 && wins[CI].min_w == 600 && wins[CI].min_h == 422 && fm_states[CI].chooser == CH_F_IMAGE, "it opens 760x520 with a 600x422 minimum (sidebar + status line + footer) and the image filter");
    { int n0 = win_count; wins[CI].minimized = 1; open_picture_chooser(); expect(win_count == n0 && count_chooser_wins() == 1 && wins[CI].minimized == 0 && focused == CI, "asking again brings the open chooser forward (restored from minimized): no second window"); }
    fm_current = CI; fm_load();
    expect(fm_path_len == 0 && FV.mode == FMV_FOLDER && fmh_cur(&FV.hist) && fmh_cur(&FV.hist)->path[0] == 0, "with no wallpaper chosen it starts at the disk");

    /* ---- the filter ---- */
    expect(fm_count == 4 && has_name("photo.PNG") && has_name("lake.jpg") && has_name("pic.bmp") && has_name("folder.png") && !has_name("notes.txt"), "the list holds the folder and the three pictures; notes.txt is hidden");
    expect(fm_entries[idx_of("folder.png")].is_dir == 1, "(folder.png is a folder: kept although its name looks like a picture)");
    open_files(); int NI = win_count - 1; while (NI >= 0 && !(wins[NI].id == WIN_FILES && fm_states[NI].chooser == CH_F_NONE && wins[NI].visible)) NI--;
    fm_current = NI; fm_load();
    expect(NI >= 0 && NI != CI && fm_count == 5 && has_name("notes.txt"), "a normal File Manager window still lists everything (5 entries)");
    { FmLayout A, B; fm_layout(NI, &A); fm_layout(CI, &B); wins[NI].w = wins[CI].w; wins[NI].h = wins[CI].h; fm_layout(NI, &A);
      expect(A.body.h - B.body.h == CH_FOOTER_H && A.cw == B.cw && A.status.y - B.status.y == CH_FOOTER_H, "the chooser's file area is exactly CH_FOOTER_H rows shorter than a normal window's");
      int ok = 1; FmRect* rs[] = { &B.side, &B.body, &B.det, &B.status }; for (unsigned i = 0; i < 4; i++) if (rs[i]->y + rs[i]->h > ch_body_h(wins[CI].h - TITLEBAR_H)) ok = 0; expect(ok, "no part of the File Manager layout reaches into the footer"); }
    { fm_current = CI; fm_count = 5; const char* nm[] = { "a.txt", "b.png", "c", "d.zip", "e.JPG" }; int dr[] = { 0, 0, 1, 0, 0 };
      for (int i = 0; i < 5; i++) { memset(&fm_entries[i], 0, sizeof(FsEnt)); strcpy(fm_entries[i].name, nm[i]); fm_entries[i].is_dir = (unsigned char)dr[i]; fm_origin[i] = (unsigned short)(100 + i); }
      fm_filter_chooser();
      expect(fm_count == 3 && !strcmp(fm_entries[0].name, "b.png") && !strcmp(fm_entries[1].name, "c") && fm_entries[1].is_dir && !strcmp(fm_entries[2].name, "e.JPG") && fm_origin[0] == 101 && fm_origin[1] == 102 && fm_origin[2] == 104, "the filter compacts the list in order and keeps every kept entry's origin (library results) in step");
      fm_current = NI; fm_count = 5; fm_filter_chooser(); expect(fm_count == 5, "...and does nothing in a normal window"); fm_current = CI; fm_load(); }

    /* ---- drawing: where things are ---- */
    redraw(CI); dump("chooser_empty");
    { Win* w = &wins[CI]; long leak = 0; for (int y = 0; y < (int)FB_H; y++) for (int x = 0; x < (int)FB_W; x++) { int in = x >= w->x && x < w->x + w->w && y >= w->y + TITLEBAR_H && y < w->y + w->h; if (!in && at(x, y) != SENT) leak++; }
      expect(leak == 0, "drawing the chooser touches nothing outside its content area"); }
    { ChLayout L = chl(CI); int fx = wins[CI].x, fy = wins[CI].y + TITLEBAR_H + L.footer.y;
      expect(at(fx + 3, fy + 20) == 0x161B22 && at(fx + 3, fy) == BORDER, "the footer band is drawn (its own colour with a border line on top)");
      expect(at(wins[CI].x + L.pick.x + 2, wins[CI].y + TITLEBAR_H + L.pick.y + 2) == 0x21262D, "nothing selected: Select is greyed");
      expect(at(wins[CI].x + L.cancel.x + 2, wins[CI].y + TITLEBAR_H + L.cancel.y + 2) == 0x21262D && at(wins[CI].x + L.cancel.x, wins[CI].y + TITLEBAR_H + L.cancel.y) == BORDER, "Cancel is a normal button (outlined)"); }

    { ChLayout L = chl(CI); int lx = wins[CI].x + L.label.x, ly = wins[CI].y + TITLEBAR_H + L.label.y;
      expect(count_col(lx, ly, L.label.w, L.label.h, DIM) > 30 && count_col(lx, ly, L.label.w, L.label.h, TEXT) == 0, "nothing selected: the hint is drawn in the dim colour inside the label area"); }
    /* ---- Select with nothing / the wrong thing selected does nothing ---- */
    notif_count = 0; { int ns = n_saved; fm_selected = -1; click_btn(CI, 0); expect(notif_count == 0 && wins[CI].visible && n_saved == ns && wall_path[0] == 0, "Select with nothing selected: nothing happens, the window stays"); }
    { int ns = n_saved; fm_selected = idx_of("folder.png"); click_btn(CI, 0); expect(notif_count == 0 && wins[CI].visible && n_saved == ns && wall_path[0] == 0 && fm_path_len == 0, "Select with a folder selected: nothing happens (it neither opens nor picks)"); }

    /* ---- a click on the footer is swallowed (does not deselect) ---- */
    click_item(CI, "lake.jpg"); { ChLayout L = chl(CI); int sel = fm_selected; click_at(CI, wins[CI].x + 20, wins[CI].y + TITLEBAR_H + L.footer.y + 24);
      expect(sel == idx_of("lake.jpg") && fm_selected == sel, "a click on the footer's label deselects nothing (swallowed)"); }
    redraw(CI); dump("chooser_lake_selected");
    { ChLayout L = chl(CI); int minx = 99999, miny = 99999, maxx = -1, maxy = -1; for (int y = 0; y < (int)FB_H; y++) for (int x = 0; x < (int)FB_W; x++) if (at(x, y) == cfg_accent && y >= wins[CI].y + TITLEBAR_H + L.footer.y) { if (x < minx) minx = x; if (y < miny) miny = y; if (x > maxx) maxx = x; if (y > maxy) maxy = y; }
      expect(minx == wins[CI].x + L.pick.x && maxx == wins[CI].x + L.pick.x + L.pick.w - 1 && miny == wins[CI].y + TITLEBAR_H + L.pick.y && maxy == wins[CI].y + TITLEBAR_H + L.pick.y + L.pick.h - 1, "a picture selected: Select is drawn in the accent colour exactly on its clickable rectangle"); }

    { ChLayout L = chl(CI); int lx = wins[CI].x + L.label.x, ly = wins[CI].y + TITLEBAR_H + L.label.y;
      expect(count_col(lx, ly, L.label.w, L.label.h, TEXT) > 30 && count_col(lx, ly, L.label.w, L.label.h, DIM) == 0, "a picture selected: 'Selected: name' is drawn in the normal text colour inside the label area"); }
    /* ---- Select on a picture that cannot be used keeps the chooser open ---- */
    notif_count = 0; { int ns = n_saved; click_btn(CI, 0); expect(wins[CI].visible && notif_count == 1 && !strcmp(notif_title[0], "Cannot use as wallpaper") && wall_path[0] == 0 && n_saved == ns, "a picture that cannot be loaded: the reason is shown, the window stays open, the wallpaper is unchanged"); }

    put("/ycfs/photo.PNG", "this is not a picture, just text", 32);
    { int wc = win_count; notif_count = 0; dbl_item(CI, "photo.PNG"); expect(win_count == wc && wins[CI].visible && notif_count >= 1 && wall_path[0] == 0, "a double-click on a file that exists but is refused (not a real picture): the reason is shown, the chooser stays, the file is NOT handed to the viewer"); }
    { int bn; unsigned char* b = mkbmp(8, 6, 32, &bn); put("/ycfs/pic.bmp", b, bn); free(b); notif_count = 0; dbl_item(CI, "pic.bmp");
      expect(wins[CI].visible && wall_path[0] == 0 && notif_count == 1 && !strcmp(notif_title[0], "Cannot use as wallpaper"), "a refused BMP (32-bit) on double-click: exactly one notification, the wallpaper's reason; the File Manager's 'Cannot open' is never reached");
      b = mkbmp(16, 9, 24, &bn); put("/ycfs/pic.bmp", b, bn); free(b); }
    { int wc = win_count; notif_count = 0; dbl_item(CI, "lake.jpg"); expect(win_count == wc && wins[CI].visible && notif_count >= 1 && wall_path[0] == 0, "a double-click on a picture that cannot be loaded: the reason is shown, the chooser stays, the file is NOT handed to the viewer"); }

    /* ---- Select on a good picture ---- */
    click_item(CI, "pic.bmp"); notif_count = 0; { int ns = n_saved; click_btn(CI, 0);
      expect(!wins[CI].visible && !strcmp(wall_path, "/ycfs/pic.bmp") && wallpaper_loaded == 1 && n_saved > ns && strstr(conf(), "wallpaper=/ycfs/pic.bmp"), "Select on a good picture: it becomes the wallpaper, is saved in yos.conf, and the chooser closes");
      expect(notif_count == 1 && !strcmp(notif_title[0], "Wallpaper"), "...with one 'Wallpaper changed' notification"); }

    /* ---- double click ---- */
    wall_path[0] = 0; wallpaper_loaded = 0; reopen(); notif_count = 0;
    { click_item(CI, "pic.bmp"); expect(wins[CI].visible && wall_path[0] == 0, "one click only selects"); g_now_ticks += 200; click_item(CI, "pic.bmp"); expect(wins[CI].visible && wall_path[0] == 0, "two clicks too far apart are two single clicks"); g_now_ticks += 10; click_item(CI, "pic.bmp");
      expect(!wins[CI].visible && !strcmp(wall_path, "/ycfs/pic.bmp"), "a double-click on a picture applies it and closes the chooser"); }
    wall_path[0] = 0; wallpaper_loaded = 0; reopen();
    { dbl_item(CI, "folder.png"); expect(wins[CI].visible && !strcmp(fm_path, "folder.png") && wall_path[0] == 0 && fm_count == 2 && has_name("inner.bmp") && has_name("deep") && !has_name("inner.doc"), "a double-click on a folder opens it (and the filter applies there: inner.doc hidden)");
      redraw(CI); dump("chooser_in_folder");
      dbl_item(CI, "inner.bmp"); expect(!wins[CI].visible && !strcmp(wall_path, "/ycfs/folder.png/inner.bmp"), "a picture inside a sub-folder is picked with its full path"); }

    /* ---- the start folder ---- */
    reopen();
    expect(!strcmp(fm_path, "folder.png") && fmh_cur(&FV.hist) && !strcmp(fmh_cur(&FV.hist)->path, "folder.png") && !fmh_can_back(&FV.hist) && fm_count == 2, "with that wallpaper set, the chooser opens in its folder (and Back has nothing to go back to)");
    wall_path[0] = 0; wallpaper_loaded = 0;

    /* ---- no menu, no file changes ---- */
    reopen(); click_item(CI, "photo.PNG");
    { int sx, sy; item_pos(CI, idx_of("photo.PNG"), &sx, &sy); mouse_x = sx; mouse_y = sy; fm_rclick(CI); expect(fm_ctx_open == 0, "right-click in the chooser opens no menu");
      fm_current = NI; fm_load(); click_item(NI, "photo.PNG"); item_pos(NI, idx_of("photo.PNG"), &sx, &sy); mouse_x = sx; mouse_y = sy; fm_rclick(NI); expect(fm_ctx_open == 1, "(control) right-click in a normal File Manager does open its menu"); fm_ctx_open = 0; fm_current = CI; }
    { fm_current = CI; fm_has_clip = 0; fm_selected = idx_of("photo.PNG");
      fm_key(CI, FMK_DELETE, 0, 0); expect(fm_dialog == 0, "Delete in the chooser opens no confirmation");
      fm_key(CI, 'c', 0, 1); fm_key(CI, 'x', 0, 1); expect(fm_has_clip == 0, "Ctrl+C / Ctrl+X in the chooser copy nothing");
      fm_current = NI; fm_selected = idx_of("photo.PNG"); fm_key(NI, FMK_DELETE, 0, 0); expect(fm_dialog == 1, "(control) Delete in a normal File Manager does open the confirmation"); fm_dialog = 0; fm_key(NI, 'c', 0, 1); expect(fm_has_clip == 1, "(control) Ctrl+C in a normal File Manager copies"); fm_has_clip = 0; fm_current = CI; }

    /* ---- keys ---- */
    notif_count = 0; wall_path[0] = 0; wallpaper_loaded = 0;
    { fm_current = CI; fm_selected = idx_of("pic.bmp"); fm_key(CI, '\n', 0, 0); expect(!wins[CI].visible && !strcmp(wall_path, "/ycfs/pic.bmp"), "Enter on a picture applies it and closes the chooser"); }
    wall_path[0] = 0; wallpaper_loaded = 0; reopen();
    { fm_selected = idx_of("folder.png"); fm_key(CI, '\n', 0, 0); expect(wins[CI].visible && !strcmp(fm_path, "folder.png") && wall_path[0] == 0, "Enter on a folder opens it"); }
    { fm_key(CI, 27, 0, 0); expect(!wins[CI].visible && wall_path[0] == 0, "Esc cancels: the window closes, the wallpaper is untouched"); }
    reopen();
    { fm_key(CI, 'z', 0, 0); expect(FV.search_focus == 1 && FV.sbuf[0] == 'z', "typing a letter starts a search as in the File Manager");
      fm_key(CI, 27, 0, 0); expect(wins[CI].visible && FV.sbuf[0] == 0 && FV.search_focus == 0, "Esc while searching only clears the search"); 
      fm_key(CI, 27, 0, 0); expect(!wins[CI].visible, "the next Esc closes the chooser"); }
    reopen();
    { fm_key(CI, 'z', 0, 0); fm_key(CI, '\n', 0, 0); expect(FV.search_focus == 0 && FV.sbuf[0] == 'z' && fm_search_active(), "(a search is active but the box has lost the focus after Enter)");
      fm_key(CI, 27, 0, 0); expect(wins[CI].visible && FV.sbuf[0] == 0 && !fm_search_active(), "Esc with an active (unfocused) search clears it first and does not close the chooser");
      fm_key(CI, 27, 0, 0); expect(!wins[CI].visible, "...the next Esc closes"); }
    reopen(); wall_path[0] = 0; wallpaper_loaded = 0;
    { fm_selected = -1; fm_key(CI, '\n', 0, 0); expect(wins[CI].visible, "Enter with nothing selected does nothing"); click_btn(CI, 1); expect(!wins[CI].visible && wall_path[0] == 0, "Cancel closes the chooser and changes nothing"); }
    { reopen(); fm_current = CI; Win* w = &wins[CI]; (void)w; wm_close(CI); open_picture_chooser(); expect(count_chooser_wins() == 1, "after closing, a new chooser can be opened"); wm_close(find_chooser()); }

    /* ---- at the minimum size, and resized ---- */
    reopen(); { Win* w = &wins[CI]; w->w = w->min_w; w->h = w->min_h; redraw(CI); dump("chooser_min");
      { FmLayout FL; fm_layout(CI, &FL); FmRect lr; fmv_side_rect(&FL, FMV_SIDE_COUNT - 1, &lr); expect(lr.y + lr.h <= FL.status.y && FL.status.y + FL.status.h <= chl(CI).footer.y, "at the minimum size the whole sidebar fits above the status line, which sits above the footer");
        w->h = w->min_h - 1; fm_layout(CI, &FL); fmv_side_rect(&FL, FMV_SIDE_COUNT - 1, &lr); expect(lr.y + lr.h > FL.status.y, "(one pixel less and the last sidebar entry would run into the status line: the minimum is tight)"); w->h = w->min_h; redraw(CI); }
      ChLayout L = chl(CI); int ok = L.label_cols >= 40 && L.pick.x > L.label.x + 300 && L.footer.y + L.footer.h == w->min_h - TITLEBAR_H;
      expect(ok, "at the minimum size the footer fits (40+ label columns, buttons inside the window)");
      long leak = 0; for (int y = 0; y < (int)FB_H; y++) for (int x = 0; x < (int)FB_W; x++) { int in = x >= w->x && x < w->x + w->w && y >= w->y + TITLEBAR_H && y < w->y + w->h; if (!in && at(x, y) != SENT) leak++; } expect(leak == 0, "...and nothing is drawn outside the window");
      click_item(CI, "pic.bmp"); redraw(CI); { int found = 0; for (int x = w->x; x < w->x + w->w; x++) if (at(x, w->y + w->h - CH_FOOTER_H + (CH_FOOTER_H - CH_BTN_H) / 2 + 2) == cfg_accent) found++; expect(found == CH_BTN_W, "the Select button is fully inside the window at the minimum width (accent run == button width)"); }
      w->w = 1000; w->h = 700; redraw(CI); L = chl(CI); expect(L.footer.y + L.footer.h == 700 - TITLEBAR_H && at(w->x + 5, w->y + TITLEBAR_H + L.footer.y + 20) == 0x161B22, "enlarged: the footer follows the bottom edge"); dump("chooser_big"); }
    wm_close(find_chooser());

    /* ---- the accent follows the system accent ---- */
    reopen(); cfg_accent = 0xE0457B; click_item(CI, "pic.bmp"); redraw(CI); { ChLayout L = chl(CI); expect(at(wins[CI].x + L.pick.x + 5, wins[CI].y + TITLEBAR_H + L.pick.y + 5) == 0xE0457B, "Select uses the system accent colour"); } cfg_accent = 0x58A6FF; wm_close(find_chooser());

    /* ---- Settings opens it ---- */
    open_settings(); { int si = settings_win_idx; (void)si; }
    wall_path[0] = 0; w0 = win_count; settings_choose_picture(); expect(count_chooser_wins() == 1 && win_count == w0 + 1, "Settings' 'Choose picture...' (settings_choose_picture) opens the chooser");
    wm_close(find_chooser());
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
