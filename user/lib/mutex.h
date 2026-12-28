#ifndef USER_MUTEX_H
#define USER_MUTEX_H
/* A lock between the threads of one program. Taking a free one costs no system call; a thread that finds it taken
 * sleeps in the kernel until it is released.
 *
 *   static mutex_t m = MUTEX_INIT;
 *   mutex_lock(&m);  ...  mutex_unlock(&m);
 *   mutex_trylock(&m)   1 = now yours, 0 = somebody has it
 *
 * Not recursive: locking a mutex you hold hangs that thread. Unlock only what you locked, and not after the
 * thread has ended holding it: the others would wait for ever. */
#ifndef MUTEX_HOST                  /* tests/host/mutex_test.c supplies its own mutex_wait / mutex_wake */
#include "syscall.h"
/* sleep while *word == value (at once if it is not); wake up to `count` of this program's sleepers on word */
static inline void mutex_wait(int* word, int value) { _sc(70, 3, (uint64_t)word, (uint64_t)value, 0, 0); }
static inline void mutex_wake(int* word, int count) { _sc(70, 4, (uint64_t)word, (uint64_t)count, 0, 0); }
#endif

typedef struct { int state; } mutex_t;      /* 0 free, 1 taken, 2 taken and somebody may be asleep */
#define MUTEX_INIT { 0 }

static inline int mutex_trylock(mutex_t* m) {
    int free_ = 0;
    return __atomic_compare_exchange_n(&m->state, &free_, 1, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}
static inline void mutex_lock(mutex_t* m) {
    if (mutex_trylock(m)) return;
    while (__atomic_exchange_n(&m->state, 2, __ATOMIC_ACQUIRE) != 0) mutex_wait(&m->state, 2);
}
static inline void mutex_unlock(mutex_t* m) {
    if (__atomic_exchange_n(&m->state, 0, __ATOMIC_RELEASE) == 2) mutex_wake(&m->state, 1);
}
#endif
