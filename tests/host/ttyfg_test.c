#include <stdio.h>
#include <string.h>
#include "kernel/ttyfg.h"
static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)

static tty_proc_t T[16]; static int N;
static void reset(void) { N = 0; memset(T, 0, sizeof T); }
static void add(uint32_t pid, uint32_t parent, uint32_t tty, int alive) { T[N].pid = pid; T[N].parent_pid = parent; T[N].tty_pid = tty; T[N].alive = alive; N++; }
static uint32_t fg(uint32_t owner) { return tty_foreground(T, N, owner); }

int main(void) {
    setbuf(stdout, 0);
    printf("== terminal foreground job selection (kernel/ttyfg.h)\n");

    /* ---- which queues a process uses ---- */
    expect(tty_owner(7, 0) == 7, "a process that did not inherit a terminal uses its own queues");
    expect(tty_owner(9, 7) == 7, "a process attached to terminal 7 uses terminal 7's queues, not its own");
    expect(tty_owner(0, 0) == 0, "pid 0 with no terminal stays 0 (the old behaviour for the idle/kernel case)");

    /* ---- the foreground job ---- */
    reset(); add(1, 0, 0, 1); add(2, 1, 0, 1); add(5, 2, 0, 1);
    expect(fg(5) == 0, "a shell with no jobs has no foreground job");
    add(6, 5, 5, 1);
    expect(fg(5) == 6, "a job that inherited the terminal (tty_pid = shell) is the foreground job");
    expect(fg(6) == 0, "the job itself has no foreground job of its own");
    reset(); add(5, 2, 0, 1); add(8, 5, 0, 1);
    expect(fg(5) == 8, "a program started with exec (parent = shell, no inherited terminal) is the foreground job too");
    reset(); add(5, 2, 0, 1); add(6, 5, 5, 0);
    expect(fg(5) == 0, "a job that has already died is not the foreground job");
    reset(); add(5, 2, 0, 1); add(6, 5, 5, 1); add(9, 5, 5, 1); add(7, 5, 5, 1);
    expect(fg(5) == 9, "with several jobs the newest (highest pid) is the foreground one");
    reset(); add(5, 2, 0, 1); add(6, 5, 5, 1); add(9, 5, 5, 0);
    expect(fg(5) == 6, "...but a newer one that is dead does not hide an older live one");
    reset(); add(5, 2, 0, 1); add(6, 5, 5, 1); add(7, 6, 5, 1);
    expect(fg(5) == 7, "a grandchild (started by the job; it inherited the same terminal) counts, and is the newest");
    reset(); add(5, 2, 0, 1); add(6, 5, 5, 1); add(7, 6, 6, 1);
    expect(fg(5) == 6 && fg(6) == 7, "a process attached to the JOB's own queues belongs to the job, not to the shell");
    reset(); add(5, 2, 0, 1); add(6, 5, 5, 1);
    expect(fg(0) == 0, "owner 0 never matches anything");
    reset(); add(5, 2, 5, 1);
    expect(fg(5) == 0, "the owner is never reported as its own foreground job");
    reset(); add(3, 0, 0, 1); add(4, 0, 0, 1);
    expect(tty_attached(&T[0], 0) == 0 && tty_attached(&T[1], 0) == 0, "owner 0: unattached processes (parent 0, terminal 0) are not 'attached' to it");
    reset(); add(3, 0, 0, 1); add(4, 0, 0, 1); add(8, 0, 0, 1);
    expect(fg(0) == 0 && fg(3) == 0, "processes with parent 0 are not treated as children of owner 0");

    /* ---- several terminals open at once ---- */
    reset(); add(5, 2, 0, 1); add(6, 5, 5, 1);      /* terminal A: shell 5, job 6 */
    add(10, 2, 0, 1); add(11, 10, 10, 1);           /* terminal B: shell 10, job 11 */
    add(12, 10, 10, 1);                              /* terminal B has a newer job too */
    expect(fg(5) == 6, "terminal A's foreground job is its own job");
    expect(fg(10) == 12, "terminal B's foreground job is its own newest job (11 < 12)");
    reset(); add(5, 2, 0, 1); add(10, 2, 0, 1); add(11, 10, 10, 1);
    expect(fg(5) == 0 && fg(10) == 11, "a job on terminal B is never reported for terminal A");
    reset(); add(5, 2, 0, 1); add(20, 5, 0, 1); add(10, 2, 0, 1); add(21, 10, 10, 1);
    expect(fg(5) == 20 && fg(10) == 21, "an exec child of A and a run job of B stay with their own terminals");

    /* ---- which processes die with their terminal's owner ---- */
    reset(); add(5, 2, 0, 1); add(6, 5, 5, 1); add(7, 6, 5, 1); add(8, 5, 0, 1); add(9, 2, 0, 1); add(10, 9, 9, 1); add(11, 5, 5, 0);
    expect(tty_dies_with(&T[1], 5) && tty_dies_with(&T[2], 5), "jobs that inherited the terminal die with it (children and grandchildren)");
    expect(!tty_dies_with(&T[3], 5), "an exec child (parent = shell only) is left to the orphan sweep");
    expect(!tty_dies_with(&T[0], 5), "the owner itself is not killed twice");
    expect(!tty_dies_with(&T[5], 5) && !tty_dies_with(&T[4], 5), "another terminal's processes are untouched");
    expect(!tty_dies_with(&T[6], 5), "an already dead job needs no killing");
    expect(!tty_dies_with(&T[1], 0), "owner 0 kills nothing");
    expect(!tty_dies_with(&T[0], 0) && !tty_dies_with(&T[4], 0) && !tty_dies_with(&T[8 - 3], 0), "owner 0 would otherwise match every process whose terminal field is 0: it must kill none of them");
    { tty_proc_t odd = { 5, 2, 5, 1 };       /* impossible in practice: a process "attached to itself" */
      expect(!tty_dies_with(&odd, 5) && !tty_attached(&odd, 5), "a process is never its own job and never killed as its own terminal's job"); }
    expect(tty_attached(&T[3], 5) && tty_attached(&T[1], 5) && !tty_attached(&T[0], 5), "attached = inherited terminal OR started by the owner; never the owner itself");

    /* ---- a full table, as in the kernel (16 processes) ---- */
    reset(); add(1, 0, 0, 1); add(2, 1, 0, 1); add(3, 1, 0, 1);
    for (uint32_t p = 4; p <= 15; p++) add(p, 3, (p % 2) ? 3 : 0, 1);
    expect(fg(3) == 15 && N == 15, "a nearly full table: the newest attached process is found");
    T[N - 1].alive = 0;
    expect(fg(3) == 14, "...and when it dies the next newest takes over");

    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
