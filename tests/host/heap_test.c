/* user/lib/heap.c against a pretend SYS_SBRK. */
#define _GNU_SOURCE
#include <linux/futex.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
static unsigned char arena[8 << 20] __attribute__((aligned(4096)));
static size_t brk_now, limit = sizeof arena;
static void* fake_sbrk(int64_t d) {
    if (d > 0 && (size_t)d > limit - brk_now) return (void*)-1;
    if (d < 0 && (size_t)-d > brk_now) return (void*)-1;
    void* old = arena + brk_now; brk_now += d; return old;
}
#define HEAP_SBRK(d) fake_sbrk(d)
/* the lock's sleep and wake are Linux's futex here */
#define MUTEX_HOST
static void mutex_wait(int* w, int v) { syscall(SYS_futex, w, FUTEX_WAIT_PRIVATE, v, NULL, NULL, 0); }
static void mutex_wake(int* w, int n) { syscall(SYS_futex, w, FUTEX_WAKE_PRIVATE, n, NULL, NULL, 0); }
#define malloc yos_malloc
#define free yos_free
#define calloc yos_calloc
#define realloc yos_realloc
#include "user/lib/heap.c"

static int fails = 0;
static void check(const char* what, int ok) { printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) fails++; }

static void* churn(void* arg) {
    unsigned char* p[32] = {0}; size_t len[32];
    unsigned char tag = (unsigned char)(long)arg;
    unsigned seed = 99u * tag;
    long bad = 0;
    for (int step = 0; step < 40000; step++) {
        int i = rand_r(&seed) % 32;
        size_t n = 1 + (size_t)(rand_r(&seed) % 2000);
        if (p[i]) for (size_t k = 0; k < len[i]; k++) if (p[i][k] != tag) { bad = 1; break; }
        if (p[i] && rand_r(&seed) % 2) { yos_free(p[i]); p[i] = 0; continue; }
        unsigned char* q = p[i] ? yos_realloc(p[i], n) : yos_malloc(n);
        if (!q) { bad = 1; break; }
        memset(q, tag, n); p[i] = q; len[i] = n;
    }
    for (int i = 0; i < 32; i++) yos_free(p[i]);
    return (void*)bad;
}

int main(void) {
    enum { N = 200 };
    static unsigned char* p[N]; static size_t len[N];
    int intact = 1, aligned = 1;
    srand(7);
    for (int step = 0; step < 100000; step++) {
        int i = rand() % N;
        if (p[i]) for (size_t k = 0; k < len[i]; k++) if (p[i][k] != (unsigned char)i) intact = 0;
        size_t n = 1 + (size_t)(rand() % (rand() % 50 ? 500 : 60000));
        if (p[i] && rand() % 3) { yos_free(p[i]); p[i] = 0; continue; }
        unsigned char* q = p[i] ? yos_realloc(p[i], n) : yos_malloc(n);
        if (!q) continue;
        if (p[i]) for (size_t k = 0; k < (n < len[i] ? n : len[i]); k++) if (q[k] != (unsigned char)i) intact = 0;
        if ((uintptr_t)q % 16) aligned = 0;
        p[i] = q; len[i] = n; memset(q, i, n);
    }
    check("100000 random malloc / realloc / free: no block overwrites another", intact);
    check("every block is 16-byte aligned", aligned);
    for (int i = 0; i < N; i++) yos_free(p[i]);
    check("after freeing everything, less than 1 MB stays reserved", brk_now < (1 << 20) + 65536);
    unsigned char* big = yos_malloc(5 << 20);
    yos_free(big);
    check("a large block freed at the top goes back to the system", big && brk_now < (1 << 20) + 65536);
    check("too large, and an overflowing calloc, return 0", !yos_malloc(64 << 20) && !yos_calloc((size_t)-1, 2));
    limit = brk_now + 1000;
    size_t before = brk_now;
    void* small = yos_malloc(900);
    check("near the limit it still serves what fits", small && brk_now >= before);
    limit = sizeof arena;
    unsigned char* d = yos_malloc(100); memset(d, 0xEE, 100); yos_free(d);
    unsigned char* z = yos_calloc(10, 10); int zero = z != 0; for (int i = 0; zero && i < 100; i++) if (z[i]) zero = 0;
    check("calloc memory is zero", zero);
    pthread_t th[8]; void* res; int clean = 1;
    for (long i = 0; i < 8; i++) pthread_create(&th[i], 0, churn, (void*)(i + 1));
    for (int i = 0; i < 8; i++) { pthread_join(th[i], &res); if (res) clean = 0; }
    check("8 threads allocating at once: no block overwrites another", clean);
    return fails ? 1 : 0;
}
