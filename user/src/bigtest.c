/* bigtest -- a large program on the running system: 20 MB of data, deep stacks, and the kernel working meanwhile.
 * "run bigtest" in a terminal window. It starts copies of itself. */
#include "../lib/syscall.h"
#include "../lib/thread.h"
#include "../lib/net.h"

static uint64_t ulen(const char* s) { uint64_t n = 0; while (s[n]) n++; return n; }
static void say(const char* s) { sys_write(1, s, ulen(s)); sys_dbglog(s, ulen(s)); }
static int failed(const char* why) { say("bigtest: FAIL, "); say(why); say("\n"); return 1; }

#define BIG (20u << 20)
static unsigned char big[BIG];
static unsigned char pattern(uint32_t i) { return (unsigned char)(i * 7 + (i >> 12)); }
static int check(void) { for (uint32_t i = 0; i < BIG; i += 509) if (big[i] != pattern(i)) return 0; return 1; }

/* about 1 KB of stack a level */
static int deep(int n) {
    volatile unsigned char b[1000];
    b[0] = (unsigned char)n; b[999] = (unsigned char)(n >> 8);
    int below = n ? deep(n - 1) : 0;
    return below + (b[0] == (unsigned char)n && b[999] == (unsigned char)(n >> 8));
}
static long thread_deep(void* arg) { (void)arg; return deep(200) == 201; }

int main(void) {
    char arg[8]; arg[0] = 0;
    sys_get_exec_arg(arg, sizeof(arg));
    if (arg[0] == 'o') return deep(1500) == 0;             /* more than the stack: must crash */
    if (arg[0] == 'c') { big[BIG - 1] = 1; return deep(900) != 901; }

    say("bigtest: running\n");
    if ((uint64_t)big < 0x40000000u || (uint64_t)arg >= 0x80000000u || (uint64_t)arg < 0x7FE00000u) return failed("not where the memory layout says");
    for (uint32_t i = 0; i < BIG; i++) if (big[i]) return failed("its data did not start as zeros");
    for (uint32_t i = 0; i < BIG; i++) big[i] = pattern(i);
    if (deep(900) != 901) return failed("900 KB of stack did not hold");
    long r = 0;
    int t = thread_create(thread_deep, 0);
    if (t <= 0 || thread_join(t, &r) != 0 || !r) return failed("200 KB of stack in a thread did not hold");

    /* the kernel working while this much memory is mapped: disk, network, other programs */
    static unsigned char back[65536];
    if (sys_save_file((unsigned long long)"/ycfs/.bigtest", (unsigned long long)(big + BIG - 65536), 65536) < 0) return failed("could not write a file");
    long fd = sys_open("/ycfs/.bigtest", 0);
    if (fd < 0 || sys_fread(fd, back, sizeof(back)) != sizeof(back)) return failed("could not read the file back");
    sys_close(fd);
    for (uint32_t i = 0; i < sizeof(back); i++) if (back[i] != pattern(BIG - 65536 + i)) return failed("the file came back changed");
    sys_unlink("/ycfs/.bigtest");
    uint8_t ip[4];
    int n = net_resolve("github.com", ip);
    if (n != NET_OK && n != NET_NO_NETWORK) say("bigtest: note, the name lookup did not succeed\n");

    uint64_t free_before = 0;
    for (int round = 0; round < 4; round++) {
        long c = sys_spawn_tty_arg("bigtest", "c"), rc;
        if (c <= 0) return failed("could not start a second large program");
        while ((rc = sys_wait_nonblock(c)) == -2) sys_yield();
        if (rc != 0) return failed("the second program failed");
        if (round == 0) free_before = sys_meminfo();       /* after the one-time allocations */
    }
    if (sys_meminfo() + 256 < free_before) return failed("memory of ended programs was not freed");
    long c = sys_spawn_tty_arg("bigtest", "o"), rc;
    while ((rc = sys_wait_nonblock(c)) == -2) sys_yield();
    if (rc != 2) return failed("a stack overflow was not stopped");
    if (!check()) return failed("its data was damaged");
    say("bigtest: OK\n");
    return 0;
}
