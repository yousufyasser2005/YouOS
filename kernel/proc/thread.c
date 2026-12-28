/* thread.c -- see kernel/thread.h. Runs inside system calls (interrupts off, one CPU); no assembly, so
 * tests/host/thread_test.c runs it against a mock scheduler. */
#include <kernel/thread.h>
#include <kernel/uheap.h>
#include <kernel/sync.h>
#include <kernel/ac97.h>

process_t* process_leader(const process_t* p) {
    return p->pid == p->tgid ? (process_t*)p : process_get(p->tgid);
}

int group_dead(uint32_t tgid) {
    process_t* first = process_first();
    process_t* p = first;
    if (!p) return 1;
    do { if (p->tgid == tgid && p->state != PROCESS_DEAD) return 0; p = p->next; } while (p != first);
    return 1;
}

void thread_died(process_t* t) {
    sync_process_died(t->pid);                              /* a dead thread must not keep a kernel lock */
    if (t->pid != t->tgid) wake_waiter_for(t->pid);         /* its joiner */
    if (group_dead(t->tgid)) wake_waiter_for(t->tgid);      /* whoever waits for the whole program */
}

void group_end(uint32_t tgid) {
    process_t* me = process_current();
    process_t* leader = process_get(tgid);
    if (leader) leader->exiting = 1;                        /* no new threads from here on */
    ac97_process_died(tgid);                                /* stop playing */
    process_t* first = process_first();
    process_t* p = first;
    if (!p) return;
    do {
        if (p->tgid == tgid && p != me && p->state != PROCESS_DEAD) {
            if (p->nointr) p->kill_pending = 1;             /* it holds a lock or waits for the disk: it ends itself */
            else { p->state = PROCESS_DEAD; thread_died(p); }
        }
        p = p->next;
    } while (p != first);
}

static uint64_t stack_low(int slot) { return THREAD_STACK_BASE + (uint64_t)(slot + 1) * THREAD_STACK_SPAN - THREAD_STACK_SIZE; }

static void stack_free(process_t* leader, int slot) {
    uheap_unmap(&leader->as, stack_low(slot), stack_low(slot) + THREAD_STACK_SIZE);
    leader->tslots &= ~(1u << slot);
}

void group_release(process_t* leader) {
    for (;;) {
        process_t* first = process_first();
        process_t* p = first;
        process_t* found = 0;
        if (!p) break;
        do { if (p != leader && p->tgid == leader->pid) { found = p; break; } p = p->next; } while (p != first);
        if (!found) break;
        process_release(found);
    }
    for (int i = 0; i < THREADS_MAX; i++) if (leader->tslots & (1u << i)) stack_free(leader, i);
}

int thread_create(uint64_t stub, uint64_t fn, uint64_t arg) {
    process_t* leader = process_leader(process_current());
    if (!leader || leader->exiting || !stub) return -1;
    int slot = 0;
    while (slot < THREADS_MAX && (leader->tslots & (1u << slot))) slot++;
    if (slot == THREADS_MAX) return -1;
    uint64_t low = stack_low(slot), top = low + THREAD_STACK_SIZE;
    if (uheap_map(&leader->as, low, top) != 0) return -1;
    uheap_poke(&leader->as, top - 16, fn);                  /* the stub pops these two */
    uheap_poke(&leader->as, top - 8, arg);
    process_t* t = process_create(leader->name, process_ring3_trampoline, leader->as);
    if (!t) { uheap_unmap(&leader->as, low, top); return -1; }
    t->tgid           = leader->pid;
    t->parent_pid     = leader->pid;
    t->tslot          = (uint8_t)slot;
    t->user_entry     = stub;
    t->user_stack_top = top - 16;
    leader->tslots |= 1u << slot;
    return (int)t->pid;
}

int thread_join(uint32_t tid, uint64_t* value) {
    process_t* me = process_current();
    process_t* t = process_get(tid);
    if (!t || t == me || t->tgid != me->tgid || t->pid == t->tgid || t->joiner) return -1;
    t->joiner = me->pid;
    while (t->state != PROCESS_DEAD) {
        me->waiting_for_pid = tid;
        me->state = PROCESS_BLOCKED;
        sched_yield_kernel();
    }
    me->waiting_for_pid = 0;
    if (value) *value = t->exit_value;
    stack_free(process_leader(me), t->tslot);
    process_release(t);
    return 0;
}

static uint64_t sleep_order;

int thread_wait(const int* addr, int value) {
    process_t* me = process_current();
    if (!addr || ((uintptr_t)addr & 3)) return -1;
    if (*(const volatile int*)addr != value) return 0;
    me->futex_addr  = (uintptr_t)addr;
    me->futex_since = ++sleep_order;
    while (me->futex_addr) {                                /* thread_wake() clears it; a kill never returns here */
        me->state = PROCESS_BLOCKED;
        sched_yield_kernel();
    }
    return 0;
}

int thread_wake(const int* addr, int count) {
    uint32_t tgid = process_current()->tgid;
    int woken = 0;
    while (woken < count) {
        process_t* first = process_first();
        process_t* p = first;
        process_t* best = 0;
        if (!p) break;
        do {
            if (p->tgid == tgid && p->state == PROCESS_BLOCKED && p->futex_addr == (uintptr_t)addr && (!best || p->futex_since < best->futex_since)) best = p;
            p = p->next;
        } while (p != first);
        if (!best) break;
        best->futex_addr = 0;
        best->state = PROCESS_READY;
        woken++;
    }
    return woken;
}
