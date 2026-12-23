/* The system log across boots: the REAL kernel/syslog.c on the REAL kernel/fs/ycfs.c and a disk image.
 * usage: syslog_test IMG boot|boot-only|... (one "boot" per process, as on the machine) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <kernel/ycfs.h>
#include <kernel/syslog.h>
#include <kernel/rtc.h>

static int fd; static long n_w = 0, crash_left = -1; static int held = 0; static uint64_t ticks = 1000; static uint32_t uid = 0;
int ata_read_sectors(uint64_t lba, uint8_t c, void* b) { return pread(fd, b, c * 512u, (off_t)lba * 512) == c * 512 ? 0 : -1; }
int ata_write_sectors(uint64_t lba, uint8_t c, const void* b) {
    if (crash_left == 0) _exit(0);
    if (crash_left > 0) crash_left--;
    n_w++; return pwrite(fd, b, c * 512u, (off_t)lba * 512) == c * 512 ? 0 : -1;
}
int ata_write_sectors_nf(uint64_t lba, uint8_t c, const void* b) { return ata_write_sectors(lba, c, b); }
int ata_flush_now(void) { return 0; }
void storage_lock(void) { held++; }
void storage_unlock(void) { held--; }
int storage_lock_held(void) { return held != 0; }
int session_lookup(uint32_t* u, uint32_t* g) { *u = uid; *g = uid; return 0; }
int session_is_elevated(void) { return 0; }
static int clock_ok = 1;
int rtc_read(rtc_time_t* t) { if (!clock_ok) return -1; t->year = 2026; t->month = 3; t->day = 7; t->hour = 4; t->minute = 5; t->second = 9; return 0; }
void vga_puts_color(const char* s, int a, int b) { (void)s; (void)a; (void)b; }
uint64_t scheduler_get_ticks(void) { return ticks; }

static int checks, fails;
#define expect(c, m) do { checks++; if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); fails++; } } while (0)
static char R[9000], F[20000];
static int rd(void) { return syslog_read(R, sizeof R); }
static int64_t file(void) { memset(F, 0, sizeof F); return ycfs_read_file("/ycfs/syslog.log", F, sizeof F - 1); }
static int count(const char* h, const char* n) { int c = 0; while ((h = strstr(h, n))) { c++; h++; } return c; }
static void attrs(uint32_t* u, uint16_t* p) { uint32_t g; *u = 99; *p = 0; ycfs_get_owner("/ycfs/syslog.log", u, &g, p); }
static void boot(void) { if (ycfs_init() != 0) { printf("  FAIL  mount\n"); exit(2); } syslog_init(); }

int main(int argc, char** argv) {
    fd = open(argv[1], O_RDWR); if (fd < 0) return 2;
    const char* mode = argv[2];
    if (getenv("CRASH_AFTER_WRITES")) crash_left = -1;
    boot();
    if (!strcmp(mode, "first")) {
        long w0 = n_w;
        syslog_write("EARLY", "before the log is ready"); syslog_tick(); syslog_flush();
        expect(n_w == w0 && file() < 0, "before syslog_ready nothing is written to the disk");
        uid = 1000; syslog_ready();
        uint32_t u; uint16_t p; attrs(&u, &p);
        expect(file() == 8192 && u == 0 && p == 0644, "ready creates an 8192-byte file owned by root, 0644, even with a normal user logged in");
        expect(rd() > 0 && !strncmp(R, "=== boot 2026-03-07 04:05:09 UTC ===\n[EARLY][1000] before the log is ready\n", 74), "the boot marker comes first, then what was already logged");
        w0 = n_w; syslog_write("A", "two\nlines\tand \x01 junk");
        expect(n_w == w0, "syslog_write itself never touches the disk (it runs in interrupts)");
        expect(rd() && strstr(R, "[A][1000] two lines and   junk\n"), "control characters become spaces: one message is one line");
        ticks += 199; syslog_tick(); expect(n_w == w0, "tick: nothing before the interval has passed");
        ticks += 1; held = 1; syslog_tick(); expect(n_w == w0, "tick: does not wait when the storage lock is held"); held = 0;
        syslog_tick(); expect(n_w > w0 && file() == 8192 && strstr(F, "[A][1000] two lines"), "tick: then the new line is saved");
        w0 = n_w; ticks += 1000; syslog_tick(); expect(n_w == w0, "tick: nothing new, nothing written");
        FsStat s0, s1; ycfs_get_stats(&s0);
        for (int i = 0; i < 600; i++) { char m[40]; sprintf(m, "line number %d", i); syslog_write("N", m); if (i % 37 == 0) syslog_flush(); }
        syslog_flush(); ycfs_get_stats(&s1);
        expect(s0.free_blocks == s1.free_blocks, "600 more lines and many saves allocate no block");
        int n = rd();
        expect(n > 7900 && n <= 8191 && R[0] == '[' && strstr(R, "line number 599\n") && !strstr(R, "line number 0\n"), "full: the oldest whole lines are dropped, the newest kept");
        char small[100]; int k = syslog_read(small, sizeof small);
        expect(k > 0 && k <= 99 && small[0] == '[' && strstr(small, "line number 599\n"), "a small reader gets the newest whole lines");
        expect(syslog_read(small, 0) == 0, "a zero-size read writes nothing");
        char big[1000]; memset(big, 'x', 999); big[999] = 0; syslog_write("BIG", big);
        n = rd(); expect(n <= 8191 && R[n - 1] == '\n', "an over-long message is cut and still ends its line");
        syslog_write("LAST", "of the first boot"); syslog_flush();
        expect(held == 0, "the storage lock is released every time");
        ycfs_shutdown_prepare();
    } else if (!strcmp(mode, "second")) {
        clock_ok = 0; syslog_ready(); rd();
        char* last = strstr(R, "of the first boot"); char* mark = strstr(R, "=== boot ===\n");
        expect(last && mark && last < mark, "second boot: the previous boot's lines are there, before the new marker (no clock: no date)");
        expect(!strstr(R, "\n\n"), "the file's padding does not come back as empty lines");
        /* a file damaged by a power cut: junk, NULs, a partial last line */
        static char d[9000]; int n = 0;
        n += sprintf(d + n, "[G][1] good one\n"); memcpy(d + n, "bad\0line\n", 9); n += 9;
        n += sprintf(d + n, "\n\n[G][2] good two\nhalf a li");
        memset(d + n, 'y', 8500 - n);
        ycfs_save_system("syslog.log", d, 8500);
        syslog_init(); syslog_ready(); rd();
        expect(strstr(R, "good one\n[G][2] good two\n=== boot") && !strstr(R, "bad") && !strstr(R, "half"), "damaged file: only whole printable lines are kept");
        expect(file() == 8192, "a longer file of that name is cut back to 8192 bytes");
        ycfs_chown("/ycfs/syslog.log", 1000, 1000); ycfs_chmod("/ycfs/syslog.log", 0600); syslog_flush();
        uint32_t u; uint16_t p; attrs(&u, &p); expect(u == 0 && p == 0644, "owner and permissions are put back");
        ycfs_unlink("/ycfs/syslog.log"); syslog_write("B", "after delete"); syslog_flush();
        expect(file() == 8192 && strstr(F, "after delete"), "a deleted log file is created again");
        ycfs_unlink("/ycfs/syslog.log"); ycfs_mkdir("/ycfs/syslog.log"); syslog_write("C", "folder in the way"); syslog_flush(); ticks += 500; syslog_tick();
        expect(file() < 0 && rd() && strstr(R, "folder in the way") && held == 0, "a folder of that name: the log stays in RAM, nothing breaks");
        ycfs_shutdown_prepare();
    } else if (!strcmp(mode, "cut")) {            /* rewrite the log, power cut before the Nth write */
        syslog_ready();
        for (int i = 0; i < 50; i++) syslog_write("CUT", "a line written just before the power went");
        const char* e = getenv("CRASH_AFTER_WRITES"); crash_left = e ? atol(e) : -1;
        long w0 = n_w; syslog_flush(); printf("writes %ld\n", n_w - w0); fflush(stdout);
        _exit(0);
    } else if (!strcmp(mode, "after")) {
        syslog_ready(); rd();
        printf("%s %s\n", strstr(R, "[KEEP][") ? "kept" : "lost", ycfs_recovery_note() ? ycfs_recovery_note() : "-");
        ycfs_shutdown_prepare();
    } else if (!strcmp(mode, "keep")) {
        syslog_ready(); syslog_write("KEEP", "from a clean session"); syslog_flush(); ycfs_shutdown_prepare();
    }
    if (checks) printf("%s\n", fails ? "SYSLOG FAILED" : "SYSLOG OK");
    return fails ? 1 : 0;
}
