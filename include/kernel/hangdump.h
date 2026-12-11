/* hangdump.h -- the "freeze detective".
 *
 * The desktop calls SYS_TICKS once per frame, so the kernel knows when it last made progress. If it stops for
 * HD_STALL_TICKS (2 s) the kernel writes ONE report to the serial line (COM1 only, nothing on the screen): who is
 * blocked on what, who holds the storage lock and who waits for it, how many files are open, and a plain-words verdict
 * (a busy loop, starvation, a real deadlock, waiting on a slow disk). A short reminder follows every 10 s while the
 * stall lasts, and a line says when the desktop is running again.
 *
 * This file is pure logic with no kernel calls: the timing rules, the text and the verdict are tested on the host
 * (tests/host/hangdump_test.c); kernel/proc/scheduler.c only collects the numbers and prints the result. It runs inside
 * the timer interrupt, so every loop here must end whatever the buffer size (the test tries every size). */
#ifndef HANGDUMP_H
#define HANGDUMP_H

#include <stdint.h>

#define HD_STALL_TICKS   200          /* 2 s at 100 Hz without progress = a stall */
#define HD_REMIND_TICKS  1000         /* while it lasts, a one-line reminder every 10 s */
#define HD_CHECK_EVERY   25           /* the scheduler looks 4 times a second */
#define HD_MAX_PROCS     16
#define HD_BUF           3072

typedef struct { uint64_t reported_at; uint64_t started_at; int active; } HdState;
enum { HD_NONE = 0, HD_START, HD_REMIND, HD_RECOVER };

/* One look at the watched process. last_progress = the tick of its last SYS_TICKS (0 = never called it: not watched).
 * Returns what to report: HD_START once when a stall begins, HD_REMIND every HD_REMIND_TICKS after, HD_RECOVER once
 * when progress resumes, HD_NONE otherwise. */
static inline int hd_step(HdState* h, uint64_t now, uint64_t last_progress) {
    if (last_progress == 0) { h->active = 0; return HD_NONE; }
    int stalled = now >= last_progress && now - last_progress >= HD_STALL_TICKS;
    if (!stalled) {
        if (h->active) { h->active = 0; return HD_RECOVER; }
        return HD_NONE;
    }
    if (!h->active) { h->active = 1; h->started_at = last_progress; h->reported_at = now; return HD_START; }
    if (now - h->reported_at >= HD_REMIND_TICKS) { h->reported_at = now; return HD_REMIND; }
    return HD_NONE;
}

/* What the kernel collects (a snapshot: it is taken in the timer interrupt, so nothing changes while it is read). */
typedef struct {
    uint32_t pid;
    char     name[32];
    int      state;                   /* 0 ready, 1 running, 2 sleeping, 3 dead, 4 blocked */
    uint32_t waiting_for_pid;         /* BLOCKED in wait(): the child it waits for */
    uint64_t wait_chan;               /* BLOCKED on a lock or queue: its address, 0 = none */
    uint64_t wake_tick;               /* SLEEPING: the tick it wakes at */
    uint64_t cpu_ticks;               /* time slices it has used in total */
} HdProc;
typedef struct { uint32_t owner_pid; uint32_t depth; uint32_t waiters; uint64_t chan; } HdLock;   /* owner_pid 0 = free */

static inline const char* hd_state_name(int s) {
    switch (s) { case 0: return "READY"; case 1: return "RUNNING"; case 2: return "SLEEPING"; case 3: return "DEAD"; case 4: return "BLOCKED"; default: return "?"; }
}

/* ---- tiny string builder (no libc in the kernel) ---- */
typedef struct { char* b; int cap, n; } HdOut;
static inline void hd_s(HdOut* o, const char* s) { while (*s && o->n < o->cap - 1) o->b[o->n++] = *s++; o->b[o->n] = 0; }
static inline void hd_u(HdOut* o, uint64_t v) { char t[24]; int k = 0; if (!v) t[k++] = '0'; while (v) { t[k++] = (char)('0' + v % 10); v /= 10; } while (k) { k--; if (o->n < o->cap - 1) o->b[o->n++] = t[k]; } o->b[o->n] = 0; }   /* (k must go down even when the buffer is full, or this never ends) */
static inline void hd_x(HdOut* o, uint64_t v) { static const char d[] = "0123456789abcdef"; hd_s(o, "0x"); int started = 0; for (int sh = 60; sh >= 0; sh -= 4) { int dg = (int)((v >> sh) & 15); if (dg || started || sh == 0) { started = 1; if (o->n < o->cap - 1) o->b[o->n++] = d[dg]; } } o->b[o->n] = 0; }
static inline void hd_secs(HdOut* o, uint64_t ticks) { hd_u(o, ticks / 100); hd_s(o, "."); hd_u(o, (ticks % 100) / 10); }   /* ticks (100 per second) as "2.1" */
static inline void hd_pad(HdOut* o, const char* s, int w) { int k = 0; while (s[k] && k < w) { if (o->n < o->cap - 1) o->b[o->n++] = s[k]; k++; } while (k < w) { if (o->n < o->cap - 1) o->b[o->n++] = ' '; k++; } o->b[o->n] = 0; }

static inline const HdProc* hd_find(const HdProc* p, int n, uint32_t pid) { for (int i = 0; i < n; i++) if (p[i].pid == pid && pid) return &p[i]; return 0; }

/* The one-sentence conclusion. `d` is the stalled process. */
static inline void hd_verdict(HdOut* o, const HdProc* d, const HdProc* p, int n, const HdLock* lk, uint64_t now) {
    hd_s(o, "[hang] verdict: ");
    if (d->state == 1) {
        hd_s(o, "the desktop is RUNNING but never finishes a frame -- a busy loop inside the desktop itself.\n"); return;
    }
    if (d->state == 0) {
        hd_s(o, "the desktop is READY but is not getting the CPU -- starved");
        for (int i = 0; i < n; i++) if (p[i].state == 1 && p[i].pid != d->pid) { hd_s(o, "; running now: pid "); hd_u(o, p[i].pid); hd_s(o, " ("); hd_s(o, p[i].name); hd_s(o, ")"); break; }
        hd_s(o, ".\n"); return;
    }
    if (d->state == 2) {
        hd_s(o, "the desktop is ASLEEP waiting for a timed event (wake tick "); hd_u(o, d->wake_tick); hd_s(o, ", now "); hd_u(o, now); hd_s(o, ")");
        if (d->wake_tick && d->wake_tick <= now) hd_s(o, " -- the wake-up time has passed, so the wake-up was lost");
        hd_s(o, ".\n"); return;
    }
    if (d->state == 4 && d->waiting_for_pid) {
        const HdProc* c = hd_find(p, n, d->waiting_for_pid);
        hd_s(o, "the desktop is waiting for process "); hd_u(o, d->waiting_for_pid);
        if (c) { hd_s(o, " ("); hd_s(o, c->name); hd_s(o, ", "); hd_s(o, hd_state_name(c->state)); hd_s(o, ")"); } else hd_s(o, " (which no longer exists: the wake-up was lost)");
        hd_s(o, " to finish.\n"); return;
    }
    if (d->state == 4 && d->wait_chan && lk && d->wait_chan == lk->chan) {
        if (lk->owner_pid == 0) { hd_s(o, "the desktop waits for the STORAGE LOCK but nobody holds it -- a lost wake-up bug in the lock.\n"); return; }
        const HdProc* ow = hd_find(p, n, lk->owner_pid);
        hd_s(o, "the desktop is queued behind the STORAGE LOCK, held by pid "); hd_u(o, lk->owner_pid);
        if (!ow) { hd_s(o, " which no longer exists -- the lock was never released (a dead owner).\n"); return; }
        hd_s(o, " ("); hd_s(o, ow->name); hd_s(o, ", "); hd_s(o, hd_state_name(ow->state)); hd_s(o, "); ");
        if (ow->state == 4 && ow->wait_chan == lk->chan) hd_s(o, "the owner is itself waiting for that same lock -- a DEADLOCK.\n");
        else if (ow->state == 4 || ow->state == 2) hd_s(o, "the owner is not running (waiting for the disk or something else) while holding it: a slow disk, or a possible deadlock if it never returns.\n");
        else hd_s(o, "the owner is busy with the disk: the desktop is waiting its turn (slow, not stuck) -- check the transfer / disk activity.\n");
        return;
    }
    if (d->state == 4 && d->wait_chan) { hd_s(o, "the desktop is blocked on a queue or lock at "); hd_x(o, d->wait_chan); hd_s(o, " (not the storage lock).\n"); return; }
    hd_s(o, "the desktop is blocked for an unknown reason.\n");
}

/* The full report for the first sign of a stall. Returns the length. */
static inline int hd_format(char* out, int cap, uint64_t now, uint64_t last_progress, const HdProc* p, int n,
                            uint32_t desktop_pid, const HdLock* lk, int open_fds, int max_fds, uint64_t free_pages) {
    HdOut o = { out, cap, 0 }; out[0] = 0;
    const HdProc* d = hd_find(p, n, desktop_pid);
    hd_s(&o, "[hang] ===== the desktop has made no progress for "); hd_secs(&o, now - last_progress); hd_s(&o, " s =====\n");
    if (!d) { hd_s(&o, "[hang] the desktop process is not in the list\n"); return o.n; }
    hd_s(&o, "[hang] desktop = pid "); hd_u(&o, d->pid); hd_s(&o, ", "); hd_s(&o, hd_state_name(d->state));
    if (d->state == 4 && d->waiting_for_pid) { hd_s(&o, ", waiting for pid "); hd_u(&o, d->waiting_for_pid); }
    if (d->state == 4 && d->wait_chan) { hd_s(&o, ", on "); if (lk && d->wait_chan == lk->chan) hd_s(&o, "the STORAGE LOCK"); else { hd_s(&o, "wait channel "); hd_x(&o, d->wait_chan); } }
    if (d->state == 2) { hd_s(&o, ", wakes at tick "); hd_u(&o, d->wake_tick); }
    hd_s(&o, "\n");
    hd_s(&o, "[hang] storage lock: ");
    if (!lk || lk->owner_pid == 0) hd_s(&o, "free");
    else { const HdProc* ow = hd_find(p, n, lk->owner_pid); hd_s(&o, "held by pid "); hd_u(&o, lk->owner_pid);
           if (ow) { hd_s(&o, " ("); hd_s(&o, ow->name); hd_s(&o, ", "); hd_s(&o, hd_state_name(ow->state)); hd_s(&o, ")"); } else hd_s(&o, " (no such process!)");
           hd_s(&o, ", depth "); hd_u(&o, lk->depth); hd_s(&o, ", "); hd_u(&o, lk->waiters); hd_s(&o, " waiting"); }
    hd_s(&o, "\n[hang] open files "); hd_u(&o, (uint64_t)open_fds); hd_s(&o, "/"); hd_u(&o, (uint64_t)max_fds);
    hd_s(&o, ", free pages "); hd_u(&o, free_pages); hd_s(&o, "\n");
    for (int i = 0; i < n; i++) {
        hd_s(&o, "[hang]   pid "); hd_u(&o, p[i].pid); hd_s(&o, "  "); hd_pad(&o, p[i].name, 12); hd_pad(&o, hd_state_name(p[i].state), 9);
        hd_s(&o, "cpu "); hd_u(&o, p[i].cpu_ticks);
        if (p[i].state == 4 && p[i].waiting_for_pid) { hd_s(&o, "  waits for pid "); hd_u(&o, p[i].waiting_for_pid); }
        if (p[i].state == 4 && p[i].wait_chan) { hd_s(&o, "  waits on "); if (lk && p[i].wait_chan == lk->chan) hd_s(&o, "STORAGE LOCK"); else hd_x(&o, p[i].wait_chan); }
        if (p[i].state == 2) { hd_s(&o, "  wakes at "); hd_u(&o, p[i].wake_tick); }
        hd_s(&o, "\n");
    }
    hd_verdict(&o, d, p, n, lk, now);
    return o.n;
}

/* The short lines for HD_REMIND and HD_RECOVER. */
static inline int hd_format_remind(char* out, int cap, uint64_t now, uint64_t last_progress, const HdLock* lk) {
    HdOut o = { out, cap, 0 }; out[0] = 0;
    hd_s(&o, "[hang] still stalled: "); hd_secs(&o, now - last_progress); hd_s(&o, " s");
    if (lk && lk->owner_pid) { hd_s(&o, ", storage lock held by pid "); hd_u(&o, lk->owner_pid); hd_s(&o, " with "); hd_u(&o, lk->waiters); hd_s(&o, " waiting"); }
    hd_s(&o, "\n"); return o.n;
}
static inline int hd_format_recover(char* out, int cap, uint64_t stall_ticks) {
    HdOut o = { out, cap, 0 }; out[0] = 0;
    hd_s(&o, "[hang] the desktop is running again after "); hd_secs(&o, stall_ticks); hd_s(&o, " s\n"); return o.n;
}

#endif
