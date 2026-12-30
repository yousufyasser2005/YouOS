#ifndef KERNEL_UMEM_H
#define KERNEL_UMEM_H
/* Where a program's memory is. The kernel reaches physical memory through an identity map of the first GB, which
 * every address space shares; a program mapped there hides that piece of it. So programs start at 1 GB (user.ld).
 * Older binaries linked at 4 MB (mpy) still load, with that drawback.
 *
 *   0x040000000  program image (code, data, bss)          user/user.ld
 *   0x07FF00000  top of the main thread's stack            below: USER_STACK_SIZE, then nothing
 *   0x200000000  heap (kernel/uheap.h)
 *   0x300000000  thread stacks (kernel/thread.h)
 * Everything up to the stack fits in 32 bits, as before. */
#define USER_PROGRAM_BASE  0x40000000ULL
#define USER_STACK_TOP     0x7FF00000ULL
#define USER_STACK_SIZE    0x100000ULL          /* 1 MB */
#endif
