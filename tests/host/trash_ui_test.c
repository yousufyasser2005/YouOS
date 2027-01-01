/* The Trash in the REAL desktop.c, over a small fake disk that really creates, renames and removes things.
 * Cannot prove anything about the real filesystem or how long a move takes there. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "include/kernel/fsent.h"
#include "include/kernel/fstime.h"

typedef struct { int used, dir, len; unsigned long long size; char path[160]; char data[400]; } Node;
static Node N[300];
static unsigned long long seq = 1, now_s = 1798000000ULL;
static int find(const char* p) { for (int i = 0; i < 300; i++) if (N[i].used && !strcmp(N[i].path, p)) return i; return -1; }
static int parent_ok(const char* p) { char d[160]; snprintf(d, sizeof d, "%s", p); char* s = strrchr(d, '/'); if (!s) return 0; *s = 0;
    if (!strcmp(d, "/ycfs")) return 1; int i = find(d); return i >= 0 && N[i].dir; }
static int add(const char* p, int dir, unsigned long long size) {
    for (int i = 0; i < 300; i++) if (!N[i].used) { memset(&N[i], 0, sizeof N[i]); N[i].used = 1; N[i].dir = dir; N[i].size = size; snprintf(N[i].path, 160, "%s", p); seq++; return i; }
    exit(2);
}
static int child_of(const Node* n, const char* d) { size_t l = strlen(d); return n->used && !strncmp(n->path, d, l) && n->path[l] == '/' && !strchr(n->path + l + 1, '/'); }
static int has_children(const char* d) { for (int i = 0; i < 300; i++) if (child_of(&N[i], d)) return 1; return 0; }
static int rm(const char* p) { int i = find(p); if (i < 0 || (N[i].dir && has_children(p))) return -1; N[i].used = 0; seq++; return 0; }
static int fdn[8], fdpos[8];
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)d; (void)e;
    const char* pa = (const char*)a;
    if (n == 6) { int i = find(pa); if (i < 0) return (uint64_t)-1; for (int f = 0; f < 8; f++) if (!fdn[f]) { fdn[f] = i + 1; fdpos[f] = 0; return 40 + f; } return (uint64_t)-1; }
    if (n == 7) { if (a >= 40 && a < 48) fdn[a - 40] = 0; return 0; }
    if (n == 8 && a >= 40 && a < 48) { Node* x = &N[fdn[a - 40] - 1]; int k = x->len - fdpos[a - 40]; if (k > (int)c) k = (int)c; memcpy((void*)b, x->data + fdpos[a - 40], (size_t)k); fdpos[a - 40] += k; return (uint64_t)k; }
    if (n == 53 && a >= 40 && a < 48) return N[fdn[a - 40] - 1].size;
    if (n == 18) { int i = find(pa); if (i < 0) { if (!parent_ok(pa)) return (uint64_t)-1; i = add(pa, 0, 0); } N[i].len = (int)c < 399 ? (int)c : 399; memcpy(N[i].data, (void*)b, (size_t)N[i].len); N[i].size = c; seq++; return 0; }
    if (n == 20) { if (find(pa) >= 0 || !parent_ok(pa)) return (uint64_t)-1; add(pa, 1, 0); return 0; }
    if (n == 21) return (uint64_t)(int64_t)rm(pa);
    if (n == 65) { int done = 0; while (done < (int)c && !rm(pa)) { pa += strlen(pa) + 1; done++; } return (uint64_t)done; }
    if (n == 25) { const char* to = (const char*)b; if (find(pa) < 0 || find(to) >= 0 || !parent_ok(to)) return (uint64_t)-1; size_t l = strlen(pa);
        for (int i = 0; i < 300; i++) if (N[i].used && !strncmp(N[i].path, pa, l) && (!N[i].path[l] || N[i].path[l] == '/')) { char t[320]; snprintf(t, sizeof t, "%s%s", to, N[i].path + l); snprintf(N[i].path, 160, "%.159s", t); }
        seq++; return 0; }
    if (n == 62) { if (strcmp(pa, "/ycfs")) { int i = find(pa); if (i < 0 || !N[i].dir) return (uint64_t)-1; }
        FsEnt* o = (FsEnt*)b; long k = 0, seen = 0;
        for (int i = 0; i < 300 && k < (long)c; i++) if (child_of(&N[i], pa) && seen++ >= (long)d) { memset(&o[k], 0, sizeof o[k]); snprintf(o[k].name, 32, "%.31s", strrchr(N[i].path, '/') + 1); o[k].size = N[i].dir ? 0 : N[i].size; o[k].is_dir = N[i].dir; o[k].mtime = o[k].ctime = 1790000000; k++; }
        return (uint64_t)k; }
    if (n == 64) { unsigned long long* s = (unsigned long long*)a; memset(s, 0, 64); s[0] = 4096; s[1] = 1000; s[2] = 500; s[3] = 1000; s[4] = 500; s[5] = 100; return 0; }
    if (n == 51) { int y, mo, dd, h, mi, s; if (b || a) return 0; fst_to_civil(now_s, &y, &mo, &dd, &h, &mi, &s);
        return ((uint64_t)y << 40) | ((uint64_t)mo << 32) | ((uint64_t)dd << 24) | ((uint64_t)h << 16) | ((uint64_t)mi << 8) | (uint64_t)s; }
    if (n == 63) return seq;
    if (n == 15) { static uint64_t t; return t += 3; }
    if (n == 26) { struct { char name[32]; unsigned int size; unsigned char is_dir; }* o = (void*)b; long k = 0;
        for (int i = 0; i < 300 && k < (long)c; i++) if (child_of(&N[i], pa)) { snprintf(o[k].name, 32, "%.31s", strrchr(N[i].path, '/') + 1); o[k].size = (unsigned)N[i].size; o[k].is_dir = (unsigned char)N[i].dir; k++; }
        return (uint64_t)k; }
    return 0;
}
#define main desktop_real_main
#include DESKTOP_SRC
#undef main

static int failures = 0, W;
#define expect(c, msg) do { if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
static void paint(void) { fm_current = W; draw_files_content(W); }
static void click_abs(int x, int y) { g_now_ticks += 100; mouse_x = x; mouse_y = y; fm_current = W; fm_click(W); }
static void settle(void) { for (long i = 0; i < 50000000L && (g_qn || ftj_active()); i++) { g_now_ticks += 5; xfer_pump(); fm_queue_pump(); } paint(); fm_fill(1); paint(); }
static int idx(const char* n) { for (int i = 0; i < fml_states[W].count; i++) if (!strcmp(fml_states[W].entries[i].name, n)) return i; return -1; }
static void pick(const char* n) { fm_current = W; fm_selected = idx(n); }
static void confirm(void) { Win* w = &wins[W]; click_abs(w->x + (w->w - 300) / 2 + 70, w->y + TITLEBAR_H + (w->h - TITLEBAR_H - 88) / 2 + 70); }
static void dlg(int b) { FmTrDlg d; fm_tr_dlg(&wins[W], fm_dialog, &d); click_abs(d.b[b].x + d.b[b].w / 2, d.b[b].y + d.b[b].h / 2); }
static void del(const char* n) { pick(n); fm_do_action(FMX_DELETE); confirm(); settle(); }
static void side(int id) { FmLayout L; fm_layout(W, &L); FmRect r; fmv_side_rect(&L, id, &r); click_abs(wins[W].x + r.x + 20, wins[W].y + TITLEBAR_H + r.y + 10); }
static void disk(void) { side(FMV_SIDE_DISK); paint(); }
static void trash(void) { side(FMV_SIDE_TRASH); paint(); }
static int in_trash_count(void) { tr_scan(); return g_tr_n; }

int main(void) {
    setbuf(stdout, 0); FB_W = 1920; FB_H = 1080; cfg_accent = 0x58A6FF; ft_tsc_per_ms = 1000000;
    add("/ycfs/a.txt", 0, 1000); add("/ycfs/b.txt", 0, 2000); add("/ycfs/docs", 1, 0); add("/ycfs/docs/in.txt", 0, 300);
    add("/ycfs/docs/deep", 1, 0); add("/ycfs/docs/deep/x.bin", 0, 500);
    add("/ycfs/huge.bin", 0, 700000); add("/ycfs/half1", 0, 400000); add("/ycfs/half2", 0, 400000);
    add("/ycfs/bigdir", 1, 0); add("/ycfs/bigdir/one", 0, 400000); add("/ycfs/bigdir/two", 0, 400000);
    W = wm_new(WIN_FILES, 100, 60, 900, 700, "File Manager", 0x58A6FF); focused = W; fm_current = W; fm_load(); paint();

    del("a.txt");
    expect(find("/ycfs/a.txt") < 0 && in_trash_count() == 1 && g_tr[0].size == 1000 && !g_tr[0].from[0] && g_tr[0].at == now_s, "Delete moves a file to the Trash and notes its size, folder and time");
    expect(idx(".trash") < 0 && idx("b.txt") >= 0, "the Trash folder is not listed on the disk");
    del("docs");
    expect(find("/ycfs/docs") < 0 && in_trash_count() == 2 && g_tr_used == 1000 + 300 + 500, "a folder goes whole, its size counted to the bottom");

    del("huge.bin");
    expect(fm_dialog == 5 && find("/ycfs/huge.bin") >= 0 && strstr(g_tr_msg1, "too big"), "a file over 15% of the disk is refused with a message");
    paint(); dlg(0); expect(fm_dialog == 0, "OK closes it");
    del("bigdir");
    expect(fm_dialog == 5 && find("/ycfs/bigdir/one") >= 0 && strstr(g_tr_msg1, "too big"), "so is a folder that adds up to more"); dlg(0);
    del("half1"); del("half2");
    expect(find("/ycfs/half1") < 0 && find("/ycfs/half2") >= 0 && fm_dialog == 5 && strstr(g_tr_msg1, "enough space"), "when the Trash is too full the next one is refused"); dlg(0);

    pick("half2"); fm_key(W, FMK_DELETE, 1, 0); paint(); expect(fm_dialog == 1 && g_fm_forever[W], "Shift+Delete asks to delete for good");
    confirm(); settle(); expect(find("/ycfs/half2") < 0 && in_trash_count() == 3, "and does not use the Trash");

    trash();
    expect(fm_in_trash() && fml_states[W].count == 3 && idx("a.txt") >= 0 && idx("docs") >= 0 && fml_states[W].entries[idx("docs")].is_dir, "the sidebar opens the Trash, with the original names");
    { char r[220]; fm_entry_shown_dir(idx("a.txt"), r, sizeof r); char f[220]; fm_entry_full(idx("a.txt"), f, sizeof f);
      expect(!r[0] && strstr(f, "/.trash/"), "it shows where an item came from, while acting on where it is"); }
    pick("docs"); fm_activate(idx("docs")); expect(fm_dialog == 5 && fm_in_trash(), "nothing in the Trash opens"); dlg(0);
    pick("docs"); fm_do_action(FMX_RENAME); fm_do_action(FMX_CUT); expect(!fm_dialog && !fm_has_clip, "and cannot be renamed or cut");
    pick("docs"); fm_do_action(FMX_RESTORE); settle();
    expect(find("/ycfs/docs/deep/x.bin") >= 0 && in_trash_count() == 2, "Restore puts the folder back where it was");
    disk(); fm_goto(FMV_FOLDER, 0, "docs", 1); paint(); del("in.txt"); disk(); del("docs"); trash();
    pick("in.txt"); fm_do_action(FMX_RESTORE); settle();
    expect(find("/ycfs/docs/in.txt") >= 0, "restoring a file whose folder is gone recreates the folder");
    add("/ycfs/a.txt", 0, 5); pick("a.txt"); fm_do_action(FMX_RESTORE); settle();
    expect(N[find("/ycfs/a.txt")].size == 5 && idx("a.txt") >= 0, "a restore never overwrites: the item stays in the Trash");

    pick("a.txt"); fm_do_action(FMX_DELETE); paint(); expect(fm_dialog == 1 && g_fm_forever[W], "Delete inside the Trash is for good");
    confirm(); settle(); expect(idx("a.txt") < 0 && find("/ycfs/a.txt") >= 0, "it goes, and the new file of that name stays");

    FmLayout SL; fm_layout(W, &SL); FmRect tr; fmv_side_rect(&SL, FMV_SIDE_TRASH, &tr);
    int sx = wins[W].x + tr.x, sy = wins[W].y + TITLEBAR_H + tr.y, by = sy + tr.h + 1;
    FmMenuItem mi[FMV_MENU_MAX];
    { int k = idx("a.txt") >= 0 ? idx("a.txt") : 0; FmRect r; paint(); fmv_item_rect(&SL, fml_states[W].count, fm_scroll, k, &r);
      mouse_x = wins[W].x + r.x + 60; mouse_y = wins[W].y + TITLEBAR_H + r.y + 8; fm_rclick(W);
      int n = fm_menu_build(mi, 1, fm_selected); expect(n == 2 && mi[0].id == FMX_RESTORE && mi[1].id == FMX_DELETE, "right-click on an item in Trash: only Restore and Delete"); fm_ctx_open = 0; }
    disk(); mouse_x = sx + 30; mouse_y = sy + 10; fm_rclick(W); paint();
    { int n = fm_menu_build(mi, 0, fm_selected); expect(fm_ctx_open && n == 2 && mi[0].id == FMX_EMPTY && mi[1].id == FMX_AUTODEL, "right-click on the sidebar's Trash: Empty Trash and Trash settings"); }
    fm_ctx_open = 0; fm_do_action(FMX_AUTODEL);
    int on, days; tr_auto_get(&on, &days); expect(fm_dialog == 6 && !on && days == 30, "auto-delete starts off, at 30 days");
    paint(); dlg(0); dlg(1); dlg(1); dlg(3); tr_auto_get(&on, &days); expect(on && days == 11, "it can be switched on and the days changed");
    dlg(1); dlg(1); tr_auto_get(&on, &days); expect(days == 1, "never below one day"); dlg(5); expect(!fm_dialog, "Close");
    int had = in_trash_count(); g_tr_next = 0; fm_queue_pump(); settle(); expect(had > 0 && in_trash_count() == had, "fresh items are kept");
    now_s += 2 * 86400; tr_auto_set(0, 1); g_tr_next = 0; fm_queue_pump(); settle(); expect(in_trash_count() == had, "old ones too while it is off");
    tr_auto_set(1, 1); g_tr_next = 0; fm_queue_pump(); settle(); expect(in_trash_count() == 0, "switched on, items past the limit are removed");

    disk(); g_now_ticks += 100; fm_index_frame(); paint();
    expect(g_tr_side_n == 0 && buf[by * (int)FB_W + sx + 2] == 0x30363D, "an empty Trash: count 0 and an empty bar");
    { unsigned long long cap = tr_cap(); static const int pc[3] = { 50, 80, 95 }; static const u32 col[3] = { 0x3FB950, 0xD29922, 0 };
      for (int k = 0; k < 3; k++) { char nm[32]; snprintf(nm, 32, "/ycfs/fill%d", k); add(nm, 0, cap * pc[k] / 100);
        expect(!tr_put(nm, cap * pc[k] / 100), "put"); seq++; g_now_ticks += 100; fm_index_frame(); paint();
        expect(g_tr_side_n == 1 && buf[by * (int)FB_W + sx + 2] == (k == 2 ? RED : col[k]) && buf[by * (int)FB_W + sx + tr.w - 2] == 0x30363D,
               k == 0 ? "half full: green bar, count 1" : k == 1 ? "80%: orange" : "95%: red");
        fm_do_action(FMX_EMPTY); dlg(0); settle(); g_now_ticks += 100; fm_index_frame(); } }
    disk(); del("b.txt"); trash(); { FmLayout L; fm_layout(W, &L); click_abs(wins[W].x + L.search.x + 10, wins[W].y + TITLEBAR_H + L.search.y + 8); }
    paint(); expect(fm_dialog == 7, "the Empty Trash button asks first");
    dlg(1); expect(!fm_dialog && in_trash_count() == 1, "Cancel keeps everything");
    fm_do_action(FMX_EMPTY); dlg(0); settle(); expect(in_trash_count() == 0 && fml_states[W].count == 0 && find("/ycfs/.trash/auto") >= 0, "Empty removes it all, not the setting");
    /* ---- a copy that will not fit is refused before it starts (2,048,000 bytes free here) */
    add("/ycfs/dest", 1, 0); add("/ycfs/whale", 0, 3000000); add("/ycfs/minnow", 0, 100);
    add("/ycfs/pack", 1, 0); add("/ycfs/pack/p1", 0, 1100000); add("/ycfs/pack/p2", 0, 1100000);
    disk(); fm_goto(FMV_FOLDER, 0, "", 1); paint();
    pick("whale"); fm_do_action(FMX_COPY); fm_goto(FMV_FOLDER, 0, "dest", 1); paint(); fm_do_action(FMX_PASTE);
    expect(fm_dialog == 5 && strstr(g_tr_msg1, "Not enough") && !g_qn && !ftj_active() && find("/ycfs/dest/whale") < 0, "a file bigger than the free space is not copied");
    paint(); dlg(0);
    disk(); pick("pack"); fm_do_action(FMX_COPY); fm_goto(FMV_FOLDER, 0, "dest", 1); paint(); fm_do_action(FMX_PASTE);
    expect(fm_dialog == 5 && find("/ycfs/dest/pack") < 0, "nor a folder whose files add up to more"); dlg(0);
    disk(); pick("minnow"); fm_do_action(FMX_COPY); fm_goto(FMV_FOLDER, 0, "dest", 1); paint(); fm_do_action(FMX_PASTE); settle();
    expect(fm_dialog != 5, "a small one goes through");
    disk(); pick("whale"); fm_do_action(FMX_CUT); fm_goto(FMV_FOLDER, 0, "dest", 1); paint(); fm_do_action(FMX_PASTE); settle();
    expect(find("/ycfs/dest/whale") >= 0 && fm_dialog != 5, "a move needs no room");
    disk(); fm_selected = idx("minnow"); fm_current = W; { g_nclips = 2; strcpy(g_clips[0].path, "/ycfs/dest/whale"); g_clips[0].is_dir = 0; strcpy(g_clips[1].path, "/ycfs/minnow"); g_clips[1].is_dir = 0; }
    fm_has_clip = 1; fm_clip_cut = 0; fm_do_action(FMX_PASTE); expect(fm_dialog == 5 && !g_qn, "several items are added up before any is copied");
    /* ---- the view is remembered, and the rename box fits the name ---- */
    disk(); fm_current = W; fm_set_view(FMV_GRID);
    expect(cs_get_int(&g_cfg, "fm_view", -1, 0, 9) == FMV_GRID, "choosing the grid is written to the settings");
    fmv_states[W].view = FMV_LIST; fml_states[W].loaded = 0; fm_load(); expect(fmv_states[W].view == FMV_GRID, "a new window uses it");
    fmv_states[W].view = FMV_LIST; fm_load(); expect(fmv_states[W].view == FMV_LIST, "a later reload leaves the view alone");
    fm_set_view(FMV_GRID); fm_set_view(FMV_LIST); fml_states[W].loaded = 0; fm_load(); expect(fmv_states[W].view == FMV_LIST, "and the list again after choosing that");
    for (int v = 0; v < 2; v++) {
        fm_set_view(v ? FMV_GRID : FMV_LIST); paint(); pick("minnow"); fm_do_action(FMX_RENAME); FmRect b; paint();
        int got = fm_rn_box(W, &b); FmLayout L; fm_layout(W, &L); FmRect it; fmv_item_rect(&L, fml_states[W].count, fml_states[W].scroll, fm_selected, &it);
        expect(fm_dialog == 2 && got && b.w == (6 + 1) * 8 + 8, v ? "grid: the box is as wide as the name" : "list: the box is as wide as the name");
        if (v) expect(b.y == wins[W].y + TITLEBAR_H + it.y + 66 && b.x + b.w / 2 == wins[W].x + it.x + it.w / 2, "and sits on the name, centred");
        for (int z = 0; z < 12; z++) fm_dlg_key(W, 'z', 0, 0); fm_rn_box(W, &b); expect(b.w > 40 && b.w <= 304, "it grows while typing"); fm_dialog = 0;
    }
    return failures != 0;
}
