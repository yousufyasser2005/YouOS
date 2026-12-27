#ifndef KERNEL_UHEAP_H
#define KERNEL_UHEAP_H
/* The user heap: memory a running program asks for (SYS_SBRK). Each process has one region that starts at
 * USER_HEAP_BASE and ends at its "break"; SYS_SBRK moves the break and the kernel maps or frees whole pages.
 * The region is above the 1 GB identity map, so it never hides physical memory from the kernel. */
#include <kernel/vmm.h>
#include <stdint.h>

#define USER_HEAP_BASE      0x200000000ULL          /* 8 GB */
#define USER_HEAP_MAX       (128ULL << 20)          /* per process */
#define UHEAP_KEEP_FREE     2048                    /* pages (8 MB) a heap never takes: the kernel needs them */
#define UHEAP_FAIL          ((uint64_t)-1)

/* Move the break by `delta` bytes. Returns the old break, or UHEAP_FAIL with nothing changed. New bytes read
 * as zero. `*brk` is 0 for a process that has no heap yet. */
uint64_t uheap_sbrk(address_space_t* as, uint64_t* brk, int64_t delta);
/* Free every heap page of a dead process (its page tables go with vmm_destroy_user_as). */
void uheap_free(address_space_t* as, uint64_t* brk);
#endif
