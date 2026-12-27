#ifndef KERNEL_KSPACE_H
#define KERNEL_KSPACE_H
/* The kernel reaches page tables and freshly allocated pages by their PHYSICAL address. A user address space
 * maps the program over part of that range (from 4 MB up), so such work must run on the kernel's own tables.
 * Interrupts stay off in between: a process switch would load the process's own CR3 again. */
#include <kernel/vmm.h>
#include <stdint.h>

typedef struct { uint64_t flags, cr3; } kspace_t;

static inline kspace_t kspace_enter(void) {
    kspace_t k;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(k.flags) : : "memory");
    __asm__ volatile ("mov %%cr3, %0" : "=r"(k.cr3));
    vmm_switch(&kernel_as);
    return k;
}

static inline void kspace_leave(kspace_t k) {
    __asm__ volatile ("mov %0, %%cr3" : : "r"(k.cr3) : "memory");
    if (k.flags & (1ULL << 9)) __asm__ volatile ("sti");
}
#endif
