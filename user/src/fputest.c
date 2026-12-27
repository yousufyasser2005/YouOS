#include "../lib/syscall.h"
#include "fputest.h"

/* fputest -- two processes do float math at the same time and check that neither sees the other's x87 / SSE
 * registers. In a terminal window: "run fputest". It starts its own second process; each prints one result.
 * (The same lines go to the serial log.) */
static uint64_t ulen(const char* s) { uint64_t n = 0; while (s[n]) n++; return n; }
static void say(const char* s) { sys_write(1, s, ulen(s)); sys_dbglog(s, ulen(s)); }

static unsigned int get_mxcsr(void) { unsigned int m; __asm__ volatile("stmxcsr %0" : "=m"(m)); return m; }
static unsigned short get_fcw(void) { unsigned short w; __asm__ volatile("fnstcw %0" : "=m"(w)); return w; }
static void set_mxcsr(unsigned int m) { __asm__ volatile("ldmxcsr %0" : : "m"(m)); }

/* 1/(1*2) + 1/(2*3) + ... = n/(n+1) */
static int sum_ok(int n) {
    double s = 0;
    for (int i = 1; i <= n; i++) {
        s += 1.0 / ((double)i * (i + 1));
        if ((i & 0xFFFF) == 0) sys_yield();          /* switch away with a partial sum in a register */
    }
    double d = s - (double)n / (n + 1);
    return d < 1e-9 && d > -1e-9;
}

int main(void) {
    char arg[8]; arg[0] = 0;
    sys_get_exec_arg(arg, sizeof(arg));
    int child = arg[0] == 'b';
    int clean = get_mxcsr() == 0x1F80 && get_fcw() == 0x037F;

    int64_t other = 0;
    if (!child) {
        set_mxcsr(0x7F80);                           /* the second process must not inherit this */
        other = sys_spawn_tty_arg("fputest", "b");
        set_mxcsr(0x1F80);
        if (other <= 0) { say("fputest: FAIL, could not start the second process\n"); return 1; }
    }

    FpRegs r;
    fpt_pattern(&r, child ? 0xBBBB000000000002ULL : 0xAAAA000000000001ULL);
    int bad = 0;
    for (int i = 0; i < 200; i++) if (!fpt_hold(&r, 1000)) bad++;          /* switches by yielding */
    for (int i = 0; i < 20; i++)  if (!fpt_hold(&r, 100000000)) bad++;     /* switches by the timer */
    int math = sum_ok(20000000);

    if (!clean)     say(child ? "fputest B: FAIL, did not start with clean registers\n" : "fputest A: FAIL, did not start with clean registers\n");
    else if (bad)   say(child ? "fputest B: FAIL, registers changed under it\n" : "fputest A: FAIL, registers changed under it\n");
    else if (!math) say(child ? "fputest B: FAIL, wrong float result\n" : "fputest A: FAIL, wrong float result\n");
    else            say(child ? "fputest B: PASS\n" : "fputest A: PASS\n");

    if (!child) while (sys_wait_nonblock(other) == -2) sys_sleep(10);
    return 0;
}
