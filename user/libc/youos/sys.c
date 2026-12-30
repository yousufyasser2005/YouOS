#include <stdint.h>
#include "../../lib/syscall.h"
#include "sys.h"

/* A terminal window's queue holds only so much and the kernel drops the rest: send again until it is all taken.
 * A terminal that takes nothing for 3 s (closed, or nobody reading) ends the attempt. */
long __yos_write(int fd, const void* buf, size_t len) {
    const char* p = buf;
    size_t done = 0;
    uint64_t last = sys_ticks();
    while (done < len) {
        uint64_t n = _sc(SYS_WRITE, (uint64_t)fd, (uint64_t)(p + done), len - done, 0, 0);
        if (n == (uint64_t)-1) return -1;
        if (n) { done += n; last = sys_ticks(); }
        else if (sys_ticks() - last > 300) return -1;
        else sys_sleep(1);
    }
    return (long)done;
}
void* __yos_sbrk(long delta) { return sys_sbrk(delta); }
void __yos_exit(int status) { sys_exit(status); for (;;) { } }
void __yos_args(char* buf, size_t size) { buf[0] = 0; sys_get_exec_arg(buf, size); buf[size - 1] = 0; }
/* each thread stack has its own MB from 0x300000000 (kernel/thread.h) */
int __yos_thread(void) {
    uint64_t sp = (uint64_t)__builtin_frame_address(0);
    return sp >= 0x300000000ULL ? (int)((sp - 0x300000000ULL) >> 20) + 2 : 1;
}
/* lib/mutex.h's sleep and wake, for the files that cannot include syscall.h (musl has a header of that name) */
void __yos_wait(int* word, int value) { _sc(70, 3, (uint64_t)word, (uint64_t)value, 0, 0); }
void __yos_wake(int* word, int count) { _sc(70, 4, (uint64_t)word, (uint64_t)count, 0, 0); }
