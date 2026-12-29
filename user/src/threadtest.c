/* threadtest -- threads on the running system. In a terminal window: "run threadtest". Takes a few seconds and
 * prints one line at the end (also in the serial log). It starts copies of itself with an argument for the cases
 * that end a whole program. */
#include "../lib/syscall.h"
#include "../lib/thread.h"
#include "../lib/mutex.h"
#include "../lib/heap.h"

static uint64_t ulen(const char* s) { uint64_t n = 0; while (s[n]) n++; return n; }
static void say(const char* s) { sys_write(1, s, ulen(s)); sys_dbglog(s, ulen(s)); }
static int failed(const char* why) { say("threadtest: FAIL, "); say(why); say("\n"); return 1; }

static volatile long counter;
static volatile int stop;
static volatile long spun[4];
static int main_pid;

/* shares memory and the process id with main; returns a value */
static long adder(void* arg) {
    if (sys_getpid() != main_pid) return -1;
    for (int i = 0; i < 1000; i++) { __atomic_add_fetch(&counter, 1, __ATOMIC_SEQ_CST); if (i % 100 == 0) sys_yield(); }
    return (long)arg * 10;
}
/* never gives the CPU away: only preemption lets the others run */
static long spinner(void* arg) { while (!stop) spun[(long)arg]++; return 0; }
static long waiter(void* arg) { while (!stop) sys_yield(); return (long)arg; }
/* each thread has its own floating point registers */
static long keeps_xmm(void* arg) {
    uint64_t mine = 0x1111111111111111ULL * (uint64_t)(long)arg, now = 0;
    __asm__ volatile("movq %0, %%xmm7" : : "r"(mine));
    for (int i = 0; i < 300; i++) {
        sys_yield();
        __asm__ volatile("movq %%xmm7, %0" : "=r"(now));
        if (now != mine) return 0;
    }
    return 1;
}
static long execs(void* arg) { (void)arg; return (long)sys_exec_arg("threadtest", "q"); }
static long grows(void* arg) { (void)arg; char* p = sys_sbrk(8192); p[0] = 42; return (long)p; }
static int deeper(int n) { volatile char b[1024]; b[0] = (char)n; return n ? deeper(n - 1) + b[0] : 0; }
static long overflows(void* arg) { (void)arg; return deeper(100000); }
static long exits(void* arg) { (void)arg; sys_sleep(5); sys_exit(0); return 0; }
static char arg_data[16];
static long writes(void* arg) {
    static char data[8192];
    const char* name = (long)arg ? "/ycfs/.threadtest1" : "/ycfs/.threadtest2";
    for (;;) sys_save_file((unsigned long long)name, (unsigned long long)data, sizeof(data));
    return 0;
}

static mutex_t lock = MUTEX_INIT, never = MUTEX_INIT;
static long guarded;
static volatile long took[2];
/* a read, a pause and a write: without the lock the threads would lose each other's counts */
static long counts(void* arg) {
    for (int i = 0; i < 2000; i++) {
        mutex_lock(&lock);
        long v = guarded;
        if ((i + (long)arg) % 50 == 0) sys_yield(); else for (volatile int k = 0; k < 2000; k++) { }
        guarded = v + 1;
        mutex_unlock(&lock);
    }
    return 0;
}
static long hammers(void* arg) { while (!stop) { mutex_lock(&lock); took[(long)arg]++; mutex_unlock(&lock); } return 0; }
static long blocks(void* arg) { (void)arg; mutex_lock(&never); return 0; }   /* asleep for good: main holds it */

/* every block must keep what its owner wrote while the others allocate, grow and free around it */
static long allocates(void* arg) {
    unsigned char* p[16]; size_t len[16];
    unsigned char tag = (unsigned char)(long)arg;
    unsigned int seed = 12345u * tag;
    for (int i = 0; i < 16; i++) p[i] = 0;
    for (int step = 0; step < 3000; step++) {
        seed = seed * 1103515245u + 12345u;
        int i = (int)((seed >> 8) % 16);
        size_t n = 1 + (seed >> 12) % 3000;
        if (p[i]) for (size_t k = 0; k < len[i]; k++) if (p[i][k] != tag) return 0;
        if (p[i] && (seed & 1)) { free(p[i]); p[i] = 0; continue; }
        unsigned char* q = p[i] ? realloc(p[i], n) : malloc(n);
        if (!q) return 0;
        for (size_t k = 0; k < n; k++) q[k] = tag;
        p[i] = q; len[i] = n;
    }
    for (int i = 0; i < 16; i++) free(p[i]);
    return 1;
}

static int child(char what) {
    if (what == 'q') return 0;
    if (what == 'm') {                                     /* main returns while threads run, sleep and wait */
        mutex_lock(&never); thread_create(blocks, 0);
        thread_create(spinner, (void*)0); thread_create(waiter, 0); thread_create(spinner, (void*)1);
        sys_sleep(5);
        return 0;
    }
    if (what == 'c') { thread_create(waiter, 0); thread_create(overflows, 0); for (;;) sys_yield(); }
    if (what == 'x') { thread_create(exits, 0); for (;;) sys_yield(); }
    if (what == 'd') {                                     /* main returns while threads are writing to the disk */
        if (sys_save_file((unsigned long long)"/ycfs/.threadtest1", (unsigned long long)arg_data, 16) < 0) return 1;
        thread_create(writes, (void*)0); thread_create(writes, (void*)1);
        sys_sleep(30);
        return 0;
    }
    mutex_lock(&never); thread_create(blocks, 0); thread_create(spinner, (void*)0); thread_create(waiter, 0);   /* 'k': runs until killed */
    for (;;) sys_yield();
}

/* starts a child, and returns how it ended (0 clean, 2 crashed), or -1 */
static long run_child(const char* what, int kill_it) {
    long c = sys_spawn_tty_arg("threadtest", what);
    if (c <= 0) return -1;
    if (kill_it) { sys_sleep(20); if (sys_kill((int)c) != 0) return -1; }
    uint64_t t0 = sys_ticks();
    long rc;
    while ((rc = sys_wait_nonblock(c)) == -2) { if (sys_ticks() - t0 > 1500) return -1; sys_yield(); }
    return rc;
}

static int all_children(void) {
    if (run_child("m", 0) != 0) return failed("returning from main did not end the program and its threads");
    if (run_child("c", 0) != 2) return failed("a thread's stack overflow did not end its program as a crash");
    if (run_child("x", 0) != 0) return failed("exit from a thread did not end the program");
    if (run_child("k", 1) != 0) return failed("a program with threads could not be killed");
    if (run_child("d", 0) != 0) return failed("a program writing to the disk from threads did not end");
    return 0;
}

int main(void) {
    char arg[8]; arg[0] = 0;
    sys_get_exec_arg(arg, sizeof(arg));
    if (arg[0]) return child(arg[0]);
    main_pid = sys_getpid();
    int t[20]; long r;

    say("threadtest: running\n");
    for (int i = 0; i < 4; i++) if ((t[i] = thread_create(adder, (void*)(long)(i + 1))) <= 0) return failed("could not create a thread");
    for (int i = 0; i < 4; i++) if (thread_join(t[i], &r) != 0 || r != (i + 1) * 10) return failed("join did not give the thread's result");
    if (counter != 4000) return failed("the threads do not share memory");
    if (thread_join(t[0], &r) != -1 || thread_join(main_pid, &r) != -1 || thread_join(9999, &r) != -1) return failed("a bad join was accepted");

    for (int i = 0; i < 3; i++) t[i] = thread_create(spinner, (void*)(long)i);
    sys_sleep(50);
    stop = 1;
    for (int i = 0; i < 3; i++) thread_join(t[i], 0);
    if (!spun[0] || !spun[1] || !spun[2]) return failed("a thread that never yields kept the others out");

    for (int i = 0; i < 4; i++) t[i] = thread_create(keeps_xmm, (void*)(long)(i + 1));
    for (int i = 0; i < 4; i++) if (thread_join(t[i], &r) != 0 || r != 1) return failed("threads mixed up their floating point registers");

    for (int round = 0; round < 3; round++) {
        stop = 0;
        for (int i = 0; i < 16; i++) if ((t[i] = thread_create(waiter, (void*)(long)i)) <= 0) return failed("could not have 16 threads");
        if (thread_create(waiter, 0) != -1) return failed("a 17th thread was accepted");
        stop = 1;
        for (int i = 0; i < 16; i++) if (thread_join(t[i], &r) != 0 || r != i) return failed("join failed with 16 threads");
    }

    stop = 0;   /* one thread waits for a program while its neighbour in the scheduler's ring keeps running */
    int e = thread_create(execs, 0), w = thread_create(waiter, 0);
    if (thread_join(e, &r) != 0 || r != 0) return failed("running a program from a thread failed");
    stop = 1; thread_join(w, 0);

    char* before = sys_sbrk(0);
    int g = thread_create(grows, 0);
    if (thread_join(g, &r) != 0 || (char*)r != before || (char*)sys_sbrk(0) != before + 8192 || before[0] != 42) return failed("threads do not share the heap");
    sys_sbrk(-8192);

    for (int i = 0; i < 4; i++) t[i] = thread_create(counts, (void*)(long)i);
    for (int i = 0; i < 4; i++) thread_join(t[i], 0);
    if (guarded != 8000) return failed("the mutex let two threads in at once");
    mutex_lock(&lock);
    if (mutex_trylock(&lock)) return failed("trylock took a taken mutex");
    int b = thread_create(counts, 0);
    sys_sleep(5);
    if (guarded != 8000) return failed("a thread got past a locked mutex");
    mutex_unlock(&lock);
    if (thread_join(b, 0) != 0 || guarded != 10000) return failed("a sleeping thread was not woken");
    stop = 0;
    for (int i = 0; i < 2; i++) t[i] = thread_create(hammers, (void*)(long)i);
    sys_sleep(50);
    stop = 1;
    for (int i = 0; i < 2; i++) thread_join(t[i], 0);
    if (!took[0] || !took[1]) return failed("one thread never got a busy mutex");

    for (int i = 0; i < 4; i++) t[i] = thread_create(allocates, (void*)(long)(i + 1));
    for (int i = 0; i < 4; i++) if (thread_join(t[i], &r) != 0 || r != 1) return failed("threads using malloc damaged each other's memory");

    if (all_children()) return 1;                          /* the first round also makes the one-time allocations */
    uint64_t free_before = sys_meminfo();
    for (int i = 0; i < 3; i++) if (all_children()) return 1;
    if (sys_meminfo() + 256 < free_before) return failed("memory of ended programs with threads was not freed");

    sys_unlink("/ycfs/.threadtest1"); sys_unlink("/ycfs/.threadtest2");
    say("threadtest: OK\n");
    return 0;
}
