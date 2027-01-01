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
static const unsigned char TINY_ZIP[] = {80,75,3,4,20,0,0,0,0,0,0,0,129,93,122,122,111,237,3,0,0,0,3,0,0,0,5,0,0,0,97,46,116,120,116,104,105,10,80,75,1,2,20,3,20,0,0,0,0,0,0,0,129,93,122,122,111,237,3,0,0,0,3,0,0,0,5,0,0,0,0,0,0,0,0,0,0,0,128,1,0,0,0,0,97,46,116,120,116,80,75,5,6,0,0,0,0,1,0,1,0,51,0,0,0,38,0,0,0,0,0};   /* one stored file, a.txt = "hi\n" */
static char last_chunk_path[240]; static int last_chunk_len;
/* a stand-in for the sound stream (syscall 69): holds `room` values until "played" */
static unsigned snd_written, snd_played, snd_room = 124800, snd_stops; static int snd_paused, snd_dead; static short snd_first[4];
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
        for (int q = 0; q < 4; q++) if (FFILES[q].path && !strcmp(p, FFILES[q].path)) { FFILES[q].pos = 0; return (uint64_t)(40 + q); }
        if (!strcmp(p, "/ycfs") || !strcmp(p, "/ycfs/")) return 3;
        for (int i = 0; i < NROW; i++) { char full[260]; snprintf(full, sizeof full, "%s/%s", ROW[i].dir, ROW[i].e.name); if (!strcmp(full, p)) return 3; }
        return (uint64_t)-1;
    }
    if (n == 53 && a >= 40 && a < 44) return (uint64_t)FFILES[a - 40].len;                 /* SYS_FSIZE of a fake file */
    if (n == 52 && a >= 40 && a < 44) { FFILES[a - 40].pos = (int)b; return b; }           /* SYS_FSEEK (from the start) */
    if (n == 54) { snprintf(last_chunk_path, sizeof last_chunk_path, "%s", (const char*)a); last_chunk_len = (int)c; return c; }   /* SYS_SAVECHUNK */
    if (n == 69) {
        if (a == 0) { if (snd_dead) return (uint64_t)-1; unsigned can = snd_room - (snd_written - snd_played), k = c < can ? (unsigned)c : can;
                      if (!snd_written && k >= 4) memcpy(snd_first, (const void*)b, 8);
                      snd_written += k; return k; }
        if (a == 1) return snd_played;
        if (a == 2) { snd_written = snd_played = 0; snd_paused = 0; snd_stops++; return 0; }
        if (a == 3) { snd_paused = (int)b; return 0; }
        return 100;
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

/* ---- v43: the text fields of the File Manager dialogs (Rename, New Folder, Properties) are LineEdits ---- */
#define KL 1003
#define KR 1004
#define KHOME 1005
#define KEND 1006
#define KDEL 1007
static unsigned pxl(int x, int y) { return buf[y * (int)FB_W + x]; }
static int K(int ch, int shift, int ctrl) { return fm_dlg_key(W, ch, shift, ctrl); }
static void typs(const char* s) { for (; *s; s++) K((unsigned char)*s, 0, 0); }
static int is(const char* s) { return fm_dlg_len == (int)strlen(s) && !strcmp(fm_dlg_buf, s) && fm_dlg_buf[fm_dlg_len] == 0; }
static int sel_name(const char* n) { for (int i = 0; i < fm_count; i++) if (!strcmp(fm_entries[i].name, n)) { fm_selected = i; return 1; } return 0; }
static void dclick(int x, int y) { mouse_x = x; mouse_y = y; fm_click(W); }
static int DX(void) { return wins[W].x + (wins[W].w - 320) / 2; }
static int DY(int dh) { return wins[W].y + TITLEBAR_H + (wins[W].h - TITLEBAR_H - dh) / 2; }
/* rename is edited in place: the box is where the item's name is */
static int FX(void) { FmRect b; return fm_rn_box(W, &b) ? b.x : -1000; }
static int FY(void) { FmRect b; return fm_rn_box(W, &b) ? b.y : -1000; }
/* a right-click as desktop.c does it: its own field menu first, else the File Manager's handler */
static int right_click(void) { if (tmenu_open_for(W)) return 1; fm_rclick(W); return tmenu.open; }
static int BW(void) { FmRect b; return fm_rn_box(W, &b) ? b.w : 0; }      /* as wide as the name being typed */
static void elsewhere(void) { dclick(wins[W].x + 5, wins[W].y + TITLEBAR_H + 5); }
static void clear_field(void) { K('a', 0, 1); K(8, 0, 0); }
static void open_rename(void) { fm_dialog = 0; sel_name("hello.py"); fm_do_action(FMX_RENAME); }

int main(void) {
    setbuf(stdout, 0);
    FB_W = 1920; FB_H = 1080; build_disk();
    open_files(); W = focused; fm_current = W; g_now_ticks = 1000;
    wins[W].x = 60; wins[W].y = 40;
    fm_load();
    cursor_blink = 60;                                                    /* caret hidden unless a test turns it on */

    printf("== Rename: the field is a LineEdit\n");
    expect(sel_name("hello.py"), "the fake disk has hello.py");
    fm_do_action(FMX_RENAME);
    expect(fm_dialog == 2 && is("hello.py") && le_has_sel(&fm_dlg_le) && fm_dlg_le.anchor == 0 && fm_dlg_le.cursor == 8 && fm_dlg_le.buf == fm_dlg_buf && fm_dlg_le.cap == 39 && fm_dlg_le.password == 0, "Rename opens with the current name, all selected, in a field of 38 characters on the dialog buffer");
    typs("abc"); expect(is("abc") && fm_dlg_le.cursor == 3, "typing appends at the cursor");
    K(KL, 0, 0); K(KL, 0, 0); typs("X"); expect(is("aXbc") && fm_dlg_le.cursor == 2, "Left, Left, X inserts in the middle");
    K(KHOME, 0, 0); K(KDEL, 0, 0); expect(is("Xbc") && fm_dlg_le.cursor == 0, "Home, Delete removes the first character");
    K(KEND, 0, 0); K(8, 0, 0); expect(is("Xb") && fm_dlg_le.cursor == 2, "End, Backspace removes the last");
    K(KL, 1, 0); K(KL, 1, 0); expect(le_has_sel(&fm_dlg_le) && fm_dlg_le.cursor == 0 && fm_dlg_le.anchor == 2, "Shift+Left twice selects both characters");
    typs("Q"); expect(is("Q"), "typing replaces the selection");
    clear_field(); typs("hello world");
    K('a', 0, 1); expect(le_has_sel(&fm_dlg_le) && fm_dlg_le.cursor == 11 && fm_dlg_le.anchor == 0, "Ctrl+A selects everything");
    K('c', 0, 1); expect(fake_clip_len == 11 && !memcmp(fake_clip, "hello world", 11) && is("hello world"), "Ctrl+C copies the selection to the system clipboard and keeps the text");
    K('x', 0, 1); expect(is("") && fake_clip_len == 11, "Ctrl+X cuts it");
    K('v', 0, 1); expect(is("hello world"), "Ctrl+V pastes it (it used to do nothing in a dialog)");
    K('v', 0, 1); expect(is("hello worldhello world"), "pasting again appends");
    clear_field(); memcpy(fake_clip, "a\nb\tc", 5); fake_clip_len = 5; K('v', 0, 1); expect(is("abc"), "pasting text with a newline and a tab keeps only the printable characters");
    clear_field(); typs("foo bar"); K(KL, 0, 1); expect(fm_dlg_le.cursor == 4, "Ctrl+Left jumps to the start of the word");
    K(KL, 1, 1); expect(le_has_sel(&fm_dlg_le) && fm_dlg_le.cursor == 0 && fm_dlg_le.anchor == 4, "Ctrl+Shift+Left extends the selection by a word");
    clear_field(); for (int i = 0; i < 50; i++) typs("a");
    expect(fm_dlg_len == 38 && fm_dlg_buf[38] == 0, "a name holds at most 38 characters (same limit as before)");
    clear_field(); memset(fake_clip, 'z', 60); fake_clip_len = 60; K('v', 0, 1); expect(fm_dlg_len == 38 && fm_dlg_buf[38] == 0, "pasting 60 characters stops at 38");
    { int u = K(KL, 0, 0); expect(u == 1, "arrow keys are used by the field (they were ignored before)"); }
    clear_field();

    printf("== Rename: Enter and the button\n");
    int r0 = n_rename; K('\n', 0, 0); expect(n_rename == r0 && fm_dialog == 2, "Enter on an empty name does nothing");
    typs("renamed.txt"); K('\n', 0, 1); expect(n_rename == r0 && fm_dialog == 2 && is("renamed.txt"), "Ctrl+Enter is not Enter: nothing happens"); K('\n', 0, 0);
    expect(n_rename == r0 + 1 && !strcmp(last_rename_from, "/ycfs/hello.py") && !strcmp(last_rename_to, "/ycfs/renamed.txt") && fm_dialog == 0, "Enter renames hello.py to renamed.txt and closes the dialog");
    open_rename(); r0 = n_rename; typs("cr.txt"); K('\r', 0, 0); expect(n_rename == r0 + 1 && !strcmp(last_rename_to, "/ycfs/cr.txt") && fm_dialog == 0, "a carriage return (Enter on some keyboards) commits too");
    open_rename(); fail_ops = 1; typs("zzz"); K('\n', 0, 0);
    expect(fm_dialog == 2 && fm_dlg_has_err && !strcmp(fm_dlg_err, "Name exists or invalid"), "a refused rename keeps the dialog open with the reason");
    typs("x"); expect(!fm_dlg_has_err && is("zzzx"), "typing clears the error and keeps the text");
    fail_ops = 0;
    r0 = n_rename; elsewhere();
    expect(n_rename == r0 + 1 && !strcmp(last_rename_to, "/ycfs/zzzx") && fm_dialog == 0, "a click elsewhere keeps the new name");
    open_rename(); fail_ops = 1; typs("qqq"); elsewhere(); expect(fm_dialog == 0, "a refused name is dropped by a click elsewhere"); fail_ops = 0;
    open_rename(); clear_field(); r0 = n_rename; elsewhere(); expect(n_rename == r0 && fm_dialog == 0, "so is an empty one, without asking the disk");
    open_rename();
    { FmRect b; FmLayout L; fm_layout(W, &L); FmRect it; fmv_item_rect(&L, fm_count, fm_scroll, fm_selected, &it);
      expect(fm_rn_box(W, &b) && b.w == (slen(fm_dlg_le.buf) + 1) * 8 + 8 && b.w < 304 && b.y >= wins[W].y + TITLEBAR_H + it.y && b.y + b.h <= wins[W].y + TITLEBAR_H + it.y + it.h, "the box sits on the item's own row"); }
    clear_field();

    printf("== Rename: clicking places the cursor\n");
    typs("hello world");
    { int fx = FX(), fy = FY();
      dclick(fx + 4 + 5 * 8, fy + 10); expect(fm_dlg_le.cursor == 5 && fm_dialog == 2, "a click on the boundary after 5 characters puts the cursor there");
      dclick(fx + 4 + 5 * 8 + 3, fy + 10); expect(fm_dlg_le.cursor == 5, "3 px to the right of it: still 5 (the nearest boundary)");
      dclick(fx + 4 + 5 * 8 + 5, fy + 10); expect(fm_dlg_le.cursor == 6, "5 px to the right of it: 6");
      dclick(fx + 1, fy + 10); expect(fm_dlg_le.cursor == 0, "a click left of the text: 0");
      { FmRect nb; fm_rn_box(W, &nb); dclick(nb.x + nb.w - 2, fy + 10); } expect(fm_dlg_le.cursor == 11, "a click right of the text: the end");
      dclick(fx + 4 + 2 * 8, fy + 10); typs("_"); expect(is("he_llo world"), "typing after a click inserts at the click"); }

    printf("== Rename: what is drawn\n");
    clear_field(); typs("hello world"); K('a', 0, 1);
    { int fx = FX(), fy = FY(); paint("fld_rename_selected");
      expect(pxl(fx + 4 + 2, fy + 2 + 15) == 0x1F4E8C && pxl(fx + 4 + 10 * 8 + 2, fy + 2 + 15) == 0x1F4E8C, "the selected characters have the selection colour behind them");
      expect(pxl(fx + 4 + 11 * 8 + 2, fy + 2 + 15) == 0x0D1117, "the empty part of the box keeps the field colour");
      expect(pxl(fx, fy + 10) == cfg_accent, "a single field is drawn with the accent outline");
      K(KEND, 0, 0); paint("fld_rename_end"); expect(pxl(fx + 4 + 2, fy + 2 + 15) == 0x0D1117, "after End nothing is highlighted");
      cursor_blink = 0; paint("fld_rename_caret"); expect(pxl(fx + 4 + 11 * 8, fy + 2 + 8) == cfg_accent && pxl(fx + 4 + 11 * 8 + 1, fy + 2 + 8) == cfg_accent, "the caret is a 2 px bar after the last character");
      cursor_blink = 60; paint("fld_rename_nocaret"); expect(pxl(fx + 4 + 11 * 8, fy + 2 + 8) == 0x0D1117, "and it blinks off"); }
    clear_field(); typs("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijkl");
    { int fx = FX(), fy = FY(); static unsigned got[16][288];
      paint("fld_rename_long");
      for (int yy = 0; yy < 16; yy++) for (int xx = 0; xx < 288; xx++) got[yy][xx] = pxl(fx + 4 + xx, fy + 2 + yy);
      for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = 0; text(1000, 200, "CDEFGHIJKLMNOPQRSTUVWXYZabcdefghijkl", TEXT, 0x0D1117);
      int same = 1; for (int yy = 0; yy < 16; yy++) for (int xx = 0; xx < 288; xx++) if (got[yy][xx] != pxl(1000 + xx, 200 + yy)) same = 0;
      expect(fm_dlg_len == 38 && same, "38 characters in a 37-column box: the text scrolls so the cursor stays in the last column (first two characters hidden)"); }
    { int fx = FX(), fy = FY(); cursor_blink = 0; paint("fld_rename_long_caret");
      expect(pxl(fx + 4 + 36 * 8, fy + 2 + 8) == cfg_accent && pxl(fx + 4 + 38 * 8, fy + 2 + 8) != cfg_accent, "in scrolled text the caret is drawn in the last column (36), not at the raw position (38)"); cursor_blink = 60; }
    { int fx = FX(), fy = FY(); dclick(fx + 4 + 4 * 8, fy + 10); expect(fm_dlg_le.cursor == 6, "a click in the scrolled text maps to the right character (column 4 + 2 hidden)"); }
    fm_dialog = 0;

    printf("== New Folder\n");
    fm_do_action(FMX_NEWFOLDER);
    expect(fm_dialog == 3 && is("") && fm_dlg_le.cap == 39, "New Folder opens with an empty field");
    typs("Docs2"); K(KL, 0, 0); K(KL, 0, 0); typs("_"); expect(is("Doc_s2"), "the same editing works");
    clear_field(); typs("Docs2"); int m0 = n_mkdir; K('\n', 0, 0);
    expect(n_mkdir == m0 + 1 && strstr(last_mkdir, "Docs2") && fm_dialog == 0, "Enter creates the folder and closes the dialog");
    fm_do_action(FMX_NEWFOLDER); fail_ops = 1; typs("Dup"); K('\n', 0, 0);
    expect(fm_dialog == 3 && fm_dlg_has_err && !strcmp(fm_dlg_err, "Folder already exists"), "a refused folder keeps the dialog open with the reason");
    { int dx = DX(), dy = DY(FM_NAME_DLG_H), lo = 99999, hi = -1; cursor_blink = 60; paint("fld_newfolder_error");
      for (int yy = dy; yy < dy + FM_NAME_DLG_H; yy++) for (int xx = dx + 2; xx < dx + 318; xx++) if (pxl(xx, yy) == RED) { if (yy < lo) lo = yy; if (yy > hi) hi = yy; }
      expect(hi >= 0 && lo >= dy + 96 && hi <= dy + FM_NAME_DLG_H - 4, "the red error text lies under the button and inside the dialog border (it used to hang over the bottom edge)"); }
    fail_ops = 0; m0 = n_mkdir; { int dx = DX(), dy = DY(FM_NAME_DLG_H); dclick(dx + 160 - 34 + 10, dy + 76 + 5); }
    expect(n_mkdir == m0 + 1 && strstr(last_mkdir, "Dup") && fm_dialog == 0, "the Create button does the same");

    printf("== Properties: permissions (octal only) and owner\n");
    sel_name("hello.py"); fm_do_action(FMX_PROPS);
    expect(fm_dialog == 4 && is("644") && fm_dlg_le.cap == 4 && fm_prop_field == 0 && fm_prop_le.buf == fm_prop_owner_buf && fm_prop_le.cap == 32, "Properties opens with the current mode 644 in a 3-character field");
    expect(K('9', 0, 0) && K('a', 0, 0) && K('-', 0, 0) && is("644"), "9, a and - are not octal digits: refused, text unchanged");
    K('a', 0, 1); K('z', 0, 0); expect(is("644") && le_has_sel(&fm_dlg_le), "a refused character does not delete the selection");
    typs("7"); expect(is("7"), "an octal digit replaces the selection"); typs("5"); expect(is("75"), "75");
    memcpy(fake_clip, "1234", 4); fake_clip_len = 4; K('v', 0, 1); expect(is("751"), "pasting 1234 adds only what fits: 751");
    K('a', 0, 1); memcpy(fake_clip, "99", 2); fake_clip_len = 2; K('v', 0, 1); expect(is("751") && le_has_sel(&fm_dlg_le), "pasting 99 (no octal digit) changes nothing and keeps the selection");
    { int dx = DX(), dy = DY(FM_PROP_DLG_H);
      dclick(dx + 8 + 10, dy + 46 + 10); expect(fm_prop_field == 1, "a click in the owner box moves the focus there");
      typs("root"); expect(!strcmp(fm_prop_owner_buf, "root") && fm_prop_owner_len == 4 && is("751"), "typing goes to the owner field; the permissions are untouched");
      K('a', 0, 1); for (int i = 0; i < 40; i++) typs("x"); expect(fm_prop_owner_len == 31 && fm_prop_owner_buf[31] == 0, "the owner name holds at most 31 characters");
      K('a', 0, 1); typs("root"); K(KL, 0, 0); typs("o"); expect(!strcmp(fm_prop_owner_buf, "rooot"), "the owner field edits like the others");
      paint("fld_props"); expect(pxl(dx + 8, dy + 46 + 10) == cfg_accent && pxl(dx + 8, dy + 88 + 10) == BORDER, "only the focused field has the accent outline");
      dclick(dx + 8 + 4 + 8, dy + 88 + 10); expect(fm_prop_field == 0 && fm_dlg_le.cursor == 1, "a click in the permissions box focuses it and places the cursor");
      K('a', 0, 1); typs("64"); dclick(dx + 160 - 64 + 10, dy + FM_PROP_DLG_H - 32 + 5);
      expect(fm_dialog == 4 && fm_dlg_has_err && !strcmp(fm_dlg_err, "Perm must be 3 digits 0-7") && n_chmod == 0, "Apply with 2 digits is refused");
      typs("4"); expect(!fm_dlg_has_err, "typing in the permissions field clears the error"); dclick(dx + 160 - 64 + 10, dy + FM_PROP_DLG_H - 32 + 5);
      expect(n_chmod == 1 && last_chmod == 0644 && fm_dialog == 0, "Apply with 644 sets the mode and closes"); }
    sel_name("hello.py"); fm_do_action(FMX_DELETE); expect(fm_dialog == 1 && K('a', 0, 0) == 0 && K('\n', 0, 0) == 0, "other dialogs (Delete) are not touched by the field keys");
    fm_dialog = 0; expect(K('a', 0, 0) == 0, "with no dialog open the field keys do nothing");

    printf("== right-click menu on the dialog fields (v45)\n");
    { int dx, dy, fx, fy;
      cbh_init(&g_cbh); fake_clip_len = 0; cm_close(&tmenu);
      open_rename(); typs("hello"); fx = FX(); fy = FY();
      mouse_x = fx + 20; mouse_y = fy + 10; expect(right_click() == 1 && tmenu.open && tmenu.kind == CMK_FIELD && tmenu.aux == 1 && tmenu.win == W && tmenu.n == 6, "right-click on the Rename field opens the field menu (6 rows)");
      expect(tmenu.en[0] == 0 && tmenu.en[1] == 0 && tmenu.en[2] == 0 && tmenu.en[3] == 0 && tmenu.en[5] == 1, "no selection, empty clipboard and history: Cut, Copy, Paste, History dimmed; Select All on");
      expect(tmenu.x == mouse_x && tmenu.y == mouse_y, "the menu opens at the pointer");
      cm_close(&tmenu); mouse_x = fx - 2; expect(tmenu_open_for(W) == 0 && !tmenu.open, "right-click just left of the box opens nothing (the File Manager's own handler decides)");
      mouse_x = fx + 20; mouse_y = fy + 20; expect(tmenu_open_for(W) == 0, "nor just below it (the box is 20 px high)");
      mouse_x = fx + BW(); mouse_y = fy + 10; expect(tmenu_open_for(W) == 0, "nor one pixel past its right edge");
      mouse_x = fx + BW() - 1; expect(right_click() == 1, "but the last column is inside"); cm_close(&tmenu);
      mouse_x = fx + 20; mouse_y = fy - 3; expect(tmenu_open_for(W) == 0, "nor just above it");
      mouse_x = fx + 20; mouse_y = fy + 10; right_click();
      tmenu_do(CM_SELALL); expect(le_has_sel(&fm_dlg_le) && fm_dlg_le.anchor == 0 && fm_dlg_le.cursor == 5, "Select All selects the whole name");
      tmenu_do(CM_COPY); expect(fake_clip_len == 5 && !memcmp(fake_clip, "hello", 5) && is("hello"), "Copy puts it on the system clipboard and keeps the text");
      fm_dlg_has_err = 1; tmenu_do(CM_CUT); expect(is("") && fake_clip_len == 5 && !fm_dlg_has_err, "Cut removes it (and clears a shown error)");
      fm_dlg_has_err = 1; tmenu_do(CM_PASTE); expect(is("hello") && !fm_dlg_has_err, "Paste inserts the clipboard (and clears a shown error)");
      tmenu_do(CM_PASTE); expect(is("hellohello"), "a second Paste appends at the cursor");
      cm_close(&tmenu); mouse_x = fx + 20; right_click();
      expect(tmenu.en[0] == 0 && tmenu.en[2] == 1 && tmenu.en[5] == 1, "with text, no selection and clipboard text: Paste and Select All are on, Cut off");
      fm_dlg_has_err = 0; fm_dlg_le.cursor = 3; fm_dlg_le.anchor = 3; right_click(); tmenu_do(CM_SELALL); right_click(); expect(tmenu.en[0] == 1 && tmenu.en[1] == 1, "after Select All the next menu has Cut and Copy on");
      cm_close(&tmenu); open_rename(); clear_field(); mouse_x = fx + 20; mouse_y = fy + 10; right_click(); expect(tmenu.en[5] == 0 && tmenu.en[0] == 0, "an empty field: Select All (and Cut) dimmed"); cm_close(&tmenu);
      cm_close(&tmenu); fm_dialog = 0; tmenu_open_for(W); expect(!tmenu.open, "with no dialog open there is no field menu");
      printf("== right-click menu: Properties fields, octal filter\n");
      sel_name("hello.py"); fm_do_action(FMX_PROPS); dx = DX(); dy = DY(FM_PROP_DLG_H);
      mouse_x = dx + 8 + 20; mouse_y = dy + 46 + 10; cm_close(&tmenu);
      expect(right_click() == 1 && tmenu.aux == 2 && fm_prop_field == 1, "right-click on the owner box opens the menu for it and focuses it");
      typs("root"); tmenu_do(CM_SELALL); tmenu_do(CM_COPY); expect(fake_clip_len == 4 && !memcmp(fake_clip, "root", 4), "Copy takes the owner text");
      cm_close(&tmenu); mouse_x = dx + 8 + 20; mouse_y = dy + 88 + 10;
      expect(right_click() == 1 && tmenu.aux == 1 && fm_prop_field == 0, "right-click on the permissions box opens the menu for it and moves the focus there");
      K('a', 0, 1); typs("7"); memcpy(fake_clip, "5x1y9", 5); fake_clip_len = 5; tmenu_do(CM_PASTE); expect(is("751"), "Paste into permissions keeps only octal digits (and the 3-digit limit)");
      cm_close(&tmenu); mouse_x = dx + 8 + 62; tmenu_open_for(W); expect(!tmenu.open, "the permissions box is 60 px wide: 2 px past it opens nothing");
      mouse_x = dx + 8 + 20; mouse_y = dy + 72; expect(tmenu_open_for(W) == 0, "nor on the label between the boxes");
      { int in1, in2, in3, in4, in5, in6, in7, in8, in9, in10;
        in1 = fm_dlg_field_at(W, dx + 8 + 59, dy + 88 + 19); in2 = fm_dlg_field_at(W, dx + 8 + 60, dy + 88 + 10); in3 = fm_dlg_field_at(W, dx + 8, dy + 88 + 20); in4 = fm_dlg_field_at(W, dx + 8, dy + 88 - 1); in5 = fm_dlg_field_at(W, dx + 8 - 1, dy + 88 + 10);
        expect(in1 == 1 && in2 == 0 && in3 == 0 && in4 == 0 && in5 == 0, "the permissions box is exactly 60 x 20 at (8, 88)");
        in6 = fm_dlg_field_at(W, dx + 8 + 303, dy + 46 + 19); in7 = fm_dlg_field_at(W, dx + 8 + 304, dy + 46 + 10); in8 = fm_dlg_field_at(W, dx + 8, dy + 46 + 20); in9 = fm_dlg_field_at(W, dx + 8, dy + 46 - 1); in10 = fm_dlg_field_at(W, dx + 8 - 1, dy + 46 + 10);
        expect(in6 == 2 && in7 == 0 && in8 == 0 && in9 == 0 && in10 == 0, "the owner box is exactly 304 x 20 at (8, 46)"); }
      mouse_x = dx + 8 + 20; mouse_y = dy + 46 + 10; right_click(); tmenu_validate(); expect(tmenu.open, "validate keeps a menu whose dialog is still open");
      fm_dialog = 2; tmenu_validate(); expect(!tmenu.open, "an owner-field menu closes if the dialog is no longer Properties"); fm_dialog = 4;
      cm_close(&tmenu); right_click(); fm_dialog = 0; tmenu_validate(); expect(!tmenu.open, "the owner menu closes with its dialog");
      fm_dialog = 4; mouse_x = dx + 8 + 20; mouse_y = dy + 88 + 10; cm_close(&tmenu); right_click(); expect(tmenu.open && tmenu.aux == 1, "(a permissions-field menu again)"); fm_dialog = 0; tmenu_validate(); expect(!tmenu.open, "the permissions menu closes with its dialog too");
      tmenu_open_for(W); expect(!tmenu.open, "(and cannot be opened without one)");

      printf("== clipboard history into the fields\n");
      cbh_init(&g_cbh); cbh_add(&g_cbh, "alpha", 5); cbh_add(&g_cbh, "755", 3);
      open_rename(); mouse_x = fx + 20; mouse_y = fy + 10; cm_close(&tmenu); right_click();
      expect(tmenu.en[3] == 1, "History is on once the history has entries");
      tmenu_do(CM_HISTORY); expect(g_cbp_open && g_cbp_target == W && !tmenu.open, "Clipboard History opens the panel for this window");
      fm_dlg_has_err = 1; { int n0 = notif_count; cbp_pick(1); expect(notif_count == n0, "a pick that pasted shows no 'Copied - paste it' notice"); }
      expect(!g_cbp_open && is("alpha") && !fm_dlg_has_err && fake_clip_len == 5 && !memcmp(fake_clip, "alpha", 5), "picking an entry pastes it into the field, makes it the clipboard and clears an error");
      typs("!"); expect(is("alpha!"), "the cursor is after the pasted text");
      K('a', 0, 1); cbp_open_panel(W); cbp_pick(0); expect(is("755"), "a pick over a selection replaces it (entry 0 is the newest, 755)");
      expect(cbh_count(&g_cbh) >= 1, "(the history is intact)");
      fm_dialog = 0; sel_name("hello.py"); fm_do_action(FMX_PROPS); fm_prop_field = 0; K('a', 0, 1); K(8, 0, 0);
      cbh_init(&g_cbh); cbh_add(&g_cbh, "abc", 3); cbh_add(&g_cbh, "755", 3);
      cbp_open_panel(W); expect(g_cbp_target == W, "the panel's target is the Properties dialog");
      cbp_pick(0); expect(is("755"), "a history entry pasted into permissions: 755");
      K('a', 0, 1); K(8, 0, 0); cbp_open_panel(W); cbp_pick(1); expect(is(""), "a history entry with no octal digit leaves permissions empty");
      fm_prop_field = 1; cbp_open_panel(W); cbp_pick(0); expect(!strcmp(fm_prop_owner_buf, "755") && fm_prop_owner_len == 3, "with the owner box focused the entry goes to the owner (no digit filter there)");
      fm_dlg_le.cursor = fm_dlg_le.anchor = fm_dlg_len;
      g_cbp_open = 0; expect(cbp_handle_key('H', 1, 1, 0) == 1 && g_cbp_open && g_cbp_target == W, "Ctrl+Shift+H on the focused File Manager window with a dialog open targets its field");
      g_cbp_open = 0; fm_dialog = 0; cbp_open_panel(W); expect(g_cbp_open && g_cbp_target == -1, "without a dialog the panel has no paste target (it only copies, as before)");
      g_cbp_open = 0; fm_dialog = 1; cbp_open_panel(W); expect(g_cbp_target == -1, "the Delete confirmation is not a paste target either"); g_cbp_open = 0;
      open_rename(); K('a', 0, 1); K(8, 0, 0); fm_prop_field = 1; cbh_init(&g_cbh); cbh_add(&g_cbh, "zeta", 4); cbp_open_panel(W); cbp_pick(0);
      expect(is("zeta") && fm_prop_owner_len != 4, "in Rename a stale owner focus does not divert the paste (it goes to the name)"); fm_prop_field = 0;
      g_cbp_open = 0;
      printf("== the menu drawn over the dialog\n");
      open_rename(); typs("hello"); K('a', 0, 1); cbh_init(&g_cbh); cbh_add(&g_cbh, "alpha", 5); fake_clip_len = 5;
      mouse_x = fx + 20; mouse_y = fy + 10; cm_close(&tmenu); right_click(); paint("fld_menu"); draw_tmenu(); dump("fld_menu");
      { int it = cm_item_at(&tmenu, tmenu.x + 20, cm_row_y(&tmenu, 2) + 5); expect(it == 2 && tmenu.id[it] == CM_PASTE, "the pointer on the third row is on Paste"); }
      expect(pxl(tmenu.x + 1, tmenu.y + 1) != 0x1B2A3A, "the menu is really drawn over the dialog"); }

    printf("== field polish (v46): Rename pre-fill, Esc, Tab, drag-select\n");
    { int dx, dy, fx, fy, r0;
      open_rename(); expect(is("hello.py") && fm_dlg_le.cursor == 8 && fm_dlg_le.anchor == 0, "Rename starts with hello.py selected");
      typs("x"); expect(is("x"), "typing replaces the whole selected name");
      open_rename(); K(KEND, 0, 0); typs("2"); expect(is("hello.py2") && !le_has_sel(&fm_dlg_le), "End deselects and lets the name be edited (hello.py2)");
      open_rename(); K(KL, 0, 0); expect(!le_has_sel(&fm_dlg_le) && fm_dlg_le.cursor == 0, "Left on the selected name puts the cursor at its start");
      open_rename(); r0 = n_rename; K('\n', 0, 0); expect(n_rename == r0 && fm_dialog == 0 && !fm_dlg_has_err, "Enter on the unchanged name just closes the dialog (no rename call)");
      open_rename(); r0 = n_rename; elsewhere(); expect(n_rename == r0 && fm_dialog == 0, "so does a click elsewhere");
      open_rename(); fail_ops = 1; r0 = n_rename; K('\n', 0, 0); expect(n_rename == r0 && fm_dialog == 0, "even when a rename would be refused (nothing is asked of the disk)"); fail_ops = 0;
      open_rename(); K(KEND, 0, 0); K(8, 0, 0); K(8, 0, 0); K('\n', 0, 0); expect(n_rename == r0 + 1 && !strcmp(last_rename_to, "/ycfs/hello."), "a changed name is renamed (hello.py -> hello.)");
      open_rename(); { int ok = 1; fm_dlg_le.cursor = 8; (void)ok; paint("fld_rename_prefill"); fx = FX(); fy = FY();
        expect(pxl(fx + 4 + 2, fy + 2 + 15) == 0x1F4E8C && pxl(fx + 4 + 7 * 8 + 2, fy + 2 + 15) == 0x1F4E8C && pxl(fx + 4 + 8 * 8 + 2, fy + 2 + 15) == 0x0D1117, "the pre-filled name is drawn selected (8 cells)"); }
      open_rename(); typs("abc"); fx = FX(); fy = FY(); cm_close(&tmenu); mouse_x = fx + 20; mouse_y = fy + 10; fm_rclick(W);
      expect(tmenu.open && tmenu.kind == CMK_FIELD && tmenu.aux == 1 && fm_dialog == 2 && !fm_ctx_open, "a right-click on the box, as the desktop passes it on, opens the field menu and keeps the edit");
      tmenu_do(CM_SELALL); tmenu_do(CM_COPY); expect(fake_clip_len == 3 && !memcmp(fake_clip, "abc", 3), "and its rows work"); cm_close(&tmenu); fm_dialog = 0;
      printf("== Esc\n");
      open_rename(); fm_dlg_has_err = 1; expect(K(27, 0, 0) == 1 && fm_dialog == 0 && !fm_dlg_has_err, "Esc closes Rename (and forgets an error)");
      fm_do_action(FMX_NEWFOLDER); r0 = n_mkdir; typs("abc"); expect(fm_dialog == 3, "(New Folder is open)"); K(27, 0, 0); expect(fm_dialog == 0 && n_mkdir == r0, "Esc closes New Folder without creating anything");
      sel_name("hello.py"); fm_do_action(FMX_PROPS); r0 = n_chmod; K(27, 0, 0); expect(fm_dialog == 0 && n_chmod == r0, "Esc closes Properties without applying");
      open_rename(); K(27, 0, 1); expect(fm_dialog == 2, "Ctrl+Esc is not Esc");
      fm_dialog = 0; sel_name("hello.py"); fm_do_action(FMX_DELETE); expect(fm_dialog == 1 && K(27, 0, 0) == 0 && fm_dialog == 1, "the Delete confirmation is not touched by the field keys"); fm_dialog = 0;
      printf("== Tab\n");
      sel_name("hello.py"); fm_do_action(FMX_PROPS); K('a', 0, 1); typs("7"); expect(fm_prop_field == 0, "Properties: the permissions box has the focus");
      expect(K(9, 0, 0) == 1 && fm_prop_field == 1, "Tab moves to the owner box");
      expect(fm_prop_le.len == 0 && fm_prop_le.anchor == 0 && fm_prop_le.cursor == 0 && !le_has_sel(&fm_dlg_le) && is("7"), "(the owner box is empty here: nothing to select) and the box left behind is not selected");
      typs("root"); K(9, 0, 0); expect(fm_prop_field == 0 && le_has_sel(&fm_dlg_le) && fm_dlg_le.cursor == fm_dlg_len && is("7"), "Tab again goes back to permissions with its text selected");
      K(9, 1, 0); expect(fm_prop_field == 1 && !strcmp(fm_prop_owner_buf, "root") && le_has_sel(&fm_prop_le), "Shift+Tab switches too (the owner text, \"root\", is selected)");
      typs("a"); expect(!strcmp(fm_prop_owner_buf, "a") && is("7"), "typing after Tab replaces the selected text of that box only");
      K(9, 0, 1); expect(fm_prop_field == 1, "Ctrl+Tab is not Tab");
      fm_dialog = 0; open_rename(); typs("abc"); expect(K(9, 0, 0) == 1 && is("abc") && fm_dialog == 2, "Tab in Rename does nothing (and types nothing)");
      fm_dialog = 0;
      printf("== drag-select\n");
      open_rename(); clear_field(); typs("hello world"); fx = FX(); fy = FY();
      mouse_btn = 1; dclick(fx + 4 + 2 * 8, fy + 10); expect(fm_dlg_le.cursor == 2 && fm_dlg_le.anchor == 2 && g_fld_drag.wi == W && g_fld_drag.which == 1, "pressing in the field places the cursor and starts a drag");
      mouse_x = fx + 4 + 6 * 8; fld_drag_frame(); expect(fm_dlg_le.anchor == 2 && fm_dlg_le.cursor == 6 && le_has_sel(&fm_dlg_le), "moving right with the button down selects 2..6");
      mouse_x = fx + 4 + 0 * 8; fld_drag_frame(); expect(fm_dlg_le.anchor == 2 && fm_dlg_le.cursor == 0, "dragging back past the start selects 0..2 (the anchor stays)");
      mouse_x = fx + 400; fld_drag_frame(); expect(fm_dlg_le.cursor == 11 && fm_dlg_le.anchor == 2, "dragging beyond the box selects to the end");
      mouse_y = fy + 200; mouse_x = fx + 4 + 4 * 8; fld_drag_frame(); expect(fm_dlg_le.cursor == 4, "the pointer may leave the box vertically; only its x counts");
      mouse_btn = 0; fld_drag_frame(); expect(g_fld_drag.wi == -1, "releasing the button ends the drag");
      { int c0 = fm_dlg_le.cursor; mouse_x = fx + 4 + 9 * 8; fld_drag_frame(); expect(fm_dlg_le.cursor == c0, "afterwards moving the pointer changes nothing"); }
      K('c', 0, 1); expect(fake_clip_len == 2 && !memcmp(fake_clip, "ll", 2), "the dragged selection (\"ll\") can be copied");
      mouse_btn = 1; dclick(fx + 4 + 3 * 8, fy + 10); fm_dialog = 0; mouse_x = fx + 4 + 8 * 8; fld_drag_frame(); expect(g_fld_drag.wi == -1, "closing the dialog during a drag cancels it"); mouse_btn = 0;
      sel_name("hello.py"); fm_do_action(FMX_PROPS); dx = DX(); dy = DY(FM_PROP_DLG_H); mouse_btn = 1;
      dclick(dx + 8 + 4 + 8, dy + 46 + 10); K('a', 0, 1); K(8, 0, 0); typs("administrator"); mouse_y = dy + 46 + 10; dclick(dx + 8 + 4 + 8, dy + 46 + 10);
      mouse_x = dx + 8 + 4 + 5 * 8; fld_drag_frame(); expect(g_fld_drag.which == 2 && fm_prop_le.anchor == 1 && fm_prop_le.cursor == 5 && fm_prop_field == 1, "dragging in the owner box selects in the owner field");
      mouse_x = dx + 8 + 20; mouse_y = dy + 88 + 10; fld_drag_frame(); expect(fm_prop_le.cursor == 2 && fm_dlg_le.anchor == fm_dlg_le.cursor, "moving over the permissions box does not select there (the owner drag follows x only)");
      { int oc = fm_prop_le.cursor, oa = fm_prop_le.anchor; mouse_y = dy + 88 + 10; dclick(dx + 8 + 4 + 1 * 8, dy + 88 + 10); mouse_x = dx + 8 + 4 + 3 * 8; fld_drag_frame();
      expect(g_fld_drag.which == 1 && fm_prop_field == 0 && fm_dlg_le.anchor == 1 && fm_dlg_le.cursor == 3 && fm_prop_le.cursor == oc && fm_prop_le.anchor == oa, "dragging in the permissions box selects 1..3 there and not in the owner box"); }
      dclick(dx + 8 + 4 + 8, dy + 46 + 10); mouse_x = dx + 8 + 4 + 2 * 8;
      fm_dialog = 2; fld_drag_frame(); expect(g_fld_drag.wi == -1, "an owner-box drag ends if the dialog is no longer Properties");
      mouse_btn = 0; fm_dialog = 0; }

    printf("== Extract here\n");
    {
        fm_dialog = 0; add("/ycfs", "Set.ZIP", 0, sizeof TINY_ZIP, D(13, 8), D(13, 8)); add("/ycfs", "new.zip", 0, 9, D(13, 9), D(13, 9));
        fake_seq++; fm_load();
        FmMenuItem mi[FMV_MENU_MAX]; int mn, has;
        #define HAS_EXTRACT() (mn = fm_menu_build(mi, 0, fm_selected), has = 0, ({ for (int q = 0; q < mn; q++) if (mi[q].id == FMX_EXTRACT) has = mi[q].enabled ? q : 0; }), has)
        expect(sel_name("Set.ZIP") && HAS_EXTRACT() == 1, "a .zip (any case) has Extract here right under Open");
        expect(sel_name("hello.py") && !HAS_EXTRACT(), "other files do not");
        FFILES[3].path = "/ycfs/Set.ZIP"; FFILES[3].data = TINY_ZIP; FFILES[3].len = sizeof TINY_ZIP;
        ft_tsc_per_ms = 1000000;                      /* skip calibration: this fake clock only moves when told */
        sel_name("Set.ZIP"); n_mkdir = 0; fm_do_action(FMX_EXTRACT);
        expect(ftj_active() && ft_job.kind == FTK_UNZIP && n_mkdir == 1 && !strcmp(last_mkdir, "/ycfs/Set"), "it starts an extraction into a folder named after the archive");
        expect(xfer_win >= 0 && wins[xfer_win].visible && !strcmp(wins[xfer_win].title, "Extracting"), "with the progress window");
        for (int i = 0; i < 50 && ftj_active(); i++) { tick(100); xfer_pump(); }
        expect(ft_job.state == FTJ_DONE && !strcmp(last_chunk_path, "/ycfs/Set/a.txt") && last_chunk_len == 3 && !wins[xfer_win].visible, "which writes the file and closes when done");
        FFILES[3].path = "/ycfs/new.zip"; fm_current = W;                 /* a folder "new" exists */
        sel_name("new.zip"); n_mkdir = 0; fm_do_action(FMX_EXTRACT);
        expect(!strcmp(last_mkdir, "/ycfs/new 2"), "a taken folder name gets a number");
        for (int i = 0; i < 50 && ftj_active(); i++) { tick(100); xfer_pump(); }
        FFILES[3].path = 0;
    }

    printf("== Image viewer\n");
    {
        u32 d0, d1;
        static const unsigned char SMALL_PNG[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,4,0,0,0,4,8,2,0,0,0,38,147,9,41,0,0,0,16,73,68,65,84,120,156,99,56,145,98,4,71,12,196,113,0,66,114,21,225,33,27,19,107,0,0,0,0,73,69,78,68,174,66,96,130};
        FFILES[3].path = "/ycfs/pic.png"; FFILES[3].data = SMALL_PNG; FFILES[3].len = sizeof SMALL_PNG;
        open_imgview("/ycfs/pic.png", "pic.png");
        expect(imgview.px && imgview.w == 4 && imgview.h == 4 && media_win >= 0 && wins[media_win].visible && !strcmp(wins[media_win].title, "pic.png"), "a picture opens in a window");
        d0 = imgview.px[0];
        for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = 0;
        draw_imgview_content(media_win);
        d1 = pxl(wins[media_win].x + wins[media_win].w / 2 - 2, wins[media_win].y + TITLEBAR_H + (wins[media_win].h - TITLEBAR_H) / 2 - 2);
        expect(d1 == d0 && d0 != IMG_BACKGROUND, "drawn centred");
        static const unsigned char ANIM_GIF[] = {71,73,70,56,57,97,4,0,4,0,129,0,0,255,0,0,0,255,0,0,0,255,255,255,255,33,255,11,78,69,84,83,67,65,80,69,50,46,48,3,1,7,0,0,33,249,4,4,20,0,0,0,44,0,0,0,0,4,0,4,0,0,2,10,4,8,16,32,64,128,0,1,2,5,0,33,249,4,9,5,0,3,0,44,1,0,1,0,2,0,2,0,0,2,3,204,184,20,0,33,249,4,12,0,0,0,0,44,0,0,0,0,2,0,1,0,0,2,2,148,10,0,33,249,4,4,5,0,0,0,44,3,0,3,0,2,0,2,0,129,9,8,7,9,8,7,9,8,7,9,8,7,2,3,4,8,20,0,59};
        FFILES[3].path = "/ycfs/move.GIF"; FFILES[3].data = ANIM_GIF; FFILES[3].len = sizeof ANIM_GIF; FFILES[3].pos = 0;
        open_media_player("/ycfs/move.GIF", "move.GIF");
        expect(media_ok && img_anim_running(&imganim) && imgview.px[5] == 0xFF0000 && fm_is_media_name("a.gif") && fm_is_media_name("a.webp"), "a GIF opens from the File Manager's path and is animating");
        wav_poll(); expect(imgview.px[5] == 0xFF0000, "not before its time");
        tick(25); wav_poll(); expect(imgview.px[5] == 0x00FF00, "the once-a-frame call advances it");
        wins[media_win].minimized = 1; tick(100); wav_poll(); expect(imgview.px[5] == 0x00FF00, "it waits while minimised");
        wins[media_win].minimized = 0; wins[media_win].visible = 0; wav_poll(); expect(!img_anim_running(&imganim), "closing the window ends it");
        wins[media_win].visible = 1;
        u32 *kept = imgview.px;
        FFILES[3].path = 0;
        open_imgview("/ycfs/bad.png", "bad.png");
        expect(imgview.px == kept && !strcmp(wins[media_win].title, "move.GIF"), "a bad file leaves the shown picture alone");
    }

    printf("== Sound player\n");
    {
        static unsigned char SONG[44 + 48000 * 4 * 3];          /* 3 s of 48 kHz stereo WAV */
        unsigned bytes = sizeof SONG - 44;
        memcpy(SONG, "RIFF\0\0\0\0WAVEfmt \x10\0\0\0\x01\0\x02\0\x80\xbb\0\0\0\xee\x02\0\x04\0\x10\0data", 40);
        memcpy(SONG + 40, &bytes, 4);
        for (unsigned i = 44; i < sizeof SONG; i += 4) { SONG[i + 1] = 1; SONG[i + 3] = 2; }
        FFILES[3].path = "/ycfs/Song.WAV"; FFILES[3].data = SONG; FFILES[3].len = sizeof SONG; FFILES[3].pos = 0;
        #define PRESS() do { Win *pw = &wins[media_win]; focused = media_win; mouse_x = pw->x + AP_BTN_X + 5; mouse_y = pw->y + pw->h - AP_BTN_UP + 5; mouse_btn = 1; wav_poll(); mouse_btn = 0; wav_poll(); } while (0)
        mouse_btn = 0; snd_written = snd_played = 0;
        open_media_player("/ycfs/Song.WAV", "Song.WAV");
        expect(media_ok && media_kind == 3 && wav_playing && wins[media_win].visible && fm_is_media_name("a.mp3") && fm_is_media_name("a.flac"), "a WAV opens the player and starts");
        expect(snd_written > 0 && snd_written <= 4096 + AP_PER_FRAME + AP_OUT, "the first frame decodes only a little");
        wav_poll(); wav_poll(); wav_poll();
        expect(snd_written == snd_room && snd_first[0] == 256 && snd_first[1] == 512, "the stream is filled with the file's samples");
        expect(ap.src->length_ms == 3000, "its length is known");
        for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = 0;
        snd_played = 96000; wav_poll(); draw_media_audio_content(media_win);
        {   Win *pw = &wins[media_win]; int by = pw->y + TITLEBAR_H + 62 + 3, bx = pw->x + 16, bw = pw->w - 32;
            expect(pxl(bx + bw / 4, by) == cfg_accent && pxl(bx + bw / 2, by) != cfg_accent, "the bar shows one second of three"); }
        PRESS(); expect(snd_paused == 1 && ap.paused, "Pause pauses");
        PRESS(); expect(snd_paused == 0 && !ap.paused, "Play carries on");
        focused = -1; mouse_btn = 1; wav_poll(); mouse_btn = 0; wav_poll(); expect(!ap.paused, "a click while another window is in front does nothing");
        for (int i = 0; i < 40 && wav_playing; i++) { snd_played = snd_written; wav_poll(); }
        expect(!wav_playing && snd_written == 3 * 96000, "every sample is delivered, then it is finished");
        unsigned stops = snd_stops; PRESS();
        expect(wav_playing && snd_stops > stops && snd_written > 0, "Replay starts from the beginning");
        wins[media_win].visible = 0; stops = snd_stops; wav_poll();
        expect(!ap.file && !wav_playing && snd_stops > stops, "closing the window stops the sound and frees it");
        wins[media_win].visible = 1;
        snd_dead = 1; FFILES[3].pos = 0; open_media_player("/ycfs/Song.WAV", "Song.WAV");
        expect(!media_ok && !ap.file && !wav_playing, "no sound card: it says so and keeps nothing");
        snd_dead = 0; FFILES[3].pos = 0; open_media_player("/ycfs/Song.WAV", "Song.WAV");
        int was_on = ap.file != 0; open_videoplayer("/ycfs/none.ymjp", "none.ymjp");
        expect(was_on && !ap.file && !wav_playing, "opening a video stops the music before the video's own sound starts");
        FFILES[3].path = 0;
    }

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
