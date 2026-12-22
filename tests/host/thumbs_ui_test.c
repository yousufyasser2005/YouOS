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

/* ---- v49: thumbnails and the Size column in the side panel and in Properties (foldersize.h walks the tree in the background) ---- */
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
/* a 200x100 24-bit BMP: left half red, right half blue */
static unsigned char BMP[54 + 200 * 100 * 3];
static void make_bmp(void) {
    memset(BMP, 0, sizeof BMP); BMP[0] = 'B'; BMP[1] = 'M'; *(uint32_t*)(BMP + 10) = 54; *(uint32_t*)(BMP + 14) = 40; *(int32_t*)(BMP + 18) = 200; *(int32_t*)(BMP + 22) = 100;
    *(uint16_t*)(BMP + 26) = 1; *(uint16_t*)(BMP + 28) = 24;
    for (int y = 0; y < 100; y++) for (int x = 0; x < 200; x++) { unsigned char* p = BMP + 54 + (y * 200 + x) * 3; if (x < 100) p[2] = 255; else p[0] = 255; }
}
static int count_col(unsigned c) { Win* w = &wins[W]; int n = 0; for (int y = w->y + TITLEBAR_H; y < w->y + w->h; y++) for (int x = w->x; x < w->x + w->w; x++) n += pxl(x, y) == c; return n; }
static void vframe(void) { tick(1); fm_fsz_update(); fm_thumb_update(); paint(0); }
static ThEnt* th_of(const char* p) { for (int i = 0; i < TH_N; i++) if (g_th.e[i].state && !strcmp(g_th.e[i].path, p)) return &g_th.e[i]; return 0; }
int main(void) {
    setbuf(stdout, 0);
    FB_W = 1920; FB_H = 1080; build_disk(); build_fake_files(); make_bmp();
    add("/ycfs", "bad.png", 0, 100, D(5, 8), D(5, 8)); add("/ycfs", "pic.png", 0, sizeof TINY_PNG, D(5, 8), D(5, 8));
    add("/ycfs", "huge.jpg", 0, 7000000, D(5, 8), D(5, 8)); add("/ycfs", "empty", 1, 0, D(5, 8), D(5, 8));
    FFILES[1].path = "/ycfs/wall.bmp"; FFILES[1].data = BMP; FFILES[1].len = sizeof BMP;
    open_files(); W = focused; fm_current = W; g_now_ticks = 1000; wins[W].x = 60; wins[W].y = 40; wins[W].w = 900; wins[W].h = 720;
    fm_load(); cursor_blink = 60;
    printf("== Size column (list view): folders show their total, not \"dir\"\n");
    fmv_states[W].view = FMV_LIST; paint(0);
    expect(find_text("dir", DIM) == 0 && find_text("...", DIM) >= 3, "before the walk: \"...\", never \"dir\"");
    for (int i = 0; i < 30; i++) vframe();
    { const char* names[] = { "docs", "test", "lib", "newdir2", "new" };
      for (int k = 0; k < 5; k++) { char p[64], t[24], m[100]; unsigned long long b; unsigned long f, d; snprintf(p, sizeof p, "/ycfs/%s", names[k]); oracle(p, &b, &f, &d); fmz_size(b, t);
          DcEnt* e = dc_find(&g_dc, p); snprintf(m, sizeof m, "%s: measured %s, equal to the prefix-sum oracle, and on screen", names[k], t);
          expect(e && e->state == FSZ_DONE && e->bytes == b && find_text(t, DIM) >= 1, m); }
      expect(find_text("...", DIM) == 0 && find_text("dir", DIM) == 0 && find_text("0 B", DIM) >= 1, "every folder has a number (empty ones 0 B)"); }
    paint("col_list");
    { DcEnt* e = dc_find(&g_dc, "/ycfs/test"); unsigned long long was = e->bytes; add("/ycfs/test", "extra.bin", 0, 9000000, D(5, 8), D(5, 8)); fake_seq++;
      int dots = 0; for (int i = 0; i < 140; i++) { vframe(); if (i % 20 == 0 || i == 101) dots += find_text("...", DIM) > 0; }
      expect(e->bytes == was + 9000000 && dots == 0, "the disk changes: the number is updated later, and never blinks back to \"...\""); }
    sel_name("many"); printf("== the selected folder goes first\n");
    memset(&g_dc, 0, sizeof g_dc); fsz_cancel(&g_fsz); add("/ycfs", "many", 1, 0, D(5, 8), D(5, 8)); for (int i = 0; i < 500; i++) { char n[32]; snprintf(n, sizeof n, "f%03d", i); add("/ycfs/many", n, 0, 10, D(5, 8), D(5, 8)); }
    fm_load(); fmv_states[W].details = 1; sel_name("many"); paint(0); tick(1); fm_fsz_update();
    expect(g_fsz.state == FSZ_RUN && !strcmp(g_fsz.root, "/ycfs/many") && g_fsz.calls == 2, "the panel's folder is walked before the column's, 2 listing calls in the frame");
    fmv_states[W].details = 0;
    printf("== thumbnails (grid view)\n");
    fmv_states[W].view = FMV_GRID; fm_selected = -1; paint(0);
    expect(count_col(0xFF0000) == 0 && th_of("/ycfs/wall.bmp") && th_of("/ycfs/wall.bmp")->state == TH_WANTED, "first frame: icons only, the pictures are queued");
    { int r0 = 0; for (int i = 0; i < TH_N; i++) r0 += g_th.e[i].state >= TH_READY; tick(1); fm_thumb_update(); int r1 = 0; for (int i = 0; i < TH_N; i++) r1 += g_th.e[i].state >= TH_READY;
      expect(r0 == 0 && r1 == 1, "one update decodes exactly one picture"); }
    mouse_btn = 1; { int a = 0, b = 0; for (int i = 0; i < TH_N; i++) a += g_th.e[i].state >= TH_READY; vframe(); for (int i = 0; i < TH_N; i++) b += g_th.e[i].state >= TH_READY; expect(a == b, "nothing is decoded while the mouse button is held"); } mouse_btn = 0;
    for (int i = 0; i < 12; i++) vframe();
    { ThEnt* t = th_of("/ycfs/wall.bmp"); expect(t && t->state == TH_READY && t->w == 96 && t->h == 48, "a 200x100 BMP becomes 96x48 (same shape)");
      int red = count_col(0xFF0000), blue = count_col(0x0000FF); expect(red >= 48 * 48 && blue >= 48 * 48, "its red and blue halves are on screen"); }
    expect(th_of("/ycfs/pic.png")->state == TH_READY && th_of("/ycfs/pic.png")->w == 4, "a small PNG is kept at its own size");
    expect(th_of("/ycfs/bad.png")->state == TH_FAILED && th_of("/ycfs/huge.jpg")->state == TH_FAILED, "a damaged or too large file keeps its icon");
    expect(!th_of("/ycfs/big.bin"), "other files are never queued");
    paint("grid_thumbs");
    { int n0 = n_fake_reads; for (int i = 0; i < 10; i++) vframe(); expect(n_fake_reads == n0, "ready and failed pictures are not read again"); }
    { for (int i = 0; i < NROW; i++) if (!strcmp(ROW[i].e.name, "wall.bmp")) ROW[i].e.mtime++; fm_load(); int n0 = n_fake_reads; for (int i = 0; i < 6; i++) vframe(); expect(n_fake_reads > n0, "a changed file time makes a new thumbnail"); }
    { for (int i = 0; i < NROW; i++) if (!strcmp(ROW[i].e.name, "wall.bmp")) ROW[i].e.size = 7000000; fm_load(); int n0 = n_fake_reads; for (int i = 0; i < 6; i++) vframe();
      expect(th_of("/ycfs/wall.bmp")->state == TH_FAILED && n_fake_reads == n0, "a file over the size limit is refused without being read"); }
    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
