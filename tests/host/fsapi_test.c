/* SYS_FS: the REAL kernel/fs/fsapi.c and ycfs.c on a disk image. usage: fsapi_test IMG [big]
 * "big" (not run by the test groups: it writes 3 GB) reads and writes past the 32-bit limits. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <kernel/ycfs.h>
#include <kernel/rtc.h>

static int disk;
int ata_read_sectors(uint64_t lba, uint8_t c, void* b) { return pread(disk, b, c * 512u, (off_t)lba * 512) == c * 512 ? 0 : -1; }
int ata_write_sectors(uint64_t lba, uint8_t c, const void* b) { return pwrite(disk, b, c * 512u, (off_t)lba * 512) == c * 512 ? 0 : -1; }
int ata_write_sectors_nf(uint64_t lba, uint8_t c, const void* b) { return ata_write_sectors(lba, c, b); }
int ata_flush_now(void) { return 0; }
void storage_lock(void) {} void storage_unlock(void) {}
static uint32_t uid = 0;
int session_lookup(uint32_t* u, uint32_t* g) { *u = uid; *g = uid; return 0; }
int session_is_elevated(void) { return 0; }
int rtc_read(rtc_time_t* t) { (void)t; return -1; }
void vga_puts_color(const char* s, int a, int b) { (void)a; (void)b; (void)s; }

static int fails, checks;
#define OK(c) do { checks++; if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define P(x) ((uint64_t)(uintptr_t)(x))
static int64_t fs(uint32_t pid, uint64_t op, uint64_t a, uint64_t b, uint64_t c) { return fs_call(pid, op, a, b, c); }
static int64_t op_open(uint32_t pid, const char* p, int flags) { return fs(pid, FS_OPEN, P(p), flags, 0644); }
static int64_t wr(uint32_t pid, int64_t fd, const void* b, uint64_t n) {
    int64_t r;
    do r = fs(pid, FS_WRITE, fd, P(b), n); while (r == -FSE_AGAIN);
    return r;
}

static unsigned char a[3 << 20], b[3 << 20];

static void big(void) {
    int64_t fd = op_open(1, "/ycfs/big", FSO_RDWR | FSO_CREAT);
    OK(fd >= 3);
    const uint64_t far = 3ull << 30;                        /* past 2^31 */
    OK(fs(1, FS_SEEK, fd, far, 0) == (int64_t)far && wr(1, fd, "FARAWAY", 7) == 7);
    fs_stat_t st;
    OK(fs(1, FS_FSTAT, fd, P(&st), 0) == 0 && st.size == far + 7);
    OK(fs(1, FS_STAT, P("/ycfs/big"), P(&st), 0) == 0 && st.size == far + 7);
    OK(fs(1, FS_SEEK, fd, (uint64_t)-7, 2) == (int64_t)far && fs(1, FS_READ, fd, P(b), 100) == 7 && !memcmp(b, "FARAWAY", 7));
    OK(fs(1, FS_SEEK, fd, far - 4096, 0) == (int64_t)(far - 4096) && fs(1, FS_READ, fd, P(b), 4096) == 4096 && !b[0] && !b[4095]);
    OK(fs(1, FS_TRUNCATE, fd, 100, 0) == 0 && fs(1, FS_FSTAT, fd, P(&st), 0) == 0 && st.size == 100);
}

int main(int argc, char** argv) {
    disk = open(argv[1], O_RDWR);
    if (disk < 0 || ycfs_init() != 0) { puts("cannot mount"); return 2; }
    fs_init();
    if (argc > 2) big();
    else {
        fs_stat_t st;
        for (size_t i = 0; i < sizeof a; i++) a[i] = (unsigned char)(i * 13 + (i >> 11));
        int64_t fd = op_open(1, "/ycfs/f", FSO_RDWR | FSO_CREAT);
        OK(fd == 3);
        /* one call moves at most 1 MB */
        OK(wr(1, fd, a, sizeof a) == FS_IO_MAX && wr(1, fd, a + FS_IO_MAX, FS_IO_MAX) == FS_IO_MAX);
        OK(fs(1, FS_SEEK, fd, 5, 0) == 5 && fs(1, FS_READ, fd, P(b), sizeof b) == FS_IO_MAX && !memcmp(b, a + 5, FS_IO_MAX));
        /* a gap longer than one call fills */
        OK(fs(1, FS_SEEK, fd, 6 << 20, 0) == 6 << 20 && fs(1, FS_WRITE, fd, P("z"), 1) == -FSE_AGAIN && wr(1, fd, "z", 1) == 1);
        OK(fs(1, FS_FSTAT, fd, P(&st), 0) == 0 && st.size == (6u << 20) + 1 && st.mode == (FS_MODE_FILE | 0644));
        OK(fs(1, FS_SEEK, fd, 5 << 20, 0) >= 0 && fs(1, FS_READ, fd, P(b), 4096) == 4096 && !b[0] && !b[4095]);
        /* another program's numbers are its own */
        OK(fs(2, FS_READ, fd, P(b), 1) == -FSE_BADF && op_open(2, "/ycfs/f", 0) == 3 && fs(2, FS_WRITE, 3, P(a), 1) == -FSE_BADF);
        /* deleted while open */
        OK(ycfs_unlink("/ycfs/f") == 0);
        OK(op_open(1, "/ycfs/g", FSO_WRONLY | FSO_CREAT) == 4);
        OK(wr(1, fd, "stale", 5) == -FSE_IO && fs(2, FS_READ, 3, P(b), 1) == -FSE_IO && fs(2, FS_CLOSE, 3, 0, 0) == 0);
        OK(fs(1, FS_STAT, P("/ycfs/g"), P(&st), 0) == 0 && st.size == 0);
        /* names */
        char name[80] = "/ycfs/";
        memset(name + 6, 'n', 56); name[62] = 0;
        OK(op_open(1, name, FSO_CREAT | FSO_WRONLY) == -FSE_NAMETOOLONG);
        name[61] = 0;
        OK(op_open(1, name, FSO_CREAT | FSO_WRONLY) == 5 && fs(1, FS_STAT, P(name), P(&st), 0) == 0);
        static fs_dirent_t ents[8];
        OK(fs(1, FS_READDIR, P("/ycfs"), P(ents), 8) >= 2);
        int found = 0;
        for (int i = 0; i < 8; i++) found |= ents[i].ino && !strcmp(ents[i].name, name + 6);
        OK(found);
        OK(op_open(1, "/disk/x", FSO_CREAT) == -FSE_NOENT && op_open(1, "/ycfs/no/x", FSO_CREAT) == -FSE_NOENT);
        OK(op_open(1, "/ycfs", FSO_WRONLY) == -FSE_ISDIR && op_open(1, "/ycfs/g", FSO_DIRECTORY) == -FSE_NOTDIR);
        /* limits, and the end of a program */
        int n = 0;
        while (op_open(7, "/ycfs/g", 0) > 0) n++;
        OK(n == FS_FD_PER_PROGRAM && op_open(7, "/ycfs/g", 0) == -FSE_MFILE);
        for (uint32_t pid = 8; pid < 20; pid++) while (op_open(pid, "/ycfs/g", 0) > 0) { }
        OK(op_open(30, "/ycfs/g", 0) == -FSE_NFILE);
        fs_release(7);
        OK(op_open(30, "/ycfs/g", 0) == 3 && fs(7, FS_CLOSE, 3, 0, 0) == -FSE_BADF);
        /* permissions: another user may read root's 0644 file, not write it */
        uid = 1000;
        OK(op_open(31, "/ycfs/g", FSO_WRONLY) == -FSE_NFILE || op_open(31, "/ycfs/g", FSO_WRONLY) == -FSE_ACCES);
        for (uint32_t pid = 8; pid < 20; pid++) fs_release(pid);
        OK(op_open(31, "/ycfs/g", FSO_WRONLY) == -FSE_ACCES && op_open(31, "/ycfs/g", 0) == 3);
    }
    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "ok", checks, fails);
    ycfs_shutdown_prepare();
    return fails != 0;
}
