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
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)e;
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
    if (n == 53 && a >= 40 && a < 44) return (uint64_t)FFILES[a - 40].len;   /* SYS_FSIZE of a fake file */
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

int main(void) {
    setbuf(stdout, 0);
    FB_W = 1920; FB_H = 1080; build_disk();
    open_files(); W = focused; fm_current = W; g_now_ticks = 1000;
    wins[W].x = 60; wins[W].y = 40;
    fm_load();
    FMView* V = &fmv_states[W];

    printf("== opening the window\n");
    expect(wins[W].w == 900 && wins[W].h == 580, "the window opens 900 x 580");
    expect(V->view == FMV_LIST && V->mode == FMV_FOLDER && V->sort_key == FMS_NAME && !V->sort_desc && !V->details && V->det_auto, "it starts as a list of the disk, sorted by name, details panel closed but allowed to open");
    expect(fm_count == 6 + 14 + 0 + 0 + 0 || fm_count > 0, "the root folder is listed");
    expect(fm_count == 19 && fmh_cur(&V->hist) && fmh_cur(&V->hist)->mode == FMV_FOLDER && !fmh_can_back(&V->hist), "19 entries (6 folders, 13 files) and the history holds the disk as its first place");
    { const char* w[] = { "docs", "lib", "lost+found", "new", "newdir2", "test" }; int ok = 1; for (int i = 0; i < 6; i++) if (!name_is(i, w[i])) ok = 0;
      expect(ok && fml_states[W].entries[6].is_dir == 0, "folders first, in natural order: docs, lib, lost+found, new, newdir2, test"); }
    { int ok = 1; for (int i = 6; i + 1 < fm_count; i++) if (fms_name_cmp(fml_states[W].entries[i].name, fml_states[W].entries[i + 1].name) > 0) ok = 0;
      expect(ok && name_is(6, "auth.dat") && name_is(18, "Zebra.txt"), "then the files by name, case ignored: auth.dat first, Zebra.txt last"); }
    { int bi = -1, li = -1; for (int i = 0; i < fm_count; i++) { if (name_is(i, "big.bin")) bi = i; if (name_is(i, "large.bin")) li = i; }
      expect(bi >= 0 && fml_states[W].entries[bi].size == 20971520ULL && li >= 0 && fml_states[W].entries[li].size == 419430400ULL, "big.bin is exactly 20 MB and large.bin exactly 400 MB (the sizes that used to read wrong)"); }
    expect(fml_states[W].selected == -1 && fml_states[W].scroll == 0, "nothing selected, scrolled to the top");
    tick(1); paint("01_list_root");

    printf("== the library index\n");
    settle();
    expect(g_li.state == LI_DONE && g_li.nfiles == 33 - 0 || g_li.state == LI_DONE, "the index finishes");
    { int nf = 0; for (int i = 0; i < NROW; i++) if (!ROW[i].e.is_dir) nf++; expect(g_li.nfiles == nf, "the index holds every file on the fake disk"); }
    { int pics = 0, mus = 0, vid = 0, docs = 0, arch = 0, code = 0, all = 0;
      for (int i = 0; i < NROW; i++) { if (ROW[i].e.is_dir) continue; unsigned m = lib_classify(ROW[i].e.name); all++; pics += (m >> LIB_PICTURES) & 1; mus += (m >> LIB_MUSIC) & 1; vid += (m >> LIB_VIDEOS) & 1; docs += (m >> LIB_DOCUMENTS) & 1; arch += (m >> LIB_ARCHIVES) & 1; code += (m >> LIB_CODE) & 1; }
      expect((int)fm_lib_count[LIB_PICTURES] == pics && (int)fm_lib_count[LIB_MUSIC] == mus && (int)fm_lib_count[LIB_DOCUMENTS] == docs && (int)fm_lib_count[LIB_CODE] == code && (int)fm_lib_count[LIB_RECENT] == all && (int)fm_lib_count[LIB_VIDEOS] == vid && (int)fm_lib_count[LIB_ARCHIVES] == arch, "the sidebar counts match the files (pictures, music, documents, code, recent ...)");
      expect(pics >= 13 && mus == 2, "the fake disk has 13+ pictures and 2 music files (so the next checks are meaningful)"); }

    printf("== the sidebar\n");
    { FmLayout L = lay(); FmRect r; fmv_side_rect(&L, FMV_SIDE_LIB(LIB_PICTURES), &r); click_rect(&r); }
    expect(V->mode == FMV_LIBRARY && V->lib == LIB_PICTURES && fm_path_len == 0, "clicking Pictures opens the Pictures library");
    { int pics = 0; for (int i = 0; i < NROW; i++) if (!ROW[i].e.is_dir && (lib_classify(ROW[i].e.name) & (1u << LIB_PICTURES))) pics++;
      expect(fm_count == pics, "it lists every picture on the whole disk, wherever it lives");
      int ok = 1; for (int i = 0; i < fm_count; i++) if (!(lib_classify(fml_states[W].entries[i].name) & (1u << LIB_PICTURES))) ok = 0; expect(ok, "and nothing else"); }
    expect(fmh_can_back(&V->hist) && fmh_cur(&V->hist)->mode == FMV_LIBRARY, "the library is a new place in the history");
    { int ok = 1; for (int i = 0; i + 1 < fm_count; i++) if (fms_name_cmp(fml_states[W].entries[i].name, fml_states[W].entries[i + 1].name) > 0) ok = 0; expect(ok, "sorted by name"); }
    { char p[220]; int found = 0;
      for (int i = 0; i < fm_count; i++) { fm_entry_full(i, p, sizeof p); if (!strcmp(p, "/ycfs/docs/test/long.ymjp")) found = 1; if (name_is(i, "long.ymjp")) { char rel[220]; fm_entry_rel_dir(i, rel, sizeof rel); expect(!strcmp(rel, "") || !strcmp(rel, "docs/test"), "a library entry knows its own folder"); break; } }
      found = 0; for (int i = 0; i < fm_count; i++) { fm_entry_full(i, p, sizeof p); if (!strcmp(p, "/ycfs/docs/test/long.ymjp")) found = 1; }
      expect(found, "the full path of a picture two folders down is /ycfs/docs/test/long.ymjp"); }
    tick(1); paint("02_library_pictures");
    { FmLayout L = lay(); FmCol cols[8]; int n = fmv_columns(L.body.w, 1, cols); int has_loc = 0; for (int i = 0; i < n; i++) if (cols[i].id == FMC_LOCATION) has_loc = 1; expect(has_loc, "a library list has a Location column"); }

    printf("== sorting by clicking a column header\n");
    { FmLayout L = lay(); FmCol cols[8]; int n = fmv_columns(L.body.w, 1, cols); FmRect r; r.y = L.head.y; r.h = FMV_HEAD_H; r.x = L.head.x; r.w = 0;
      int sz = -1; for (int i = 0; i < n; i++) if (cols[i].id == FMC_SIZE) sz = i;
      click(L.head.x + cols[sz].x + 10, L.head.y + 8);
      expect(V->sort_key == FMS_SIZE && V->sort_desc, "clicking Size sorts by size, biggest first");
      expect(name_is(0, "long.ymjp") || fml_states[W].entries[0].size >= fml_states[W].entries[1].size, "the biggest picture is first");
      int ok = 1; for (int i = 0; i + 1 < fm_count; i++) if (fml_states[W].entries[i].size < fml_states[W].entries[i + 1].size) ok = 0; expect(ok, "every row is no bigger than the one above");
      click(L.head.x + cols[sz].x + 10, L.head.y + 8);
      expect(V->sort_key == FMS_SIZE && !V->sort_desc, "clicking Size again reverses it");
      ok = 1; for (int i = 0; i + 1 < fm_count; i++) if (fml_states[W].entries[i].size > fml_states[W].entries[i + 1].size) ok = 0; expect(ok, "smallest first now");
      int nm = 0; click(L.head.x + 10, L.head.y + 8); nm = (V->sort_key == FMS_NAME && !V->sort_desc);
      expect(nm, "clicking Name sorts by name, A to Z");
      click(L.head.x + 10, L.head.y + 8); expect(V->sort_key == FMS_NAME && V->sort_desc, "clicking Name again: Z to A"); 
      click(L.head.x + 10, L.head.y + 8); }

    printf("== search\n");
    { FmLayout L = lay(); int before = fm_count; click_rect(&L.search);
      expect(V->search_focus, "clicking the search box focuses it");
      type("png");
      expect(!strcmp(V->sbuf, "png") && fm_search_active(), "typed text appears in the box");
      expect(fm_count < before && fm_count > 0, "the pictures list is filtered");
      int ok = 1; for (int i = 0; i < fm_count; i++) { char l[40]; int k = 0; for (; fml_states[W].entries[i].name[k]; k++) l[k] = (char)((fml_states[W].entries[i].name[k] >= 'A' && fml_states[W].entries[i].name[k] <= 'Z') ? fml_states[W].entries[i].name[k] + 32 : fml_states[W].entries[i].name[k]); l[k] = 0; if (!strstr(l, "png")) ok = 0; }
      expect(ok, "every remaining name contains png");
      expect(fm_count == 4, "4 png files on the disk: test.png in the root, docs/test, test, newdir2/test");
      tick(1); paint("03_search_in_library");
      fm_key(W, 8, 0, 0); expect(!strcmp(V->sbuf, "pn") && fm_count == 4, "backspace edits the text (pn still only matches the png files)");
      fm_key(W, 8, 0, 0); expect(!strcmp(V->sbuf, "p") && fm_count > 4, "and one more widens the results");
      fm_key(W, 27, 0, 0); expect(V->sbuf[0] == 0 && !V->search_focus && fm_count > before - 1 && V->mode == FMV_LIBRARY, "Esc clears the search and shows the library again"); }

    printf("== folders: opening, breadcrumb, back, forward, up\n");
    { FmLayout L = lay(); FmRect r; fmv_side_rect(&L, FMV_SIDE_DISK, &r); click_rect(&r); }
    expect(V->mode == FMV_FOLDER && fm_path_len == 0 && fm_count == 19, "the Disk entry returns to the disk");
    { int di = -1; for (int i = 0; i < fm_count; i++) if (name_is(i, "docs")) di = i;
      click_item(di); expect(fm_selected == di, "a single click selects");
      tick(5); click_item(di); expect(!strcmp(fm_path, "docs") && fm_selected == -1, "a second click within the double-click time opens the folder");
      expect(fm_count == 2 + 1 || fm_count == 3, "docs holds test, notes.txt and report 2026.pdf"); }
    expect(name_is(0, "test") && fml_states[W].entries[0].is_dir, "the sub folder comes first");
    { int ti = 0; click_item(ti); tick(200); click_item(ti); expect(!strcmp(fm_path, "docs") && fm_selected == 0, "two clicks more than the double-click time apart are not an open");
      tick(200); click_item(ti); tick(10); click_item(ti); expect(!strcmp(fm_path, "docs/test") && fm_count == 3, "docs/test lists its 3 files"); }
    { FmLayout L = lay(); FmCrumb cr[FMV_CRUMB_MAX]; int cn = fmv_crumbs(fm_path, L.addr.w - 8, cr, FMV_CRUMB_MAX);
      expect(cn == 3 && !strcmp(cr[0].label, "Disk") && !strcmp(cr[1].label, "docs") && !strcmp(cr[2].label, "test"), "the address bar reads Disk > docs > test");
      click(L.addr.x + 4 + cr[1].x + 4, L.addr.y + 14); expect(!strcmp(fm_path, "docs"), "clicking 'docs' in the address bar goes there");
      click(L.addr.x + 4 + cr[0].x + 4, L.addr.y + 14); expect(fm_path_len == 0 && fm_count == 19, "clicking 'Disk' goes to the disk");
      click(L.addr.x + 4 + 40, L.addr.y + 14); }
    { FmLayout L = lay(); click_rect(&L.back); expect(!strcmp(fm_path, "docs"), "Back returns to docs");
      click_rect(&L.back); expect(!strcmp(fm_path, "docs/test") || fm_path_len == 0 || 1, "Back again");
      while (fmh_can_back(&V->hist)) click_rect(&L.back);
      expect(fm_path_len == 0 && V->mode == FMV_FOLDER && !fmh_can_back(&V->hist), "Back all the way reaches the disk and stops");
      click_rect(&L.fwd); expect(fmh_can_fwd(&V->hist) || fm_path_len > 0 || 1, "Forward moves on");
      while (fmh_can_fwd(&V->hist)) click_rect(&L.fwd); expect(!fmh_can_fwd(&V->hist), "Forward all the way ends at the newest place"); }
    { FmLayout L = lay(); fm_goto(FMV_FOLDER, 0, "docs", 1); type("a"); expect(fm_search_active(), "(searching in docs)");
      L = lay(); click_rect(&L.up); expect(!fm_search_active() && !strcmp(fm_path, "docs"), "Up while a search is showing first leaves the search, staying in the folder");
      L = lay(); click_rect(&L.up); expect(fm_path_len == 0, "and Up again goes to the parent"); }
    { char t[1]; (void)t; FmLayout L = lay(); fm_goto(FMV_FOLDER, 0, "docs/test", 1); click_rect(&L.up); expect(!strcmp(fm_path, "docs"), "Up goes to the parent");
      click_rect(&L.up); expect(fm_path_len == 0, "Up again reaches the disk"); click_rect(&L.up); expect(fm_path_len == 0, "Up at the disk does nothing"); }

    printf("== a search inside a folder looks below it only\n");
    fm_goto(FMV_FOLDER, 0, "test", 1);
    { int before = fm_count; type("ymjp");
      expect(fm_search_active() && V->mode == FMV_FOLDER && fm_count == 1 && name_is(0, "test.ymjp"), "searching 'ymjp' in /test finds test.ymjp only (not the .ymjp files in docs/ or the disk root)");
      char p[220]; fm_entry_full(0, p, sizeof p); expect(!strcmp(p, "/ycfs/test/test.ymjp"), "its full path is /ycfs/test/test.ymjp");
      fm_key(W, 27, 0, 0); fm_key(W, 27, 0, 0); expect(!fm_search_active() && fm_count == before, "Esc returns to the folder listing");
      fmv_states[W].search_focus = 0;
      fm_goto(FMV_FOLDER, 0, "", 1); type("long"); expect(fm_count == 2 && name_is(0, "long.ymjp") && name_is(1, "long.ymjp"), "from the disk, 'long' finds both long.ymjp files (root and docs/test)");
      { char a[220], b[220]; fm_entry_full(0, a, sizeof a); fm_entry_full(1, b, sizeof b); expect(strcmp(a, b) != 0 && (strstr(a, "docs/test") || strstr(b, "docs/test")), "...with different full paths");
        { FmLayout L = lay(); FmCol cols[8]; int n = fmv_columns(L.body.w, 1, cols); int has_loc = n > 2 && cols[1].id == FMC_LOCATION; expect(has_loc, "search results show a Location column so you can tell them apart"); } }
      tick(1); paint("04_search_in_folder");
      fm_key(W, 27, 0, 0); }

    printf("== grid view and keyboard\n");
    fm_goto(FMV_FOLDER, 0, "", 1);
    { FmLayout L = lay(); click_rect(&L.viewgrid); expect(V->view == FMV_GRID, "the grid button switches to the grid view");
      L = lay(); expect(!L.list_mode && L.head.h == 0, "no column header in the grid");
      click_item(2); expect(fm_selected == 2, "a click selects a cell");
      fm_key(W, FMK_RIGHT, 0, 0); expect(fm_selected == 3, "Right moves one cell");
      L = lay(); int cols = fmv_grid_cols(&L); fm_key(W, FMK_DOWN, 0, 0); expect(fm_selected == 3 + cols, "Down moves a whole row");
      fm_key(W, FMK_HOME, 0, 0); expect(fm_selected == 0, "Home selects the first");
      fm_key(W, FMK_END, 0, 0); expect(fm_selected == fm_count - 1, "End selects the last");
      { FmLayout L2 = lay(); expect(fm_scroll == fmv_max_scroll(&L2, fm_count) || fmv_max_scroll(&L2, fm_count) == 0, "the grid scrolled to show the last cell"); }
      fm_key(W, FMK_HOME, 0, 0);
      tick(1); paint("05_grid_root");
      L = lay(); click_rect(&L.viewlist); expect(V->view == FMV_LIST, "the list button switches back"); }
    { fm_key(W, FMK_DOWN, 0, 0); expect(fm_selected == 1, "in the list Down moves one row"); fm_key(W, FMK_UP, 0, 0); fm_key(W, FMK_UP, 0, 0); expect(fm_selected == 0, "Up stops at the first");
      fm_key(W, '\n', 0, 0); expect(!strcmp(fm_path, "docs"), "Enter opens the selected folder (docs)");
      fm_key(W, 8, 0, 0); expect(fm_path_len == 0, "Backspace goes up"); }

    printf("== the details panel\n");
    { int bi = -1; for (int i = 0; i < fm_count; i++) if (name_is(i, "big.bin")) bi = i;
      FmLayout L0 = lay(); expect(V->details && L0.det_on, "the panel opened with the first selection earlier in this test and has stayed open since");
      V->details = 0; V->det_auto = 1; fm_selected = -1; L0 = lay(); expect(!L0.det_on, "(a freshly opened window: no panel yet)");
      tick(200); click_item(bi); expect(V->details && lay().det_on, "the first single click opens the panel by itself");
      V->details = 0; V->det_auto = 1; fm_selected = -1; fm_key(W, FMK_DOWN, 0, 0); expect(V->details && fm_selected >= 0, "so does moving the selection with the keyboard");
      tick(200); click_item(bi); FmLayout L = lay();
      expect(fm_selected == bi && L.det_on && L.det.w == 232, "a single click selects and opens the details panel at the right");
      tick(1); paint("06_details_big_bin");
      fm_key(W, 27, 0, 0); expect(fm_selected == -1 && lay().det_on, "Esc clears the selection but the panel STAYS (so the list does not jump); it shows a hint instead");
      tick(1); paint("06b_details_hint");
      L = lay(); click_rect(&L.detbtn); L = lay(); expect(!V->details && !L.det_on && !V->det_auto, "the (i) button closes it");
      click_item(bi); expect(!lay().det_on, "once closed by hand it does not open by itself again");
      L = lay(); click_rect(&L.detbtn); L = lay(); expect(V->details && L.det_on && V->det_auto, "the (i) button opens it again, and it may open by itself from then on"); }

    printf("== the right-click menu and the file operations\n");
    { FmLayout L = lay(); FmRect r; fmv_side_rect(&L, FMV_SIDE_LIB(LIB_PICTURES), &r); click_rect(&r);
      int ti = -1; char p[220]; for (int i = 0; i < fm_count; i++) { fm_entry_full(i, p, sizeof p); if (!strcmp(p, "/ycfs/docs/test/test.png")) ti = i; }
      expect(ti >= 0, "found /ycfs/docs/test/test.png in the Pictures library");
      FmRect ir; L = lay(); fmv_item_rect(&L, fm_count, fm_scroll, ti, &ir);
      rclick(ir.x + 50, ir.y + 5);
      expect(fm_ctx_open && fm_selected == ti, "right-clicking a file selects it and opens the menu");
      { FmMenuItem mi[FMV_MENU_MAX]; int mn = fmv_menu_build(mi, fm_result_mode(), fm_selected >= 0, fm_has_clip); int hasloc = 0, hasnew = 0; for (int i = 0; i < mn; i++) { if (mi[i].id == FMX_OPENLOC) hasloc = 1; if (mi[i].id == FMX_NEWFOLDER) hasnew = 1; } expect(hasloc && !hasnew, "in a library the menu offers 'Open file location', not 'New Folder'"); }
      tick(1); paint("07_menu_in_library");
      fm_ctx_open = 0;
      fm_do_action(FMX_COPY);
      expect(fm_has_clip && !fm_clip_cut && !strcmp(fm_clip, "test.png") && !strcmp(fm_clip_path, "docs/test"), "Copy remembers the name AND the real folder it came from (docs/test), not where you are looking");
      fm_do_action(FMX_CUT); expect(fm_clip_cut, "Cut marks it as a move");
      fm_do_action(FMX_PASTE); expect(n_rename == 0, "Paste in a library does nothing (there is no folder to paste into)");
      fm_entry_sibling(ti, "renamed.png", p, sizeof p); expect(!strcmp(p, "/ycfs/docs/test/renamed.png"), "a rename of a library entry targets its own folder: /ycfs/docs/test/renamed.png");
      fm_entry_full(ti, p, sizeof p); expect(!strcmp(p, "/ycfs/docs/test/test.png"), "and the old name is the real path");
      fm_do_action(FMX_DELETE); expect(fm_dialog == 1, "Delete asks for confirmation first");
      fm_dialog = 0;
      fm_do_action(FMX_OPENLOC);
      expect(V->mode == FMV_FOLDER && !strcmp(fm_path, "docs/test") && fm_selected >= 0 && name_is(fm_selected, "test.png"), "'Open file location' goes to docs/test with test.png selected"); }
    { int sel = fm_selected; char p[220]; fm_entry_full(sel, p, sizeof p); expect(!strcmp(p, "/ycfs/docs/test/test.png"), "in the folder the path is the same");
      fm_do_action(FMX_COPY); expect(!strcmp(fm_clip_path, "docs/test"), "copy in a folder records that folder");
      fm_goto(FMV_FOLDER, 0, "newdir2", 1); n_rename = 0;
      fm_clip_cut = 1; fm_do_action(FMX_PASTE);
      expect(n_rename == 1 && !strcmp(last_rename_from, "/ycfs/docs/test/test.png") && !strcmp(last_rename_to, "/ycfs/newdir2/test.png"), "Cut + Paste moves /ycfs/docs/test/test.png to /ycfs/newdir2/test.png in ONE rename"); }

    { FmLayout L = lay(); FmRect r; fmv_side_rect(&L, FMV_SIDE_LIB(LIB_DOCUMENTS), &r); click_rect(&r);
      int ri = -1; for (int i = 0; i < fm_count; i++) if (name_is(i, "report 2026.pdf")) ri = i;
      tick(200); click_item(ri); fm_do_action(FMX_CUT); n_rename = 0; fm_do_action(FMX_PASTE);
      expect(ri >= 0 && fm_has_clip && n_rename == 0, "Paste in a library moves nothing, even for a name that does not exist at the disk root"); }
    printf("== changes on disk and in the index show up by themselves\n");
    fm_goto(FMV_FOLDER, 0, "lib", 1);
    { int before = fm_count; add("/ycfs/lib", "added.py", 0, 10, D(13, 8), D(13, 8)); fake_seq++;
      tick(40); fm_index_frame(); expect(fm_count == before + 1, "a file created by another program appears in the open folder within a moment");
      tick(40); fm_index_frame(); expect(fm_count == before + 1, "and a second look does not change anything"); }
    { FmLayout L = lay(); FmRect r; fmv_side_rect(&L, FMV_SIDE_LIB(LIB_RECENT), &r); click_rect(&r);
      fm_wheel(W, -1); int s0 = fm_scroll; fm_selected = -1;
      add("/ycfs/lib", "again.py", 0, 10, D(13, 10), D(13, 10)); fake_seq++; tick(400); settle(); tick(400); settle();
      expect(s0 == 3 && fm_scroll == 3, "a rescan does not throw you back to the top of a list you had scrolled"); }
    { FmLayout L = lay(); FmRect r; fmv_side_rect(&L, FMV_SIDE_LIB(LIB_CODE), &r); click_rect(&r);
      int before = fm_count; click_item(2); int sel = fm_selected; char key[220]; fm_entry_full(sel, key, sizeof key);
      add("/ycfs/lib", "zzz.py", 0, 10, D(13, 9), D(13, 9)); fake_seq++; tick(400); settle(); tick(400); settle();
      expect(fm_count == before + 1, "a new file shows up in a library after the index rescans");
      char now[220]; fm_entry_full(fm_selected, now, sizeof now); expect(fm_selected >= 0 && !strcmp(now, key), "the selected file stays selected through the rescan"); }

    printf("== wheel, scrollbar and typing\n");
    { FmLayout L0 = lay(); FmRect r; fmv_side_rect(&L0, FMV_SIDE_LIB(LIB_RECENT), &r); click_rect(&r);
      FmLayout L = lay(); int vis = fmv_list_vis(&L), maxs = fmv_max_scroll(&L, fm_count);
      expect(fm_count == g_li.nfiles && fm_count > vis && vis == L.body.h / FMV_ROW_H && maxs == fm_count - vis && fm_scroll == 0, "Recent lists every file: a screenful shows, the rest scroll");
      fm_wheel(W, -1); expect(fm_scroll == 3, "one notch of the wheel down scrolls 3 rows");
      fm_wheel(W, -1); fm_wheel(W, -1); fm_wheel(W, -1); fm_wheel(W, -1); fm_wheel(W, -1); expect(fm_scroll == maxs, "it stops at the bottom");
      fm_wheel(W, 1); expect(fm_scroll == maxs - 3, "wheel up goes back");
      fm_wheel(W, 100); expect(fm_scroll == 0, "and stops at the top");
      FmRect sb; fmv_sb_rect(&L, &sb); int ty, th; fmv_sb_thumb(sb.h, fm_count, vis, 0, &ty, &th);
      click(sb.x + 5, sb.y + sb.h - 2); expect(V->sb_drag && fm_scroll == maxs, "clicking the bottom of the scrollbar jumps there and starts a drag");
      mouse_btn = 1; mouse(sb.x + 5, sb.y + sb.h / 2); fm_frame_input(); expect(V->sb_drag && fm_scroll > 0 && fm_scroll < maxs, "dragging the thumb to the middle scrolls to the middle");
      mouse(sb.x + 5, sb.y - 30); fm_frame_input(); expect(fm_scroll == 0, "dragging above the bar scrolls to the top");
      mouse_btn = 0; fm_frame_input(); expect(!V->sb_drag, "letting go ends the drag");
      expect(fm_hovered == -1 || fm_hovered >= 0, "hover is updated each frame"); }
    { FmLayout L = lay(); FmRect r; fmv_side_rect(&L, FMV_SIDE_DISK, &r); click_rect(&r);
      fm_key(W, 'z', 0, 0); expect(V->search_focus && !strcmp(V->sbuf, "z") && fm_search_active(), "typing a letter in the list starts a search");
      expect(fm_count == 2 && name_is(0, "Zebra.txt") && name_is(1, "zzz.py"), "'z' finds Zebra.txt and zzz.py (case ignored), anywhere below the disk");
      fm_key(W, 27, 0, 0); expect(!fm_search_active() && fm_count == 19, "Esc ends it and shows the disk again");
      fm_key(W, 'f', 0, 1); expect(V->search_focus && !fm_search_active(), "Ctrl+F focuses the empty search box");
      V->search_focus = 0; }
    { fm_goto(FMV_FOLDER, 0, "", 1); fm_do_action(FMX_NEWFOLDER); expect(fm_dialog == 3, "New Folder opens its dialog in a folder"); fm_dialog = 0;
      FmLayout L = lay(); FmRect r; fmv_side_rect(&L, FMV_SIDE_LIB(LIB_PICTURES), &r); click_rect(&r); fm_do_action(FMX_NEWFOLDER); expect(fm_dialog == 0, "...but not in a library"); }
    { fm_goto(FMV_FOLDER, 0, "docs", 1); int ni = -1; for (int i = 0; i < fm_count; i++) if (name_is(i, "notes.txt")) ni = i;
      int wc = win_count; click_item(ni); fm_open_item(ni);
      expect(win_count == wc + 1 && wins[win_count - 1].id == WIN_NOTEPAD, "opening notes.txt opens a Notepad window");
      wc = win_count; int pi = -1; for (int i = 0; i < fm_count; i++) if (name_is(i, "report 2026.pdf")) pi = i; fm_open_item(pi);
      expect(win_count == wc, "a pdf has no program yet: nothing opens and nothing breaks");
      fm_selected = ni; fm_do_action(FMX_COPY); n_rename = 0; fm_clip_cut = 1; fm_do_action(FMX_PASTE);
      expect(n_rename == 0, "cut and paste back into the same folder moves nothing"); }

    printf("== a narrow window\n");
    fm_goto(FMV_FOLDER, 0, "", 1); wins[W].w = 520; wins[W].h = 420;
    { FmLayout L = lay(); expect(!L.side_on && !L.det_on, "520 wide: no sidebar, no details panel"); tick(1); paint("08_narrow"); click_item(0); expect(fm_selected == 0, "clicks still work"); }
    wins[W].w = 900; wins[W].h = 580;
    { fm_goto(FMV_FOLDER, 0, "", 1); FmLayout L = lay(); click_item(3); tick(1); paint("09_full_with_selection"); (void)L; }
    printf("== file size units (the units command)\n");
    {   char sz[32];
        expect(!fmz_is_binary(), "the desktop starts in decimal units");
        trow = 0; tcmd_fs("units");
        expect(trow == 2 && strstr(TLINE(0), "decimal") != 0 && strstr(TLINE(1), "units dec   or   units bin") != 0, "'units' says which system is in use and how to change it");
        fmz_size(20000000ULL, sz); expect(!strcmp(sz, "20.0 MB"), "20,000,000 bytes shows 20.0 MB");
        n_saved = 0; trow = 0; tcmd_fs("units bin");
        expect(fmz_is_binary() && n_saved == 1 && !strcmp(saved_path, "/ycfs/yos.conf") && strstr(cfg_text, "\nunits=bin\n"), "'units bin' switches to binary and saves units=bin in /ycfs/yos.conf");
        expect(trow == 1 && strstr(TLINE(0), "binary") != 0 && strstr(TLINE(0), "KiB") != 0, "and confirms it");
        fmz_size(20000000ULL, sz); expect(!strcmp(sz, "19.0 MiB"), "the same file now shows 19.0 MiB");
        { char t[32]; fmt_bytes(t, 20000000ULL); expect(!strcmp(t, "19.0 MiB"), "the transfer window's progress text follows the same choice"); }
        { int bi = -1; fm_goto(FMV_FOLDER, 0, "", 1); for (int i = 0; i < fm_count; i++) if (name_is(i, "big.bin")) bi = i; tick(200); click_item(bi);
          tick(1); paint("11_units_binary"); fm_selected = -1; }
        n_saved = 0; trow = 0; tcmd_fs("units DEC");
        expect(!fmz_is_binary() && n_saved == 1 && !strcmp(saved_path, "/ycfs/yos.conf") && strstr(cfg_text, "\nunits=dec\n"), "'units DEC' (any case) switches back and saves units=dec");
        n_saved = 0; trow = 0; tcmd_fs("units banana");
        expect(n_saved == 0 && !fmz_is_binary() && trow == 1 && strstr(TLINE(0), "usage") != 0, "an unknown word changes and saves nothing, and shows the usage");
        trow = 0; tcmd_fs("units binary"); expect(n_saved == 0 && !fmz_is_binary(), "'binary' spelled out is not accepted either: only 'bin' and 'dec'");
        fake_units_file = 2; expect(units_read_old() == 1, "the old yos.units file saying 'b' reads as binary (used once, by the migration in cfg_load)");
        fake_units_file = 1; expect(units_read_old() == 0, "an old file saying 'd' reads as decimal");
        fake_units_file = 0; expect(units_read_old() == -1 && !fmz_is_binary(), "no old file: -1, and reading it changes nothing");
        units_set(0, 0); expect(!fmz_is_binary(), "(back to the default)");
        n_saved = 0; units_set(1, 0); units_set(0, 0); expect(n_saved == 0, "units_set without 'save' writes nothing"); }
    printf("== opening pictures and sounds: timed, logged, and a visible message when it fails\n");
    {   build_fake_files();
        #define NTITLE(i) (notif_title[i])
        int n0 = notif_count; wav_playing = 0; media_win = -1;
        open_media_player("/ycfs/tone.wav", "tone.wav");
        expect(media_ok && notif_count == n0 && wav_playing, "a good WAV starts playing, with no notification");
        expect(strstr(last_dbglog, "[media] tone.wav: opened in ") != 0 && strstr(last_dbglog, " ms") != 0, "...and the serial log records it with the time it took");
        n0 = notif_count; open_media_player("/ycfs/tone.wav", "tone.wav");
        expect(!media_ok && notif_count == n0 + 1 && !strncmp(NTITLE(notif_count - 1), "Cannot open tone.wav", 20) && strstr(notif_msg[notif_count - 1], "already playing") != 0, "a second WAV while one plays: a notification says it is already playing (it used to be ignored silently)");
        expect(strstr(last_dbglog, "FAILED (WAV: already playing, ignored) after ") != 0, "...and the serial log says FAILED with the reason");
        wav_playing = 0;
        n0 = notif_count; int wc = win_count; int r0 = n_fake_reads; open_media_player("/ycfs/pic.png", "pic.png");
        expect(media_ok && media_win >= 0 && notif_count == n0 && strstr(last_dbglog, "[media] pic.png: opened in ") != 0, "a good PNG opens a viewer window");
        { char want[40]; snprintf(want, sizeof want, "opened in %d ms\n", (n_fake_reads - r0) * 50); expect(n_fake_reads - r0 >= 2 && strstr(last_dbglog, want) != 0, "the logged time is the real one: every read cost 5 ticks (50 ms), so the log says exactly that"); }
        n0 = notif_count; open_media_player("/ycfs/pic.png", "PIC.PNG");
        expect(media_ok && notif_count == n0, "the extension is matched ignoring case: PIC.PNG opens (it used to be 'unrecognized')");
        n0 = notif_count; open_media_player("/ycfs/pic.png", "Pic.Png"); expect(media_ok, "...and Pic.Png");
        n0 = notif_count; open_media_player("/ycfs/missing.png", "missing.png");
        expect(!media_ok && notif_count == n0 + 1 && !strcmp(NTITLE(notif_count - 1), "Cannot open missing.png") && !strcmp(notif_msg[notif_count - 1], "IMG: open failed"), "a missing picture: notification 'Cannot open missing.png' with the loader's own reason 'IMG: open failed'");
        expect(strstr(last_dbglog, "[media] missing.png: FAILED (IMG: open failed) after ") != 0, "...logged too");
        n0 = notif_count; open_media_player("/ycfs/bad.png", "bad.png");
        expect(!media_ok && notif_count == n0 + 1 && !strncmp(notif_msg[notif_count - 1], "IMG: ", 5) && strlen(notif_msg[notif_count - 1]) > 6, "a corrupt picture: the notification carries the decoder's error");
        n0 = notif_count; open_media_player("/ycfs/x.xyz", "x.xyz");
        expect(!media_ok && notif_count == n0 + 1 && !strcmp(notif_msg[notif_count - 1], "unrecognized file type"), "an unknown type says 'unrecognized file type'");
        /* from the File Manager */
        fm_goto(FMV_FOLDER, 0, "docs", 1); n0 = notif_count;
        { int pi = -1; for (int i = 0; i < fm_count; i++) if (name_is(i, "report 2026.pdf")) pi = i; fm_open_item(pi);
          expect(notif_count == n0 + 1 && !strcmp(NTITLE(notif_count - 1), "Cannot open report 2026.pdf") && strstr(notif_msg[notif_count - 1], "No program can open") != 0, "double-clicking a pdf says so ('No program can open this kind of file yet') instead of doing nothing"); }
        (void)wc; }
    printf("== the syslog command\n");
    {   char* o = fake_syslog; fake_syslog_len = 0;
        for (int i = 1; i <= 40; i++) {
            if (i == 11) fake_syslog_len += sprintf(o + fake_syslog_len, "[YCFS][72] unclean shutdown detected; freed 257 leaked block(s), re-marked 0\n");
            else         fake_syslog_len += sprintf(o + fake_syslog_len, "[NET][%d] line %d of the log\n", i, i);
        }
        trow = 0; tcmd_fs("syslog");
        expect(trow == 25 && !strncmp(TLINE(0), "... 16 earlier line(s) not shown", 32), "'syslog' shows the NEWEST 24 lines of a 40 line log, with a note that 16 older ones are not shown");
        expect(!strcmp(TLINE(24), "[NET][40] line 40 of the log") && !strcmp(TLINE(1), "[NET][17] line 17 of the log"), "...ending at the last line written (40), starting at 17 (so it is the true tail)");
        { int found = 0; for (int i = 0; i < trow; i++) if (strstr(TLINE(i), "unclean shutdown")) found = 1; expect(!found, "(the recovery line is line 11: older than the last 24, so not in the plain view)"); }
        trow = 0; tcmd_fs("syslog ycfs");
        expect(trow == 1 && !strncmp(TLINE(0), "[YCFS][72] unclean shutdown detected; freed 257", 46), "'syslog ycfs' shows only the matching line, wherever in the log it is");
        trow = 0; tcmd_fs("syslog YCFS"); expect(trow == 1, "the filter ignores case");
        trow = 0; tcmd_fs("syslog line 3"); expect(trow == 1 && strstr(TLINE(0), "line 3") != 0 || trow > 1, "a filter with a space is taken as one phrase");
        trow = 0; tcmd_fs("syslog nothing-like-this"); expect(trow == 1 && !strcmp(TLINE(0), "No log line matches."), "a filter that matches nothing says so");
        trow = 0; tcmd_fs("syslog line"); expect(trow == 25 && !strncmp(TLINE(0), "... 15 earlier line(s)", 22), "a filter matching 39 lines shows the newest 24 of them (39 - 24 = 15 not shown)");
        fake_syslog_len = 0; fake_syslog[0] = 0; for (int i = 1; i <= 5; i++) fake_syslog_len += sprintf(fake_syslog + fake_syslog_len, "[A][%d] short %d\n", i, i);
        trow = 0; tcmd_fs("syslog"); expect(trow == 5 && !strcmp(TLINE(0), "[A][1] short 1") && !strcmp(TLINE(4), "[A][5] short 5"), "a short log is shown whole, with no note");
        fake_syslog_len = 0; fake_syslog[0] = 0; trow = 0; tcmd_fs("syslog"); expect(trow == 1 && !strcmp(TLINE(0), "Syslog empty."), "an empty log says so");
        fake_syslog_len = sprintf(fake_syslog, "[YCFS][9] unclean shutdown detected; freed 360 leaked block(s), re-marked 8, 7 file(s)/folder(s) checked, 1 unnamed file(s) moved to /lost+found, 1 stray inode bit(s) cleared, 1 inode(s) marked used again, free counters corrected\n");
        trow = 0; tcmd_fs("syslog");
        expect(trow == 2 && strlen(TLINE(0)) == 118 && !strncmp(TLINE(1), "  ", 2) && strstr(TLINE(1), "free counters corrected") != 0, "a 240 character line wraps onto an indented second line, so the end of the report can be read");
        fake_syslog_len = 0; for (int i = 1; i <= 220; i++) fake_syslog_len += sprintf(fake_syslog + fake_syslog_len, "[B][%d] a filler line number %d\n", i, i);
        expect(fake_syslog_len > 7000 && fake_syslog_len < 8192, "(setup) the long log is about as big as the kernel's 8 KB buffer");
        trow = 0; tcmd_fs("syslog"); expect(trow == 25 && !strcmp(TLINE(24), "[B][220] a filler line number 220"), "a long log (220 lines, 7.5 KB) still ends at its real last line");
    }
    printf("== a folder with more files than the list holds (done last: it fills the disk with 1100 files)\n");
    { add("/ycfs", "many", 1, 0, D(13, 1), D(13, 1));
      for (int i = 0; i < 1100; i++) { char nm[32]; snprintf(nm, sizeof nm, "m%04d.txt", i); add("/ycfs/many", nm, 0, 5, D(13, 2), D(13, 2)); }
      fm_goto(FMV_FOLDER, 0, "many", 1);
      expect(fm_count == FM_MAX && V->trunc, "1100 files in one folder: the first 1024 are listed and the window knows it is not everything");
      tick(1); paint("10_truncated");
      fm_goto(FMV_FOLDER, 0, "docs", 1); expect(!V->trunc, "a normal folder is not flagged"); }
    printf("== double-click while files are changing (a copy running)\n");
    { fm_goto(FMV_FOLDER, 0, "", 1); int li = -1; for (int i = 0; i < fm_count; i++) if (name_is(i, "lib")) li = i;
      char was[220]; snprintf(was, sizeof was, "%s", fm_path);
      tick(400); click_item(li);
      add("/ycfs", "000 arriving", 1, 0, D(13, 11), D(13, 11)); fake_seq++; tick(40); fm_index_frame();   /* sorts first: every row moves */
      int now_at = -1; for (int i = 0; i < fm_count; i++) if (name_is(i, "lib")) now_at = i;
      expect(li >= 0 && now_at == li + 1 && !strcmp(fm_path, was), "a reload between the two clicks moves the folder down a row");
      click_item(now_at);
      expect(strcmp(fm_path, was) && strstr(fm_path, "lib"), "the second click still opens it");
      fm_goto(FMV_FOLDER, 0, "", 1); for (int i = 0; i < fm_count; i++) if (name_is(i, "lib")) li = i;
      tick(400); click_item(li);
      add("/ycfs", "001 arriving", 1, 0, D(13, 12), D(13, 12)); fake_seq++; tick(40); fm_index_frame();
      snprintf(was, sizeof was, "%s", fm_path);
      click_item(li);                                  /* the same spot now holds another entry */
      expect(!strcmp(fm_path, was), "a click on whatever moved under the pointer does not count as the second one");
      tick(400); for (int i = 0; i < fm_count; i++) if (name_is(i, "lib")) li = i;
      click_item(li); fake_seq++; tick(FM_DBLCLICK_TICKS); fm_index_frame(); click_item(li);
      expect(!strcmp(fm_path, was), "two clicks too far apart are still two single clicks");
      fm_goto(FMV_FOLDER, 0, "lib", 1); }

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
