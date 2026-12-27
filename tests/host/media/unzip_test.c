/* Host test for the streaming inflate and the "Extract here" job: fs_tree.h and
 * apps/unzip_job.h unchanged, their system calls mapped to a host folder.
 * Usage: unzip_test <fixtures> <empty work folder> */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <kernel/unlinkv.h>

static int fds[64];
static long long free_blocks = 1000000, fail_write_after = -1;
static int sys_open(const char* p, int f) { (void)f; return open(p, O_RDONLY); }
static int sys_close(int fd) { return close(fd); }
static int64_t sys_fread(int fd, void* b, uint64_t l) { return read(fd, b, l); }
static int64_t sys_fseek(int64_t fd, int64_t off, int wh) { return lseek(fd, off, wh); }
static int64_t sys_fsize(int64_t fd) { struct stat s; return fstat(fd, &s) ? -1 : s.st_size; }
static int n_mkdir = 0;
static int sys_mkdir(const char* p) { n_mkdir++; return mkdir(p, 0700); }
static int sys_unlink(const char* p) { return remove(p); }
static long sys_unlink_many(const char* p, uint64_t l, uint64_t n) { (void)p; (void)l; (void)n; return -1; }
static int64_t sys_save_chunk(const char* p, const void* b, uint64_t l, uint64_t off) {
    if (fail_write_after >= 0 && l && fail_write_after-- == 0) return -1;
    int fd = open(p, O_WRONLY | O_CREAT, 0600); if (fd < 0) return -1;
    int64_t n = l ? pwrite(fd, b, l, off) : 0; close(fd); return n;
}
typedef struct { char name[32]; unsigned int size; unsigned char is_dir; } Dirent;
#define FT_DIRENT_DEFINED
static long sys_readdir2(const char* p, void* buf, long max) {
    DIR* d = opendir(p); if (!d) return -1;
    Dirent* out = buf; long n = 0; struct dirent* e;
    while (n < max && (e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(out[n].name, 32, "%s", e->d_name); out[n].is_dir = e->d_type == DT_DIR; out[n].size = 0; n++;
    }
    closedir(d); return n;
}
#include <kernel/fsstat.h>
static long sys_fsstat(void* o) {
    FsStat* s = o; memset(s, 0, sizeof *s);
    s->block_size = 4096; s->total_blocks = 2000000; s->free_blocks = free_blocks; s->data_start = 10; s->total_inodes = 100; s->free_inodes = 50;
    return 0;
}
static unsigned long long ms;
static uint64_t sys_ticks(void) { return ms++; }
#include "user/src/fs_tree.h"

static int fails = 0;
static void ck(int c, const char* m) { printf("  %s  %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }
static const char *fx, *wk;
static u8* load(const char* dir, const char* name, long* n) {
    char p[600]; snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE* f = fopen(p, "rb"); if (!f) return 0;
    fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f);
    u8* b = malloc(*n + 1); if (fread(b, 1, *n, f) != (size_t)*n) exit(1);
    b[*n] = 0; fclose(f); return b;
}

typedef struct { const u8* p; long n, at; int step; } src_t;
static int fill(void* c, u8* buf, u32 cap) {
    src_t* s = c; long n = s->n - s->at;
    if (n > s->step) n = s->step;
    if (n > (long)cap) n = cap;
    memcpy(buf, s->p + s->at, n); s->at += n; return (int)n;
}
/* inflate a stream in output pieces of the given size; -1 on error */
static long stream(const u8* in, long n, u8* out, long cap, u32 piece, int step) {
    static zinf_t z; src_t s = { in, n, 0, step };
    zinf_init(&z, fill, &s);
    long total = 0, got;
    u8* b = malloc(piece);
    while ((got = zinf_read(&z, b, piece)) > 0) {
        if (total + got > cap) { got = -1; break; }
        memcpy(out + total, b, got); total += got;
    }
    free(b);
    return got < 0 ? -1 : total;
}

static char path[700];
static const char* in_work(const char* name) { snprintf(path, sizeof path, "%s/%s", wk, name); return path; }
/* run an extraction; returns the final state, error text in ft_job.err */
static int extract(const char* zip, const char* out) {
    char a[700], b[700];
    snprintf(a, sizeof a, "%s/%s", fx, zip); snprintf(b, sizeof b, "%s/%s", wk, out);
    ft_job_clear();
    if (ft_job_start_unzip(a, b) != 0) return FTJ_ERROR;
    while (ftj_active()) ft_job_step_n(1000, 3);
    return ft_job.state;
}
static int gone(const char* name) { struct stat s; return stat(in_work(name), &s) != 0; }
static int open_fds(void) { int n = 0; for (int i = 3; i < 200; i++) if (fcntl(i, F_GETFD) != -1) n++; return n; }

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    fx = argv[1]; wk = argv[2]; (void)fds;
    int fd0 = open_fds();

    static u8 out[1 << 20];
    int ok = 1;
    static const u32 pieces[4] = { 1, 7, 4096, 65536 };
    for (int i = 0; i < 6 && ok; i++) for (int t = 0; t < 3; t++) {
        char name[32]; long pn, cn;
        snprintf(name, sizeof name, "plain%d", i); u8* p = load(fx, name, &pn);
        snprintf(name, sizeof name, "raw%d%c", i, "abc"[t]); u8* c = load(fx, name, &cn);
        for (int k = 0; k < 4; k++) {
            long got = stream(c, cn, out, sizeof out, pieces[k], k == 1 ? 1 : 4096);
            if (got != pn || memcmp(out, p, pn)) { printf("        %s piece %u: %ld of %ld\n", name, pieces[k], got, pn); ok = 0; }
        }
        free(p); free(c);
    }
    ck(ok, "streaming inflate matches zlib: stored, fixed and dynamic blocks, any piece size");
    {
        long cn; u8* c = load(fx, "raw3a", &cn);
        int bad = 1;
        for (long cut = 0; cut < cn; cut += cut < 100 ? 1 : 997) if (stream(c, cut, out, sizeof out, 4096, 4096) != -1) bad = 0;
        ck(bad, "a cut-off stream is an error");
        u32 seed = 1; u8* t = malloc(cn);
        for (int i = 0; i < 1500; i++) {
            memcpy(t, c, cn);
            for (int k = 0; k < 3; k++) { seed = seed * 1103515245u + 12345u; t[(seed >> 4) % (i & 1 ? 200 : cn)] ^= (u8)(seed >> 24); }
            stream(t, cn, out, sizeof out, 4096, 4096);
        }
        ck(1, "damaged streams stay in bounds");
        free(t); free(c);
    }

    {
        /* a fixed-code block that opens with a copy, and a stored block with a wrong length check */
        static const u8 early[] = { 0x03, 0x02, 0x00 }, nlen[] = { 0x01, 0x01, 0x00, 0x00, 0x00, 'A' };
        ck(stream(early, sizeof early, out, sizeof out, 4096, 4096) == -1 &&
           stream(nlen, sizeof nlen, out, sizeof out, 4096, 4096) == -1,
           "a copy before the start and a wrong stored length are errors");
    }

    ck(extract("good.zip", "out") == FTJ_DONE, "extraction finishes");
    ok = 1;
    for (int i = 0; i < 7; i++) {
        char name[32]; long n, dn, gn = 0;
        snprintf(name, sizeof name, "name%d", i); char* member = (char*)load(fx, name, &n);
        snprintf(name, sizeof name, "data%d", i); u8* want = load(fx, name, &dn);
        char full[600]; snprintf(full, sizeof full, "%s/out/%s", wk, member);
        struct stat s;
        if (member[n - 1] == '/') { if (stat(full, &s) || !S_ISDIR(s.st_mode)) ok = 0; }
        else {
            u8* got = load("/", full + 1, &gn);
            if (!got || gn != dn || memcmp(got, want, dn)) { printf("        %s differs\n", member); ok = 0; }
            free(got);
        }
        free(member); free(want);
    }
    ck(ok, "every file and folder arrives byte for byte");
    ck(ft_job.done_files == ft_job.total_files && ft_job.total_files == 6 && ft_job.done_bytes == ft_job.total_bytes &&
       ft_job_percent() == 100, "progress counts add up");
    ck(extract("good.zip", "out") == FTJ_ERROR && !strcmp(ft_job.err, "that folder already exists") && !gone("out/readme.txt"), "an existing folder is refused and left alone");

    static const struct { const char* zip; const char* err; const char* what; } bad[] = {
        { "unsafe.zip", "unsafe file name in the archive", "a path leaving the folder" },
        { "longname.zip", "a name in it is over 31 characters", "a name too long to list" },
        { "locked.zip", "password-protected ZIP", "a password-protected member" },
        { "notzip.zip", "not a ZIP archive", "a file that is not a ZIP" },
        { "twice.zip", "same name twice in the archive", "the same name twice" },
        { "badcrc.zip", "a file inside is damaged", "a wrong checksum" },
        { "bomb.zip", "the archive is damaged", "data longer than the directory says" },
    };
    for (int i = 0; i < 7; i++) {
        char msg[120]; snprintf(msg, sizeof msg, "%s: refused or undone, nothing left behind", bad[i].what);
        n_mkdir = 0;
        int st = extract(bad[i].zip, "bad");
        /* the first four are known from the directory: nothing may even be created */
        ck(st == FTJ_ERROR && !strcmp(ft_job.err, bad[i].err) && strlen(ft_job.err) < 36 && gone("bad") &&
           (i >= 4 || !n_mkdir), msg);
        if (st != FTJ_ERROR || strcmp(ft_job.err, bad[i].err)) printf("        state %d: %s\n", st, ft_job.err);
    }
    ck(gone("out.txt"), "nothing was written outside the folder");

    free_blocks = 3;
    ck(extract("good.zip", "full") == FTJ_ERROR && !strcmp(ft_job.err, "not enough free space") && gone("full"),
       "lack of space is reported before anything is created");
    free_blocks = 1000000;
    fail_write_after = 4;       /* the second buffer of big.bin */
    ck(extract("good.zip", "wf") == FTJ_ERROR && !strcmp(ft_job.err, "write failed (disk full?)") && gone("wf"),
       "a failed write removes the folder");
    fail_write_after = -1;
    {
        char a[700], b[700]; snprintf(a, sizeof a, "%s/good.zip", fx); snprintf(b, sizeof b, "%s/stop", wk);
        ft_job_clear();
        int started = ft_job_start_unzip(a, b) == 0;
        for (int i = 0; i < 7 && ftj_active(); i++) ft_job_step_n(1000, 1);
        int mid = ftj_active() && !gone("stop");
        ft_job_cancel();
        ck(started && mid && ft_job.state == FTJ_CANCELLED && gone("stop"), "Cancel removes what was written");
    }
    ck(open_fds() == fd0, "no file is left open");
    printf(fails ? "unzip_test: %d FAILED\n" : "unzip_test: all passed\n", fails);
    return fails != 0;
}
