/* user/libc/youos/sys.h on Linux, so that the C library can be run here. */
#include <stddef.h>
#include "sys.h"
static long call(long n, long a, long b, long c, long d) {
    register long r10 __asm__("r10") = d;
    long r;
    __asm__ volatile("syscall" : "=a"(r) : "0"(n), "D"(a), "S"(b), "d"(c), "r"(r10) : "rcx", "r11", "memory");
    return r;
}
long __yos_write(int fd, const void* buf, size_t len) { return call(1, fd, (long)buf, (long)len, 0) == (long)len ? (long)len : -1; }
static char arena[64 << 20] __attribute__((aligned(16)));
static size_t brk_;
void* __yos_sbrk(long d) {
    if ((d > 0 && brk_ + (size_t)d > sizeof(arena)) || (d < 0 && brk_ < (size_t)-d)) return (void*)-1;
    void* old = arena + brk_; brk_ += (size_t)d; return old;
}
void __yos_exit(int s) { call(231, s, 0, 0, 0); for (;;) { } }
void __yos_args(char* b, size_t n) { (void)n; b[0] = 0; }
int __yos_thread(void) { return 1; }
void __yos_wait(int* w, int v) { call(202, (long)w, 128, v, 0); }
void __yos_wake(int* w, int c) { call(202, (long)w, 129, c, 0); }

/* SYS_FS on Linux: "/ycfs/x" is "x" in the current folder; errors come back as minus errno, as from the kernel. */
#include "../../include/kernel/fsapi.h"
static const char* here(unsigned long p) { const char* s = (const char*)p; return s[5] ? s + 6 : "."; }
static void to_stat(const unsigned char* in, fs_stat_t* out) {          /* from Linux's struct stat (x86_64) */
    out->ino = (uint32_t)*(const uint64_t*)(in + 8);
    out->mode = *(const uint32_t*)(in + 24);
    out->uid = out->gid = 0;
    out->size = *(const uint64_t*)(in + 48);
    out->blocks = (uint32_t)(*(const uint64_t*)(in + 64) / 8);
    out->mtime = *(const uint64_t*)(in + 88);
    out->ctime = *(const uint64_t*)(in + 104);
}
long __yos_fs(int op, unsigned long a, unsigned long b, unsigned long c) {
    unsigned char st[144];
    long r;
    switch (op) {
    case FS_OPEN:  return call(2, (long)here(a), (long)b, (long)c, 0);
    case FS_CLOSE: return call(3, (long)a, 0, 0, 0);
    case FS_READ:  return call(0, (long)a, (long)b, (long)c, 0);
    case FS_WRITE: return call(1, (long)a, (long)b, (long)c, 0);
    case FS_SEEK:  return call(8, (long)a, (long)b, (long)c, 0);
    case FS_FSTAT: r = call(5, (long)a, (long)st, 0, 0); if (!r) to_stat(st, (fs_stat_t*)b); return r;
    case FS_STAT:  r = call(4, (long)here(a), (long)st, 0, 0); if (!r) to_stat(st, (fs_stat_t*)b); return r;
    case FS_TRUNCATE: return call(77, (long)a, (long)b, 0, 0);
    case FS_GETFL: return call(72, (long)a, 3, 0, 0);
    case FS_SETFL: return call(72, (long)a, 4, (long)b, 0);
    case FS_READDIR: {
        long fd = call(2, (long)here(a), 0200000, 0, 0), n;
        if (fd < 0) return fd;
        unsigned skip = (unsigned)(c >> 32), max = (unsigned)c, got = 0;
        static char buf[4096];
        while (got < max && (n = call(217, fd, (long)buf, sizeof(buf), 0)) > 0)
            for (long o = 0; o < n && got < max; o += *(unsigned short*)(buf + o + 16)) {
                const char* name = buf + o + 19;
                if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]))) continue;
                if (skip) { skip--; continue; }
                fs_dirent_t* e = (fs_dirent_t*)b + got++;
                e->ino = 1; e->is_dir = buf[o + 18] == 4;
                int k = 0; while (name[k] && k < FS_NAME_MAX) { e->name[k] = name[k]; k++; }
                e->name[k] = 0;
            }
        call(3, fd, 0, 0, 0);
        return got;
    }
    }
    return -FSE_INVAL;
}
long __yos_read_term(void* buf, size_t len) { return call(0, 0, (long)buf, (long)len, 0); }
int __yos_mkdir(const char* p) { return call(83, (long)here((unsigned long)p), 0755, 0, 0) ? -1 : 0; }
int __yos_unlink(const char* p) {
    const char* h = here((unsigned long)p);
    return call(87, (long)h, 0, 0, 0) && call(84, (long)h, 0, 0, 0) ? -1 : 0;
}
int __yos_rename(const char* a, const char* b) { return call(82, (long)here((unsigned long)a), (long)here((unsigned long)b), 0, 0) ? -1 : 0; }
unsigned long long __yos_rtc(void) {
    long t = call(201, 0, 0, 0, 0), days = t / 86400, rem = t % 86400;
    long z = days + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1;
    long m = mp < 10 ? mp + 3 : mp - 9, y = yoe + era * 400 + (m <= 2);
    return (unsigned long long)y << 40 | (unsigned long long)m << 32 | (unsigned long long)d << 24 |
           (unsigned long long)(rem / 3600) << 16 | (unsigned long long)(rem % 3600 / 60) << 8 | (unsigned long long)(rem % 60);
}
unsigned long long __yos_clock(int op) {
    long ts[2];
    call(228, op == CLOCK_OP_CPU ? 2 : 1, (long)ts, 0, 0);
    return (unsigned long long)ts[0] * 100 + (unsigned long long)ts[1] / 10000000;
}
void __yos_sleep(unsigned long long ticks) {
    long ts[2] = { (long)(ticks / 100), (long)(ticks % 100) * 10000000 };
    call(35, (long)ts, 0, 0, 0);
}

/* SYS_NET on Linux: enough for the checks that need no server. Handles are the descriptors themselves, shifted. */
#include "../../include/kernel/netapi.h"
static int fds[64];                          /* handle -> Linux descriptor + 1 */
long __yos_net(int op, unsigned long a, unsigned long b, unsigned long c) {
    if (op == NET_OPEN) {
        for (int i = 0; i < 64; i++) if (!fds[i]) { long fd = call(41, 2, 1, 0, 0); if (fd < 0) return fd; fds[i] = (int)fd + 1; return i; }
        return -24;
    }
    if (a >= 64 || !fds[a]) return -9;
    if (op == NET_CLOSE) { call(3, fds[a] - 1, 0, 0, 0); fds[a] = 0; return 0; }
    if (op == NET_STATUS) { char* p = (char*)b; for (unsigned i = 0; i < sizeof(net_sock_t); i++) p[i] = 0; return 0; }
    if (op == NET_RECV) { long r = call(0, fds[a] - 1, (long)b, (long)c, 0); return r; }
    return -22;
}
int __yos_resolve(const char* name, unsigned char ip[4]) { (void)name; (void)ip; return NET_NO_NETWORK; }
