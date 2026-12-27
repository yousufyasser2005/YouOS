/* Runs include/kernel/fpu.h and user/src/fputest.h for real (FXSAVE and FXRSTOR work in user mode). */
#include <stdio.h>
#include <string.h>
#include <kernel/fpu.h>
#define FPT_YIELD_NR 24               /* Linux sched_yield, which keeps the registers */
#include "user/src/fputest.h"

static int fails = 0;
static void check(const char* what, int ok) { printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }

static uint8_t a[FPU_STATE_SIZE] __attribute__((aligned(16))), b[FPU_STATE_SIZE] __attribute__((aligned(16)));
static uint8_t mine[FPU_STATE_SIZE] __attribute__((aligned(16)));

static void load(unsigned long long v, unsigned int mx) {
    __asm__ volatile ("movq %0, %%xmm0; movq %0, %%xmm15; ldmxcsr %1" : : "r"(v), "m"(mx) : "xmm0", "xmm15");
}

int main(void) {
    unsigned long long x0, x15; unsigned int mx; unsigned short cw;
    fpu_save(mine);
    memset(a, 0xEE, sizeof a); fpu_state_init(a);
    fpu_restore(a);
    __asm__ volatile ("movq %%xmm0, %0; movq %%xmm15, %1; stmxcsr %2; fnstcw %3" : "=r"(x0), "=r"(x15), "=m"(mx), "=m"(cw));
    fpu_restore(mine);
    check("a new program's image: zeroed XMM registers, default MXCSR and x87 control word",
          x0 == 0 && x15 == 0 && mx == FPU_MXCSR_DEFAULT && cw == FPU_FCW_DEFAULT);

    /* two "processes", switched the way switch_to() does it */
    fpu_state_init(a); fpu_state_init(b);
    int ok = 1;
    fpu_restore(a); load(1111, 0x3F80);
    for (int i = 0; i < 100; i++) {
        fpu_save(a); fpu_restore(b);
        if (i) { __asm__ volatile ("movq %%xmm0, %0; movq %%xmm15, %1; stmxcsr %2" : "=r"(x0), "=r"(x15), "=m"(mx)); if (x0 != 2222 || x15 != 2222 || mx != 0x5F80) ok = 0; }
        else load(2222, 0x5F80);
        fpu_save(b); fpu_restore(a);
        __asm__ volatile ("movq %%xmm0, %0; movq %%xmm15, %1; stmxcsr %2" : "=r"(x0), "=r"(x15), "=m"(mx));
        if (x0 != 1111 || x15 != 1111 || mx != 0x3F80) ok = 0;
    }
    fpu_restore(mine);
    check("save / restore keeps two processes' registers apart over 100 switches", ok);

    FpRegs r; fpt_pattern(&r, 0xAAAA000000000001ULL);
    int held = 1; for (int i = 0; i < 50; i++) if (!fpt_hold(&r, 1000)) held = 0;
    check("the block in fputest keeps all 16 XMM registers, MXCSR and x87 (no false alarm)", held);
    return fails ? 1 : 0;
}
