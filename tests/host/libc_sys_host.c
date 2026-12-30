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
