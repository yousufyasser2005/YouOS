/* What musl expects from the rest of itself: errno, locks, the locale, start and exit. */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "stdio_impl.h"
#include "locale_impl.h"
#include "pthread_impl.h"
#include "libc.h"
#include "sys.h"
#define MUTEX_HOST
static inline void mutex_wait(int* w, int v) { __yos_wait(w, v); }
static inline void mutex_wake(int* w, int n) { __yos_wake(w, n); }
#include "mutex.h"
#include "sys.h"

/* One errno for all threads. */
static int error_number;
int* __errno_location(void) { return &error_number; }
int* ___errno_location(void) { return &error_number; }          /* the name musl uses inside itself */

struct __pthread __yos_tp_block = { .tid = 1, .locale = C_LOCALE };
extern char __yos_tp[] __attribute__((alias("__yos_tp_block")));
struct __libc __libc;

/* stdio: one thread at a time per stream; taking a stream one already holds is allowed */
int __lockfile(FILE* f) {
    int me = __yos_thread();
    if (__atomic_load_n(&f->lockcount, __ATOMIC_RELAXED) == me) return 0;
    mutex_lock((mutex_t*)&f->lock);
    __atomic_store_n(&f->lockcount, me, __ATOMIC_RELAXED);
    return 1;
}
void __unlockfile(FILE* f) {
    __atomic_store_n(&f->lockcount, 0, __ATOMIC_RELAXED);
    mutex_unlock((mutex_t*)&f->lock);
}
void __lock(volatile int* l)   { mutex_lock((mutex_t*)l); }
void __unlock(volatile int* l) { mutex_unlock((mutex_t*)l); }

static void (*at_exit[32])(void);
static int n_at_exit;
int atexit(void (*f)(void)) { if (n_at_exit == 32) return -1; at_exit[n_at_exit++] = f; return 0; }
void __stdio_exit(void);
_Noreturn void exit(int status) {
    while (n_at_exit) at_exit[--n_at_exit]();
    __stdio_exit();                              /* what is still buffered */
    __yos_exit(status);
}
_Noreturn void _Exit(int status) { __yos_exit(status); }
/* ends as a crash does, so that whoever waits can tell */
_Noreturn void abort(void) { for (;;) __asm__ volatile("ud2"); }
char* getenv(const char* name) { (void)name; return 0; }

extern int main(int argc, char** argv);
/* argv[1] is the whole argument, not split into words */
_Noreturn void __yos_start(void) {
    static char arg[256], name[] = "program";
    static char* argv[3];
    __yos_args(arg, sizeof(arg));
    argv[0] = name; argv[1] = arg[0] ? arg : 0;
    exit(main(arg[0] ? 2 : 1, argv));
}
