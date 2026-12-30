#ifndef USER_THREAD_H
#define USER_THREAD_H
/* Threads. All threads of a program share its memory, terminal and sound stream; each has its own stack (256 KB,
 * overflowing it crashes the program) and floating point registers. The scheduler switches between them at any
 * moment. When main returns, or any thread crashes, the whole program ends.
 *
 *   int  thread_create(long (*fn)(void*), void* arg)   -> thread id > 0, or -1 (16 at once, unjoined ones included)
 *   int  thread_join(int id, long* result)             -> 0 when it has ended (result may be 0), or -1
 *   void thread_exit(long result)                      same as returning from fn
 *
 * NOT thread-safe yet: malloc / free / realloc / calloc (lib/heap.h). Call them from one thread only. */
#include "syscall.h"

#define SYS_THREAD 70

static inline void thread_exit(long result) { _sc(SYS_THREAD, 1, (uint64_t)result, 0, 0, 0); }

/* entered with fn and arg on a new, 16-byte aligned stack */
__asm__(".text\n"
        "__thread_stub:\n"
        "    pop %rax\n"               /* fn */
        "    pop %rdi\n"               /* arg */
        "    call *%rax\n"
        "    mov %rax, %rdx\n"
        "    mov $70, %rax\n"          /* SYS_THREAD */
        "    mov $1, %rdi\n"           /* THREAD_EXIT */
        "    mov %rdx, %rsi\n"
        "    syscall\n"
        "1:  jmp 1b\n");
extern void __thread_stub(void);

static inline int thread_create(long (*fn)(void*), void* arg) {
    return (int)_sc(SYS_THREAD, 0, (uint64_t)__thread_stub, (uint64_t)fn, (uint64_t)arg, 0);
}
static inline int thread_join(int id, long* result) {
    return (int)_sc(SYS_THREAD, 2, (uint64_t)id, (uint64_t)result, 0, 0);
}
#endif
