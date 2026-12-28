/* The real user/lib/mutex.h with real threads; the kernel's wait and wake are stood in for by Linux's futex, which
 * has the same contract. */
#define _GNU_SOURCE
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <sys/syscall.h>
#include <unistd.h>

static int sleeps, wakes;
static void mutex_wait(int* w, int v) { __atomic_add_fetch(&sleeps, 1, __ATOMIC_RELAXED); syscall(SYS_futex, w, FUTEX_WAIT_PRIVATE, v, NULL, NULL, 0); }
static void mutex_wake(int* w, int n) { __atomic_add_fetch(&wakes, 1, __ATOMIC_RELAXED); syscall(SYS_futex, w, FUTEX_WAKE_PRIVATE, n, NULL, NULL, 0); }
#define MUTEX_HOST
#include "../../user/lib/mutex.h"

static mutex_t m = MUTEX_INIT;
static long total, inside, broken;
static void* work(void* a) {
    for (int i = 0; i < 20000; i++) {
        mutex_lock(&m);
        if (inside++) broken++;
        long t = total; if (i % 64 == 0) sched_yield(); total = t + 1;
        inside--;
        mutex_unlock(&m);
    }
    return a;
}
int main(void) {
    int fails = 0;
#define OK(c, what) do { if (c) printf("  ok %s\n", what); else { printf("  FAIL %s\n", what); fails++; } } while (0)
    mutex_lock(&m); mutex_unlock(&m);
    OK(!sleeps && !wakes && m.state == 0, "a free lock needs no system call");
    OK(mutex_trylock(&m) && !mutex_trylock(&m), "trylock takes it once");
    mutex_unlock(&m);
    pthread_t t[8];
    for (int i = 0; i < 8; i++) pthread_create(&t[i], 0, work, 0);
    for (int i = 0; i < 8; i++) pthread_join(t[i], 0);
    OK(!broken && total == 160000, "8 threads: one at a time, nothing lost");
    OK(sleeps > 0 && m.state == 0, "they did sleep, and none was left asleep");
    printf(fails ? "FAILED\n" : "passed\n");
    return fails != 0;
}
