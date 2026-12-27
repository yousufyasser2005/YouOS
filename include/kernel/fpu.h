#ifndef KERNEL_FPU_H
#define KERNEL_FPU_H
/* x87 / SSE registers of user programs.
 *
 * The kernel is built with -mgeneral-regs-only, so kernel code never touches these registers: what a program
 * left in them stays there through system calls and interrupts, and only a process switch has to save and
 * restore them (switch_to in proc/scheduler.c). AVX is not enabled (no OSXSAVE): user code is SSE2 only.
 * Everything but fpu_cpu_init() is unprivileged, so tests/host/fpu_test.c runs it for real. */
#include <stdint.h>

#define FPU_STATE_SIZE   512            /* the FXSAVE area */
#define FPU_STATE_ALIGN  16
#define FPU_FCW_DEFAULT  0x037F         /* x87: every exception masked, 64-bit precision, round to nearest */
#define FPU_MXCSR_DEFAULT 0x1F80        /* SSE: every exception masked, round to nearest */

/* The image a new program starts from: empty x87 stack, zeroed XMM registers, default control words.
 * Nothing of another process is in it. */
static inline void fpu_state_init(uint8_t* area) {
    for (int i = 0; i < FPU_STATE_SIZE; i++) area[i] = 0;
    area[0]  = (uint8_t)(FPU_FCW_DEFAULT & 0xFF);
    area[1]  = (uint8_t)(FPU_FCW_DEFAULT >> 8);
    area[24] = (uint8_t)(FPU_MXCSR_DEFAULT & 0xFF);
    area[25] = (uint8_t)(FPU_MXCSR_DEFAULT >> 8);
}

static inline void fpu_save(uint8_t* area) {
    __asm__ volatile ("fxsave64 (%0)" : : "r"(area) : "memory");
}

static inline void fpu_restore(const uint8_t* area) {
    __asm__ volatile ("fxrstor64 (%0)" : : "r"(area) : "memory");
}

/* Let ring 3 use x87 and SSE. Every x86_64 CPU has FXSR and SSE2, so there is nothing to probe. */
static inline void fpu_cpu_init(void) {
    uint64_t cr0, cr4;
    __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
    cr0 &= ~((1ULL << 2) | (1ULL << 3));          /* EM = 0 (no emulation), TS = 0 (no lazy switching) */
    cr0 |=  (1ULL << 1) | (1ULL << 5);            /* MP, NE (x87 errors arrive as exception 16) */
    __asm__ volatile ("mov %0, %%cr0" : : "r"(cr0));
    __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));
    cr4 |= (1ULL << 9) | (1ULL << 10);            /* OSFXSR, OSXMMEXCPT */
    __asm__ volatile ("mov %0, %%cr4" : : "r"(cr4));
    __asm__ volatile ("fninit");
}
#endif
