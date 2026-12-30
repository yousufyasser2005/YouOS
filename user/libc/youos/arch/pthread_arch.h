/* musl finds its per-thread block through the fs register, which YouOS does not set up. There is one stand-in block
 * for the whole program (youos/runtime.c): it only supplies the locale. */
extern char __yos_tp[];
static inline uintptr_t __get_tp(void) { return (uintptr_t)__yos_tp; }
#define MC_PC gregs[REG_RIP]
