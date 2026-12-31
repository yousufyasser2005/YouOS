/* Host test for the File Manager glue in the REAL desktop.c (syscalls stubbed, like window_slots_test.c).
 *
 * A fake disk answers SYS_READDIR3 / SYS_FSSEQ; the test draws the real window into the real framebuffer buffer
 * (optionally dumping PPM files: set FM_DUMP_DIR) and drives the real fm_click / fm_rclick / fm_key / fm_wheel with
 * pointer positions taken from the SAME layout the drawing uses (fmv_layout, tested on its own in fmview_test.c).
 * It proves what a click does, what each mode lists, how sorting, search, history and the menu behave, and that file
 * operations name the right path in library and search results. It cannot prove how the pixels look on a real screen
 * (use the dumps) or anything about the kernel. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "include/kernel/fsent.h"
#include "include/kernel/fstime.h"

/* ---------- the fake disk ---------- */
typedef struct { char dir[160]; FsEnt e; } Row;
static Row ROW[1800]; static int NROW;
static uint64_t fake_seq = 1, fake_ticks = 1000;
static char last_rename_from[240], last_rename_to[240], last_mkdir[240]; static int n_rename, n_mkdir;
static char fake_syslog[16384]; static int fake_syslog_len;
/* ---- a few real files for the media loaders: a 4x4 PNG, a short WAV, a corrupt PNG ---- */
static const unsigned char TINY_PNG[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,4,0,0,0,4,8,2,0,0,0,38,147,9,41,0,0,0,20,73,68,65,84,120,218,99,60,33,103,195,0,3,76,12,72,0,55,7,0,58,52,1,42,237,37,1,136,0,0,0,0,73,69,78,68,174,66,96,130};
static unsigned char fake_wav[44 + 4000]; static unsigned char junk_png[100];
typedef struct { const char* path; const unsigned char* data; int len; int pos; } FakeFile;
static FakeFile FFILES[4]; static char last_dbglog[300]; static int n_fake_reads;
static void build_fake_files(void) {
    memcpy(fake_wav, "RIFF", 4); *(uint32_t*)(fake_wav + 4) = 36 + 4000; memcpy(fake_wav + 8, "WAVEfmt ", 8); *(uint32_t*)(fake_wav + 16) = 16;
    *(uint16_t*)(fake_wav + 20) = 1; *(uint16_t*)(fake_wav + 22) = 2; *(uint32_t*)(fake_wav + 24) = 44100; *(uint32_t*)(fake_wav + 28) = 44100 * 4;
    *(uint16_t*)(fake_wav + 32) = 4; *(uint16_t*)(fake_wav + 34) = 16; memcpy(fake_wav + 36, "data", 4); *(uint32_t*)(fake_wav + 40) = 4000;
    for (int i = 0; i < 4000; i++) fake_wav[44 + i] = (unsigned char)(i * 7);
    for (int i = 0; i < 100; i++) junk_png[i] = (unsigned char)(i * 13 + 5);
    FFILES[0].path = "/ycfs/pic.png";  FFILES[0].data = TINY_PNG;  FFILES[0].len = sizeof TINY_PNG;
    FFILES[1].path = "/ycfs/tone.wav"; FFILES[1].data = fake_wav;  FFILES[1].len = sizeof fake_wav;
    FFILES[2].path = "/ycfs/bad.png";  FFILES[2].data = junk_png;  FFILES[2].len = sizeof junk_png;
}
static char saved_path[120]; static char saved_byte; static int n_saved; static int fake_units_file;   /* SYS_SAVEFILE record; a pretend /ycfs/yos.units */
static void add(const char* dir, const char* name, int is_dir, unsigned long long size, unsigned long long mt, unsigned long long ct) {
    snprintf(ROW[NROW].dir, sizeof ROW[NROW].dir, "%s", dir); memset(&ROW[NROW].e, 0, sizeof(FsEnt));
    strncpy(ROW[NROW].e.name, name, 31); ROW[NROW].e.size = size; ROW[NROW].e.mtime = mt; ROW[NROW].e.ctime = ct; ROW[NROW].e.is_dir = (unsigned char)is_dir; NROW++;
}
static unsigned long long D(int d, int h) { return fst_from_civil(2026, 11, d, h, 30, 0); }
static void build_disk(void) {
    NROW = 0;
    const char* top_dirs[] = { "lost+found", "docs", "test", "lib", "newdir2", "new", 0 };   /* ("many" is added at the end) */
    for (int i = 0; top_dirs[i]; i++) add("/ycfs", top_dirs[i], 1, 0, D(10, 9), D(10, 9));
    add("/ycfs", "auth.dat", 0, 2048, D(1, 8), 0);                add("/ycfs", "evtest.py", 0, 137, D(2, 8), D(2, 8));
    add("/ycfs", "hello.py", 0, 62, D(2, 9), D(2, 9));            add("/ycfs", "new test.txt", 0, 20, D(3, 8), D(3, 8));
    add("/ycfs", "test.jpg", 0, 23040, D(4, 8), D(4, 8));         add("/ycfs", "test.png", 0, 11366, D(4, 9), D(4, 9));
    add("/ycfs", "test.ymjp", 0, 1363148, D(5, 8), D(5, 8));      add("/ycfs", "wall.bmp", 0, 3000000, D(6, 8), D(6, 8));
    add("/ycfs", "ding.wav", 0, 205414, D(7, 8), D(7, 8));        add("/ycfs", "big.bin", 0, 20971520ULL, D(8, 8), D(8, 8));
    add("/ycfs", "large.bin", 0, 419430400ULL, D(9, 8), D(9, 8)); add("/ycfs", "long.ymjp", 0, 4928307, D(9, 12), D(9, 12));
    add("/ycfs", "Zebra.txt", 0, 5, D(12, 8), D(12, 8));
    add("/ycfs/docs", "test", 1, 0, D(11, 8), D(11, 8));          add("/ycfs/docs", "report 2026.pdf", 0, 55555, D(11, 9), D(11, 9));
    add("/ycfs/docs", "notes.txt", 0, 300, D(11, 10), D(11, 10));
    add("/ycfs/docs/test", "test.jpg", 0, 23040, D(12, 8), D(12, 8)); add("/ycfs/docs/test", "test.png", 0, 11366, D(12, 9), D(12, 9));
    add("/ycfs/docs/test", "long.ymjp", 0, 4928307, D(12, 10), D(12, 10));
    add("/ycfs/test", "big.bin", 0, 20971520ULL, D(8, 8), D(8, 8)); add("/ycfs/test", "ding.wav", 0, 205414, D(7, 8), D(7, 8));
    add("/ycfs/test", "test.png", 0, 11366, D(4, 9), D(4, 9));     add("/ycfs/test", "test.jpg", 0, 23040, D(4, 8), D(4, 8));
    add("/ycfs/test", "test.ymjp", 0, 1363148, D(5, 8), D(5, 8));  add("/ycfs/test", "large.bin", 0, 419430400ULL, D(9, 8), D(9, 8));
    add("/ycfs/test", "hi.txt", 0, 154, D(5, 9), D(5, 9));
    add("/ycfs/newdir2", "test", 1, 0, D(12, 11), D(12, 11));      add("/ycfs/newdir2", "hello.txt", 0, 61, D(12, 11), D(12, 11));
    add("/ycfs/newdir2/test", "test.jpg", 0, 23040, D(12, 12), D(12, 12)); add("/ycfs/newdir2/test", "test.png", 0, 11366, D(12, 12), D(12, 12));
    add("/ycfs/new", "test", 1, 0, D(12, 13), D(12, 13));          add("/ycfs/new/test", "test.jpg", 0, 23040, D(12, 13), D(12, 13));
    add("/ycfs/lib", "mylib.py", 0, 900, D(10, 10), D(10, 10));
}
static int fail_ops; static char fake_clip[512]; static int fake_clip_len; static unsigned last_chmod = 9999; static int n_chmod;
static int fake_mods, n_removed, n_batches; static char removed[64][100]; static const char* refuse;
static unsigned long long fake_free;
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)e;
    if (n == 58) { int l = (int)b < 511 ? (int)b : 511; memcpy(fake_clip, (const char*)a, (size_t)l); fake_clip_len = l; return 0; }          /* SYS_CLIPSET */
    if (n == 59) { int l = fake_clip_len < (int)b ? fake_clip_len : (int)b; memcpy((char*)a, fake_clip, (size_t)l); return (uint64_t)fake_clip_len; }   /* SYS_CLIPGET */
    if (n == 60) { *(unsigned*)a = (unsigned)fake_clip_len; *(unsigned*)b = 1; *(unsigned*)c = 1; return 0; }                                       /* SYS_CLIPINFO */
    if (n == 35) { *(unsigned*)b = 0; *(unsigned*)c = 0; *(unsigned short*)d = 0644; return 0; }                                                    /* SYS_FILEINFO: owner 0, mode 644 */
    if (n == 33) { last_chmod = (unsigned)b; n_chmod++; return 0; }                                                                                  /* SYS_CHMOD */
    if ((n == 25 || n == 20) && fail_ops) return (uint64_t)-1;
    if (n == 64) {                                   /* SYS_FSSTAT: 4 GB, fake_free blocks free */
        unsigned long long* s = (unsigned long long*)a; memset(s, 0, 64); if (!fake_free) return (uint64_t)-1;
        s[0] = 4096; s[1] = 1048576; s[2] = fake_free; s[3] = 1000; s[4] = 500; s[5] = 100; return 0; }
    if (n == 62) {                                   /* SYS_READDIR3(path, buf, max, skip) */
        const char* path = (const char*)a; FsEnt* out = (FsEnt*)b; int max = (int)c, skip = (int)d, k = 0, seen = 0;
        int found = 0; for (int i = 0; i < NROW; i++) if (!strcmp(ROW[i].dir, path)) found = 1;
        if (!found && strcmp(path, "/ycfs")) { int isdir = 0; for (int i = 0; i < NROW; i++) { char full[240]; snprintf(full, sizeof full, "%s/%s", ROW[i].dir, ROW[i].e.name); if (ROW[i].e.is_dir && !strcmp(full, path)) isdir = 1; } if (!isdir) return (uint64_t)-1; }
        for (int i = 0; i < NROW && k < max; i++) { if (strcmp(ROW[i].dir, path)) continue; if (seen++ < skip) continue; memcpy(&out[k++], &ROW[i].e, sizeof(FsEnt)); }
        return (uint64_t)k;
    }
    if (n == 67) return (uint64_t)fake_mods;          /* SYS_MODS */
    if (n == 65 || n == 21) {                         /* SYS_UNLINKV / SYS_UNLINK: really remove the rows */
        const char* p = (const char*)a; int cnt = n == 65 ? (int)c : 1, done = 0;
        if (n == 65) n_batches++;
        for (int k = 0; k < cnt; k++, p += strlen(p) + 1) {
            int f = -1; for (int i = 0; i < NROW; i++) { char full[260]; snprintf(full, sizeof full, "%s/%s", ROW[i].dir, ROW[i].e.name); if (!strcmp(full, p)) f = i; }
            if (f < 0 || (refuse && !strcmp(ROW[f].e.name, refuse))) break;
            snprintf(removed[n_removed++ % 64], 100, "%s", p); memmove(&ROW[f], &ROW[f + 1], (size_t)(NROW - f - 1) * sizeof(Row)); NROW--; done++;
        }
        fake_seq++;
        return n == 65 ? (uint64_t)done : (done ? 0 : (uint64_t)-1);
    }
    if (n == 63) return fake_seq;                    /* SYS_FSSEQ */
    if (n == 18) { snprintf(saved_path, sizeof saved_path, "%s", (const char*)a); if (c >= 1) saved_byte = *(char*)b; n_saved++; return 0; }   /* SYS_SAVEFILE */
    if (n == 55) { int c2 = (int)b < 299 ? (int)b : 299; memcpy(last_dbglog, (const char*)a, (size_t)c2); last_dbglog[c2] = 0; return 0; }   /* SYS_DBGLOG */
    if (n == 8 && a >= 40 && a < 44) { n_fake_reads++; fake_ticks += 5; FakeFile* f = &FFILES[a - 40]; int left = f->len - f->pos, c2 = (int)c < left ? (int)c : left; memcpy((void*)b, f->data + f->pos, (size_t)c2); f->pos += c2; return (uint64_t)c2; }   /* SYS_FREAD of a fake file: each read costs 5 ticks */
    if (n == 8) { if (fake_units_file && a == 9) { *(char*)b = fake_units_file == 2 ? 'b' : 'd'; return 1; } return 0; }               /* SYS_FREAD of the pretend units file */
    if (n == 28) {                                   /* SYS_READSYSLOG(buf, size): the log as one string, like the kernel's RAM buffer */
        int c = fake_syslog_len < (int)b - 1 ? fake_syslog_len : (int)b - 1; memcpy((char*)a, fake_syslog, (size_t)c); return (uint64_t)c;
    }
    if (n == 6 || n == 7) {                          /* SYS_OPEN / SYS_CLOSE: a path exists when the fake disk has it */
        if (n == 7) return 0;
        const char* p = (const char*)a; if (!strcmp(p, "/ycfs/yos.units")) return fake_units_file ? 9 : (uint64_t)-1;
        for (int q = 0; q < 3; q++) if (FFILES[q].path && !strcmp(p, FFILES[q].path)) { FFILES[q].pos = 0; return (uint64_t)(40 + q); }
        if (!strcmp(p, "/ycfs") || !strcmp(p, "/ycfs/")) return 3;
        for (int i = 0; i < NROW; i++) { char full[260]; snprintf(full, sizeof full, "%s/%s", ROW[i].dir, ROW[i].e.name); if (!strcmp(full, p)) return 3; }
        return (uint64_t)-1;
    }
    if (n == 15) return fake_ticks;                  /* SYS_TICKS */
    if (n == 26) return (uint64_t)-1;                /* SYS_READDIR2: not needed, the extended listing works */
    if (n == 25) { snprintf(last_rename_from, sizeof last_rename_from, "%s", (const char*)a); snprintf(last_rename_to, sizeof last_rename_to, "%s", (const char*)b); n_rename++; return 0; }
    if (n == 20) { snprintf(last_mkdir, sizeof last_mkdir, "%s", (const char*)a); n_mkdir++; return 0; }
    return 0;
}
#define main desktop_real_main
#include DESKTOP_SRC
#undef main

static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)

#define TLINE(i) (tlines[i])                       /* a line of the built-in terminal's output */
static int W;                                         /* the window under test */
static void mouse(int rx, int ry) { mouse_x = wins[W].x + rx; mouse_y = wins[W].y + TITLEBAR_H + ry; }
static void click(int rx, int ry) { mouse(rx, ry); fm_click(W); }
static void click_rect(const FmRect* r) { click(r->x + r->w / 2, r->y + r->h / 2); }
static void rclick(int rx, int ry) { mouse(rx, ry); fm_rclick(W); }
static void tick(int n) { g_now_ticks += (u64)n; fake_ticks += (uint64_t)n; }
static FmLayout lay(void) { FmLayout L; fm_layout(W, &L); return L; }
static void settle(void) { for (int i = 0; i < 400 && g_li.state != LI_DONE; i++) { tick(1); fm_index_frame(); } fm_index_frame(); }
static int name_is(int i, const char* n) { return i >= 0 && i < fml_states[W].count && !strcmp(fml_states[W].entries[i].name, n); }
static void type(const char* s) { for (; *s; s++) fm_key(W, (unsigned char)*s, 0, 0); }
static void click_item(int idx) { FmLayout L = lay(); FmRect r; if (fmv_item_rect(&L, fm_count, fm_scroll, idx, &r)) click(r.x + r.w / 2, r.y + r.h / 2); }
static void dump(const char* name) {
    const char* dir = getenv("FM_DUMP_DIR"); if (!dir) return;
    char p[300]; snprintf(p, sizeof p, "%s/%s.ppm", dir, name); FILE* f = fopen(p, "wb"); if (!f) return;
    int x0 = wins[W].x - 10, y0 = wins[W].y - 10, w = wins[W].w + 20, h = wins[W].h + 20;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) { u32 c = buf[y * (int)FB_W + x]; fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); }
    fclose(f);
}
static void paint(const char* name) {
    for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = 0x1B2A3A;                                  /* a desktop-ish background */
    rect(wins[W].x, wins[W].y, wins[W].w, TITLEBAR_H, 0x21262D); text(wins[W].x + 12, wins[W].y + 6, "File Manager", TEXT, 0x21262D);
    fm_current = W; draw_files_content(W); dump(name);
}

/* ---- v51: multi-select in the side panel and in Properties (foldersize.h walks the tree in the background) ---- */
static unsigned pxl(int x, int y) { return buf[y * (int)FB_W + x]; }
static int sel_name(const char* n) { for (int i = 0; i < fm_count; i++) if (!strcmp(fm_entries[i].name, n)) { fm_selected = i; return 1; } return 0; }
static int DX(void) { return wins[W].x + (wins[W].w - 320) / 2; }
static int DY(int dh) { return wins[W].y + TITLEBAR_H + (wins[W].h - TITLEBAR_H - dh) / 2; }
/* the real main loop, one frame: the update step first, then drawing (which renews the request) */
static void frame(void) { tick(1); fm_fsz_update(); paint(0); }
static void forget(void) { memset(&g_dc, 0, sizeof g_dc); fsz_cancel(&g_fsz); }
static void frames(int n) { for (int k = 0; k < n; k++) frame(); }
/* how many places in the window show s in colour col (glyph pixels only; the background is ignored) */
static int find_text(const char* s, u32 col) {
    int n = (int)strlen(s) * 8; static unsigned char fg[400 * 16]; if (n > 400) return 0;
    int sx = 1500, sy = 1000; for (int r = 0; r < 16; r++) for (int c = 0; c < n; c++) px(sx + c, sy + r, 0x000000);
    text(sx, sy, s, col, 0x000000); int nfg = 0;
    for (int r = 0; r < 16; r++) for (int c = 0; c < n; c++) { fg[r * n + c] = pxl(sx + c, sy + r) == col; nfg += fg[r * n + c]; }
    if (!nfg) return 0;
    Win* w = &wins[W]; int found = 0;
    for (int y = w->y + TITLEBAR_H; y + 16 <= w->y + w->h; y++) for (int x = w->x; x + n <= w->x + w->w; x++) {
        int ok = 1; for (int r = 0; r < 16 && ok; r++) for (int c = 0; c < n; c++) if ((pxl(x + c, y + r) == col) != (fg[r * n + c] != 0)) { ok = 0; break; }
        if (ok) found++; }
    return found;
}
static int idx(const char* n) { for (int i = 0; i < fm_count; i++) if (!strcmp(fm_entries[i].name, n)) return i; return -1; }
static void mclick(const char* n, int mods) { fake_mods = mods; g_now_ticks += 100; click_item(idx(n)); fake_mods = 0; }
static int sel(const char* n) { return idx(n) >= 0 && fm_is_sel(idx(n)); }
static void pump(void) { for (int k = 0; k < 8; k++) fm_queue_pump(); }
int main(void) {
    setbuf(stdout, 0);
    FB_W = 1920; FB_H = 1080; build_disk();
    ft_tsc_per_ms = 1000000;                          /* the fake ticks do not run by themselves */
    open_files(); W = focused; fm_current = W; g_now_ticks = 1000; wins[W].x = 60; wins[W].y = 40; wins[W].w = 900; wins[W].h = 720;
    fm_load(); cursor_blink = 60; fmv_states[W].view = FMV_LIST; fmv_states[W].details = 0; paint(0);
    printf("== clicks\n");
    mclick("big.bin", 0); expect(sel("big.bin") && fm_sel_count() == 1, "a plain click selects one");
    mclick("ding.wav", MOD_CTRL); expect(sel("big.bin") && sel("ding.wav") && fm_sel_count() == 2, "Ctrl+click adds");
    mclick("hello.py", MOD_CTRL); mclick("ding.wav", MOD_CTRL); expect(sel("big.bin") && !sel("ding.wav") && sel("hello.py") && fm_sel_count() == 2, "Ctrl+click on a selected item removes just it");
    mclick("hello.py", MOD_CTRL); expect(fm_sel_count() == 1 && sel("big.bin"), "removing the primary item moves it to another selected one");
    mclick("big.bin", MOD_CTRL); expect(fm_sel_count() == 0 && fm_selected < 0, "removing the last one leaves nothing selected");
    mclick("big.bin", 0); mclick("evtest.py", MOD_SHIFT);
    expect(fm_sel_count() == idx("evtest.py") - idx("big.bin") + 1 && sel("big.bin") && sel("ding.wav") && sel("evtest.py"), "Shift+click selects the range");
    mclick("ding.wav", MOD_SHIFT); expect(fm_sel_count() == 2, "a second Shift+click starts from the same anchor");
    mclick("wall.bmp", MOD_CTRL); mclick("Zebra.txt", MOD_CTRL | MOD_SHIFT); expect(sel("big.bin") && sel("ding.wav") && sel("wall.bmp") && sel("Zebra.txt"), "Ctrl+Shift+click adds a range");
    mclick("hello.py", 0); expect(fm_sel_count() == 1, "a plain click goes back to one");
    { int c = fm_count; mclick("test", MOD_CTRL); fake_mods = 0; click_item(idx("test")); expect(fm_count == c && !strcmp(fm_path, ""), "Ctrl+clicks are not half of a double-click: the folder is not opened"); mclick("hello.py", 0); }
    printf("== the + / - button and the disk bar\n");
    for (int view = 0; view < 2; view++) {
        fmv_states[W].view = view ? FMV_GRID : FMV_LIST; paint(0); mclick("big.bin", 0); paint(0);
        FmLayout L = lay(); FmRect r; int ok = fmv_pick_rect(&L, fm_count, fm_scroll, idx("ding.wav"), &r);
        int ax = wins[W].x + r.x, ay = wins[W].y + TITLEBAR_H + r.y;
        mouse_x = ax + 9; mouse_y = ay + 9; fm_frame_input(); paint(view ? "pick_grid" : "pick_list");
        ok = ok && buf[(ay + 8) * (int)FB_W + ax + 9] == 0x0D1117 && buf[(ay + 2) * (int)FB_W + ax + 2] == cfg_accent;
        expect(ok, view ? "grid: the button shows on the item under the pointer" : "list: the button shows on the item under the pointer");
        g_now_ticks += 1000; click(r.x + 9, r.y + 9);
        expect(sel("big.bin") && sel("ding.wav") && fm_sel_count() == 2, "+ adds it and keeps what was selected");
        click(r.x + 9, r.y + 9);
        expect(sel("big.bin") && !sel("ding.wav") && fm_sel_count() == 1, "- takes it out again; a second quick click is not a double-click");
    }
    fmv_states[W].view = FMV_LIST; paint(0);
    mouse_x = 0; mouse_y = 0; fm_frame_input();
    fake_free = 0; paint(0); expect(find_text("free of", DIM) == 0, "no disk numbers, no bar");
    fake_free = 524288; paint("disk_half"); expect(find_text("free of", DIM) == 1, "the status bar says how much is free");
    fake_free = 10000; paint("disk_full"); expect(find_text("free of", RED) == 1, "a nearly full disk is red");
    { int keep = wins[W].w; wins[W].w = 300; paint(0); expect(find_text("free of", RED) == 0, "a narrow window leaves it out"); wins[W].w = keep; }
    fake_free = 0; fmv_states[W].view = FMV_LIST; paint(0); mclick("big.bin", 0);
    printf("== keyboard, drawing, menu\n");
    fm_key(W, FMK_DOWN, 1, 0); fm_key(W, FMK_DOWN, 1, 0); expect(fm_sel_count() == 3, "Shift+Down extends");
    fm_key(W, FMK_UP, 1, 0); expect(fm_sel_count() == 2, "Shift+Up shrinks");
    paint("msel_list"); expect(find_text("2 selected", DIM) == 1, "the status bar counts them");
    fm_key(W, FMK_DOWN, 0, 0); expect(fm_sel_count() == 1, "a plain arrow goes back to one");
    fm_key(W, 'a', 0, 1); expect(fm_sel_count() == fm_count, "Ctrl+A selects everything");
    fm_key(W, 27, 0, 0); expect(fm_sel_count() == 0, "Esc clears");
    mclick("big.bin", 0); mclick("ding.wav", MOD_CTRL);
    { FmLayout L = lay(); FmRect r; fmv_item_rect(&L, fm_count, fm_scroll, idx("big.bin"), &r); rclick(r.x + 40, r.y + 8);
      FmMenuItem mi[FMV_MENU_MAX]; int n = fm_menu_build(mi, 0, fm_selected), ren = 1, del = 0; for (int q = 0; q < n; q++) { if (mi[q].id == FMX_RENAME) ren = mi[q].enabled; if (mi[q].id == FMX_DELETE) del = mi[q].enabled; }
      expect(fm_sel_count() == 2 && !ren && del, "right-click on a selected item keeps the selection; Rename is greyed, Delete is not"); fm_ctx_open = 0;
      fmv_item_rect(&L, fm_count, fm_scroll, idx("hello.py"), &r); rclick(r.x + 40, r.y + 8); expect(fm_sel_count() == 1 && sel("hello.py"), "right-click elsewhere selects only that"); fm_ctx_open = 0; }
    mclick("big.bin", 0); mclick("ding.wav", MOD_CTRL); fm_do_action(FMX_RENAME); expect(fm_dialog == 0, "F2 / Rename does nothing with several selected");
    printf("== cut and paste (move)\n");
    mclick("big.bin", 0); mclick("ding.wav", MOD_CTRL); fm_do_action(FMX_CUT);
    expect(g_nclips == 2 && fm_has_clip && !strcmp(fm_clip, "2 items"), "Cut remembers both");
    mclick("docs", 0); fm_activate(idx("docs")); n_rename = 0; fm_do_action(FMX_PASTE);
    expect(n_rename == 2 && !strcmp(last_rename_to, "/ycfs/docs/ding.wav") && !strcmp(last_rename_from, "/ycfs/ding.wav") && !fm_has_clip, "Paste renames each into the folder");
    printf("== copy and paste\n");
    static unsigned char DATA[100];
    FFILES[1].path = "/ycfs/big.bin"; FFILES[1].data = DATA; FFILES[1].len = sizeof DATA;
    fm_goto(FMV_FOLDER, 0, "", 1); paint(0); mclick("big.bin", 0); mclick("ding.wav", MOD_CTRL); fm_do_action(FMX_COPY);
    expect(g_nclips == 2 && !fm_clip_cut, "Copy remembers both");
    fm_goto(FMV_FOLDER, 0, "docs", 1); paint(0); mclick("test", 0);
    fm_do_action(FMX_PASTE); expect(g_qn == g_nclips && g_qkind == FTK_COPY && g_qi == 0 && !strcmp(g_qdst, "docs"), "Paste queues one copy per item into this folder");
    fm_queue_pump(); expect(g_qi == 1 && ftj_active(), "the first one starts");
    fm_do_action(FMX_PASTE); expect(g_qi == 1, "a second Paste while busy is refused");
    fm_queue_pump(); expect(g_qi == 1 && g_qn == 2, "the next item waits for the running one");
    { int st = ft_job.state; ft_job.state = FTJ_ERROR; xfer_job_ended_ui(); expect(!g_qn, "a failed item drops the rest of the queue"); ft_job.state = st; fm_queue_start(FTK_COPY, g_clips, 2, "docs"); g_qi = 1; }
    xfer_cancel(); expect(!g_qn, "Cancel stops the whole queue");
    for (int k = 0; k < 50 && ftj_active(); k++) ft_job_step_n(1000, 100);
    ft_job_clear();
    printf("== delete\n");
    fm_goto(FMV_FOLDER, 0, "", 1); paint(0); mclick("Zebra.txt", 0); mclick("hello.py", MOD_CTRL); mclick("evtest.py", MOD_CTRL);
    n_removed = n_batches = 0; fm_key(W, FMK_DELETE, 1, 0); expect(fm_dialog == 1 && n_removed == 0, "Shift+Delete asks first");
    paint("msel_del"); expect(find_text("3 items", TEXT) == 1, "the dialog says how many");
    { int dx = (900 - 300) / 2, dy = (720 - TITLEBAR_H - 88) / 2; click(dx + 70, dy + 70); }
    expect(g_qn == 3 && fm_dialog == 0 && n_removed == 0, "confirming queues them"); pump();
    expect(n_removed == 3 && n_batches == 1 && idx("Zebra.txt") < 0 && idx("hello.py") < 0 && idx("evtest.py") < 0 && idx("auth.dat") >= 0 && !g_qn, "exactly those three are deleted, in one call");
    mclick("auth.dat", 0); mclick("long.ymjp", MOD_CTRL); mclick("test.jpg", MOD_CTRL); refuse = "long.ymjp";
    fm_key(W, FMK_DELETE, 1, 0); { int dx = (900 - 300) / 2, dy = (720 - TITLEBAR_H - 88) / 2; click(dx + 70, dy + 70); } n_removed = 0; pump();
    expect(n_removed == 1 && !g_qn && idx("long.ymjp") >= 0 && idx("test.jpg") >= 0, "a refused file stops the queue: later ones are kept"); refuse = 0;
    mclick("test.jpg", 0); mclick("test.png", MOD_CTRL); fm_key(W, FMK_DELETE, 1, 0); { int dx = (900 - 300) / 2, dy = (720 - TITLEBAR_H - 88) / 2; n_removed = 0; click(dx + 230, dy + 70); }
    pump(); expect(n_removed == 0 && !g_qn && fm_sel_count() == 2, "Cancel deletes nothing and keeps the selection");
    printf("== a selection does not follow into another folder\n");
    fm_goto(FMV_FOLDER, 0, "test", 1); paint(0); expect(fm_sel_count() == 0, "nothing is selected after navigating");
    mclick("test.jpg", 0); expect(fm_sel_count() == 1, "and a click there selects only that");
    printf("== Shift+click in text fields\n");
    { fm_goto(FMV_FOLDER, 0, "", 1); paint(0); mclick("big.bin", 0); fm_do_action(FMX_RENAME);
      FmRect rb; paint(0); fm_rn_box(W, &rb); int fx = rb.x - wins[W].x + 4, fy = rb.y - wins[W].y - TITLEBAR_H + 10; LineEdit* e = fm_dlg_le_of(W, 1); int a, b;
      click(fx + 8 * 1, fy); mouse_btn = 0; fld_drag_frame(); expect(!le_has_sel(e) && e->cursor == 1, "a plain click places the cursor");
      fake_mods = MOD_SHIFT; click(fx + 8 * 5, fy); le_sel(e, &a, &b); expect(a == 1 && b == 5, "Shift+click in the Rename field selects up to there");
      click(fx + 8 * 3, fy); le_sel(e, &a, &b); expect(a == 1 && b == 3, "another Shift+click keeps the same start");
      fake_mods = 0; fm_dialog = 0;
      FmLayout L = lay(); le_set(&fmv_states[W].le, "abcdefgh"); int sx = L.search.x + 26, sy = L.search.y + L.search.h / 2; LineEdit* q = &fmv_states[W].le;
      click(sx + 8 * 2, sy); fake_mods = MOD_SHIFT; click(sx + 8 * 6, sy); fake_mods = 0; le_sel(q, &a, &b); expect(a == 2 && b == 6, "Shift+click in the search box selects"); }
    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
