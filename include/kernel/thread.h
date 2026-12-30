#ifndef KERNEL_THREAD_H
#define KERNEL_THREAD_H
/* Threads. A thread is a process_t of its own (kernel stack, FPU state, scheduling) that runs in the address space
 * of its leader, the process it was made in: tgid = the leader's pid (a plain process is its own leader). What
 * belongs to the program as a whole -- heap, program image, terminal, exec argument, sound stream -- stays with the
 * leader. A program ends as a whole: exit, a crash or a kill end every thread, and its memory is freed only when the
 * last one is gone (one inside a kernel critical section finishes it first). */
#include <kernel/process.h>

#define THREADS_MAX        16                      /* per process besides the main one, unjoined ones included */
#define THREAD_STACK_BASE  0x300000000ULL          /* 12 GB, above the user heap */
#define THREAD_STACK_SPAN  0x100000ULL             /* one per MB: everything below the stack is an unmapped guard */
#define THREAD_STACK_SIZE  0x40000ULL              /* 256 KB */

process_t* process_leader(const process_t* p);
int        group_dead(uint32_t tgid);              /* no thread of it can run any more */
void       group_end(uint32_t tgid);               /* end every thread of it except the one running */
void       thread_died(process_t* t);              /* call once, right after marking t PROCESS_DEAD */
void       group_release(process_t* leader);       /* free the dead threads and their stacks (before the leader) */
int        thread_create(uint64_t stub, uint64_t fn, uint64_t arg);       /* tid, or -1 */
int        thread_join(uint32_t tid, uint64_t* value);                    /* 0, or -1: not a thread to join */
/* Sleep while the int at `addr` (in the caller's memory) equals `value`; return at once if it does not. Checking and
 * going to sleep cannot be separated: interrupts are off. thread_wake() wakes up to `count` sleepers of the same
 * program on `addr`, and returns how many. lib/mutex.h is built on these. */
int        thread_wait(const int* addr, int value);                        /* 0, or -1: bad address */
int        thread_wake(const int* addr, int count);
void       thread_exit(uint64_t value);            /* never returns; in the main thread it ends the program */
#endif
