/* Host test for include/kernel/hangdump.h: when the freeze detective speaks, and what it says. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/hangdump.h"
static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
static int has(const char* hay, const char* needle) { return strstr(hay, needle) != 0; }

static void proc(HdProc* p, uint32_t pid, const char* name, int state, uint32_t wfp, uint64_t chan, uint64_t wake, uint64_t cpu) {
    memset(p, 0, sizeof *p); p->pid = pid; strncpy(p->name, name, 31); p->state = state; p->waiting_for_pid = wfp; p->wait_chan = chan; p->wake_tick = wake; p->cpu_ticks = cpu;
}
#define LOCKCHAN 0xFFFF8000DEAD0000ull

int main(void) {
    setbuf(stdout, 0);
    printf("== when to speak (hd_step)\n");
    { HdState h; memset(&h, 0, sizeof h);
      expect(hd_step(&h, 1000, 0) == HD_NONE && hd_step(&h, 99999, 0) == HD_NONE, "a process that never called SYS_TICKS is never watched");
      expect(hd_step(&h, 1000, 900) == HD_NONE && hd_step(&h, 1099, 900) == HD_NONE, "up to 1.99 s without progress: silent");
      expect(hd_step(&h, 1100, 900) == HD_START, "at exactly 2 s (200 ticks): the report starts");
      expect(hd_step(&h, 1101, 900) == HD_NONE && hd_step(&h, 1500, 900) == HD_NONE && hd_step(&h, 2099, 900) == HD_NONE, "then silence until the reminder is due");
      expect(hd_step(&h, 2100, 900) == HD_REMIND, "10 s after the report (1000 ticks): a reminder");
      expect(hd_step(&h, 2101, 900) == HD_NONE && hd_step(&h, 3099, 900) == HD_NONE && hd_step(&h, 3100, 900) == HD_REMIND, "...and again every 10 s");
      expect(hd_step(&h, 3200, 3190) == HD_RECOVER, "when progress resumes: one 'running again' line");
      expect(hd_step(&h, 3201, 3190) == HD_NONE && hd_step(&h, 3300, 3290) == HD_NONE, "then silent again");
      expect(hd_step(&h, 3600, 3290) == HD_START, "a second stall is reported afresh");
      HdState g; memset(&g, 0, sizeof g);
      expect(hd_step(&g, 500, 600) == HD_NONE && hd_step(&g, 500, 501) == HD_NONE, "a progress tick 'in the future' (clock oddity) is not a stall");
      HdState k; memset(&k, 0, sizeof k); hd_step(&k, 1000, 700);
      expect(k.active && hd_step(&k, 1001, 0) == HD_NONE && !k.active, "if the process stops being watched mid-stall (last_progress 0), the state resets without a false 'recovered'"); }

    printf("== the report: desktop waiting for the storage lock held by a busy copy worker\n");
    { HdProc p[4]; HdLock lk = { 9, 1, 2, LOCKCHAN };
      proc(&p[0], 1, "kernel", 2, 0, 0, 100, 5000); proc(&p[1], 5, "desktop", 4, 0, LOCKCHAN, 0, 3000);
      proc(&p[2], 9, "copyd", 1, 0, 0, 0, 90000); proc(&p[3], 12, "ticker", 2, 0, 0, 1234, 40);
      char out[HD_BUF]; int n = hd_format(out, sizeof out, 5210, 5000, p, 4, 5, &lk, 12, 64, 61000);
      expect(n == (int)strlen(out) && n > 300, "the length returned is the text's length");
      expect(has(out, "[hang] ===== the desktop has made no progress for 2.1 s ====="), "headline with the stall time (210 ticks = 2.1 s)");
      expect(has(out, "[hang] desktop = pid 5, BLOCKED, on the STORAGE LOCK\n"), "the desktop's state and what it waits on");
      expect(has(out, "[hang] storage lock: held by pid 9 (copyd, RUNNING), depth 1, 2 waiting\n"), "who holds the storage lock and how many wait");
      expect(has(out, "[hang] open files 12/64, free pages 61000\n"), "open files out of the table size, free pages");
      expect(has(out, "pid 1  kernel      SLEEPING cpu 5000") && has(out, "wakes at 100"), "a sleeping process: state, cpu and wake tick");
      expect(has(out, "pid 5  desktop     BLOCKED  cpu 3000  waits on STORAGE LOCK"), "the desktop's table row names the lock");
      expect(has(out, "pid 9  copyd       RUNNING  cpu 90000"), "the copy worker's row");
      expect(has(out, "queued behind the STORAGE LOCK, held by pid 9 (copyd, RUNNING)") && has(out, "waiting its turn (slow, not stuck)"), "verdict: slow, not stuck");
      expect(out[n - 1] == '\n', "ends with a newline"); }

    printf("== the verdicts\n");
    { HdProc p[3]; HdLock lk = { 9, 1, 1, LOCKCHAN }; char out[HD_BUF];
      proc(&p[0], 5, "desktop", 4, 0, LOCKCHAN, 0, 1); proc(&p[1], 9, "copyd", 4, 0, LOCKCHAN, 0, 1); proc(&p[2], 2, "shell", 1, 0, 0, 0, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "DEADLOCK") && has(out, "itself waiting for that same lock"), "the owner is itself blocked on the same lock: DEADLOCK");
      proc(&p[1], 9, "copyd", 4, 0, 0x1234, 0, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(!has(out, "DEADLOCK") && has(out, "owner is not running") && has(out, "possible deadlock if it never returns"), "the owner is blocked on something ELSE while holding the lock: slow disk or a possible deadlock");
      proc(&p[1], 9, "copyd", 2, 0, 0, 9500, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "owner is not running"), "an asleep owner counts the same");
      proc(&p[1], 9, "copyd", 0, 0, 0, 0, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "the owner is busy with the disk"), "a ready owner is 'busy'");
      lk.owner_pid = 0;
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "storage lock: free\n") && has(out, "nobody holds it -- a lost wake-up bug"), "waiting on a lock that nobody holds: lost wake-up");
      lk.owner_pid = 77;
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "held by pid 77 (no such process!)") && has(out, "which no longer exists -- the lock was never released"), "a lock held by a process that is gone");
      lk.owner_pid = 9;
      proc(&p[0], 5, "desktop", 4, 0, 0xABCDEF, 0, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "wait channel 0xabcdef") && has(out, "blocked on a queue or lock at 0xabcdef (not the storage lock)"), "blocked on some other channel: its address in hex");
      proc(&p[0], 5, "desktop", 1, 0, 0, 0, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "RUNNING but never finishes a frame -- a busy loop inside the desktop itself"), "desktop RUNNING: a busy loop in the desktop");
      proc(&p[0], 5, "desktop", 0, 0, 0, 0, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "READY but is not getting the CPU -- starved; running now: pid 2 (shell)"), "desktop READY while another process runs: starved, and by whom");
      proc(&p[0], 5, "desktop", 2, 0, 0, 9500, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "ASLEEP waiting for a timed event (wake tick 9500, now 9000).") && !has(out, "wake-up was lost"), "asleep with a future wake time: normal sleeping");
      proc(&p[0], 5, "desktop", 2, 0, 0, 8800, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "the wake-up time has passed, so the wake-up was lost"), "asleep past its wake time: a lost wake-up");
      proc(&p[0], 5, "desktop", 2, 0, 0, 9000, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "the wake-up time has passed"), "asleep and the wake time is exactly now: it is due, so it counts as passed");
      proc(&p[0], 5, "desktop", 4, 2, 0, 0, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "waiting for process 2 (shell, RUNNING) to finish") && has(out, ", waiting for pid 2"), "blocked in wait() for a child that exists");
      proc(&p[0], 5, "desktop", 4, 44, 0, 0, 1);
      hd_format(out, sizeof out, 9000, 8000, p, 3, 5, &lk, 3, 64, 100); expect(has(out, "waiting for process 44 (which no longer exists: the wake-up was lost)"), "blocked in wait() for a child that is gone");
      hd_format(out, sizeof out, 9000, 8000, p, 3, 99, &lk, 3, 64, 100); expect(has(out, "the desktop process is not in the list"), "the desktop pid is not in the snapshot: says so instead of guessing"); }

    printf("== the short lines\n");
    { char out[200]; HdLock lk = { 9, 1, 3, LOCKCHAN };
      int n = hd_format_remind(out, sizeof out, 6234, 5000, &lk);
      expect(n == (int)strlen(out) && !strcmp(out, "[hang] still stalled: 12.3 s, storage lock held by pid 9 with 3 waiting\n"), "reminder: 12.3 s and the lock holder");
      lk.owner_pid = 0; hd_format_remind(out, sizeof out, 5300, 5000, &lk); expect(!strcmp(out, "[hang] still stalled: 3.0 s\n"), "reminder with a free lock says nothing about it");
      hd_format_recover(out, sizeof out, 1234); expect(!strcmp(out, "[hang] the desktop is running again after 12.3 s\n"), "recovery line"); }

    printf("== never overflows (and always ends)\n");
    { HdProc p[HD_MAX_PROCS]; HdLock lk = { 3, 1, 1, LOCKCHAN };
      for (int i = 0; i < HD_MAX_PROCS; i++) { char nm[32]; snprintf(nm, sizeof nm, "a-very-long-process-name-%d", i); proc(&p[i], (uint32_t)(i + 1), nm, i % 5, i, LOCKCHAN, 99999999ull, 1ull << 40); }
      char big[HD_BUF]; int nb = hd_format(big, sizeof big, 123456789ull, 1, p, HD_MAX_PROCS, 2, &lk, 64, 64, ~0ull);
      expect(nb < HD_BUF && nb == (int)strlen(big), "16 processes with long names and huge numbers fit the 3 KB buffer");
      int ok = 1; for (int cap = 1; cap < 400; cap += 7) { char* t = malloc((size_t)cap); int r = hd_format(t, cap, 9000, 8000, p, HD_MAX_PROCS, 2, &lk, 3, 64, 100); if (r >= cap || t[r] != 0) ok = 0; free(t); }
      expect(ok, "for every buffer size from 1 to 400 bytes the text is cut, terminated, never written past the end, and the loops end (AddressSanitizer checks)");
      char t2[8]; hd_format_remind(t2, sizeof t2, 6234, 5000, &lk); expect(strlen(t2) < 8, "a tiny buffer for the reminder is safe too"); }
    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
