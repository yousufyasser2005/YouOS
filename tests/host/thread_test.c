/* The real kernel/proc/thread.c against a mock scheduler: who is ended when, who is woken, and what is freed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <stdint.h>
#include <kernel/thread.h>
#include <kernel/uheap.h>

static process_t* list, *cur;
static uint32_t next_pid = 1;
static int stacks, woke[512], locks_freed[512], audio_stopped, entries;
static void (*on_yield)(void);

process_t* process_first(void) { return list; }
process_t* process_current(void) { return cur; }
process_t* process_get(uint32_t pid) { process_t* p = list; if (p) do { if (p->pid == pid) return p; p = p->next; } while (p != list); return 0; }
process_t* process_create(const char* name, void (*entry)(void), address_space_t as) {
    (void)name; (void)entry;
    process_t* p = calloc(1, sizeof(*p));
    p->pid = p->tgid = next_pid++; p->as = as; entries++;
    if (!list) { list = p; p->next = p; } else { process_t* t = list; while (t->next != list) t = t->next; t->next = p; p->next = list; }
    return p;
}
void process_release(process_t* v) {
    process_t* t = list; while (t->next != v) t = t->next;
    t->next = v->next; if (list == v) list = v->next == v ? 0 : v->next;
    entries--; free(v);
}
void process_ring3_trampoline(void) {}
void wake_waiter_for(uint32_t pid) {
    woke[pid]++;
    process_t* p = list; do { if (p->state == PROCESS_BLOCKED && p->waiting_for_pid == pid) { p->state = PROCESS_READY; p->waiting_for_pid = 0; break; } p = p->next; } while (p != list);
}
void sync_process_died(uint32_t pid) { locks_freed[pid]++; }
void ac97_process_died(uint32_t pid) { audio_stopped = (int)pid; }
void sched_yield_kernel(void) { if (on_yield) on_yield(); else cur->state = PROCESS_READY; }
int uheap_map(address_space_t* as, uint64_t a, uint64_t b) { (void)as; (void)a; (void)b; stacks++; return 0; }
void uheap_unmap(address_space_t* as, uint64_t a, uint64_t b) { (void)as; (void)a; (void)b; stacks--; }
static uint64_t poked[2];
void uheap_poke(address_space_t* as, uint64_t va, uint64_t v) { (void)as; poked[(va & 15) ? 1 : 0] = v; }

static int fails;
#define OK(c, what) do { if (c) printf("  ok %s\n", what); else { printf("  FAIL %s (line %d)\n", what, __LINE__); fails++; } } while (0)

static process_t* prog(void) { address_space_t as; memset(&as, 0, sizeof(as)); return process_create("p", 0, as); }
static void die(process_t* t) { t->state = PROCESS_DEAD; thread_died(t); }
static uint32_t joined_target;
static void target_returns(void) { process_t* t = process_get(joined_target); process_t* me = cur; t->exit_value = 77; die(t); if (me->state != PROCESS_READY) { printf("  FAIL joiner not woken\n"); fails++; } }

static jmp_buf back;
static void stays_asleep(void) { longjmp(back, 1); }
int main(void) {
    process_t* parent = prog(); (void)parent;
    process_t* a = prog(); cur = a;
    int t1 = thread_create(0x1000, 0x2000, 0x3000);
    process_t* p1 = process_get((uint32_t)t1);
    OK(t1 > 0 && p1->tgid == a->pid && p1->parent_pid == a->pid && p1->user_entry == 0x1000 && poked[0] == 0x2000 && poked[1] == 0x3000, "a thread belongs to its program and gets fn and arg");
    OK((p1->user_stack_top & 15) == 0 && p1->user_stack_top == THREAD_STACK_BASE + THREAD_STACK_SPAN - 16, "its stack is aligned and above a guard gap");
    cur = p1;
    int t2 = thread_create(0x1000, 1, 1);
    OK(t2 > 0 && process_get((uint32_t)t2)->tgid == a->pid && process_get((uint32_t)t2)->tslot == 1, "a thread can start a thread, in the same program");

    cur = a; joined_target = (uint32_t)t1; on_yield = target_returns;
    uint64_t v = 0; int r = thread_join((uint32_t)t1, &v);
    OK(r == 0 && v == 77 && stacks == 1 && !process_get((uint32_t)t1), "join waits, returns the value and frees the thread and its stack");
    on_yield = 0;
    process_t* b = prog();
    cur = b;  OK(thread_join((uint32_t)t2, &v) == -1, "another program cannot join it");
    cur = a;  OK(thread_join(a->pid, &v) == -1 && thread_join(b->pid, &v) == -1 && thread_join(9999, &v) == -1, "only a thread of one's own can be joined");
    cur = process_get((uint32_t)t2); OK(thread_join((uint32_t)t2, &v) == -1, "not oneself");
    cur = a;
    int made = 0; while (thread_create(1, 2, 3) > 0) made++;
    OK(made == THREADS_MAX - 1, "16 threads at once");

    /* the program ends while one thread is inside a critical section */
    process_t* stuck = process_get((uint32_t)t2); stuck->nointr = 1; stuck->state = PROCESS_BLOCKED;
    process_t* waiter = parent; waiter->state = PROCESS_BLOCKED; waiter->waiting_for_pid = a->pid;
    group_end(a->pid); die(a);
    OK(audio_stopped == (int)a->pid && a->exiting, "ending the program stops its sound and refuses new threads");
    OK(stuck->state == PROCESS_BLOCKED && stuck->kill_pending && !group_dead(a->pid) && waiter->state == PROCESS_BLOCKED, "a thread holding a lock finishes first, and the program is not over yet");
    cur = stuck; OK(thread_create(1, 2, 3) == -1, "it cannot start threads any more");
    stuck->nointr = 0; group_end(a->pid); die(stuck);
    OK(group_dead(a->pid) && waiter->state == PROCESS_READY, "when the last one is gone, the waiting parent is woken");
    int all = 1; process_t* p = list; do { if (p->tgid == a->pid && !locks_freed[p->pid]) all = 0; p = p->next; } while (p != list);
    OK(all, "every dead thread's locks were released");
    cur = b; group_release(a); process_release(a);
    OK(stacks == 0 && entries == 2, "the threads and all their stacks are freed with the program");

    /* a thread dies first: the program goes on */
    int t3 = thread_create(1, 2, 3); b->state = PROCESS_RUNNING; woke[b->pid] = 0;
    die(process_get((uint32_t)t3));
    OK(!group_dead(b->pid) && !woke[b->pid] && woke[t3] == 1, "one thread ending does not end the program");
    OK(thread_join((uint32_t)t3, 0) == 0 && stacks == 0, "joining a thread that already ended");

    /* wait and wake */
    static int word = 5, other = 5;
    cur = b;
    OK(thread_wait(&word, 4) == 0 && cur->state != PROCESS_BLOCKED, "waiting for a value that is not there returns at once");
    OK(thread_wait((const int*)((char*)&word + 1), 5) == -1 && thread_wait(0, 0) == -1, "a bad address is refused");
    int w1 = thread_create(1, 2, 3), w2 = thread_create(1, 2, 3), w3 = thread_create(1, 2, 3);
    process_t* s1 = process_get((uint32_t)w1), * s2 = process_get((uint32_t)w2), * s3 = process_get((uint32_t)w3);
    on_yield = stays_asleep;
    cur = s2; if (!setjmp(back)) thread_wait(&word, 5); cur = s1; if (!setjmp(back)) thread_wait(&word, 5); cur = s3; if (!setjmp(back)) thread_wait(&other, 5);
    on_yield = 0;
    process_t* x = prog(); x->state = PROCESS_BLOCKED; x->futex_addr = (uintptr_t)&word;   /* same address, another program */
    cur = b;
    OK(thread_wake(&word, 1) == 1 && s2->state == PROCESS_READY && s1->state == PROCESS_BLOCKED, "the longest sleeper is woken first");
    OK(thread_wake(&word, 10) == 1 && s1->state == PROCESS_READY && s3->state == PROCESS_BLOCKED && x->state == PROCESS_BLOCKED, "only this program's sleepers on this address");
    OK(thread_wake(&word, 1) == 0, "nobody left");
    group_end(b->pid);
    OK(s3->state == PROCESS_DEAD, "a sleeping thread ends with its program");

    printf(fails ? "FAILED\n" : "passed\n");
    return fails != 0;
}
