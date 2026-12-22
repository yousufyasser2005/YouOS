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
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)e;
    if (n == 58) { int l = (int)b < 511 ? (int)b : 511; memcpy(fake_clip, (const char*)a, (size_t)l); fake_clip_len = l; return 0; }          /* SYS_CLIPSET */
    if (n == 59) { int l = fake_clip_len < (int)b ? fake_clip_len : (int)b; memcpy((char*)a, fake_clip, (size_t)l); return (uint64_t)fake_clip_len; }   /* SYS_CLIPGET */
    if (n == 60) { *(unsigned*)a = (unsigned)fake_clip_len; *(unsigned*)b = 1; *(unsigned*)c = 1; return 0; }                                       /* SYS_CLIPINFO */
    if (n == 35) { *(unsigned*)b = 0; *(unsigned*)c = 0; *(unsigned short*)d = 0644; return 0; }                                                    /* SYS_FILEINFO: owner 0, mode 644 */
    if (n == 33) { last_chmod = (unsigned)b; n_chmod++; return 0; }                                                                                  /* SYS_CHMOD */
    if ((n == 25 || n == 20) && fail_ops) return (uint64_t)-1;
    if (n == 62) {                                   /* SYS_READDIR3(path, buf, max, skip) */
        const char* path = (const char*)a; FsEnt* out = (FsEnt*)b; int max = (int)c, skip = (int)d, k = 0, seen = 0;
        int found = 0; for (int i = 0; i < NROW; i++) if (!strcmp(ROW[i].dir, path)) found = 1;
        if (!found && strcmp(path, "/ycfs")) { int isdir = 0; for (int i = 0; i < NROW; i++) { char full[240]; snprintf(full, sizeof full, "%s/%s", ROW[i].dir, ROW[i].e.name); if (ROW[i].e.is_dir && !strcmp(full, path)) isdir = 1; } if (!isdir) return (uint64_t)-1; }
        for (int i = 0; i < NROW && k < max; i++) { if (strcmp(ROW[i].dir, path)) continue; if (seen++ < skip) continue; memcpy(&out[k++], &ROW[i].e, sizeof(FsEnt)); }
        return (uint64_t)k;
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

/* ---- v48: the size of a folder in the side panel and in Properties (foldersize.h walks the tree in the background) ---- */
static unsigned pxl(int x, int y) { return buf[y * (int)FB_W + x]; }
static int sel_name(const char* n) { for (int i = 0; i < fm_count; i++) if (!strcmp(fm_entries[i].name, n)) { fm_selected = i; return 1; } return 0; }
static int DX(void) { return wins[W].x + (wins[W].w - 320) / 2; }
static int DY(int dh) { return wins[W].y + TITLEBAR_H + (wins[W].h - TITLEBAR_H - dh) / 2; }
/* the real main loop, one frame: the update step first, then drawing (which renews the request) */
static void frame(void) { tick(1); fm_fsz_update(); paint(0); }
static void forget(void) { memset(&g_dc, 0, sizeof g_dc); fsz_cancel(&g_fsz); }
static void frames(int n) { for (int k = 0; k < n; k++) frame(); }
/* what the fake disk holds under `path`, found by a different method than the walk: a prefix sum over the rows */
static void oracle(const char* path, unsigned long long* bytes, unsigned long* files, unsigned long* dirs) {
    char pre[300]; snprintf(pre, sizeof pre, "%s/", path); *bytes = 0; *files = *dirs = 0;
    for (int i = 0; i < NROW; i++) if (!strcmp(ROW[i].dir, path) || !strncmp(ROW[i].dir, pre, strlen(pre))) { if (ROW[i].e.is_dir) (*dirs)++; else { (*files)++; *bytes += ROW[i].e.size; } }
}
static int text_on(int x, int y, const char* s, u32 col, u32 bg) {          /* is s, drawn with the real font on bg, exactly what is at (x, y)? */
    int n = (int)strlen(s) * 8; static u32 act[600 * 16]; if (n > 600 || n == 0) return 0;
    for (int r = 0; r < 16; r++) for (int c = 0; c < n; c++) act[r * n + c] = pxl(x + c, y + r);
    int sx = 1000, sy = 1000; for (int r = 0; r < 16; r++) for (int c = 0; c < n + 8; c++) px(sx + c, sy + r, bg);
    text(sx, sy, s, col, bg);
    for (int r = 0; r < 16; r++) for (int c = 0; c < n; c++) if (act[r * n + c] != pxl(sx + c, sy + r)) return 0;
    return 1;
}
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
static void size_text(unsigned long long b, char* o) { fmz_size(b, o); }
static void counts_text(unsigned long f, unsigned long d, char* o) { snprintf(o, 80, "%lu file%s, %lu folder%s", f, f == 1 ? "" : "s", d, d == 1 ? "" : "s"); }

int main(void) {
    setbuf(stdout, 0);
    FB_W = 1920; FB_H = 1080; build_disk();
    add("/ycfs", "many", 1, 0, D(5, 8), D(5, 8));
    for (int i = 0; i < 500; i++) { char n[32]; snprintf(n, sizeof n, "f%03d", i); add("/ycfs/many", n, 0, 1000ULL + (unsigned)i * 3, D(5, 8), D(5, 8)); }   /* 16 listing pages */
    add("/ycfs/many", "zsub", 1, 0, D(5, 8), D(5, 8)); add("/ycfs/many/zsub", "inside", 0, 4096, D(5, 8), D(5, 8));
    open_files(); W = focused; fm_current = W; g_now_ticks = 1000; wins[W].x = 60; wins[W].y = 40;
    fm_load(); cursor_blink = 60; fmv_states[W].details = 1; fmv_states[W].view = FMV_GRID;   /* grid: only the panel asks (the Size column: thumbs_ui_test.c) */                   /* the details panel on (the user's "i" button) */
    FmLayout L0 = lay(); expect(L0.det_on, "the details panel is on in a normal-size window");
    unsigned long long ob; unsigned long of, od; char exp[40], det[80];

    printf("== side panel: a folder shows its total size\n");
    expect(sel_name("docs"), "the fake disk has a folder docs (with a nested folder)");
    { sel_name("big.bin"); frame(); int dots0 = find_text("...", TEXT); sel_name("docs"); frame();
      expect(fsz_matches(&g_fsz, "/ycfs/docs") == 0 && find_text("...", TEXT) == dots0 + 1 && find_text("0 B", TEXT) == 0, "the first frame only draws: it records the request and shows \"...\" (no number from another folder); the walk starts in the next update"); }
    frame();
    oracle("/ycfs/docs", &ob, &of, &od);
    expect(g_fsz.state == FSZ_DONE && g_fsz.bytes == ob && g_fsz.files == of && g_fsz.dirs == od && !g_fsz.truncated, "the walk of a small folder finishes in its first update (4 + ... entries) with the totals of the prefix-sum oracle");
    size_text(ob, exp); counts_text(of, od, det);
    expect(find_text("Size", DIM) >= 1 && find_text(exp, TEXT) >= 1 && find_text(det, DIM) >= 1, "the panel shows a Size row: the total and \"N files, M folders\" under it");
    paint("fsz_panel_folder");
    printf("== side panel: a big folder is walked a few listing calls per frame\n");
    expect(sel_name("many"), "(selected the 500-file folder)");
    frame(); frame();
    expect(g_fsz.state == FSZ_RUN && g_fsz.calls == 2 && fsz_matches(&g_fsz, "/ycfs/many"), "after the first update it is still running (2 listing calls)");
    expect(find_text("Calculating...", TEXT) == 1, "the panel says \"Calculating...\"");
    snprintf(det, sizeof det, "%lu items so far", g_fsz.entries); expect(g_fsz.entries == 64 && find_text(det, DIM) >= 1, "...and how far it is (\"64 items so far\")");
    paint("fsz_panel_running");
    int n = 2; while (g_fsz.state == FSZ_RUN && n < 40) { frame(); n++; }
    expect(n >= 8 && n <= 12, "it takes about 9 frames (17 listing calls, 2 per frame): the desktop is not stalled");
    oracle("/ycfs/many", &ob, &of, &od); size_text(ob, exp); counts_text(of, od, det);
    expect(g_fsz.state == FSZ_DONE && g_fsz.bytes == ob && g_fsz.files == of && g_fsz.dirs == od, "the final totals equal the oracle's (incl. the file inside the subfolder)");
    expect(find_text(exp, TEXT) >= 1 && find_text(det, DIM) >= 1 && find_text("Calculating...", TEXT) == 0, "the panel shows the final numbers, no more \"Calculating...\"");
    printf("== switching the selection restarts the walk; closing the panel drops it\n");
    sel_name("many"); forget(); frames(2);
    expect(g_fsz.state == FSZ_RUN, "(started again)");
    sel_name("test"); frames(2); oracle("/ycfs/test", &ob, &of, &od);
    { DcEnt* t = dc_find(&g_dc, "/ycfs/test"); DcEnt* m = dc_find(&g_dc, "/ycfs/many"); expect(t && t->state == FSZ_DONE && t->bytes == ob && m && !m->state, "selecting another folder in the middle of a walk: it is measured first, before the old one is finished"); }
    forget(); sel_name("many"); frames(2); expect(g_fsz.state == FSZ_RUN, "(running on 'many')");
    tick(40); fm_fsz_update(); expect(g_fsz.state == FSZ_IDLE, "40 ticks without anything asking for the size (panel closed, window hidden): the walk is cancelled");
    sel_name("many"); frames(12); expect(g_fsz.state == FSZ_DONE, "and it is measured again when asked");
    sel_name("test"); frames(3); { unsigned long long c0 = g_fsz.done_tick; sel_name("many"); frames(1); expect(g_fsz.done_tick == c0 && find_text("Calculating...", TEXT) == 0, "a folder already measured is shown from the cache, with no new walk"); }
    forget(); sel_name("test"); frames(3);
    printf("== the disk changes\n");
    unsigned long long before = g_fsz.bytes; add("/ycfs/test", "extra.bin", 0, 1000000, D(5, 8), D(5, 8)); fake_seq++;
    frames(50); expect(g_fsz.bytes == before, "the disk changed but only 50 ticks ago: the shown size is kept (no restart storm)");
    frames(60); oracle("/ycfs/test", &ob, &of, &od); expect(g_fsz.bytes == ob && g_fsz.bytes == before + 1000000 && g_fsz.state == FSZ_DONE, "after 100 ticks the folder is measured again and includes the new file");
    { unsigned long long dt = g_fsz.done_tick, sq = g_fsz.seq; frames(200); expect(g_fsz.done_tick == dt && g_fsz.seq == sq && g_fsz.state == FSZ_DONE, "with nothing changing it is not measured again (same start and finish stamps after 200 frames)"); }
    printf("== error and lower-bound displays\n");
    DcEnt* te = dc_find(&g_dc, "/ycfs/test"); te->state = FSZ_ERROR; frame(); expect(find_text("unavailable", TEXT) == 1 && find_text("cannot read this folder", DIM) == 1, "an unreadable folder: \"unavailable\" and the reason");
    te->state = FSZ_DONE; te->truncated = 1; frame(); size_text(te->bytes, exp); char gt[48]; snprintf(gt, sizeof gt, ">%s", exp);
    expect(find_text(gt, TEXT) == 1, "a lower bound (folder too deep): the size starts with \">\"");
    te->truncated = 0;
    printf("== a file still shows its own size\n");
    sel_name("big.bin"); frame(); size_text(20971520ULL, exp);
    expect(find_text(exp, TEXT) >= 1 && find_text("Calculating...", TEXT) == 0, "a file: its size, and no walk");

    printf("== Properties: the size line\n");
    cm_close(&tmenu); sel_name("docs"); forget(); fm_do_action(FMX_PROPS);
    expect(fm_dialog == 4, "Properties is open on the folder docs"); frames(3);
    { int dx = DX(), dy = DY(FM_PROP_DLG_H); oracle("/ycfs/docs", &ob, &of, &od); size_text(ob, exp); counts_text(of, od, det);
      expect(text_on(dx + 8, dy + 114, "Size:", DIM, 0x1C2128), "the label \"Size:\" is under the permissions box");
      expect(text_on(dx + 8, dy + 130, exp, TEXT, 0x1C2128), "the folder's total size is on the next line");
      expect(text_on(dx + 8, dy + 148, det, DIM, 0x1C2128), "and \"N files, M folders\" below it");
      expect(pxl(dx + 50, dy + FM_PROP_DLG_H - 1) == cfg_accent && pxl(dx + 50, dy + FM_PROP_DLG_H) != cfg_accent && pxl(dx, dy + 100) == cfg_accent && pxl(dx - 1, dy + 100) != cfg_accent, "the dialog frame is the new height (bottom edge at 222, left edge)");
      fm_dlg_has_err = 1; snprintf(fm_dlg_err, sizeof fm_dlg_err, "Perm must be 3 digits 0-7"); paint("fsz_props_err");
      int lo = 99999, hi = -1; for (int yy = dy; yy < dy + FM_PROP_DLG_H; yy++) for (int xx = dx + 2; xx < dx + 318; xx++) if (pxl(xx, yy) == RED) { if (yy < lo) lo = yy; if (yy > hi) hi = yy; }
      expect(hi >= 0 && lo >= dy + 164 && hi <= dy + FM_PROP_DLG_H - 36, "an error line sits below the size lines and above the buttons (no overlap)");
      fm_dlg_has_err = 0; }
    printf("== Properties of a file: its size and exact bytes\n");
    fm_dialog = 0; sel_name("big.bin"); fm_do_action(FMX_PROPS); frame();
    { int dx = DX(), dy = DY(FM_PROP_DLG_H); char ex[48]; fmz_size(20971520ULL, exp); fmz_size_exact(20971520ULL, ex);
      expect(text_on(dx + 8, dy + 130, exp, TEXT, 0x1C2128) && text_on(dx + 8, dy + 148, ex, DIM, 0x1C2128), "a file: its size (21.0 MB) and the exact byte count under it");
      paint("fsz_props_file"); }
    fm_dialog = 0;
    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
