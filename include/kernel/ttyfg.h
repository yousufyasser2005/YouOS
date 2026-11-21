#ifndef KERNEL_TTYFG_H
#define KERNEL_TTYFG_H
#include <stdint.h>

/*
 * Terminals and their foreground jobs.
 *
 * A terminal window is backed by one process, its OWNER (normally the shell): the two IPC queues
 * term_out_<pid> / term_in_<pid> carry everything it prints and every key typed into the window.
 *
 * A program the shell runs with "run" is spawned in terminal-inheriting mode: it gets tty_pid = the
 * owner's pid, and its stdout / stdin then use the OWNER's queues -- it prints into the same window
 * and reads what is typed there (the shell is waiting, not reading). Such a child, and anything it
 * starts in turn, shares the owner's tty_pid, so every descendant is attached to the same terminal.
 *
 * The FOREGROUND JOB of a terminal is the newest live process that is attached to it, either by
 * inheriting the terminal (tty_pid == owner) or because the owner started it with "exec"
 * (parent_pid == owner). The desktop asks for it (SYS_TTYFG) when Ctrl+C is pressed in the window and
 * kills it, exactly like a Unix terminal driver delivering an interrupt to its foreground job.
 *
 * Everything here is pure, so it is compiled into the host test (tests/host/ttyfg_test.c) as well as
 * the kernel. tty_proc_t is a small snapshot of one process; the scheduler fills an array of them.
 */
typedef struct {
    uint32_t pid;
    uint32_t parent_pid;
    uint32_t tty_pid;        /* 0 = not attached to a terminal by inheritance */
    int      alive;          /* not PROCESS_DEAD */
} tty_proc_t;

/* the pid whose queues a process reads and writes: its own, or its terminal owner's */
static inline uint32_t tty_owner(uint32_t pid, uint32_t tty_pid) { return tty_pid ? tty_pid : pid; }

/* is `p` a live job of the terminal owned by `owner` (the owner itself is not a job of its own terminal)? */
static inline int tty_attached(const tty_proc_t* p, uint32_t owner) {
    return owner != 0 && p->alive && p->pid != owner && (p->tty_pid == owner || p->parent_pid == owner);
}
/* must `p` die together with the owner of its terminal? Only processes that inherited the terminal: they
 * would otherwise keep writing into queues that no longer exist. (A plain "exec" child is not attached to
 * the queues, and is reaped by the existing orphan sweep.) */
static inline int tty_dies_with(const tty_proc_t* p, uint32_t owner) {
    return owner != 0 && p->alive && p->pid != owner && p->tty_pid == owner;
}
/* the foreground job: the newest (highest pid) live process attached to the terminal, or 0 if there is none */
static inline uint32_t tty_foreground(const tty_proc_t* t, int n, uint32_t owner) {
    uint32_t best = 0;
    for (int i = 0; i < n; i++) if (tty_attached(&t[i], owner) && t[i].pid > best) best = t[i].pid;
    return best;
}

#endif
