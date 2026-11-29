/* Host test for user/src/libindex.h: the incremental walk, the library queries and the rescan rules, against a fake
 * disk that behaves like SYS_READDIR3 (pages with `skip`, folders that cannot be read). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "user/src/libindex.h"
static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)

/* ---------- a fake disk: a table of (folder path, entry) rows ---------- */
#define MAXROWS 20000
static struct { char dir[160]; FsEnt e; } ROW[MAXROWS]; static int NROW;
static char UNREADABLE[160]; static int calls, max_page_seen;
static void disk_clear(void) { NROW = 0; UNREADABLE[0] = 0; calls = 0; max_page_seen = 0; }
static void disk_add(const char* dir, const char* name, int is_dir, unsigned long long size, unsigned long long mt, unsigned long long ct) {
    snprintf(ROW[NROW].dir, sizeof ROW[NROW].dir, "%s", dir); memset(&ROW[NROW].e, 0, sizeof(FsEnt));
    strncpy(ROW[NROW].e.name, name, 31); ROW[NROW].e.size = size; ROW[NROW].e.mtime = mt; ROW[NROW].e.ctime = ct; ROW[NROW].e.is_dir = (unsigned char)is_dir; NROW++;
}
static int disk_list(const char* path, FsEnt* out, int max, int skip, void* ctx) {
    (void)ctx; calls++; if (max > max_page_seen) max_page_seen = max;
    if (UNREADABLE[0] && !strcmp(path, UNREADABLE)) return -1;
    int n = 0, seen = 0;
    for (int i = 0; i < NROW && n < max; i++) {
        if (strcmp(ROW[i].dir, path)) continue;
        if (seen++ < skip) continue;
        out[n++] = ROW[i].e;
    }
    return n;
}
static LibIndex LI;
static int find(const char* name) { for (int i = 0; i < LI.nfiles; i++) if (!strcmp(LI.files[i].name, name)) return i; return -1; }
static int walk(void) { disk_clear(); return 0; }
static void run_all(void) { li_start(&LI, 1, 0); li_run(&LI, disk_list, 0, 100000); }

int main(void) {
    setbuf(stdout, 0);
    printf("== the walk\n");
    walk();
    disk_add("/ycfs", "Pictures", 1, 0, 0, 0); disk_add("/ycfs", "Docs", 1, 0, 0, 0); disk_add("/ycfs", "readme.txt", 0, 120, 500, 400);
    disk_add("/ycfs", ".hidden", 1, 0, 0, 0); disk_add("/ycfs", "lost+found", 1, 0, 0, 0); disk_add("/ycfs", "song.MP3", 0, 3000000, 900, 800);
    disk_add("/ycfs", "noext", 0, 5, 50, 50); disk_add("/ycfs", ".bashrc", 0, 9, 60, 60);
    disk_add("/ycfs/Pictures", "a.png", 0, 1000, 100, 90); disk_add("/ycfs/Pictures", "b.JPG", 0, 2000, 300, 0); disk_add("/ycfs/Pictures", "2026", 1, 0, 0, 0);
    disk_add("/ycfs/Pictures/2026", "deep.webp", 0, 777, 700, 650); disk_add("/ycfs/Pictures/2026", "clip.mp4", 0, 40000000ULL, 800, 800);
    disk_add("/ycfs/Docs", "report 2026.pdf", 0, 55555, 600, 500); disk_add("/ycfs/Docs", "main.c", 0, 4000, 200, 200); disk_add("/ycfs/Docs", "data.json", 0, 300, 250, 250);
    disk_add("/ycfs/.hidden", "secret.png", 0, 1, 1, 1); disk_add("/ycfs/lost+found", "orphan.png", 0, 1, 1, 1);
    li_init(&LI); expect(LI.state == LI_IDLE, "a new index is idle");
    expect(li_step(&LI, disk_list, 0) == 0 && calls == 0, "stepping an index that was not started does nothing");
    li_start(&LI, 7, 1000); expect(LI.state == LI_SCANNING && LI.walks == 1 && LI.seen_seq == 7 && LI.last_start == 1000, "starting records the change counter and the time");
    int steps = li_run(&LI, disk_list, 0, 1000);
    expect(LI.state == LI_DONE && steps >= 3, "the walk finishes");
    expect(LI.nfiles == 11, "11 files found: every file in the visible folders (hidden and lost+found are not entered)");
    expect(find("secret.png") < 0 && find("orphan.png") < 0, "files inside .hidden and lost+found are not indexed");
    expect(LI.ndirs == 4, "4 folders known: root, Pictures, Docs, 2026");
    { char p[160]; int f = find("deep.webp"); li_file_path(&LI, f, p, sizeof p); expect(!strcmp(p, "/ycfs/Pictures/2026/deep.webp"), "a file two folders down reports its full path"); }
    { char p[160]; li_file_path(&LI, find("readme.txt"), p, sizeof p); expect(!strcmp(p, "/ycfs/readme.txt"), "a file in the root: /ycfs/readme.txt"); }
    { char p[160]; li_path(&LI, 0, p, sizeof p); expect(!strcmp(p, "/ycfs"), "the root folder is /ycfs"); }
    { int f = find("a.png"); expect(f >= 0 && LI.files[f].size == 1000 && LI.files[f].mtime == 100 && LI.files[f].ctime == 90, "size and both times are kept"); }
    expect(LI.failed_dirs == 0 && LI.lost_files == 0 && LI.lost_dirs == 0, "nothing failed and nothing was dropped");

    printf("== libraries\n");
    unsigned short q[200]; int n;
    n = li_query(&LI, LIB_PICTURES, "", q, 200); expect(n == 3, "Pictures: a.png, b.JPG, deep.webp (webp is a picture)");
    n = li_query(&LI, LIB_VIDEOS, "", q, 200); expect(n == 1 && !strcmp(LI.files[q[0]].name, "clip.mp4"), "Videos: only clip.mp4, found two folders down");
    n = li_query(&LI, LIB_MUSIC, "", q, 200); expect(n == 1 && !strcmp(LI.files[q[0]].name, "song.MP3"), "Music: song.MP3 (upper-case extension)");
    n = li_query(&LI, LIB_DOCUMENTS, "", q, 200); expect(n == 3, "Documents: readme.txt, report 2026.pdf, data.json (main.c is not a document)");
    n = li_query(&LI, LIB_CODE, "", q, 200); expect(n == 2, "Code: main.c and data.json (json is in two libraries)");
    n = li_query(&LI, LIB_ARCHIVES, "", q, 200); expect(n == 0, "Archives: none on this disk");
    n = li_query(&LI, LIB_RECENT, "", q, 200); expect(n == 11, "Recent holds every file, including noext and .bashrc");
    n = li_query(&LI, LIB_PICTURES, "", q, 2); expect(n == 3, "when the buffer is smaller, the TOTAL is still returned");
    n = li_query(&LI, LIB_PICTURES, "", q, 0); expect(n == 3, "a zero-size buffer stores nothing but still counts");
    n = li_query(&LI, 99, "", q, 200); expect(n == 0 && li_query(&LI, -1, "", q, 200) == 0, "an unknown library is empty");
    n = li_query(&LI, LIB_PICTURES, "png", q, 200); expect(n == 1 && !strcmp(LI.files[q[0]].name, "a.png"), "search inside a library: 'png' in Pictures");
    n = li_query(&LI, LIB_RECENT, "2026", q, 200); expect(n == 1, "search in Recent matches file NAMES only: '2026' finds report 2026.pdf, not files inside a folder called 2026");
    n = li_query(&LI, LIB_DOCUMENTS, "report 2026", q, 200); expect(n == 1, "two search terms in a library");
    n = li_query(&LI, LIB_RECENT, "*.png", q, 200); expect(n == 1, "wildcard search");
    n = li_query(&LI, LIB_RECENT, "   ", q, 200); expect(n == 11, "a blank search box does not filter");
    { n = li_query(&LI, LIB_RECENT, "", q, 200); FmSort s = { FMS_MODIFIED, 1, 0 }; unsigned short tmpo[200]; fm_sort(&LI, li_key, q, n, s, tmpo);
      expect(!strcmp(LI.files[q[0]].name, "song.MP3") && !strcmp(LI.files[q[1]].name, "clip.mp4"), "Recent sorted newest first: song.MP3 (900), then clip.mp4 (800)"); }

    printf("== paging and caps\n");
    for (int total = 0; total < 5; total++) {
        static const int sizes[] = { 63, 64, 65, 128, 200 }; int cnt = sizes[total];
        disk_clear(); for (int i = 0; i < cnt; i++) { char nm[32]; snprintf(nm, sizeof nm, "f%03d.png", i); disk_add("/ycfs", nm, 0, (unsigned)i, 1, 1); }
        run_all(); char msg[96]; snprintf(msg, sizeof msg, "a folder of %d files: every file is found exactly once", cnt);
        int dup = 0; for (int i = 0; i < LI.nfiles; i++) for (int j = i + 1; j < LI.nfiles; j++) if (!strcmp(LI.files[i].name, LI.files[j].name)) dup++;
        expect(LI.nfiles == cnt && dup == 0 && LI.state == LI_DONE, msg);
    }
    expect(max_page_seen == LI_PAGE, "the walker never asks for more than one page at a time");
    disk_clear(); for (int i = 0; i < LI_MAX_FILES + 100; i++) { char nm[32]; snprintf(nm, sizeof nm, "g%05d.txt", i); disk_add("/ycfs", nm, 0, 1, 1, 1); }
    run_all(); expect(LI.nfiles == LI_MAX_FILES && LI.lost_files == 100 && LI.state == LI_DONE, "more files than the index holds: the cap is respected and the 100 dropped ones are COUNTED");
    disk_clear(); for (int i = 0; i < LI_MAX_DIRS + 20; i++) { char nm[32]; snprintf(nm, sizeof nm, "d%04d", i); disk_add("/ycfs", nm, 1, 0, 0, 0); }
    run_all(); expect(LI.ndirs == LI_MAX_DIRS && LI.lost_dirs == 21, "more folders than the table holds: capped (root takes one slot) and the rest counted");
    disk_clear(); { char path[400] = "/ycfs"; char parent[400]; for (int d = 0; d < LI_DEPTH_MAX; d++) { snprintf(parent, sizeof parent, "%s", path); disk_add(parent, "n", 1, 0, 0, 0); strcat(path, "/n"); } disk_add(path, "bottom.png", 0, 1, 1, 1); }
    run_all(); { char p[400]; int f = find("bottom.png"); expect(f >= 0 && LI.lost_dirs == 0, "a file 32 folders deep (the limit) is indexed and nothing is lost");
        if (f >= 0) { li_file_path(&LI, f, p, sizeof p); expect(strlen(p) == 5 + 2 * LI_DEPTH_MAX + 11, "its full path is rebuilt correctly"); } }
    disk_clear(); { char path[400] = "/ycfs"; char parent[400]; for (int d = 0; d < LI_DEPTH_MAX + 8; d++) { snprintf(parent, sizeof parent, "%s", path); disk_add(parent, "n", 1, 0, 0, 0); strcat(path, "/n"); } disk_add(path, "toodeep.png", 0, 1, 1, 1); }
    run_all(); expect(find("toodeep.png") < 0 && LI.lost_dirs == 1 && LI.ndirs == LI_DEPTH_MAX + 1 && LI.state == LI_DONE, "folders deeper than the limit are not entered and are COUNTED (a wrong path is never built)");
    { char p[20]; li_path(&LI, LI.ndirs - 1, p, 20); expect(strlen(p) < 20, "a path longer than its buffer is cut, never overrun"); }

    printf("== a folder that cannot be read\n");
    disk_clear(); disk_add("/ycfs", "locked", 1, 0, 0, 0); disk_add("/ycfs", "open", 1, 0, 0, 0); disk_add("/ycfs", "top.png", 0, 1, 1, 1);
    disk_add("/ycfs/locked", "x.png", 0, 1, 1, 1); disk_add("/ycfs/open", "y.png", 0, 1, 1, 1); strcpy(UNREADABLE, "/ycfs/locked");
    run_all(); expect(LI.state == LI_DONE && LI.failed_dirs == 1 && find("y.png") >= 0 && find("top.png") >= 0 && find("x.png") < 0, "an unreadable folder is counted and skipped; everything else is still indexed");
    disk_clear(); disk_add("/ycfs", "empty", 1, 0, 0, 0); run_all(); expect(LI.state == LI_DONE && LI.nfiles == 0 && LI.ndirs == 2, "an empty folder and an empty disk are fine");
    disk_clear(); run_all(); expect(LI.state == LI_DONE && LI.nfiles == 0 && LI.ndirs == 1, "a disk with nothing on it");

    printf("== when to scan again\n");
    disk_clear(); disk_add("/ycfs", "a.png", 0, 1, 1, 1); li_init(&LI);
    li_poll(&LI, 5, 100, 0); expect(LI.state == LI_SCANNING && LI.walks == 1 && LI.seen_seq == 5, "the first poll starts the first walk");
    li_poll(&LI, 5, 101, 0); expect(LI.walks == 1, "polling again does not start another");
    li_run(&LI, disk_list, 0, 1000); expect(LI.state == LI_DONE && LI.nfiles == 1, "the first walk completes");
    li_poll(&LI, 5, 5000, 0); expect(LI.walks == 1 && !LI.dirty, "an unchanged counter never causes a rescan, however much time passes");
    disk_add("/ycfs", "b.png", 0, 1, 1, 1);
    li_poll(&LI, 6, 200, 0); expect(LI.dirty && LI.walks == 1, "a changed counter marks the index dirty but waits (changed 100 ticks after the start)");
    li_poll(&LI, 6, 399, 0); expect(LI.walks == 1, "still waiting at 299 ticks after the start");
    li_poll(&LI, 6, 400, 1); expect(LI.walks == 1 && LI.dirty, "at 300 ticks it still waits while a copy or delete is running (hold)");
    li_poll(&LI, 6, 400, 0); expect(LI.walks == 2 && LI.state == LI_SCANNING && !LI.dirty && LI.seen_seq == 6 && LI.last_start == 400, "at 300 ticks with nothing running it rescans");
    li_poll(&LI, 7, 9999, 0); expect(LI.walks == 2 && LI.dirty, "a change DURING a walk does not restart it (no half-built results thrown away)");
    li_run(&LI, disk_list, 0, 1000); expect(LI.nfiles == 2, "the second walk saw the new file");
    li_poll(&LI, 7, 9999, 0); expect(LI.walks == 3, "once the walk is done the pending change triggers the next one");
    li_run(&LI, disk_list, 0, 1000);
    expect(LI.walks == 3 && LI.nfiles == 2, "restarting does not duplicate files (the list is rebuilt, not appended)");
    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
