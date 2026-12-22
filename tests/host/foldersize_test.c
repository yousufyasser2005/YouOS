/* Host test for user/src/foldersize.h: the background folder-size walk, on a fake tree. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <kernel/fsent.h>

/* ---- a fake file system: a list of (folder, entry) rows, listed with skip/max like SYS_READDIR3 ---- */
typedef struct { char dir[240]; FsEnt e; } Row;
static Row ROW[20000]; static int NROW;
static long n_calls, fail_path_calls; static const char* fail_path;           /* fail_path: listing this folder fails */
static void add(const char* dir, const char* name, int is_dir, unsigned long long size) {
    Row* r = &ROW[NROW++]; memset(r, 0, sizeof *r);
    snprintf(r->dir, sizeof r->dir, "%s", dir); snprintf(r->e.name, sizeof r->e.name, "%s", name); r->e.is_dir = (unsigned char)is_dir; r->e.size = is_dir ? 0 : size;
}
static int is_folder(const char* path) {
    if (!strcmp(path, "/ycfs")) return 1;
    for (int i = 0; i < NROW; i++) { char full[300]; snprintf(full, sizeof full, "%s/%s", ROW[i].dir, ROW[i].e.name); if (!strcmp(full, path) && ROW[i].e.is_dir) return 1; }
    return 0;
}
static long sys_readdir3(const char* path, void* buf, long max, long skip) {
    n_calls++;
    if (fail_path && !strcmp(path, fail_path)) { fail_path_calls++; return -1; }
    if (!is_folder(path)) return -1;
    FsEnt* out = (FsEnt*)buf; long k = 0, seen = 0;
    for (int i = 0; i < NROW && k < max; i++) { if (strcmp(ROW[i].dir, path)) continue; if (seen++ < skip) continue; out[k++] = ROW[i].e; }
    return k;
}
#define FSZ_MAX_ENTRIES 150UL                       /* small, so the runaway guard can be tested with a fake folder */
#include "../../user/src/foldersize.h"

static int checks, failures;
static void expect(int ok, const char* m) { checks++; printf("  %s%s\n", ok ? "ok    " : "FAIL  ", m); if (!ok) failures++; }
static FolderSize Z;
static int walk(const char* path, unsigned long long seq) { fsz_start(&Z, path, seq, 10); n_calls = 0; while (fsz_run(&Z, 3, 20) == FSZ_RUN) ; return Z.state; }
static char det[80];

int main(void) {
    printf("== totals\n");
    add("/ycfs", "a", 1, 0); add("/ycfs", "top.txt", 0, 100);
    add("/ycfs/a", "f1", 0, 1000); add("/ycfs/a", "f2", 0, 2000); add("/ycfs/a", "sub", 1, 0); add("/ycfs/a", "empty", 1, 0);
    add("/ycfs/a/sub", "g", 0, 40);
    expect(walk("/ycfs/a", 5) == FSZ_DONE && Z.bytes == 3040 && Z.files == 3 && Z.dirs == 2 && Z.entries == 5 && !Z.truncated, "a folder with a subfolder and an empty one: 3040 bytes, 3 files, 2 folders");
    fsz_detail(&Z, det, sizeof det); expect(!strcmp(det, "3 files, 2 folders"), "detail line: \"3 files, 2 folders\"");
    expect(walk("/ycfs/a/empty", 5) == FSZ_DONE && Z.bytes == 0 && Z.files == 0 && Z.dirs == 0, "an empty folder: 0 of everything");
    fsz_detail(&Z, det, sizeof det); expect(!strcmp(det, "empty folder"), "detail line: \"empty folder\"");
    expect(walk("/ycfs/a/sub", 5) == FSZ_DONE && Z.files == 1 && Z.dirs == 0, "one file, no folder");
    fsz_detail(&Z, det, sizeof det); expect(!strcmp(det, "1 file, 0 folders"), "singular and plural: \"1 file, 0 folders\"");
    add("/ycfs/a/empty", "only", 1, 0); walk("/ycfs/a/empty", 5); fsz_detail(&Z, det, sizeof det); expect(!strcmp(det, "0 files, 1 folder"), "\"0 files, 1 folder\"");
    expect(walk("/ycfs", 5) == FSZ_DONE && Z.bytes == 3140 && Z.files == 4 && Z.dirs == 4, "the whole fake disk from its root");

    printf("== paging: a folder bigger than one listing page\n");
    NROW = 0; add("/ycfs", "big", 1, 0);
    unsigned long long want = 0;
    for (int i = 0; i < 100; i++) { char n[32]; snprintf(n, sizeof n, "file%03d", i); add("/ycfs/big", n, 0, 1000ULL + (unsigned)i); want += 1000ULL + (unsigned)i; }
    add("/ycfs/big", "zdir", 1, 0); add("/ycfs/big/zdir", "inner", 0, 7); want += 7;
    expect(walk("/ycfs/big", 1) == FSZ_DONE && Z.bytes == want && Z.files == 101 && Z.dirs == 1, "100 files + a subfolder (4 listing pages): every entry counted once");
    expect(Z.calls == 5 && n_calls == 5, "listing calls: 4 pages of the big folder + 1 page of the subfolder = 5 (a short page is the last: no empty end-of-folder call)");
    NROW = 0; add("/ycfs", "exact", 1, 0); for (int i = 0; i < 64; i++) { char n[32]; snprintf(n, sizeof n, "e%02d", i); add("/ycfs/exact", n, 0, 1); }
    walk("/ycfs/exact", 1); expect(Z.state == FSZ_DONE && Z.files == 64 && Z.calls == 3, "a folder of exactly 2 pages: 3 calls (the third, empty, proves it is over)");
    NROW = 0; add("/ycfs", "p31", 1, 0); for (int i = 0; i < 31; i++) { char n[32]; snprintf(n, sizeof n, "q%02d", i); add("/ycfs/p31", n, 0, 1); }
    walk("/ycfs/p31", 1); expect(Z.state == FSZ_DONE && Z.files == 31 && Z.calls == 1, "31 entries: ONE call (a page of 31 is short, so it is the last)");
    add("/ycfs/p31", "q31", 0, 1); walk("/ycfs/p31", 1); expect(Z.state == FSZ_DONE && Z.files == 32 && Z.calls == 2, "32 entries: two calls (a full page might not be the last)");
    NROW = 0; add("/ycfs", "empty", 1, 0); walk("/ycfs/empty", 1); expect(Z.state == FSZ_DONE && Z.calls == 1, "an empty folder: 1 call");
    NROW = 0; add("/ycfs", "big", 1, 0);
    for (int i = 0; i < 100; i++) { char n[32]; snprintf(n, sizeof n, "file%03d", i); add("/ycfs/big", n, 0, 1000ULL + (unsigned)i); }
    add("/ycfs/big", "zdir", 1, 0); add("/ycfs/big/zdir", "inner", 0, 7);
    printf("== the call budget keeps the desktop responsive\n");
    fsz_start(&Z, "/ycfs/big", 1, 10); fsz_run(&Z, 1, 11);
    expect(Z.state == FSZ_RUN && Z.calls == 1 && Z.entries == 32, "fsz_run with a budget of 1 makes exactly 1 listing call, looks at its 32 entries, and stops");
    fsz_run(&Z, 2, 12); expect(Z.calls == 3 && Z.state == FSZ_RUN, "then 2 more");
    unsigned long long mid = Z.bytes; fsz_run(&Z, 1000, 13); expect(Z.state == FSZ_DONE && Z.bytes == want && Z.bytes > mid && Z.done_tick == 13, "it finishes later with the same total; done_tick is when it finished");
    fsz_detail(&Z, det, sizeof det); expect(!strcmp(det, "101 files, 1 folder"), "\"101 files, 1 folder\"");
    fsz_start(&Z, "/ycfs/big", 1, 10); fsz_run(&Z, 2, 11); fsz_detail(&Z, det, sizeof det); expect(!strcmp(det, "64 items so far"), "while walking: \"64 items so far\" (2 pages)");
    expect(fsz_run(&Z, 0, 11) == FSZ_RUN && Z.calls == 2, "a budget of 0 makes no call");
    NROW = 0; add("/ycfs", "tiny", 1, 0); add("/ycfs/tiny", "s", 1, 0); add("/ycfs/tiny", "f", 0, 9); add("/ycfs/tiny/s", "g", 0, 1);
    fsz_start(&Z, "/ycfs/tiny", 1, 10); fsz_run(&Z, 2, 11);
    expect(Z.state == FSZ_DONE && Z.calls == 2 && Z.bytes == 10 && Z.done_tick == 11, "a small tree (2 folders = 2 calls) is finished by ONE fsz_run with a budget of 2: the calls-free steps after the last call are free");
    NROW = 0; add("/ycfs", "big", 1, 0);
    for (int i = 0; i < 100; i++) { char n[32]; snprintf(n, sizeof n, "file%03d", i); add("/ycfs/big", n, 0, 1000ULL + (unsigned)i); }
    add("/ycfs/big", "zdir", 1, 0); add("/ycfs/big/zdir", "inner", 0, 7);

    NROW = 0; add("/ycfs", "lots", 1, 0); for (int i = 0; i < 200; i++) { char n[32]; snprintf(n, sizeof n, "L%03d", i); add("/ycfs/lots", n, 0, 10); }
    walk("/ycfs/lots", 1); expect(Z.state == FSZ_DONE && Z.truncated && Z.files == 150 && Z.bytes == 1500 && Z.entries == 151, "the runaway guard (150 entries in this test) ends the walk as DONE + truncated, with what was counted");
    NROW = 0; add("/ycfs", "justfits", 1, 0); for (int i = 0; i < 150; i++) { char n[32]; snprintf(n, sizeof n, "J%03d", i); add("/ycfs/justfits", n, 0, 10); }
    walk("/ycfs/justfits", 1); expect(Z.state == FSZ_DONE && !Z.truncated && Z.files == 150, "exactly 150 entries are fine (the guard is for MORE than the limit)");
    printf("== big numbers\n");
    NROW = 0; add("/ycfs", "huge", 1, 0); add("/ycfs/huge", "a", 0, 4000000000ULL); add("/ycfs/huge", "b", 0, 4000000000ULL); add("/ycfs/huge", "c", 0, 3000000000ULL);
    walk("/ycfs/huge", 1); expect(Z.bytes == 11000000000ULL, "11 GB in three files: no 32-bit overflow");

    printf("== depth, limits, errors\n");
    NROW = 0; char p[240] = "/ycfs"; add("/ycfs", "d0", 1, 0); snprintf(p, sizeof p, "/ycfs/d0");
    for (int d = 1; d < 40; d++) { char nm[16]; snprintf(nm, sizeof nm, "d%d", d); add(p, nm, 1, 0); add(p, "f", 0, 1); char q[240]; snprintf(q, sizeof q, "%s/%s", p, nm); snprintf(p, sizeof p, "%s", q); }
    walk("/ycfs/d0", 1);
    expect(Z.state == FSZ_DONE && Z.truncated && Z.dirs == 24 && Z.files == 24, "a tree 40 levels deep is walked 24 levels down and marked truncated (lower bound)");
    fsz_detail(&Z, det, sizeof det); expect(!strcmp(det, "at least 24 files, 24 folders"), "detail line starts with \"at least\"");
    NROW = 0; add("/ycfs", "p", 1, 0); add("/ycfs/p", "ok", 0, 10); add("/ycfs/p", "locked", 1, 0); add("/ycfs/p/locked", "secret", 0, 99); add("/ycfs/p", "z", 0, 5);
    fail_path = "/ycfs/p/locked"; walk("/ycfs/p", 1); fail_path = 0;
    expect(Z.state == FSZ_DONE && Z.truncated && Z.bytes == 15 && Z.files == 2 && Z.dirs == 1, "an unreadable subfolder is skipped, the rest is counted, the result is a lower bound");
    expect(walk("/ycfs/nothing", 1) == FSZ_ERROR, "a folder that does not exist: error");
    fsz_detail(&Z, det, sizeof det); expect(!strcmp(det, "cannot read this folder"), "detail line: \"cannot read this folder\"");
    add("/ycfs", "plain.txt", 0, 5); expect(walk("/ycfs/plain.txt", 1) == FSZ_ERROR, "a plain file (the listing refuses it): error");
    fsz_start(&Z, "", 1, 1); expect(Z.state == FSZ_ERROR, "an empty path: error");
    expect(walk("/disk/x", 1) == FSZ_ERROR, "a path that is not on /ycfs: error");
    fsz_cancel(&Z); expect(Z.state == FSZ_IDLE && !fsz_matches(&Z, "/ycfs/p"), "cancel forgets the walk");
    fsz_detail(&Z, det, sizeof det); expect(det[0] == 0, "an idle walk has no detail text");

    printf("== when does a request start a walk?\n");
    NROW = 0; add("/ycfs", "q", 1, 0); add("/ycfs/q", "x", 0, 1); add("/ycfs", "r", 1, 0);
    fsz_start(&Z, "/ycfs/q", 7, 1000);
    expect(fsz_wants_restart(&Z, "/ycfs/r", 7, 1000) == 1, "another folder: yes");
    expect(fsz_wants_restart(&Z, "/ycfs/q", 99, 5000) == 0, "the same folder while it is still being walked: never");
    fsz_run(&Z, 100, 1200);
    expect(Z.state == FSZ_DONE && fsz_wants_restart(&Z, "/ycfs/q", 7, 9000) == 0, "finished, the disk has not changed: no");
    expect(fsz_wants_restart(&Z, "/ycfs/q", 8, 1250) == 0, "the disk changed but only 50 ticks after the result: not yet");
    expect(fsz_wants_restart(&Z, "/ycfs/q", 8, 1299) == 0 && fsz_wants_restart(&Z, "/ycfs/q", 8, 1300) == 1, "...from 100 ticks after the result: yes");
    expect(fsz_wants_restart(&Z, "/ycfs/q", 8, 100) == 0, "a clock that went backwards does not trigger a restart");
    fsz_cancel(&Z); expect(fsz_wants_restart(&Z, "/ycfs/q", 7, 1) == 1, "after cancel: yes");
    walk("/ycfs/nothing", 3); expect(fsz_wants_restart(&Z, "/ycfs/nothing", 3, 99999) == 0 && fsz_wants_restart(&Z, "/ycfs/nothing", 4, 99999) == 1, "an error result is retried only when the disk changed");
    expect(fsz_same("/a/b", "/a/b") && !fsz_same("/a/b", "/a/bc") && !fsz_same("/a/bc", "/a/b") && !fsz_same("/a", "/b"), "path comparison is exact");

    printf("== path building\n");
    char o[40];
    expect(fsz_join(o, sizeof o, "/ycfs/a", "b") == 0 && !strcmp(o, "/ycfs/a/b") && fsz_join(o, sizeof o, "/", "b") == 0 && !strcmp(o, "/b"), "join adds one slash");
    expect(fsz_join(o, 8, "/ycfs/a", "bcd") == -1 && fsz_join(o, 11, "/ycfs/a", "bcd") == -1 && fsz_join(o, 12, "/ycfs/a", "bcd") == 0, "join refuses what does not fit (cap counts the NUL)");
    expect(fsz_copy(o, "abc", 4) == 0 && fsz_copy(o, "abc", 3) == -1 && o[0] == 0, "copy refuses what does not fit");
    char num[24]; fsz_u64(num, 0); expect(!strcmp(num, "0"), "number 0"); fsz_u64(num, 18446744073709551615ULL); expect(!strcmp(num, "18446744073709551615"), "number 2^64-1");

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
