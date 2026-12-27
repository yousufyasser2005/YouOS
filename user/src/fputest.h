/* The part of fputest that needs exact control of the registers (also run on the host by tests/host/fpu_test.c).
 * One block of assembly loads all 16 XMM registers, MXCSR, the x87 control word and one x87 value, then gives
 * up the CPU and spins, then stores everything again. The compiler cannot touch a register in between. */
typedef struct {
    unsigned long long xmm[16][2];
    unsigned int   mxcsr;
    unsigned short fcw;
    unsigned long long st0;
} FpRegs;

#ifndef FPT_YIELD_NR
#define FPT_YIELD_NR 4                /* SYS_YIELD */
#endif

static void fpt_pattern(FpRegs* r, unsigned long long seed) {
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 2; j++) r->xmm[i][j] = seed ^ (0x0101010101010101ULL * (unsigned)(i * 2 + j + 1));
    r->mxcsr = 0x1F80 | ((seed & 1) ? 0x2000 : 0x4000);            /* round down / round up */
    r->fcw   = (unsigned short)(0x037F | ((seed & 1) ? 0x0400 : 0x0800));
    r->st0   = 1000000 + seed % 1000;
}

/* returns 1 if every register still holds what was loaded */
static int fpt_hold(const FpRegs* in, unsigned long long spins) {
    FpRegs out;
    unsigned int old_mx; unsigned short old_cw;
    unsigned long long n = spins ? spins : 1, sys = FPT_YIELD_NR;
    __asm__ volatile (
        "stmxcsr %[omx]\n\t" "fnstcw %[ocw]\n\t"
        "ldmxcsr 256(%[in])\n\t" "fldcw 260(%[in])\n\t" "fildq 264(%[in])\n\t"
        ".irp i,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15\n\t" "movdqu \\i*16(%[in]),%%xmm\\i\n\t" ".endr\n\t"
        "syscall\n\t"
        "1: dec %[n]\n\t" "jnz 1b\n\t"
        ".irp i,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15\n\t" "movdqu %%xmm\\i,\\i*16(%[out])\n\t" ".endr\n\t"
        "stmxcsr 256(%[out])\n\t" "fnstcw 260(%[out])\n\t" "fistpq 264(%[out])\n\t"
        "ldmxcsr %[omx]\n\t" "fldcw %[ocw]\n\t"
        : [n] "+r"(n), "+a"(sys), [omx] "=m"(old_mx), [ocw] "=m"(old_cw)
        : [in] "r"(in), [out] "r"(&out)
        : "rcx", "r11", "memory", "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7",
          "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15");
    for (int i = 0; i < 16; i++)
        for (int j = 0; j < 2; j++) if (out.xmm[i][j] != in->xmm[i][j]) return 0;
    return out.mxcsr == in->mxcsr && out.fcw == in->fcw && out.st0 == in->st0;
}

_Static_assert(__builtin_offsetof(FpRegs, mxcsr) == 256 && __builtin_offsetof(FpRegs, fcw) == 260 &&
               __builtin_offsetof(FpRegs, st0) == 264, "the offsets used in the assembly");
