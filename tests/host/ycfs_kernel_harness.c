/* Host harness: runs the REAL kernel/fs/ycfs.c against a disk image. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <kernel/ycfs.h>
#include <kernel/rtc.h>
#include <kernel/fstime.h>

#define UNLINK_TEST_MAX 32
#include <kernel/fsent.h>
static long sys_readdir3(const char* path, void* buf, long max, long skip) { return ycfs_list_dir3(path, (ycfs_entry3_t*)buf, (int)max, (int)skip); }
#include "../../user/src/foldersize.h"                      /* the File Manager's background folder-size walk, run on the real file system */
static int fd; static uint64_t max_lba = 0; static long n_r = 0, n_w = 0;
static long crash_left = -1;        /* >= 0: simulate a power cut -- the process ends just before the Nth disk write after arming */
int ata_read_sectors(uint64_t lba, uint8_t count, void* buf) {
    if (lba + count > max_lba) max_lba = lba + count;
    n_r++; return pread(fd, buf, (size_t)count * 512, (off_t)(lba * 512)) == (ssize_t)count * 512 ? 0 : -1;
}
static int probe_on = 0, probe_n = 0; static unsigned long long probe_free[8192];   /* fsstat test: free blocks as a reader would see them DURING a write */
int ata_write_sectors(uint64_t lba, uint8_t count, const void* buf) {
    if (probe_on && probe_n < 8192) { FsStat pr; ycfs_get_stats(&pr); probe_free[probe_n++] = pr.free_blocks; }
    if (crash_left == 0) _exit(0);
    if (crash_left > 0) crash_left--;
    if (lba + count > max_lba) max_lba = lba + count;
    n_w++; return pwrite(fd, buf, (size_t)count * 512, (off_t)(lba * 512)) == (ssize_t)count * 512 ? 0 : -1;
}
static long n_nf = 0, n_flush = 0; static int flush_pending = 0;
static long n_lock = 0, n_unlock = 0;
void storage_lock(void) { n_lock++; }
void storage_unlock(void) { n_unlock++; }

int ata_write_sectors_nf(uint64_t lba, uint8_t count, const void* buf) { n_nf++; flush_pending = 1; return ata_write_sectors(lba, count, buf); }
int ata_flush_now(void) { if (flush_pending) { n_flush++; flush_pending = 0; } return 0; }
int session_lookup(uint32_t* u, uint32_t* g) { *u = 0; *g = 0; return 0; }
int session_is_elevated(void) { return 1; }
/* A clock the tests can set: the real kernel reads the CMOS chip, here fake_ok = 0 means "unreadable". */
static int fake_ok = 0; static rtc_time_t fake_t;
int rtc_read(rtc_time_t* out) { if (!fake_ok) return -1; *out = fake_t; return 0; }
static void set_clock(int y, int mo, int d, int h, int mi, int s) {
    fake_ok = 1; fake_t.year = (uint16_t)y; fake_t.month = (uint8_t)mo; fake_t.day = (uint8_t)d;
    fake_t.hour = (uint8_t)h; fake_t.minute = (uint8_t)mi; fake_t.second = (uint8_t)s;
}
void vga_puts_color(const char* s, int a, int b) { (void)a; (void)b; fputs(s, stderr); }

static uint32_t root_ino(void) { return ycfs_root_inode(); }
static int find(const char* name, uint32_t* ino, uint64_t* size) {
    uint32_t t; return ycfs_lookup(root_ino(), name, ino, &t, size);
}
static int die(const char* m) {
    fprintf(stderr, "HARNESS FAIL: %s\n", m);
    if (!getenv("HARNESS_DIRTY_EXIT")) ycfs_shutdown_prepare();       /* an error is not a power cut: the process still shuts down properly */
    return 1;
}

/* NOCACHE=1 runs without the block cache, for comparing */
static unsigned char bc_mem[512 * 4096];
int main(int argc, char** argv) {
    if (!getenv("NOCACHE")) ycfs_cache_enable(bc_mem, 512);
    fd = open(argv[1], O_RDWR); if (fd < 0) { perror("open"); return 1; }
    if (ycfs_init() != 0) return die("ycfs_init failed");
    const char* cmd = argv[2];
    if (!strcmp(cmd, "read")) {                 /* read NAME OUTFILE  (chunked, via ycfs_read) */
        uint32_t ino; uint64_t size;
        if (find(argv[3], &ino, &size)) return die("lookup failed");
        FILE* o = fopen(argv[4], "wb"); static uint8_t buf[1 << 20]; uint64_t off = 0;
        while (off < size) {
            uint32_t want = size - off > sizeof buf ? sizeof buf : (uint32_t)(size - off);
            int64_t n = ycfs_read(ino, off, want, buf);
            if (n != want) { fprintf(stderr, "short read at %llu: %lld of %u\n", (unsigned long long)off, (long long)n, want); return 1; }
            fwrite(buf, 1, n, o); off += n;
        }
        fclose(o); printf("read %s: %llu bytes\n", argv[3], (unsigned long long)size);
    } else if (!strcmp(cmd, "pread")) {         /* pread NAME OFFSET LEN OUTFILE (arbitrary offset) */
        uint32_t ino; uint64_t size;
        if (find(argv[3], &ino, &size)) return die("lookup failed");
        uint64_t off = strtoull(argv[4], 0, 0); uint32_t len = (uint32_t)strtoul(argv[5], 0, 0);
        uint8_t* b = malloc(len); int64_t n = ycfs_read(ino, off, len, b);
        FILE* o = fopen(argv[6], "wb"); fwrite(b, 1, n > 0 ? n : 0, o); fclose(o); printf("pread %lld\n", (long long)n);
    } else if (!strcmp(cmd, "write")) {         /* write NAME SRCFILE  (create + chunked ycfs_write) */
        FILE* s = fopen(argv[4], "rb"); if (!s) return die("src");
        uint32_t ino;
        if (ycfs_create(root_ino(), argv[3], YCFS_TYPE_FILE, &ino) != 0) return die("create failed");
        static uint8_t buf[1 << 20]; uint64_t off = 0; size_t n;
        { const char* ce = getenv("CRASH_AFTER_WRITES"); if (ce) crash_left = atol(ce); }   /* the power goes out during the data, after the file exists */
        while ((n = fread(buf, 1, sizeof buf, s)) > 0) {
            int64_t w = ycfs_write(ino, off, (uint32_t)n, buf);
            if (w != (int64_t)n) { fprintf(stderr, "short write at %llu: %lld of %zu\n", (unsigned long long)off, (long long)w, n); return 1; }
            off += n;
        }
        printf("wrote %s: %llu bytes\n", argv[3], (unsigned long long)off);
    } else if (!strcmp(cmd, "readcount")) {     /* readcount NAME: read the whole file in 1MB pieces, report disk read commands used */
        uint32_t ino; uint64_t size;
        if (find(argv[3], &ino, &size)) return die("lookup failed");
        static uint8_t buf[1 << 20]; uint64_t off = 0; long r0 = n_r;
        while (off < size) {
            uint32_t want = size - off > sizeof buf ? sizeof buf : (uint32_t)(size - off);
            int64_t n = ycfs_read(ino, off, want, buf);
            if (n != want) return die("short read");
            off += n;
        }
        printf("readcount %s: %llu bytes in %ld read commands\n", argv[3], (unsigned long long)size, n_r - r0);
    } else if (!strcmp(cmd, "frag")) {          /* two files written alternately, block by block, so their blocks interleave on disk */
        uint32_t ia, ib;
        if (ycfs_create(root_ino(), "frag_a", YCFS_TYPE_FILE, &ia) != 0 || ycfs_create(root_ino(), "frag_b", YCFS_TYPE_FILE, &ib) != 0) return die("create");
        static uint8_t blk[4096], big[200 * 4096];
        for (int i = 0; i < 200; i++) {
            memset(blk, (uint8_t)(i * 3 + 1), sizeof blk); if (ycfs_write(ia, (uint64_t)i * 4096, 4096, blk) != 4096) return die("write a");
            memset(blk, (uint8_t)(i * 5 + 2), sizeof blk); if (ycfs_write(ib, (uint64_t)i * 4096, 4096, blk) != 4096) return die("write b");
        }
        long r0 = n_r; int ok = 1;
        for (int f = 0; f < 2; f++) {
            memset(big, 0, sizeof big);
            int64_t n = ycfs_read(f ? ib : ia, 0, sizeof big, big);
            if (n != (int64_t)sizeof big) ok = 0;
            for (int i = 0; ok && i < 200; i++) {
                uint8_t want = (uint8_t)(f ? i * 5 + 2 : i * 3 + 1);
                for (int k = 0; k < 4096; k++) if (big[(size_t)i * 4096 + k] != want) { ok = 0; break; }
            }
        }
        /* and an unaligned read that starts and ends inside blocks, across many gaps */
        static uint8_t part[3 * 4096 + 777]; int64_t n = ycfs_read(ia, 4096 * 10 + 100, sizeof part, part);
        if (n != (int64_t)sizeof part) ok = 0;
        for (size_t k = 0; ok && k < sizeof part; k++) { uint64_t o = 4096ull * 10 + 100 + k; uint8_t want = (uint8_t)((o / 4096) * 3 + 1); if (part[k] != want) ok = 0; }
        printf("frag: %s, %ld read commands for two interleaved 200-block files\n", ok ? "PASS" : "FAIL", n_r - r0);
        if (!ok) return 1;
    } else if (!strcmp(cmd, "unlink")) {
        char p[80]; snprintf(p, sizeof p, "/%s", argv[3]);
        { const char* ce = getenv("CRASH_AFTER_WRITES"); if (ce) crash_left = atol(ce); }   /* power cut during the delete */
        if (ycfs_unlink(p) != 0) return die("unlink failed");
        printf("unlinked %s\n", argv[3]);
    } else if (!strcmp(cmd, "script")) {        /* script FILE: many operations in ONE mount (caches persist, like the real kernel) */
        FILE* sc = fopen(argv[3], "r"); char line[512]; int errs = 0;
        static uint8_t sbuf[1 << 22];
        { const char* ce = getenv("CRASH_AFTER_WRITES"); if (ce) crash_left = atol(ce); }   /* the power goes out somewhere in the script */
        while (fgets(line, sizeof line, sc)) {
            char op[32], a1[200], a2[200], a3[64]; a1[0] = a2[0] = a3[0] = 0;
            int n = sscanf(line, "%31s %199s %199s %63s", op, a1, a2, a3); if (n < 1) continue;
            if (!strcmp(op, "save")) {               /* save PATH SRCFILE */
                FILE* f = fopen(a2, "rb"); size_t m = fread(sbuf, 1, sizeof sbuf, f); fclose(f);
                int64_t w = ycfs_savefile(a1, sbuf, (uint32_t)m); if (w != (int64_t)m) { printf("FAIL save %s\n", a1); errs++; }
            } else if (!strcmp(op, "chunkfile")) {   /* chunkfile PATH SRCFILE CHUNKSIZE: copy in pieces via ycfs_write_chunk */
                FILE* f = fopen(a2, "rb"); uint32_t cs = (uint32_t)strtoul(a3, 0, 0); uint64_t off = 0; size_t m;
                static uint8_t cb[1 << 20]; if (cs > sizeof cb) cs = sizeof cb;
                int any = 0;
                while ((m = fread(cb, 1, cs, f)) > 0) { any = 1;
                    if (ycfs_write_chunk(a1, off, cb, (uint32_t)m) != (int64_t)m) { printf("FAIL chunk %s at %llu\n", a1, (unsigned long long)off); errs++; break; }
                    off += m; }
                if (!any && ycfs_write_chunk(a1, 0, cb, 0) != 0) { printf("FAIL empty chunk %s\n", a1); errs++; }
                fclose(f);
            } else if (!strcmp(op, "read")) {        /* read PATH OUTFILE */
                int64_t m = ycfs_read_file(a1, sbuf, sizeof sbuf);
                if (m < 0) { printf("FAIL read %s\n", a1); errs++; m = 0; }
                FILE* o = fopen(a2, "wb"); fwrite(sbuf, 1, m, o); fclose(o);
            } else if (!strcmp(op, "unlink"))  { if (ycfs_unlink(a1)) { printf("FAIL unlink %s\n", a1); errs++; } }
            else if (!strcmp(op, "unlink_many")) {   /* unlink_many DIR PREFIX COUNT: DIR/PREFIX1 .. DIR/PREFIXCOUNT, in chunks of 32 like the syscall; prints the disk writes used */
                int cnt = atoi(a3), done = 0; long w0 = n_w;
                static char pb[UNLINK_TEST_MAX][96]; const char* pp[UNLINK_TEST_MAX];
                while (done < cnt) {
                    int m = cnt - done > 32 ? 32 : cnt - done;
                    for (int i = 0; i < m; i++) { snprintf(pb[i], sizeof pb[i], "%s/%s%d", a1, a2, done + i + 1); pp[i] = pb[i]; }
                    int r = ycfs_unlink_many(pp, m);
                    if (r != m) { printf("FAIL unlink_many chunk at %d: removed %d of %d\n", done, r, m); errs++; break; }
                    done += m;
                }
                printf("MANY removed=%d writes=%ld\n", done, n_w - w0);
            } else if (!strcmp(op, "unlink_list")) {  /* unlink_list EXPECTED_REMOVED PATH PATH ...: one call with exactly these paths (read from the rest of the line) */
                char* q = line; const char* pp[40]; int m = 0; char* tok; int expect_n = -1; int first = 1;
                for (tok = strtok(q, " \t\r\n"); tok; tok = strtok(0, " \t\r\n")) {
                    if (first) { first = 0; continue; }             /* the op name */
                    if (expect_n < 0) { expect_n = atoi(tok); continue; }
                    pp[m++] = tok; }
                long w0 = n_w; int r = ycfs_unlink_many(pp, m);
                printf("LIST removed=%d expected=%d writes=%ld\n", r, expect_n, n_w - w0);
                if (r != expect_n) { printf("FAIL unlink_list: removed %d, expected %d\n", r, expect_n); errs++; }
            }
            else if (!strcmp(op, "unlink_must_fail")) { if (!ycfs_unlink(a1)) { printf("FAIL: unlink %s should have been refused\n", a1); errs++; } }
            else if (!strcmp(op, "mkdir"))     { if (ycfs_mkdir(a1)) { printf("FAIL mkdir %s\n", a1); errs++; } }
            else if (!strcmp(op, "rename"))    { if (ycfs_rename(a1, a2)) { printf("FAIL rename %s %s\n", a1, a2); errs++; } }
            else if (!strcmp(op, "rename_must_fail")) { if (!ycfs_rename(a1, a2)) { printf("FAIL: rename %s %s should have been refused\n", a1, a2); errs++; } }
            else if (!strcmp(op, "size")) {          /* size PATH EXPECTED */
                uint32_t sz; uint8_t d; if (ycfs_stat(a1, &sz, &d)) { printf("FAIL stat %s\n", a1); errs++; }
                else if (sz != (uint32_t)strtoul(a2, 0, 0)) { printf("FAIL size %s = %u, expected %s\n", a1, sz, a2); errs++; } }
        }
        printf("script done, errors=%d\n", errs); if (errs) return 1;
    } else if (!strcmp(cmd, "list3")) {         /* list3 PATH: name size mtime ctime isdir per line (the extended listing) */
        static ycfs_entry3_t e[512]; int n = ycfs_list_dir3(argv[3], e, 512, 0);
        if (n < 0) return die("list3 failed");
        for (int i = 0; i < n; i++) printf("%s %llu %llu %llu %d\n", e[i].name, e[i].size, e[i].mtime, e[i].ctime, e[i].is_dir);
    } else if (!strcmp(cmd, "fsize")) {          /* fsize PATH: walk the folder with foldersize.h (budget of 5 calls per run, like the desktop) and print the totals */
        static FolderSize z; fsz_start(&z, argv[3], 0, 0); unsigned long guard = 0;
        while (fsz_run(&z, 5, 0) == FSZ_RUN && ++guard < 100000000UL) ;
        printf("FSIZE state=%d bytes=%llu files=%lu dirs=%lu trunc=%d calls=%lu\n", z.state, z.bytes, z.files, z.dirs, z.truncated, z.calls);
    } else if (!strcmp(cmd, "fstest")) {        /* time stamps, the change counter, the extended listing: self-checking */
        int bad = 0;
#define EXPECT(c, msg) do { if (c) printf("PASS %s\n", msg); else { printf("FAIL %s\n", msg); bad++; } } while (0)
        static ycfs_entry3_t e[64]; uint32_t ino, d1; uint8_t buf[5000]; for (int i = 0; i < 5000; i++) buf[i] = (uint8_t)i;
        unsigned long long t1 = fst_from_civil(2026, 11, 22, 14, 5, 9), t2 = fst_from_civil(2026, 11, 23, 8, 0, 0);
        uint64_t s0 = ycfs_change_seq();
        EXPECT(s0 >= 1, "the change counter starts at 1 or more");
        set_clock(2026, 11, 22, 14, 5, 9);
        EXPECT(ycfs_create(root_ino(), "stamp.bin", YCFS_TYPE_FILE, &ino) == 0, "create a file");
        uint64_t s1 = ycfs_change_seq(); EXPECT(s1 > s0, "creating moves the change counter");
        EXPECT(ycfs_write(ino, 0, 5000, buf) == 5000, "write 5000 bytes");
        uint64_t s2 = ycfs_change_seq(); EXPECT(s2 > s1, "writing moves the change counter");
        int n = ycfs_list_dir3("/ycfs", e, 64, 0); int k = -1; for (int i = 0; i < n; i++) if (!strcmp(e[i].name, "stamp.bin")) k = i;
        EXPECT(k >= 0, "the extended listing shows the new file");
        EXPECT(k >= 0 && e[k].size == 5000 && !e[k].is_dir, "size is exact and it is not a folder");
        EXPECT(k >= 0 && e[k].ctime == t1, "created time is the clock at creation");
        EXPECT(k >= 0 && e[k].mtime == t1, "modified time is the clock at the write");
        EXPECT(ycfs_change_seq() == s2, "listing does not move the change counter");
        uint8_t rb[16]; ycfs_read(ino, 0, 16, rb);
        EXPECT(ycfs_change_seq() == s2, "reading does not move the change counter");
        set_clock(2026, 11, 23, 8, 0, 0);
        { uint32_t ei; EXPECT(ycfs_create(root_ino(), "empty.bin", YCFS_TYPE_FILE, &ei) == 0, "create an EMPTY file (never written)");
          n = ycfs_list_dir3("/ycfs", e, 64, 0); k = -1; for (int i = 0; i < n; i++) if (!strcmp(e[i].name, "empty.bin")) k = i;
          EXPECT(k >= 0 && e[k].size == 0 && e[k].ctime == t2 && e[k].mtime == t2, "an empty file has created = modified = the clock at creation"); }
        EXPECT(ycfs_write(ino, 0, 100, buf) == 100, "overwrite the start");
        n = ycfs_list_dir3("/ycfs", e, 64, 0); k = -1; for (int i = 0; i < n; i++) if (!strcmp(e[i].name, "stamp.bin")) k = i;
        EXPECT(k >= 0 && e[k].mtime == t2, "a later write moves the modified time");
        EXPECT(k >= 0 && e[k].ctime == t1, "a later write keeps the created time");
        EXPECT(k >= 0 && e[k].size == 5000, "overwriting inside the file keeps its size");
        fake_ok = 0;
        EXPECT(ycfs_write(ino, 0, 10, buf) == 10, "write while the clock is unreadable");
        n = ycfs_list_dir3("/ycfs", e, 64, 0); k = -1; for (int i = 0; i < n; i++) if (!strcmp(e[i].name, "stamp.bin")) k = i;
        EXPECT(k >= 0 && e[k].mtime == t2, "an unreadable clock leaves the old modified time (no zeroing)");
        uint64_t s3 = ycfs_change_seq();
        EXPECT(ycfs_mkdir("/ycfs/stampdir") == 0, "mkdir");
        EXPECT(ycfs_change_seq() > s3, "mkdir moves the change counter");
        EXPECT(ycfs_lookup(root_ino(), "stampdir", &d1, &(uint32_t){0}, &(uint64_t){0}) == 0, "the folder can be found");
        { uint32_t ii; EXPECT(ycfs_create(d1, "inner", YCFS_TYPE_FILE, &ii) == 0, "put a file inside the folder (its own byte size is no longer 0)"); }
        n = ycfs_list_dir3("/ycfs", e, 64, 0); k = -1; for (int i = 0; i < n; i++) if (!strcmp(e[i].name, "stampdir")) k = i;
        EXPECT(k >= 0 && e[k].is_dir && e[k].size == 0, "a folder lists as a folder with size 0");
        EXPECT(k >= 0 && e[k].ctime == 0, "a file made with an unreadable clock has created time 0, not garbage");
        uint64_t s4 = ycfs_change_seq();
        EXPECT(ycfs_rename("/ycfs/stamp.bin", "/ycfs/stamp2.bin") == 0, "rename");
        EXPECT(ycfs_change_seq() > s4, "rename moves the change counter");
        uint64_t s5 = ycfs_change_seq();
        EXPECT(ycfs_unlink("/ycfs/stampdir/inner") == 0 && ycfs_unlink("/ycfs/empty.bin") == 0, "delete the inner and the empty file");
        EXPECT(ycfs_unlink("/ycfs/stamp2.bin") == 0 && ycfs_unlink("/ycfs/stampdir") == 0, "delete the file and the folder");
        EXPECT(ycfs_change_seq() > s5, "delete moves the change counter");
        EXPECT(ycfs_list_dir3("/ycfs/nonexistent", e, 64, 0) < 0, "listing a missing folder fails");
        EXPECT(ycfs_list_dir3("/ycfs", e, 0, 0) == 0, "max 0 returns no entries");
        /* paging: 7 files, read in pages of 3 with skip, must equal one read of everything, with no repeat and no gap */
        { char nm[40]; for (int i = 0; i < 7; i++) { snprintf(nm, sizeof nm, "/ycfs/pg%d", i); ycfs_mkdir(nm); }
          static ycfs_entry3_t all[64], pg[3]; int na = ycfs_list_dir3("/ycfs", all, 64, 0), got = 0, same = 1, calls = 0;
          for (int skip = 0; skip < na + 3 && calls < 20; skip += 3, calls++) {
              int m = ycfs_list_dir3("/ycfs", pg, 3, skip);
              for (int i = 0; i < m; i++, got++) if (got >= na || strcmp(pg[i].name, all[got].name)) same = 0;
          }
          EXPECT(na >= 7 && got == na && same, "reading a folder in pages of 3 gives exactly the whole listing, in order");
          EXPECT(ycfs_list_dir3("/ycfs", pg, 3, na) == 0 && ycfs_list_dir3("/ycfs", pg, 3, na + 50) == 0, "skipping past the end returns no entries");
          for (int i = 0; i < 7; i++) { snprintf(nm, sizeof nm, "/ycfs/pg%d", i); ycfs_unlink(nm); } }
        printf("fstest: %s\n", bad ? "FAIL" : "PASS"); if (bad) return 1;
    } else if (!strcmp(cmd, "fsstat")) {        /* ycfs_get_stats against what the file system really does (run on a fresh mkfs image) */
        int bad = 0;
#define EXPECT(c, msg) do { if (c) printf("PASS %s\n", msg); else { printf("FAIL %s\n", msg); bad++; } } while (0)
        FsStat a0, a1, a2, a3; memset(&a0, 0xFF, sizeof a0); memset(&a1, 0xFF, sizeof a1); memset(&a2, 0xFF, sizeof a2); memset(&a3, 0xFF, sizeof a3);   /* so "reserved is zero" really is the kernel's doing */
        ycfs_get_stats(&a0);
        EXPECT(fss_valid(&a0), "a fresh file system gives believable numbers");
        EXPECT(a0.block_size == 4096 && a0.reserved[0] == 0 && a0.reserved[1] == 0, "block size 4096, reserved fields zero");
        EXPECT(a0.data_start > 0 && a0.data_start < a0.total_blocks && a0.free_blocks <= a0.total_blocks - a0.data_start, "metadata comes first, free never exceeds the data area");
        EXPECT(a0.free_blocks > a0.total_blocks / 2 && fss_used_permille(&a0) < 500, "a fresh file system is mostly free");
        EXPECT(fss_items(&a0) == 0, "a fresh file system holds no files or folders (slot 0 and the root are not counted)");
        uint32_t ino; static uint8_t big[3 << 20]; for (size_t i = 0; i < sizeof big; i++) big[i] = (uint8_t)(i * 7);
        EXPECT(ycfs_create(root_ino(), "empty", YCFS_TYPE_FILE, &ino) == 0, "create an empty file");
        ycfs_get_stats(&a1); FsStat base = a1;      /* the first entry in the root folder gets the folder its first data block; that block stays for good */
        EXPECT(a0.free_blocks - a1.free_blocks <= 1 && a1.free_inodes == a0.free_inodes - 1 && fss_items(&a1) == 1, "an empty file uses one inode and at most the root folder's first block");
        EXPECT(ycfs_create(root_ino(), "small", YCFS_TYPE_FILE, &ino) == 0 && ycfs_write(ino, 0, 5000, big) == 5000, "create and write 5000 bytes");
        ycfs_get_stats(&a2);
        EXPECT(base.free_blocks - a2.free_blocks == 2 && fss_items(&a2) == 2, "5000 bytes use exactly 2 blocks (and one more item)");
        EXPECT(ycfs_mkdir("/ycfs/folder") == 0, "make a folder");
        ycfs_get_stats(&a3);
        EXPECT(fss_items(&a3) == 3 && a2.free_blocks - a3.free_blocks <= 1, "a folder is one more item and at most one block");
        /* a big write, watching what a reader would see in the middle of it */
        EXPECT(ycfs_create(root_ino(), "big", YCFS_TYPE_FILE, &ino) == 0, "create the big file");
        ycfs_get_stats(&a1); unsigned long long before = a1.free_blocks;
        probe_on = 1; probe_n = 0;
        EXPECT(ycfs_write(ino, 0, sizeof big, big) == (int64_t)sizeof big, "write 3 MiB");
        probe_on = 0; ycfs_get_stats(&a2);
        unsigned long long drop = before - a2.free_blocks;
        EXPECT(drop >= 768 && drop <= 768 + 4, "3 MiB use 768 data blocks plus a few for indexing");
        { int inrange = 1, distinct = 0; unsigned long long prev = ~0ULL, lo = ~0ULL, hi = 0;
          for (int i = 0; i < probe_n; i++) { unsigned long long f = probe_free[i]; if (f > before || f < a2.free_blocks) inrange = 0; if (f != prev) distinct++; prev = f; if (f < lo) lo = f; if (f > hi) hi = f; }
          printf("     (%d probes during the write; free went %llu .. %llu, before %llu, after %llu)\n", probe_n, hi, lo, before, a2.free_blocks);
          { int up = 0, maxstep = 0; for (int i = 1; i < probe_n; i++) { if (probe_free[i] > probe_free[i - 1]) up++; else if ((int)(probe_free[i - 1] - probe_free[i]) > maxstep) maxstep = (int)(probe_free[i - 1] - probe_free[i]); }
            printf("     (largest drop between two looks: %d blocks)\n", maxstep);
            EXPECT(up == 0, "while the write runs, free never goes UP between two looks (no block is counted twice)");
            EXPECT(maxstep <= 64, "...and never drops by more than one disk write can use: blocks set aside for the write count as free until they are used (a pool refill claims up to 256 at once)"); }
          EXPECT(probe_n >= 8, "the write made several disk writes to watch");
          EXPECT(inrange, "while the write runs, free is never above what it was before and never below what it ends at");
          EXPECT(distinct >= 4, "...and it goes down gradually as blocks are used (blocks set aside but unused still count as free)");
          EXPECT(before - lo >= 1 && hi - a2.free_blocks >= 1, "the first look sees nearly all blocks free, the last nearly none"); }
        EXPECT(ycfs_unlink("/ycfs/big") == 0 && ycfs_unlink("/ycfs/small") == 0 && ycfs_unlink("/ycfs/empty") == 0 && ycfs_unlink("/ycfs/folder") == 0, "delete everything again");
        ycfs_get_stats(&a3);
        EXPECT(a3.free_blocks == base.free_blocks && a3.free_inodes == a0.free_inodes && fss_items(&a3) == 0, "after deleting, every data block and inode is back (only the root folder's own block stays)");
        { FsStat g; int ok = ycfs_unlink("/ycfs/nothing") != 0; ycfs_get_stats(&g); EXPECT(ok && g.free_blocks == base.free_blocks && g.free_inodes == a0.free_inodes, "a failed delete changes nothing"); }
        ycfs_get_stats(&a3);
        printf("FSSTAT total=%llu free=%llu itotal=%llu ifree=%llu\n", a3.total_blocks, a3.free_blocks, a3.total_inodes, a3.free_inodes);
        printf("fsstat: %s\n", bad ? "FAIL" : "PASS"); if (bad) return 1;
    } else if (!strcmp(cmd, "recover")) {       /* the mount above already ran the boot-time recovery if the disk was not clean: report it */
        const ycfs_recovery_t* r = ycfs_recovery_info();
        { char sbf[320]; if (ycfs_recovery_summary(sbf, sizeof sbf)) printf("summary: %s\n", sbf); }
        printf("recovery: ran=%d inodes=%u leaked_freed=%u remarked=%u double=%u bad=%u counter_fixed=%d orphans=%u discarded=%u inode_bits=%u counts=%u inode_counter=%d dups=%u walked=%d mounts=%u recovered_total=%u\n",
               r->ran, r->inodes, r->leaked_freed, r->remarked, r->double_claimed, r->bad_pointers, r->counter_fixed, r->orphans_relinked, r->orphans_discarded, r->inode_bits_fixed, r->counts_fixed, r->inode_counter_fixed, r->dup_names_removed, r->names_checked, ycfs_mount_count(), ycfs_recovered_total());
    } else if (!strcmp(cmd, "journaltest")) {
        int r = ycfs_journal_self_test(); printf("journal self test: %s\n", r == 0 ? "PASS" : "FAIL"); if (r) return 1;
    } else return die("unknown command");
    fprintf(stderr, "[io: %ld reads %ld writes, highest LBA %llu, %ld unflushed data writes]\n[flushes: %ld]\n", n_r, n_w, (unsigned long long)max_lba, n_nf, n_w - n_nf + n_flush);
    if (!getenv("HARNESS_DIRTY_EXIT")) ycfs_shutdown_prepare();      /* a normal exit is a proper shutdown; a crash test never gets here */
    return 0;
}
