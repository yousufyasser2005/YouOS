#include "../lib/syscall.h"
#include "../lib/heap.h"

/* heaptest -- the user heap on the running system. In a terminal window: "run heaptest".
 * It asks for memory, checks it, gives it back, then runs child processes that exit without freeing and checks
 * that the kernel got every page back. One line at the end (also in the serial log). */
static uint64_t ulen(const char* s) { uint64_t n = 0; while (s[n]) n++; return n; }
static void say(const char* s) { sys_write(1, s, ulen(s)); sys_dbglog(s, ulen(s)); }
static int failed(const char* why) { say("heaptest: FAIL, "); say(why); say("\n"); return 1; }

#define MB (1024 * 1024)

static void fill(unsigned char* p, size_t n, unsigned char v) { for (size_t i = 0; i < n; i += 512) p[i] = v; }
static int holds(const unsigned char* p, size_t n, unsigned char v) { for (size_t i = 0; i < n; i += 512) if (p[i] != v) return 0; return 1; }

int main(void) {
    char arg[8]; arg[0] = 0;
    sys_get_exec_arg(arg, sizeof(arg));
    if (arg[0] == 'c') {                                   /* child: take memory, use it, exit holding it */
        unsigned char* p = malloc(24 * MB);
        if (!p) return failed("child got no memory");
        if (!holds(p, 24 * MB, 0)) return failed("child's new memory is not zero");
        fill(p, 24 * MB, 0xCC);
        sys_yield();
        if (!holds(p, 24 * MB, 0xCC)) return failed("child's memory changed");
        return 0;
    }

    char* base = sys_sbrk(0);
    unsigned char* a = sys_sbrk(100);
    if ((char*)a != base) return failed("sbrk did not return the old end");
    for (int i = 0; i < 100; i++) { if (a[i]) return failed("new memory is not zero"); a[i] = 7; }
    sys_sbrk(-60); sys_sbrk(60);
    for (int i = 40; i < 100; i++) if (a[i]) return failed("memory given back and taken again is not zero");
    sys_sbrk(-100);
    if (sys_sbrk((int64_t)1 << 40) != (void*)-1 || sys_sbrk(-1) != (void*)-1) return failed("an impossible request was accepted");
    if (sys_sbrk(0) != base) return failed("a refused request moved the end");

    unsigned char* keep = malloc(8 * MB);
    unsigned char* big = malloc(48 * MB);
    if (!keep || !big) return failed("could not get 56 MB");
    fill(keep, 8 * MB, 0x5A); fill(big, 48 * MB, 0xA5);
    if (!holds(keep, 8 * MB, 0x5A) || !holds(big, 48 * MB, 0xA5)) return failed("memory does not hold what was written");
    uint64_t with_big = sys_meminfo();
    free(big);
    if (sys_meminfo() < with_big + 12000) return failed("free() of 48 MB did not give the pages back");

    uint64_t before = 0;
    for (int round = 0; round < 6; round++) {
        int64_t c = sys_spawn_tty_arg("heaptest", "c");
        if (c <= 0) return failed("could not start a child");
        int64_t rc;
        while ((rc = sys_wait_nonblock(c)) == -2) sys_yield();
        if (rc != 0) return failed("a child crashed");
        if (round == 0) before = sys_meminfo();            /* after one round, so one-time allocations are in */
    }
    if (sys_meminfo() + 512 < before) return failed("pages of finished programs were not freed");
    if (!holds(keep, 8 * MB, 0x5A)) return failed("a child changed the parent's memory");

    free(keep);
    say("heaptest: PASS\n");
    return 0;
}
