/* Atomic operations: the REAL kernel/fs/ycfs.c on a disk image, with the power cut before any disk write, and with the
 * writes that were not flushed yet lost at random (as a drive's cache may).
 * usage: atomic_test IMG setup | snap | OP      env: CUT=N (die before the Nth write), SEED=S (which unflushed writes survive)
 *        OP prints "writes N" when it finishes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <kernel/ycfs.h>
#include <kernel/rtc.h>

static int fd; static long n_w = 0, cut = -1, fail_at = -1; static int fail_on = 0; static int counting = 0;
static struct { off_t off; size_t len; unsigned char *old, *new_; } pend[4096]; static int npend = 0;
static void forget(void) { for (int i = 0; i < npend; i++) { free(pend[i].old); free(pend[i].new_); } npend = 0; }
static void die(void) {
    for (int i = npend - 1; i >= 0; i--) if (pwrite(fd, pend[i].old, pend[i].len, pend[i].off) < 0) _exit(3);
    srand((unsigned)atol(getenv("SEED") ? getenv("SEED") : "0"));
    int keep = getenv("SEED") ? atoi(getenv("SEED")) % 3 : 0;          /* 0: lose all, 1: keep all, 2: random */
    for (int i = 0; i < npend; i++) if (keep == 1 || (keep == 2 && (rand() & 1))) if (pwrite(fd, pend[i].new_, pend[i].len, pend[i].off) < 0) _exit(3);
    _exit(7);
}
static int put(uint64_t lba, uint8_t c, const void* b, int durable) {
    if (counting) { if (cut >= 0 && n_w == cut) die(); long k = n_w++; if (k == fail_at || (fail_on && fail_at >= 0 && k > fail_at)) return -1; }    /* FAIL=N: the Nth write errors */
    off_t off = (off_t)lba * 512; size_t len = c * 512u;
    if (durable) forget();                          /* an ordinary write flushes what was pending first, then itself */
    else {
        if (npend >= 4096) { fprintf(stderr, "pending table full\n"); exit(3); }
        pend[npend].off = off; pend[npend].len = len; pend[npend].old = malloc(len); pend[npend].new_ = malloc(len);
        if (pread(fd, pend[npend].old, len, off) != (ssize_t)len) return -1;
        memcpy(pend[npend].new_, b, len); npend++;
    }
    return pwrite(fd, b, len, off) == (ssize_t)len ? 0 : -1;
}
int ata_read_sectors(uint64_t lba, uint8_t c, void* b) { return pread(fd, b, c * 512u, (off_t)lba * 512) == c * 512 ? 0 : -1; }
int ata_write_sectors(uint64_t lba, uint8_t c, const void* b) { return put(lba, c, b, 1); }
int ata_write_sectors_nf(uint64_t lba, uint8_t c, const void* b) { return put(lba, c, b, 0); }
int ata_flush_now(void) { forget(); return 0; }
void storage_lock(void) {} void storage_unlock(void) {}
static uint32_t uid = 0;
int session_lookup(uint32_t* u, uint32_t* g) { *u = uid; *g = uid; return 0; }
int session_is_elevated(void) { return 0; }
int rtc_read(rtc_time_t* t) { (void)t; return -1; }
void vga_puts_color(const char* s, int a, int b) { (void)a; (void)b; fputs(s, stdout); }

static unsigned char data[6 * 1024 * 1024];
static void make(const char* path, uint32_t size) {
    for (uint32_t i = 0; i < size; i++) data[i] = (unsigned char)(i * 7 + size);
    if (ycfs_savefile(path, data, size) != (int64_t)size) { printf("setup failed: %s\n", path); exit(2); }
}
static void walk(const char* dir) {
    ycfs_entry_t* e = malloc(sizeof *e * 200); int n = ycfs_list_dir(dir, e, 200);
    for (int i = 0; i < n; i++) {
        char p[256]; snprintf(p, sizeof p, "%s/%s", dir, e[i].name);
        uint32_t u = 0, g = 0; uint16_t perm = 0; ycfs_get_owner(p, &u, &g, &perm);
        uint64_t h = 1469598103934665603ull;
        if (!e[i].is_dir) { int64_t got = ycfs_read_file(p, data, sizeof data); for (int64_t k = 0; k < got; k++) h = (h ^ data[k]) * 1099511628211ull; }
        printf("%s %c %u %o %u:%u %llx\n", p, e[i].is_dir ? 'd' : 'f', e[i].size, perm, u, g, (unsigned long long)(e[i].is_dir ? 0 : h));
        if (e[i].is_dir) walk(p);
    }
    free(e);
}

int main(int argc, char** argv) {
    fd = open(argv[1], O_RDWR); if (fd < 0 || argc < 3) return 2;
    const char* op = argv[2];
    static unsigned char bc_mem[64 * 4096];
    ycfs_cache_enable(bc_mem, 64);                  /* small, so that entries are evicted too */
    if (ycfs_init() != 0) { printf("mount failed\n"); return 2; }
    if (!strcmp(op, "snap")) {
        walk("/ycfs");
        FsStat s; ycfs_get_stats(&s);
        printf("free blocks %llu inodes %llu\n", s.free_blocks, s.free_inodes);
        const char* note = ycfs_recovery_note(); printf("NOTE %s\n", note ? note : "-");
        ycfs_shutdown_prepare(); return 0;
    }
    if (!strcmp(op, "scratch")) {
        uint64_t l = ycfs_dma_scratch_lba();
        printf("scratch %llu\n", (unsigned long long)l); ycfs_shutdown_prepare(); return 0;
    }
    if (!strcmp(op, "selftest")) { int r = ycfs_journal_self_test(); printf("selftest %d\n", r); ycfs_shutdown_prepare(); return r != 0; }
    if (!strcmp(op, "inplace")) {                    /* a full disk: saving over a file still works */
        uint32_t fino, ino, t; uint64_t sz, at = 0; FsStat s;
        memset(data, 3, sizeof data);
        ycfs_create(ycfs_root_inode(), "filler", YCFS_TYPE_FILE, &fino);
        for (uint32_t n = 1 << 20; n >= 4096; ) { if (ycfs_write(fino, at, n, data) == n) at += n; else n /= 2; }
        ycfs_get_stats(&s); unsigned long long left = s.free_blocks;
        memset(data, 4, sizeof data);
        int64_t w = ycfs_savefile("/ycfs/a/big", data, 5 * 1024 * 1024);
        ycfs_lookup(ycfs_root_inode(), "a", &ino, &t, &sz);
        memset(data, 0, sizeof data);
        int64_t g = ycfs_read_file("/ycfs/a/big", data, sizeof data);
        int ok = left < 16 && w == 5 * 1024 * 1024 && g == w && data[0] == 4 && data[w - 1] == 4;
        /* a save that needs more room than there is changes nothing */
        memset(data, 5, sizeof data);
        ok = ok && ycfs_savefile("/ycfs/a/small", data, 1 << 20) == -1 && ycfs_read_file("/ycfs/a/small", data, sizeof data) == 100;
        printf("inplace: free %llu, %d\n", left, ok);
        ycfs_shutdown_prepare(); return ok ? 0 : 1;
    }
    if (!strcmp(op, "fill")) {                       /* leave no free block, then ask for one inside a create */
        FsStat s; uint32_t dir, t; uint64_t sz, at = 0; static uint32_t fino, ino;
        ycfs_mkdir("/ycfs/full"); char p[64];
        for (int i = 0; i < 64; i++) { snprintf(p, sizeof p, "/ycfs/full/f%d", i); make(p, 0); }
        ycfs_create(ycfs_root_inode(), "filler", YCFS_TYPE_FILE, &fino);
        memset(data, 1, sizeof data);
        for (;;) { ycfs_get_stats(&s); if (!s.free_blocks) break;
            uint32_t n = s.free_blocks > 64 ? 64 * 4096 : 4096; if (ycfs_write(fino, at, n, data) != n) { if (n == 4096) break; continue; } at += n; }
        ycfs_get_stats(&s); unsigned long long b = s.free_blocks, i0 = s.free_inodes;
        ycfs_lookup(ycfs_root_inode(), "full", &dir, &t, &sz);
        int r = ycfs_create(dir, "no_room", YCFS_TYPE_FILE, &ino);
        ycfs_get_stats(&s);
        printf("fill: create %d, free blocks %llu->%llu, inodes %llu->%llu\n", r, b, (unsigned long long)s.free_blocks, i0, (unsigned long long)s.free_inodes);
        int ok = r != 0 && b == s.free_blocks && i0 == s.free_inodes && ycfs_chmod("/ycfs/filler", 0600) == 0;
        ycfs_shutdown_prepare(); return ok ? 0 : 1;
    }
    if (!strcmp(op, "setup")) {
        char p[64];
        ycfs_mkdir("/ycfs/a"); ycfs_mkdir("/ycfs/b"); ycfs_mkdir("/ycfs/empty"); ycfs_mkdir("/ycfs/full"); ycfs_mkdir("/ycfs/many");
        make("/ycfs/sys.log", 0); ycfs_save_system("sys.log", "old log\n", 8);
        make("/ycfs/a/small", 100); make("/ycfs/a/big", 5 * 1024 * 1024); make("/ycfs/b/other", 70000);
        for (int i = 0; i < 63; i++) { snprintf(p, sizeof p, "/ycfs/full/f%d", i); make(p, 0); }     /* one dirent short of a block */
        ycfs_mkdir("/ycfs/full/last");                                                                /* 64: the next one needs a new block */
        for (int i = 0; i < 32; i++) { snprintf(p, sizeof p, "/ycfs/many/m%d", i); make(p, i % 5 ? 3000 : 60000); }
        ycfs_shutdown_prepare(); return 0;
    }
    fail_on = getenv("STAYS") != 0; cut = getenv("CUT") ? atol(getenv("CUT")) : -1; fail_at = getenv("FAIL") ? atol(getenv("FAIL")) : -1; counting = 1;
    int r = -99;
    if (!strcmp(op, "create")) { uint32_t dir = ycfs_root_inode(), ino; r = ycfs_create(dir, "new", YCFS_TYPE_FILE, &ino); }
    else if (!strcmp(op, "create_grow")) { uint32_t ino, fino, t; uint64_t s; ycfs_lookup(ycfs_root_inode(), "full", &fino, &t, &s); r = ycfs_create(fino, "one_more", YCFS_TYPE_FILE, &ino); }
    else if (!strcmp(op, "mkdir")) r = ycfs_mkdir("/ycfs/a/newdir");
    else if (!strcmp(op, "rename")) r = ycfs_rename("/ycfs/a/small", "/ycfs/a/renamed");
    else if (!strcmp(op, "move")) r = ycfs_rename("/ycfs/a/big", "/ycfs/full/moved");
    else if (!strcmp(op, "movedir")) r = ycfs_rename("/ycfs/b", "/ycfs/a/b2");
    else if (!strcmp(op, "unlink")) r = ycfs_unlink("/ycfs/a/big");
    else if (!strcmp(op, "rmdir")) r = ycfs_unlink("/ycfs/empty");
    else if (!strcmp(op, "chmod")) r = ycfs_chmod("/ycfs/a/small", 0600);
    else if (!strcmp(op, "chown")) r = ycfs_chown("/ycfs/a/small", 1000, 1000);
    else if (!strcmp(op, "after")) r = ycfs_mkdir("/ycfs/afterwards");
    else if (!strcmp(op, "unlink_many")) {
        static char names[32][40]; const char* list[32];
        for (int i = 0; i < 32; i++) { snprintf(names[i], 40, "/ycfs/many/m%d", i); list[i] = names[i]; }
        r = ycfs_unlink_many(list, 32) == 32 ? 0 : -1;
    }
    else if (!strncmp(op, "w_", 2)) {                      /* file contents: stages 2 and 3 */
        for (uint32_t i = 0; i < sizeof data; i++) data[i] = (unsigned char)(i * 11 + 5);
        uint32_t ino, t; uint64_t sz, dir = 0; (void)dir;
        uint32_t a; ycfs_lookup(ycfs_root_inode(), "a", &a, &t, &sz);
        if (!strcmp(op, "w_new")) r = ycfs_savefile("/ycfs/a/fresh", data, 300000) == 300000 ? 0 : -1;
        else if (!strcmp(op, "w_longer")) r = ycfs_savefile("/ycfs/a/small", data, 90000) == 90000 ? 0 : -1;
        else if (!strcmp(op, "w_shorter")) r = ycfs_savefile("/ycfs/a/big", data, 1000) == 1000 ? 0 : -1;
        else if (!strcmp(op, "w_same")) r = ycfs_savefile("/ycfs/a/big", data, 5 * 1024 * 1024) == 5 * 1024 * 1024 ? 0 : -1;
        else if (!strcmp(op, "w_empty")) r = ycfs_savefile("/ycfs/b/other", data, 0) == 0 ? 0 : -1;
        else if (!strcmp(op, "w_middle")) { ycfs_lookup(a, "big", &ino, &t, &sz); r = ycfs_write(ino, 4100000 - 5000, 200001, data) == 200001 ? 0 : -1; }
        else if (!strcmp(op, "w_append")) r = ycfs_write_chunk("/ycfs/b/other", 70000, data, 100000) == 100000 ? 0 : -1;
        else if (!strcmp(op, "w_copyover")) r = ycfs_write_chunk("/ycfs/a/big", 0, data, 1 << 20) == 1 << 20 ? 0 : -1;
        else if (!strcmp(op, "w_system")) r = ycfs_save_system("sys.log", data, 8192) == 8192 ? 0 : -1;
    }
    printf("result %d writes %ld\n", r, n_w); fflush(stdout);
    if (getenv("THEN")) { fail_at = -1;                                    /* the disk works again */ printf("then %d\n", ycfs_mkdir("/ycfs/afterwards")); }   /* the same mount carries on */
    counting = 0; ycfs_shutdown_prepare();
    return r ? 1 : 0;
}
