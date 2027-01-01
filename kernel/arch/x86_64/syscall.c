#include <kernel/syscall.h>
#include <kernel/uheap.h>
#include <kernel/session.h>
#include <kernel/ipc.h>
#include <kernel/syslog.h>
#include <kernel/crash.h>
#include <kernel/process.h>
#include <kernel/vga.h>
#include <kernel/vfs.h>
#include <kernel/elf.h>
#include <kernel/initrd.h>
#include <kernel/gdt.h>
#include <kernel/keyboard.h>
#include <kernel/fb.h>
#include <kernel/mouse.h>
#include <kernel/pmm.h>
#include <kernel/rtc.h>
#include <kernel/ata.h>
#include <kernel/clipboard.h>
#include <kernel/keyev.h>
#include <kernel/fsstat.h>
#include <kernel/unlinkv.h>
#include <kernel/ac97.h>
#include <kernel/thread.h>
#include <kernel/umem.h>
#include <kernel/netapi.h>
#include <kernel/tcp.h>
#include <kernel/fsapi.h>
#include <kernel/dns.h>
#include <kernel/dhcp.h>
#include <kernel/arp.h>
#include <kernel/rtl8139.h>
#include <kernel/irq.h>
uint64_t kernel_stack_top  = 0;
uint64_t kernel_return_rsp = 0;
static uint8_t syscall_kernel_stack[262144];

static int path_is_ycfs(const char* p);

static uint64_t sys_exit(uint64_t code,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)code;(void)a2;(void)a3;(void)a4;(void)a5;
    /* Every real process is now spawned via process_create() (real_exit
     * is set unconditionally there), including the fallback shell's
     * exec command -- the last holdout. The old kernel_exit_jmp_valid
     * longjmp fallback below is therefore permanently unreachable and
     * has been removed; see the handoff doc for the verification that
     * made this safe. process_exit() marks DEAD (already done above,
     * but it does so again harmlessly) and never returns. */
    process_exit();
    return 0;
}
/* Builds "term_out_<pid>" or "term_in_<pid>" into `out` (caller-
 * provided, must be at least 21 bytes: 9-char longest prefix +
 * up to 10 digits for a uint32_t pid + nul). Phase 2 of true
 * concurrent multi-program execution: the naming convention a
 * windowed process's fd 0/1/2 get redirected through, via the
 * existing ipc_post()/ipc_recv() primitive -- and the same convention
 * a future window manager (Phase 3) uses directly (via sys_msgpost()/
 * sys_msgrecv()) to drain a window's output and feed it input,
 * without needing any new syscall of its own to look the names up. */
static void term_queue_name(uint32_t pid, int is_out, char* out) {
    const char* prefix = is_out ? "term_out_" : "term_in_";
    int oi = 0;
    while (prefix[oi]) { out[oi] = prefix[oi]; oi++; }
    if (pid == 0) { out[oi++] = '0'; }
    else {
        char tmp[12]; int ti = 0;
        uint32_t pv = pid;
        while (pv) { tmp[ti++] = (char)('0' + (pv % 10)); pv /= 10; }
        while (ti > 0) out[oi++] = tmp[--ti];
    }
    out[oi] = 0;
}

/* See its own declaration in process.h -- frees the 2 IPC queues (if
 * any) term_queue_name() above would have named for this pid. Called
 * from process_reap(), unconditionally: harmless (ipc_destroy() no-ops)
 * for a pid that was never windowed or never actually touched fd 0/1/2,
 * and correct for one that did. */
void windowed_ipc_queues_free(uint32_t pid) {
    char qname[24];
    term_queue_name(pid, 1, qname); ipc_destroy(qname);
    term_queue_name(pid, 0, qname); ipc_destroy(qname);
}

static uint64_t sys_write(uint64_t fd,uint64_t buf,uint64_t len,uint64_t a4,uint64_t a5){
    (void)a4;(void)a5;
    const char* s=(const char*)buf;
    if(!s||len==0) return 0;
    if(fd!=1 && fd!=2) return (uint64_t)-1;

    process_t* me = process_leader(process_current());   /* the terminal belongs to the program */
    if (me->windowed) {
        /* Phase 2: redirect through this process's own output queue
         * instead of the single shared console, chunked to
         * IPC_MAX_MSGLEN per message since ipc_post() deals in whole
         * messages, not a byte stream. If the queue fills up (a slow
         * reader not draining it -- 32 messages deep) the remainder is
         * dropped rather than blocking: sys_write() has never blocked
         * before, and introducing that now would be a bigger behavior
         * change than this redirection is meant to make. A caller that
         * cares can check the returned count against `len`. */
        char qname[24];
        term_queue_name(tty_owner(me->pid, me->tty_pid), 1, qname);   /* a program run from a terminal prints into the terminal's queue */
        uint64_t sent = 0;
        while (sent < len) {
            uint32_t chunk = (uint32_t)(len - sent);
            if (chunk > IPC_MAX_MSGLEN) chunk = IPC_MAX_MSGLEN;
            if (ipc_post(qname, s + sent, chunk) != 0) break;
            sent += chunk;
        }
        return sent;
    }

    if(fd==1) vga_set_color(VGA_WHITE,VGA_BLACK);
    else vga_set_color(VGA_LIGHT_RED,VGA_BLACK);
    for(uint64_t i=0;i<len;i++) vga_putchar(s[i]);
    vga_set_color(VGA_LIGHT_GREY,VGA_BLACK);
    return len;
}
static uint64_t sys_read(uint64_t fd,uint64_t buf,uint64_t len,uint64_t a4,uint64_t a5){
    (void)a4;(void)a5;
    if(fd!=0) return (uint64_t)-1;
    char* b=(char*)buf; uint64_t i=0;

    process_t* me = process_leader(process_current());   /* the terminal belongs to the program */
    if (me->windowed) {
        /* Phase 2 originally used a busy-spin here (process_yield() and
         * retry immediately, forever, until something's in the queue)
         * -- harmless-looking on paper, but it means a windowed shell
         * sitting idle at its own prompt is PROCESS_READY 100% of the
         * time, so do_switch()'s search finds it before it ever falls
         * through to idle_process. Confirmed via this session's new,
         * real sys_cpuinfo(): opening a single "newterm" window (doing
         * nothing in it) pinned CPU at 100% until it was closed --
         * accurate, not a measurement bug; that busy-spin really was
         * consuming its full round-robin share every timeslice. Genuine
         * sleep instead: 1 tick (~10ms at 100Hz) of real latency per
         * retry, imperceptible for keystroke echo, but the process is
         * actually PROCESS_SLEEPING while waiting -- do_switch() can
         * now correctly skip it and reach idle_process. */
        char qname[24];
        term_queue_name(tty_owner(me->pid, me->tty_pid), 0, qname);
        while (i < len) {
            uint8_t c; uint32_t rlen = 0, from = 0;
            if (ipc_recv(qname, &c, &rlen, &from) != 0) { process_sleep(1); continue; }
            if (rlen < 1) continue;
            b[i++] = (char)c;
            if ((char)c == '\n') break;
        }
        return i;
    }

    extern char keyboard_getchar(void);
    while(i<len){char c=keyboard_getchar();b[i++]=c;if(c=='\n')break;}
    return i;
}
static uint64_t sys_getpid(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    return process_current()->tgid;
}
static uint64_t sys_yield(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    process_yield(); return 0;
}
static uint64_t sys_sleep(uint64_t t,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a2;(void)a3;(void)a4;(void)a5;
    process_sleep(t); return 0;
}
static uint64_t sys_open(uint64_t path,uint64_t flags,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a3;(void)a4;(void)a5;
    return (uint64_t)vfs_open((const char*)path,(int)flags);
}
static uint64_t sys_close(uint64_t fd,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a2;(void)a3;(void)a4;(void)a5;
    return (uint64_t)vfs_close((int)fd);
}
/* Shared by sys_exec() (blocking) and sys_spawn() (non-blocking, Phase 1
 * of the true-concurrency work): builds a fresh child process from an
 * initrd ELF, ready to run, but does NOT wait on or reap it -- that part
 * differs between the two callers. Returns the new process_t* on
 * success, or NULL with *err set to sys_exec()'s existing error codes
 * (-1 not found, -2 elf_load failed, -4 process_create failed), so both
 * callers can keep returning the exact values they always have.
 *
 * No longer static, and no longer only for syscall-handler callers:
 * kernel_main.c's boot-time desktop/shell launch and its internal
 * fallback shell's "exec"/"userspace" commands used to hand-roll this
 * exact same ELF-load/stack-map/process_create sequence themselves,
 * three separate times, and consequently never populated
 * user_stack_base/elf_load_base/elf_load_end -- meaning process_reap()
 * silently skipped freeing THEIR pages, the one gap last session's
 * memory-leak fix explicitly left open (see process_reap()'s comment).
 * Routing all three through this single choke point instead closes
 * that gap for them too, for free, rather than duplicating the
 * leak-fix bookkeeping a fourth time.
 *
 * `path`/`arg` are raw pointers into the CALLING process's own address
 * space -- copied out before the CR3 switch below, for the same reason
 * sys_exec() always has (see the CR3 comment further down). For
 * kernel_main.c's callers specifically, "the calling process's own
 * address space" is just kernel_as itself (this all runs before any
 * user process is ever scheduled, or from pid 1's own kernel-mode
 * context afterward) -- the CR3 switch below is a no-op there, and
 * `path`/`arg` are ordinary kernel string literals/buffers, always
 * dereferenceable regardless of CR3. */
process_t* spawn_common(const char* path, const char* arg, uint64_t* err) {
    const char* name = path;
    syslog_write("EXEC", name);

    uint64_t elf_size = 0;
    const void* elf_data = initrd_find(name, &elf_size);
    if (!elf_data) { *err = (uint64_t)-1; return 0; }

    /* Copy the program name AND the optional argument string (e.g.
     * yourun's script path) out of the CALLER's own address space NOW,
     * while CR3 is still whatever the caller had active -- syscall
     * entry doesn't change CR3 (see syscall_entry.asm), so this is the
     * only point at which `name`/`arg` (pointers into the caller's own
     * memory) are guaranteed dereferenceable. Once we switch to
     * kernel_as below for page-table construction, they would not be
     * -- and process_create() dereferences its own `name` argument
     * internally (copying it into process_t.name), which would happen
     * AFTER that switch if we passed the raw pointer through instead
     * of this local copy. */
    char name_buf[PROCESS_NAME_MAX];
    {
        int ni = 0;
        while (name[ni] && ni < PROCESS_NAME_MAX - 1) { name_buf[ni] = name[ni]; ni++; }
        name_buf[ni] = 0;
    }
    char arg_buf[PROCESS_EXEC_ARG_SIZE];
    {
        int ai = 0;
        if (arg) {
            while (arg[ai] && ai < PROCESS_EXEC_ARG_SIZE - 1) {
                arg_buf[ai] = arg[ai];
                ai++;
            }
        }
        arg_buf[ai] = 0;
    }

    /* Page-table construction (vmm_create_user_as/elf_load/stack mapping)
     * dereferences physical addresses as if they were directly-mapped
     * pointers, which only holds under the kernel's own pristine identity
     * map. A user process's own CR3 (e.g. the caller's) can have that low
     * 1GB region partially punched by its own ELF load at 0x400000, so we
     * must do all of this construction work under kernel_as, not whatever
     * CR3 happened to be active when this was called. Unlike the old
     * implementation, there is no manual "restore the caller's CR3"
     * needed anywhere below: do_switch() (via each caller's own wait/yield
     * loop) sets CR3 unconditionally based on process_t.as, comparing
     * LOGICAL address-space values rather than reading the actual
     * register, so it doesn't matter what the register's prior value was
     * by the time it runs. Error-return paths before that point DO need
     * to restore it manually, since we're about to sysretq straight back
     * into the caller's own ring-3 code otherwise. */
    extern address_space_t kernel_as;
    __asm__ volatile("mov %0, %%cr3" :: "r"(kernel_as.pml4_phys) : "memory");

    elf_load_result_t res;
    address_space_t proc_as = vmm_create_user_as();
    if (elf_load(&proc_as, elf_data, elf_size, &res) != 0) {
        __asm__ volatile("mov %0, %%cr3" :: "r"(process_current()->as.pml4_phys) : "memory");
        *err = (uint64_t)-2;
        return 0;
    }

    uint64_t stack_base = USER_STACK_TOP - USER_STACK_SIZE;
    uint64_t stack_top  = USER_STACK_TOP;
    if (uheap_map(&proc_as, stack_base, stack_top) != 0) {     /* zeroed, not executable */
        __asm__ volatile("mov %0, %%cr3" :: "r"(process_current()->as.pml4_phys) : "memory");
        *err = (uint64_t)-2;
        return 0;
    }

    process_t* child = process_create(name_buf, process_ring3_trampoline, proc_as);
    if (!child) {
        __asm__ volatile("mov %0, %%cr3" :: "r"(process_current()->as.pml4_phys) : "memory");
        *err = (uint64_t)-4;
        return 0;
    }

    child->user_entry      = res.entry;
    child->user_stack_top  = stack_top;
    /* Recorded purely so process_reap() can later free this process's
     * own ELF/stack backing physical pages -- see their comments in
     * process.h for why vmm_destroy_user_as() can't do this itself. */
    child->user_stack_base = stack_base;
    child->elf_load_base   = res.load_base;
    child->elf_load_end    = res.load_end;
    {
        int ai = 0;
        while (arg_buf[ai] && ai < PROCESS_EXEC_ARG_SIZE - 1) { child->exec_arg[ai] = arg_buf[ai]; ai++; }
        child->exec_arg[ai] = 0;
    }

    return child;
}

static uint64_t sys_exec(uint64_t path, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a3;(void)a4;(void)a5;
    uint64_t err = 0;
    process_t* child = spawn_common((const char*)path, (const char*)a2, &err);
    if (!child) return err;

    /* Full-screen clear before handing off — the caller (e.g. desktop)
     * may have left graphical content on screen, and the exec'd
     * process's own text console only draws into a small fixed region,
     * so without this the old frame stays visible underneath. Safe to
     * do here (still under kernel_as, before the child ever actually
     * runs) since fb_fill/fb_terminal_init are kernel-side, not
     * address-space-dependent. */
    fb_fill(FB_BLACK);
    fb_terminal_init();

    /* Block until the child exits — preserves sys_exec()'s existing
     * synchronous, blocking semantics from the caller's perspective
     * exactly, just via a real scheduler wait instead of a longjmp.
     * do_switch() sets CR3 correctly the moment it picks the child as
     * next, regardless of what the register currently holds. */
    process_wait(child);

    /* Read child->crashed BEFORE reaping -- process_reap() kfree()s the
     * process_t, so this is the last point it's safe to look at. Closes
     * the "[RECOVERED] message invisible" backlog item: previously
     * there was no way to tell a crash-recovery exit apart from a clean
     * one here at all (both just returned 0), so the caller (typically
     * an interactive shell.c "exec" -- see its comment for how it uses
     * this) had no way to report anything, live or otherwise, about
     * what actually happened. 2 is a new, distinct return value -- not
     * one of the existing pre-launch error codes above (-1/-2/-4, all
     * negative), so a caller checking `r < 0` for "failed to launch" is
     * unaffected unless it's specifically updated to also check for 2. */
    int was_crashed = child->crashed;
    process_reap(child);

    return was_crashed ? 2 : 0;
}

/* Non-blocking counterpart to sys_exec() -- Phase 1 of true concurrent
 * multi-program execution. Builds and starts the child exactly the same
 * way, but returns its pid immediately instead of waiting for it to
 * exit, and deliberately skips the fb_fill/fb_terminal_init() full-
 * screen clear sys_exec() does: a spawned-but-not-waited-on child isn't
 * meant to take over the caller's whole screen the way a blocking exec
 * does. The caller is responsible for later calling sys_wait_nonblock()
 * on the returned pid -- otherwise the child is never reaped once it
 * exits (the same resource-leak risk sys_exec()'s own process_reap()
 * call exists to avoid). */
static uint64_t sys_spawn(uint64_t path, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a4;(void)a5;
    uint64_t err = 0;
    process_t* child = spawn_common((const char*)path, (const char*)a2, &err);
    if (!child) return err;

    /* Phase 2: a3 nonzero means the caller wants this child's fd 0/1/2
     * redirected through its own IPC queues (see term_queue_name())
     * instead of the single shared console -- the prerequisite for a
     * window manager to host it in its own window rather than it
     * fighting every other process over one shared text console.
     * ipc_post()/ipc_recv() auto-create a queue on first use, so
     * nothing needs to be explicitly created here; whichever side
     * (this child writing output, or its window posting input) touches
     * a queue first brings it into existence. Note: ipc.c's queues are
     * a fixed-size, never-freed registry (IPC_MAX_QUEUES=16, no
     * destroy call exists) -- each windowed process permanently
     * consumes 2 slots for its lifetime and beyond, a real but
     * accepted constraint of the existing, already-tested IPC
     * primitive this reuses rather than something new here. */
    child->windowed = (a3 != 0) ? 1 : 0;
    if (a3 == 2) {
        /* Mode 2: run in the CALLER's terminal. The child prints into the caller's window and reads what is typed
         * there (the caller -- a shell -- waits meanwhile); see kernel/ttyfg.h. If the caller has no terminal
         * (it is a plain console process), the child gets none either. */
        process_t* me = process_leader(process_current());
        if (me->windowed) child->tty_pid = tty_owner(me->pid, me->tty_pid);
        else child->windowed = 0;
    }

    /* CRITICAL, unlike sys_exec(): spawn_common()'s success path leaves
     * CR3 pointing at kernel_as (needed for the page-table construction
     * inside it) and never restores it -- sys_exec() gets away with
     * this because process_wait() right after it always triggers
     * do_switch(), which restores CR3 correctly as a side effect before
     * ever returning to ring 3. sys_spawn() deliberately has no such
     * call (that's the whole point of not blocking), so nothing else
     * will fix this up -- without restoring it explicitly here, we'd
     * sysretq straight back into the CALLING process's ring-3 code
     * with kernel_as still active, which doesn't have that process's
     * own ELF/stack mapped at all and crashes essentially immediately. */
    __asm__ volatile("mov %0, %%cr3" :: "r"(process_current()->as.pml4_phys) : "memory");

    return child->pid;
}

/* Non-blocking check on a pid previously returned by sys_spawn(). Never
 * blocks or yields, unlike process_wait(): if the process doesn't exist
 * (bad pid, or already reaped by an earlier call), returns -1. If it's
 * still running, returns -2 without touching it further -- the caller
 * is expected to poll again later (e.g. once per desktop frame). If
 * it's exited, reaps it immediately (same as sys_exec()'s own
 * process_reap() call) and returns 0. A caller that never calls this
 * on a pid it spawned leaks that child's resources forever, the same
 * way skipping process_reap() always has. */
static uint64_t sys_wait_nonblock(uint64_t pid, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a2;(void)a3;(void)a4;(void)a5;
    process_t* p = process_get((uint32_t)pid);
    if (!p || p->pid != p->tgid) return (uint64_t)-1;
    if (p->awaited || !group_dead(p->pid)) return (uint64_t)-2;
    int was_crashed = p->crashed;      /* read before process_reap() frees it */
    process_reap(p);
    return was_crashed ? 2 : 0;        /* 2: it crashed and was recovered, like sys_exec() */
}

/* Forcibly terminates another process -- see process_kill()'s own
 * comment in scheduler.c for the full contract and why this is safe
 * on this single-core scheduler. Thin wrapper, same as every other
 * syscall here that's really just a process.h function underneath. */
static uint64_t sys_kill(uint64_t pid, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a2;(void)a3;(void)a4;(void)a5;
    return (uint64_t)process_kill((uint32_t)pid);
}

/* Returns free physical pages (each PAGE_SIZE=4096 bytes) -- added
 * while auditing/fixing the process-reap memory leak (see
 * vmm_destroy_user_as()/process_reap()'s comments) so it's actually
 * possible to observe free memory from userspace and confirm a
 * spawn/kill or spawn/exit cycle really does give its pages back,
 * rather than having to trust it. Nothing existed for this before --
 * desktop.c's own "MEM" sidebar widget turned out to be a hardcoded
 * "50%" string, not backed by any real stat. */
/* The foreground job of the terminal owned by process `owner` (0 if none): what the desktop kills on Ctrl+C. */
static uint64_t sys_ttyfg(uint64_t owner, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a2;(void)a3;(void)a4;(void)a5;
    tty_proc_t t[MAX_PROCESSES];
    int n = process_snapshot(t, MAX_PROCESSES);
    return (uint64_t)tty_foreground(t, n, (uint32_t)owner);
}

/* Extended listing of a /ycfs folder (64-bit sizes and time stamps). Anything that is not /ycfs returns -1. */
static uint64_t sys_readdir3(uint64_t path, uint64_t buf, uint64_t max, uint64_t skip, uint64_t a5) {
    (void)a5;
    const char* p = (const char*)path;
    if (!p || !buf || (int64_t)max <= 0 || max > 4096 || !path_is_ycfs(p)) return (uint64_t)(int64_t)-1;
    if ((int64_t)skip < 0 || skip > 1000000) return (uint64_t)(int64_t)-1;
    extern int ycfs_list_dir3(const char*, void*, int, int);
    return (uint64_t)(int64_t)ycfs_list_dir3(p, (void*)buf, (int)max, (int)skip);
}

/* The /ycfs change counter (see ycfs_change_seq). */
static uint64_t sys_fsseq(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    extern uint64_t ycfs_change_seq(void);
    return ycfs_change_seq();
}

/* How full /ycfs is (see ycfs_get_stats). */
static uint64_t sys_fsstat(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a2;(void)a3;(void)a4;(void)a5;
    if (!a1) return (uint64_t)(int64_t)-1;
    extern void ycfs_get_stats(FsStat*);
    ycfs_get_stats((FsStat*)a1);
    return 0;
}

static uint64_t sys_sbrk(uint64_t delta, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a2; (void)a3; (void)a4; (void)a5;
    process_t* p = process_leader(process_current());    /* one heap per program */
    return uheap_sbrk(&p->as, &p->heap_end, (int64_t)delta);
}

static uint64_t sys_meminfo(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    return pmm_get_stats().free_pages;
}

/* Total physical page count -- pairs with sys_meminfo()'s free-page
 * count so userspace can compute a real used/total percentage. Added
 * alongside sys_cpuinfo() below while finally wiring desktop's sidebar
 * stats to real numbers -- sys_meminfo() itself already existed (from
 * the memory-leak audit) but nothing had ever called it from
 * draw_stats(), so the "MEM" widget stayed hardcoded at "50%" even
 * after that fix landed. */
static uint64_t sys_mem_total(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    return pmm_get_stats().total_pages;
}

/* Live CPU-busy percentage (0-100) for the interval since the previous
 * call to this syscall -- see scheduler_get_cpu_percent()'s own comment
 * in scheduler.c for how this is actually measured (a real idle task's
 * tick count, not a since-boot average or anything approximated from
 * userspace timing). Same motivation as sys_mem_total() above: the
 * "CPU" sidebar widget was hardcoded at "8%" the whole time. */
static uint64_t sys_cpuinfo(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    return (uint64_t)scheduler_get_cpu_percent();
}

/* Used IPC queue slots out of IPC_MAX_QUEUES (16) -- added alongside
 * the queue-leak fix (windowed_ipc_queues_free(), called from
 * process_reap()) so it's actually observable, not trusted, same
 * reasoning as sys_meminfo() for the process-reap page leak. See
 * ipc_used_count()'s comment in ipc.c. */
static uint64_t sys_ipcinfo(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    return (uint64_t)ipc_used_count();
}

/* Exact count of process_t entries currently tracked (live + zombie).
 * Added specifically to verify the orphan-reparenting fix
 * (reap_orphaned_zombies(), scheduler.c) with a noise-free integer --
 * a single orphaned process's leak is only ~20-25 pages, easy to lose
 * in sys_meminfo()'s free-page count alone against ordinary allocator
 * fluctuation (the original, much larger memory-leak fix was verified
 * over 10+ cumulative cycles for exactly this reason; a single orphan
 * needs a sharper signal than one before/after page-count snapshot). */
static uint64_t sys_procinfo(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    return (uint64_t)scheduler_process_count();
}

/* Wall-clock time, see SYS_RTC in syscall.h. */
static uint64_t sys_rtc(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a2;(void)a3;(void)a4;(void)a5;
    if (a1 == 1) return rtc_debug(0);   /* diagnostics for the 'date' command */
    if (a1 == 2) return rtc_debug(1);
    rtc_time_t t;
    if (rtc_read(&t) != 0) return 0;
    return ((uint64_t)t.year << 40) | ((uint64_t)t.month << 32) |
           ((uint64_t)t.day << 24)  | ((uint64_t)t.hour << 16) |
           ((uint64_t)t.minute << 8) | (uint64_t)t.second;
}

/* SYS_MODS, see syscall.h. */
static uint64_t sys_mods(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    extern int keyboard_mods(void);
    return (uint64_t)keyboard_mods();
}

/* SYS_RTCSET, see syscall.h. */
static uint64_t sys_rtcset(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a2;(void)a3;(void)a4;(void)a5;
    if ((a1 >> 40) > 2099) return (uint64_t)-1;
    rtc_time_t t = { (uint16_t)(a1 >> 40), (uint8_t)(a1 >> 32), (uint8_t)(a1 >> 24),
                     (uint8_t)(a1 >> 16), (uint8_t)(a1 >> 8), (uint8_t)a1 };
    if (rtc_write(&t) != 0) return (uint64_t)-1;
    char m[] = "[rtc] clock set to 0000-00-00 00:00 UTC\n";
    unsigned v[5] = { t.year, t.month, t.day, t.hour, t.minute };
    static const int end[5] = { 22, 25, 28, 31, 34 }, len[5] = { 4, 2, 2, 2, 2 };
    for (int i = 0; i < 5; i++) for (int k = 0; k < len[i]; k++, v[i] /= 10) m[end[i] - k] = (char)('0' + v[i] % 10);
    vga_serial_write(m, sizeof m - 1);
    return 0;
}

static uint64_t sys_fseek(uint64_t fd, uint64_t off, uint64_t whence, uint64_t a4, uint64_t a5) {
    (void)a4;(void)a5;
    return (uint64_t)vfs_seek((int)fd, (int64_t)off, (int)whence);
}
static uint64_t sys_fsize(uint64_t fd, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a2;(void)a3;(void)a4;(void)a5;
    return (uint64_t)vfs_size((int)fd);
}

static uint64_t sys_dbglog(uint64_t buf,uint64_t len,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a3;(void)a4;(void)a5;
    const char* s=(const char*)buf;
    if(!s||len==0) return 0;
    if(len>512) len=512;
    vga_serial_write(s,len);
    return len;
}
static uint64_t sys_keyev(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    extern int keyboard_get_event(key_event_t*);
    extern int keyboard_available(void);
    if (!keyboard_available()) return 0;
    key_event_t e;
    if (!keyboard_get_event(&e)) return 0;
    if (!e.pressed) return 0;
    return keyev_pack(e.scancode, e.ascii, e.shift, e.ctrl, e.alt, e.capslock);
}
static uint64_t sys_clipset(uint64_t buf,uint64_t len,uint64_t type,uint64_t a4,uint64_t a5){
    (void)a4;(void)a5;
    if (len > CLIP_MAX) return (uint64_t)-1;
    return (uint64_t)clip_set((const void*)buf,(uint32_t)len,(uint32_t)type);
}
static uint64_t sys_clipget(uint64_t buf,uint64_t max,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a3;(void)a4;(void)a5;
    if (max > CLIP_MAX) max = CLIP_MAX;
    return (uint64_t)clip_get((void*)buf,(uint32_t)max);
}
static uint64_t sys_clipinfo(uint64_t pl,uint64_t pt,uint64_t ps,uint64_t a4,uint64_t a5){
    (void)a4;(void)a5;
    clip_info((uint32_t*)pl,(uint32_t*)pt,(uint32_t*)ps);
    return 0;
}
static uint64_t sys_ioinfo(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    return (uint64_t)(ata_irq_active() ? 1 : 0) | (uint64_t)(ata_dma_active() ? 2 : 0) | (uint64_t)(ata_dma_reads_active() ? 4 : 0);
}
static uint64_t sys_savechunk(uint64_t path_arg, uint64_t buf, uint64_t len, uint64_t offset, uint64_t a5) {
    (void)a5;
    const char* path = (const char*)path_arg;
    if (!path_is_ycfs(path)) return (uint64_t)-1;
    extern int64_t ycfs_write_chunk(const char*, uint64_t, const void*, uint32_t);
    static int first_call = 1;
    static ata_stats_t rep_prev;      /* what the last per-second line already reported */
    if (first_call) { rep_prev = ata_stats; first_call = 0; }   /* drop everything counted since boot */
    uint32_t lo0, hi0; __asm__ volatile("rdtsc" : "=a"(lo0), "=d"(hi0));
    uint64_t t0 = ((uint64_t)hi0 << 32) | lo0;
    int64_t n = ycfs_write_chunk(path, offset, (const void*)buf, (uint32_t)len);
    uint32_t lo1, hi1; __asm__ volatile("rdtsc" : "=a"(lo1), "=d"(hi1));
    uint64_t t1 = ((uint64_t)hi1 << 32) | lo1;
    static uint64_t acc_calls, acc_cycles, acc_bytes, win_start;
    acc_calls++; acc_cycles += t1 - t0; acc_bytes += (n > 0 ? (uint64_t)n : 0);
    if (!win_start) win_start = t1;
    if (t1 - win_start >= 2000000000ULL) {          /* ~1 s at 2 GHz */
        /* Differences against the previous report. The counters themselves are never reset: several
         * processes can now be inside disk operations at once, so a reset by one would corrupt
         * another's measurement (it showed up as huge garbage numbers in the [slow] lines). */
        ata_stats_t cur = ata_stats, st;
        st.rd_cmds = cur.rd_cmds - rep_prev.rd_cmds; st.rd_sectors = cur.rd_sectors - rep_prev.rd_sectors; st.rd_cycles = cur.rd_cycles - rep_prev.rd_cycles;
        st.wr_cmds = cur.wr_cmds - rep_prev.wr_cmds; st.wr_sectors = cur.wr_sectors - rep_prev.wr_sectors; st.wr_cycles = cur.wr_cycles - rep_prev.wr_cycles;
        st.fl_cmds = cur.fl_cmds - rep_prev.fl_cmds; st.fl_cycles = cur.fl_cycles - rep_prev.fl_cycles;
        st.dma_cmds = cur.dma_cmds - rep_prev.dma_cmds; st.pio_cmds = cur.pio_cmds - rep_prev.pio_cmds; st.rd_dma_cmds = cur.rd_dma_cmds - rep_prev.rd_dma_cmds;
        rep_prev = cur;
        char b[200]; int k = 0;
        #define LP(s_) { const char* q_ = s_; while (*q_) b[k++] = *q_++; }
        #define LN(v_) { char tmp_[24]; int l_ = 0; uint64_t x_ = (v_); if (!x_) tmp_[l_++] = '0'; while (x_) { tmp_[l_++] = (char)('0' + x_ % 10); x_ /= 10; } while (l_) b[k++] = tmp_[--l_]; }
        LP("[ata] calls=") LN(acc_calls) LP(" KB=") LN(acc_bytes / 1024) LP(" in-syscall=") LN(acc_cycles / 1000000) LP("Mc")
        LP(" | rd cmds=") LN(st.rd_cmds) LP(" sec=") LN(st.rd_sectors) LP(" ") LN(st.rd_cycles / 1000000) LP("Mc dma=") LN(st.rd_dma_cmds)
        LP(" | wr cmds=") LN(st.wr_cmds) LP(" sec=") LN(st.wr_sectors) LP(" ") LN(st.wr_cycles / 1000000) LP("Mc")
        LP(" | flush n=") LN(st.fl_cmds) LP(" ") LN(st.fl_cycles / 1000000) LP("Mc | wr-by dma=") LN(st.dma_cmds) LP(" pio=") LN(st.pio_cmds) LP(" (1000Mc ~ 0.46s)\n")
        #undef LP
        #undef LN
        vga_serial_write(b, (uint64_t)k);
        acc_calls = acc_cycles = acc_bytes = 0; win_start = t1;
    }
    return (n < 0) ? (uint64_t)-1 : (uint64_t)n;
}

static uint64_t sys_get_exec_arg(uint64_t buf, uint64_t bufsize, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a3;(void)a4;(void)a5;
    char* out = (char*)buf;
    if (bufsize == 0) {
        return 0;
    }
    /* exec_arg now lives directly on the calling process's own
     * process_t (set by sys_exec() when it spawned this process),
     * instead of a level-indexed static array. Empty for anything not
     * spawned via sys_exec (e.g. the very first process kernel_main.c
     * launches directly) -- no argument, not an error, since
     * process_t.exec_arg is zero-initialized by kzalloc() in
     * process_create() and scheduler_init(). */
    const char* src = process_leader(process_current())->exec_arg;
    uint64_t n = 0;
    while (src[n] && n < bufsize - 1) {
        out[n] = src[n];
        n++;
    }
    out[n] = 0;
    return n;
}
static uint64_t sys_shutdown(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    syslog_write("SHUTDOWN","Clean shutdown");
    syslog_flush();
    { extern void ycfs_shutdown_prepare(void); ycfs_shutdown_prepare(); }   /* last disk write: the disk now says "clean" */
    __asm__ volatile("outw %0, %1"::"a"((uint16_t)0x2000),"Nd"((uint16_t)0x604));
    __asm__ volatile("outw %0, %1"::"a"((uint16_t)0x2000),"Nd"((uint16_t)0xB004));
    __asm__ volatile("cli;hlt");
    return 0;
}
static uint64_t sys_reboot(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    syslog_write("SHUTDOWN","Reboot");
    syslog_flush();
    { extern void ycfs_shutdown_prepare(void); ycfs_shutdown_prepare(); }   /* the disk says "clean" before the reset */
    uint8_t tmp;
    do { __asm__ volatile("inb $0x64,%0":"=a"(tmp)); } while(tmp & 0x02);
    __asm__ volatile("outb %0,$0x64"::"a"((uint8_t)0xFE));
    __asm__ volatile("cli;hlt");
    return 0;
}
static uint64_t sys_fread(uint64_t fd,uint64_t buf,uint64_t size,uint64_t a4,uint64_t a5){
    (void)a4;(void)a5;
    return vfs_read((int)fd,(void*)buf,size);
}
static uint64_t sys_fbinfo(uint64_t buf, uint64_t a2, uint64_t a3,
                            uint64_t a4, uint64_t a5) {
    (void)a2;(void)a3;(void)a4;(void)a5;
    if (!fb_available()) return (uint64_t)-1;
    uint64_t* out = (uint64_t*)buf;
    fb_info_t* info = fb_get_info();
    out[0] = info->addr;
    out[1] = info->width;
    out[2] = info->height;
    out[3] = info->pitch;
    out[4] = info->bpp;
    return 0;
}
static uint64_t sys_fbwrite(uint64_t x, uint64_t y, uint64_t w,
                             uint64_t h, uint64_t pixels) {
    if (!fb_available()) return (uint64_t)-1;
    fb_info_t* info = fb_get_info();
    if (x + w > info->width || y + h > info->height) return (uint64_t)-1;
    uint32_t* src = (uint32_t*)pixels;
    /* A full-screen blit is ~8 MB of copying. It touches nothing but the caller's buffer and the
     * framebuffer, so it does not need interrupts off: with them off, every disk completion (and
     * timer tick) that arrived during the copy waited for it -- measured as a background copy
     * running at half speed while the desktop redraws. Interrupts are switched back off before
     * returning, as every system call expects. */
    __asm__ volatile ("sti" : : : "memory");
    for (uint64_t row = 0; row < h; row++) {
        uint32_t* dst = (uint32_t*)(info->addr
                        + (y + row) * info->pitch
                        + x * (info->bpp / 8));
        for (uint64_t col = 0; col < w; col++)
            dst[col] = src[row * w + col];
    }
    __asm__ volatile ("cli" : : : "memory");
    return 0;
}
static uint64_t sys_keypoll(uint64_t a1,uint64_t a2,uint64_t a3,
                             uint64_t a4,uint64_t a5) {
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    extern int keyboard_get_event(key_event_t*);
    extern int keyboard_available(void);
    if (!keyboard_available()) return 0;
    key_event_t e;
    if (!keyboard_get_event(&e)) return 0;
    if (!e.pressed) return 0;
    /* Scancodes checked FIRST — arrow keys produce numpad ASCII chars
       (4/6/8/2) on some keyboards so we must intercept before e.ascii */
    switch (e.scancode) {
        case 0x48: return 1001;
        case 0x50: return 1002;
        case 0x4B: return 1003;
        case 0x4D: return 1004;
        case 0x47: return 1005;
        case 0x4F: return 1006;
        case 0x53: return 1007;
        case 0x49: return 1008;
        case 0x51: return 1009;
    }
    if (e.ascii) return (uint64_t)e.ascii;
    return 0;
}
static uint64_t sys_ticks(uint64_t a1,uint64_t a2,uint64_t a3,
                           uint64_t a4,uint64_t a5) {
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    extern uint64_t scheduler_get_ticks(void);
    extern void sched_note_progress(void);
    sched_note_progress();                       /* the freeze detective: this process is alive and finishing frames */
    syslog_tick();                               /* process context: a safe place to save new log lines */
    return scheduler_get_ticks();
}
static uint64_t sys_mouseread(uint64_t buf, uint64_t a2, uint64_t a3,
                               uint64_t a4, uint64_t a5) {
    (void)a2;(void)a3;(void)a4;(void)a5;
    uint64_t* out = (uint64_t*)buf;
    if (!out) return (uint64_t)-1;
    out[0] = (uint64_t)mouse_get_x();
    out[1] = (uint64_t)mouse_get_y();
    out[2] = (uint64_t)mouse_get_buttons();
    return 0;
}
#include <kernel/fat16.h>
static uint64_t sys_readdir(uint64_t buf, uint64_t max, uint64_t a3,
                             uint64_t a4, uint64_t a5) {
    (void)a3;(void)a4;(void)a5;
    fat16_entry_t* entries = (fat16_entry_t*)buf;
    if (!entries || max == 0) return 0;
    return (uint64_t)fat16_list(entries, (int)max);
}
static uint64_t sys_savefile(uint64_t path_arg, uint64_t buf,
                              uint64_t size, uint64_t a4, uint64_t a5) {
    (void)a4;(void)a5;
    const char* path = (const char*)path_arg;
    if (path_is_ycfs(path)) {
        extern int64_t ycfs_savefile(const char*, const void*, uint32_t);
        int64_t n = ycfs_savefile(path, (const void*)buf, (uint32_t)size);
        return (n < 0) ? (uint64_t)-1 : (uint64_t)n;
    }
    /* extract filename after last '/' */
    const char* name = path;
    for(const char* p = path; *p; p++) if(*p=='/') name=p+1;
    if(!name[0]) return (uint64_t)-1;
    syslog_write("SAVEFILE",name);
    int fd = fat16_create(name);
    if(fd < 0) return (uint64_t)-1;
    int n = fat16_write(fd, (const void*)buf, (uint32_t)size);
    fat16_close(fd);
    return (n < 0) ? (uint64_t)-1 : (uint64_t)n;
}
static uint64_t sys_set_session_uid(uint64_t uid, uint64_t gid, uint64_t a3,
                                     uint64_t a4, uint64_t a5) {
    (void)a3; (void)a4; (void)a5;
    session_set_uid((uint32_t)uid, (uint32_t)gid);
    return 0;
}
static uint64_t sys_youdo(uint64_t on, uint64_t a2, uint64_t a3,
                           uint64_t a4, uint64_t a5) {
    (void)a2; (void)a3; (void)a4; (void)a5;
    session_set_elevated((int)on);
    return 0;
}
static uint64_t sys_chmod(uint64_t path, uint64_t perm, uint64_t a3,
                           uint64_t a4, uint64_t a5) {
    (void)a3; (void)a4; (void)a5;
    extern int ycfs_chmod(const char*, uint16_t);
    return (uint64_t)(int64_t)ycfs_chmod((const char*)path, (uint16_t)perm);
}
static uint64_t sys_chown(uint64_t path, uint64_t uid, uint64_t gid,
                           uint64_t a4, uint64_t a5) {
    (void)a4; (void)a5;
    extern int ycfs_chown(const char*, uint32_t, uint32_t);
    return (uint64_t)(int64_t)ycfs_chown((const char*)path, (uint32_t)uid, (uint32_t)gid);
}
static uint64_t sys_fileinfo(uint64_t path, uint64_t uid_out, uint64_t gid_out,
                              uint64_t perm_out, uint64_t a5) {
    (void)a5;
    extern int ycfs_get_owner(const char*, uint32_t*, uint32_t*, uint16_t*);
    return (uint64_t)(int64_t)ycfs_get_owner((const char*)path, (uint32_t*)uid_out,
                                              (uint32_t*)gid_out, (uint16_t*)perm_out);
}
static uint64_t sys_play_pcm(uint64_t ptr, uint64_t count, uint64_t rate,
                              uint64_t channels, uint64_t a5) {
    (void)a5;
    extern int ac97_play_pcm(const int16_t*, uint32_t, uint32_t, uint8_t);
    return (uint64_t)(int64_t)ac97_play_pcm((const int16_t*)ptr, (uint32_t)count,
                                             (uint32_t)rate, (uint8_t)channels);
}
static uint64_t sys_pcm_done(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5;
    extern int ac97_is_done(void);
    return (uint64_t)ac97_is_done();
}
static uint64_t sys_pcm_can_submit(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5;
    extern int ac97_can_submit(void);
    return (uint64_t)ac97_can_submit();
}
static uint64_t sys_play_stream(uint64_t ptr, uint64_t count, uint64_t rate,
                                 uint64_t channels, uint64_t a5) {
    (void)rate; (void)channels; (void)a5;
    return (uint64_t)(int64_t)ac97_stream_start(process_current()->tgid, (const int16_t*)ptr, (uint32_t)count);
}
/* SYS_THREAD(op, a, b, c): threads (kernel/thread.h). */
static uint64_t sys_thread(uint64_t op, uint64_t a, uint64_t b, uint64_t c, uint64_t a5) {
    (void)a5;
    switch (op) {
    case THREAD_CREATE: return (uint64_t)(int64_t)thread_create(a, b, c);
    case THREAD_EXIT:   thread_exit(a); return 0;
    case THREAD_JOIN: {
        uint64_t v = 0;
        int r = thread_join((uint32_t)a, &v);
        if (r == 0 && b) *(uint64_t*)b = v;
        return (uint64_t)(int64_t)r;
    }
    case THREAD_WAIT:   return (uint64_t)(int64_t)thread_wait((const int*)a, (int)b);
    case THREAD_WAKE:   return (uint64_t)(int64_t)thread_wake((const int*)a, (int)b);
    }
    return (uint64_t)-1;
}
/* SYS_NET(op, a, b): the network, for programs (kernel/netapi.h). */
static int64_t sys_sock(uint64_t op, uint64_t a, uint64_t b, uint64_t c) {
    uint32_t me = process_current()->tgid;
    net_poll();
    if (op == NET_OPEN) return tcp_open(me);
    if (a >= TCP_MAX_CONNS || !tcp_owned((int)a, me)) return -9;          /* EBADF */
    int s = (int)a;
    if (op == NET_CONNECT) {
        const uint8_t* ip = (const uint8_t*)b;
        if (!ip || c > 65535) return -22;
        if (!(net_config()->ip[0])) return -101;                         /* ENETUNREACH */
        uint32_t lo, hi;
        __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
        return tcp_connect(s, ip, (uint16_t)c, lo ^ hi * 31);
    }
    if (op == NET_SEND) return b || !c ? tcp_send(s, (const void*)b, c) : -22;
    if (op == NET_RECV) return b || !c ? tcp_recv(s, (void*)b, c) : -22;
    if (op == NET_SHUTDOWN) return b <= 2 ? tcp_shutdown(s, (int)b) : -22;
    if (op == NET_CLOSE) { tcp_close(s); return 0; }
    if (op == NET_STATUS && b) { tcp_status(s, (net_sock_t*)b); return 0; }
    return -22;
}
static uint64_t sys_net(uint64_t op, uint64_t a, uint64_t b, uint64_t c, uint64_t a5) {
    (void)a5;
    extern int rtl8139_present(void);
    if (op >= NET_OPEN) return (uint64_t)(rtl8139_present() ? sys_sock(op, a, b, c) : -101);
    if (!rtl8139_present()) return (uint64_t)(int64_t)NET_NO_NETWORK;
    if (op == NET_INFO && a) {
        net_info_t* out = (net_info_t*)a;
        const net_config_t* c = net_config();
        for (int i = 0; i < 4; i++) { out->ip[i] = c->ip[i]; out->netmask[i] = c->netmask[i]; out->gateway[i] = c->gateway[i]; out->dns[i] = c->dns[i]; }
        rtl8139_get_mac(out->mac);
        out->dhcp = (uint8_t)dhcp_bound();
        return 0;
    }
    if (op == NET_RESOLVE && a && b) {
        char name[256];
        const char* in = (const char*)a;
        int n = 0;
        while (n < 255 && in[n]) { name[n] = in[n]; n++; }
        name[n] = 0;
        uint8_t ip[4];
        uint32_t seed = process_current()->pid;
        for (;;) {
            __asm__ volatile ("cli");           /* the timer polls the network too; a sleep leaves interrupts on */
            net_poll();
            uint32_t lo, hi;
            __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
            int r = dns_query(name, ip, irq_get_ticks(), seed ^ lo);
            if (r != DNS_PENDING) {
                if (r == NET_OK) for (int i = 0; i < 4; i++) ((uint8_t*)b)[i] = ip[i];
                return (uint64_t)(int64_t)r;
            }
            process_sleep(1);                   /* others run; a kill lands here */
        }
    }
    return (uint64_t)-1;
}
/* SYS_AUDIO(op, a, b): the sound stream (ac97.c). */
static uint64_t sys_audio(uint64_t op, uint64_t a, uint64_t b, uint64_t a4, uint64_t a5) {
    (void)a4; (void)a5;
    uint32_t pid = process_current()->tgid;
    switch (op) {
    case AUDIO_WRITE:  return (uint64_t)(int64_t)ac97_audio_write(pid, (const int16_t*)a, b > 0x100000 ? 0x100000u : (uint32_t)b);
    case AUDIO_PLAYED: return ac97_audio_played(pid);
    case AUDIO_STOP:   return (uint64_t)(int64_t)ac97_audio_stop(pid);
    case AUDIO_PAUSE:  return (uint64_t)(int64_t)ac97_audio_pause(pid, a != 0);
    case AUDIO_VOLUME: return (uint64_t)(int64_t)ac97_audio_volume((int)(int64_t)a);
    }
    return (uint64_t)-1;
}
static uint64_t sys_fs(uint64_t op, uint64_t a, uint64_t b, uint64_t c, uint64_t a5) {
    (void)a5;
    return (uint64_t)fs_call(process_current()->tgid, op, a, b, c);
}
static uint64_t sys_clock(uint64_t op, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a2; (void)a3; (void)a4; (void)a5;
    extern uint64_t scheduler_get_ticks(void);      /* unlike SYS_TICKS: nothing for the freeze detective */
    if (op == CLOCK_OP_UPTIME) return scheduler_get_ticks();
    if (op == CLOCK_OP_CPU) return process_leader(process_current())->ticks;
    return (uint64_t)-1;
}
static uint64_t sys_stream_active(uint64_t a1, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a1; (void)a2; (void)a3; (void)a4; (void)a5;
    extern int ac97_stream_is_playing(void);
    return (uint64_t)ac97_stream_is_playing();
}
static uint64_t sys_ac97_debug(uint64_t which, uint64_t a2, uint64_t a3, uint64_t a4, uint64_t a5) {
    (void)a3; (void)a4; (void)a5;
    extern uint32_t ac97_debug_irq_fire_count(void);
    extern uint32_t ac97_debug_irq_bcis_count(void);
    extern uint32_t ac97_debug_last_sr(void);
    extern uint32_t ac97_debug_current_civ_lvi(void);
    extern uint32_t ac97_debug_ring_counts(void);
    extern uint32_t ac97_debug_path_counts(void);
    extern void ac97_debug_restart_log_reset(void);
    extern uint32_t ac97_debug_restart_log_get(uint32_t);
    extern uint32_t ac97_debug_cold_start_duration(void);
    extern uint32_t ac97_debug_last_alloc_fail_pages(void);
    extern uint32_t ac97_debug_feed_counts_a(void);
    extern uint32_t ac97_debug_feed_counts_b(void);
    extern uint32_t ac97_stream_played_samples(void);
    if (which == 12) return ac97_stream_played_samples();
    if (which == 0) return ac97_debug_irq_fire_count();
    if (which == 1) return ac97_debug_irq_bcis_count();
    if (which == 2) return ac97_debug_last_sr();
    if (which == 3) return ac97_debug_current_civ_lvi();
    if (which == 4) return ac97_debug_ring_counts();
    if (which == 5) return ac97_debug_path_counts();
    if (which == 6) { ac97_debug_restart_log_reset(); return 0; }
    if (which == 7) return ac97_debug_restart_log_get((uint32_t)a2);
    if (which == 8) return ac97_debug_cold_start_duration();
    if (which == 9) return ac97_debug_last_alloc_fail_pages();
    if (which == 10) return ac97_debug_feed_counts_a();
    return ac97_debug_feed_counts_b(); /* which == 11 */
}
typedef uint64_t (*syscall_fn_t)(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t);

static uint64_t sys_readcrash(uint64_t buf,uint64_t sz,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a3;(void)a4;(void)a5;
    return (uint64_t)(int64_t)crash_read((void*)buf,(uint32_t)sz);
}
static uint64_t sys_mousewheel(uint64_t a1,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a1;(void)a2;(void)a3;(void)a4;(void)a5;
    return (uint64_t)(int64_t)mouse_get_wheel_delta();
}
static uint64_t sys_mousedbg(uint64_t buf,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a2;(void)a3;(void)a4;(void)a5;
    uint64_t* out=(uint64_t*)buf;
    if(!out)return (uint64_t)-1;
    out[0]=(uint64_t)mouse_get_debug_len();
    out[1]=(uint64_t)mouse_get_debug_byte3();
    out[2]=(uint64_t)mouse_has_wheel_support();
    out[3]=(uint64_t)(int64_t)mouse_get_wheel_delta();
    return 0;
}
static uint64_t sys_readsyslog(uint64_t buf,uint64_t sz,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a3;(void)a4;(void)a5;
    return (uint64_t)(int64_t)syslog_read((void*)buf,(uint32_t)sz);
}
static int path_is_ycfs(const char* p) {
    if (p[0] == '/') p++;
    return p[0]=='y'&&p[1]=='c'&&p[2]=='f'&&p[3]=='s'&&(p[4]=='/'||p[4]==0);
}
static uint64_t sys_readdir2(uint64_t path,uint64_t buf,uint64_t max,uint64_t a4,uint64_t a5){
    (void)a4;(void)a5;
    const char* p = (const char*)path;
    if (path_is_ycfs(p)) {
        extern int ycfs_list_dir(const char*, void*, int);
        return (uint64_t)(int64_t)ycfs_list_dir(p, (void*)buf, (int)max);
    }
    return (uint64_t)(int64_t)fat16_list_dir(p,(fat16_entry_t*)buf,(int)max);
}
static uint64_t sys_rename(uint64_t op,uint64_t np,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a3;(void)a4;(void)a5;
    const char* o = (const char*)op;
    if (path_is_ycfs(o)) {
        extern int ycfs_rename(const char*, const char*);
        return (uint64_t)(int64_t)ycfs_rename(o, (const char*)np);
    }
    return (uint64_t)(int64_t)fat16_rename(o,(const char*)np);
}
static uint64_t sys_msgpost(uint64_t name,uint64_t data,uint64_t len,uint64_t a4,uint64_t a5){
    (void)a4;(void)a5;
    return (uint64_t)(int64_t)ipc_post((const char*)name,(const void*)data,(uint32_t)len);
}
static uint64_t sys_msgrecv(uint64_t name,uint64_t data,uint64_t lenp,uint64_t fromp,uint64_t a5){
    (void)a5;
    return (uint64_t)(int64_t)ipc_recv((const char*)name,(void*)data,(uint32_t*)lenp,(uint32_t*)fromp);
}
static uint64_t sys_mqcreate(uint64_t name,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a2;(void)a3;(void)a4;(void)a5;
    return (uint64_t)(int64_t)ipc_create((const char*)name);
}
static uint64_t sys_stat(uint64_t p,uint64_t so,uint64_t io,uint64_t a4,uint64_t a5){
    (void)a4;(void)a5;uint32_t sz=0;uint8_t isd=0;
    const char* path = (const char*)p;
    int r;
    if (path_is_ycfs(path)) {
        extern int ycfs_stat(const char*, uint32_t*, uint8_t*);
        r = ycfs_stat(path,&sz,&isd);
    } else {
        r = fat16_stat(path,&sz,&isd);
    }
    if (r < 0) return (uint64_t)-1ULL;
    if (so) *(uint32_t*)so = sz;
    if (io) *(uint8_t*)io  = isd;
    return 0;
}
static uint64_t sys_mkdir(uint64_t p,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a2;(void)a3;(void)a4;(void)a5;
    const char* path = (const char*)p;
    if (path_is_ycfs(path)) {
        extern int ycfs_mkdir(const char*);
        return (uint64_t)(int64_t)ycfs_mkdir(path);
    }
    return (uint64_t)(int64_t)fat16_mkdir(path);
}
static uint64_t sys_unlink(uint64_t p,uint64_t a2,uint64_t a3,uint64_t a4,uint64_t a5){
    (void)a2;(void)a3;(void)a4;(void)a5;
    const char* path = (const char*)p;
    if (path_is_ycfs(path)) {
        extern int ycfs_unlink(const char*);
        return (uint64_t)(int64_t)ycfs_unlink(path);
    }
    return (uint64_t)(int64_t)fat16_unlink(path);
}
/* SYS_UNLINKV(packed, len, count): delete several files / empty folders in one call (unlinkv.h). A run of /ycfs paths
 * is handed to ycfs_unlink_many together; any other path is deleted on its own, as SYS_UNLINK does. */
static uint64_t sys_unlinkv(uint64_t packed,uint64_t len,uint64_t count,uint64_t a4,uint64_t a5){
    (void)a4;(void)a5;
    const char* list[UNLINKV_MAX_PATHS];
    int n=unlinkv_split((const char*)packed,len,count,list);
    if(n<0) return (uint64_t)(int64_t)-1;
    extern int ycfs_unlink_many(const char* const*,int);
    int removed=0,i=0;
    while(i<n){
        if(path_is_ycfs(list[i])){
            int j=i;
            while(j<n&&path_is_ycfs(list[j])) j++;
            int r=ycfs_unlink_many(&list[i],j-i);
            if(r<0) return removed>0?(uint64_t)removed:(uint64_t)(int64_t)-1;
            removed+=r;
            if(r<j-i) return (uint64_t)removed;       /* the next one was refused: stop, like the caller expects */
            i=j;
        }else{
            if(fat16_unlink(list[i])!=0) return (uint64_t)removed;
            removed++;i++;
        }
    }
    return (uint64_t)removed;
}
/* Each entry names its number, so two patches adding calls cannot shift each other.
 * tests/host/syscall_table_test.py checks the table against both headers. */
static syscall_fn_t syscall_table[SYSCALL_COUNT] = {
    [SYS_EXIT            ] = sys_exit,
    [SYS_WRITE           ] = sys_write,
    [SYS_READ            ] = sys_read,
    [SYS_GETPID          ] = sys_getpid,
    [SYS_YIELD           ] = sys_yield,
    [SYS_SLEEP           ] = sys_sleep,
    [SYS_OPEN            ] = sys_open,
    [SYS_CLOSE           ] = sys_close,
    [SYS_FREAD           ] = sys_fread,
    [SYS_SHUTDOWN        ] = sys_shutdown,
    [SYS_REBOOT          ] = sys_reboot,
    [SYS_EXEC            ] = sys_exec,
    [SYS_FBINFO          ] = sys_fbinfo,
    [SYS_FBWRITE         ] = sys_fbwrite,
    [SYS_KEYPOLL         ] = sys_keypoll,
    [SYS_TICKS           ] = sys_ticks,
    [SYS_MOUSEREAD       ] = sys_mouseread,
    [SYS_READDIR         ] = sys_readdir,
    [SYS_SAVEFILE        ] = sys_savefile,
    [SYS_STAT            ] = sys_stat,
    [SYS_MKDIR           ] = sys_mkdir,
    [SYS_UNLINK          ] = sys_unlink,
    [SYS_MSGPOST         ] = sys_msgpost,
    [SYS_MSGRECV         ] = sys_msgrecv,
    [SYS_MQCREATE        ] = sys_mqcreate,
    [SYS_RENAME          ] = sys_rename,
    [SYS_READDIR2        ] = sys_readdir2,
    [SYS_READCRASH       ] = sys_readcrash,
    [SYS_READSYSLOG      ] = sys_readsyslog,
    [SYS_MOUSEDBG        ] = sys_mousedbg,
    [SYS_MOUSEWHEEL      ] = sys_mousewheel,
    [SYS_SET_SESSION_UID ] = sys_set_session_uid,
    [SYS_YOUDO           ] = sys_youdo,
    [SYS_CHMOD           ] = sys_chmod,
    [SYS_CHOWN           ] = sys_chown,
    [SYS_FILEINFO        ] = sys_fileinfo,
    [SYS_PLAY_PCM        ] = sys_play_pcm,
    [SYS_PCM_DONE        ] = sys_pcm_done,
    [SYS_AC97_DEBUG      ] = sys_ac97_debug,
    [SYS_PCM_CAN_SUBMIT  ] = sys_pcm_can_submit,
    [SYS_PLAY_STREAM     ] = sys_play_stream,
    [SYS_STREAM_ACTIVE   ] = sys_stream_active,
    [SYS_GET_EXEC_ARG    ] = sys_get_exec_arg,
    [SYS_SPAWN           ] = sys_spawn,
    [SYS_WAIT_NONBLOCK   ] = sys_wait_nonblock,
    [SYS_KILL            ] = sys_kill,
    [SYS_MEMINFO         ] = sys_meminfo,
    [SYS_MEM_TOTAL       ] = sys_mem_total,
    [SYS_CPUINFO         ] = sys_cpuinfo,
    [SYS_IPCINFO         ] = sys_ipcinfo,
    [SYS_PROCCOUNT       ] = sys_procinfo,
    [SYS_RTC             ] = sys_rtc,
    [SYS_FSEEK           ] = sys_fseek,
    [SYS_FSIZE           ] = sys_fsize,
    [SYS_SAVECHUNK       ] = sys_savechunk,
    [SYS_DBGLOG          ] = sys_dbglog,
    [SYS_IOINFO          ] = sys_ioinfo,
    [SYS_KEYEV           ] = sys_keyev,
    [SYS_CLIPSET         ] = sys_clipset,
    [SYS_CLIPGET         ] = sys_clipget,
    [SYS_CLIPINFO        ] = sys_clipinfo,
    [SYS_TTYFG           ] = sys_ttyfg,
    [SYS_READDIR3        ] = sys_readdir3,
    [SYS_FSSEQ           ] = sys_fsseq,
    [SYS_FSSTAT          ] = sys_fsstat,
    [SYS_UNLINKV         ] = sys_unlinkv,
    [SYS_RTCSET          ] = sys_rtcset,
    [SYS_MODS            ] = sys_mods,
    [SYS_SBRK            ] = sys_sbrk,
    [SYS_AUDIO           ] = sys_audio,
    [SYS_THREAD          ] = sys_thread,
    [SYS_NET             ] = sys_net,
    [SYS_FS              ] = sys_fs,
    [SYS_CLOCK           ] = sys_clock,
};
uint64_t syscall_handler(uint64_t num,uint64_t a1,uint64_t a2,
                         uint64_t a3,uint64_t a4,uint64_t a5){
    if(num>=SYSCALL_COUNT||!syscall_table[num]) return (uint64_t)-1;
    uint32_t slo, shi; __asm__ volatile("rdtsc" : "=a"(slo), "=d"(shi));
    uint64_t st0 = ((uint64_t)shi << 32) | slo;
    ata_stats_t before = ata_stats;
    uint64_t ret = syscall_table[num](a1,a2,a3,a4,a5);
    sched_check_pending_kill();   /* a kill that arrived while this call was inside a critical section happens now */
    uint32_t elo, ehi; __asm__ volatile("rdtsc" : "=a"(elo), "=d"(ehi));
    uint64_t took = (((uint64_t)ehi << 32) | elo) - st0;
    /* Diagnostics: any syscall other than the copy step that touched the disk and took
     * more than ~70 ms gets one serial line saying how the time was spent. */
    if (num != SYS_SAVECHUNK && took > 150000000ULL &&
        (ata_stats.rd_cmds != before.rd_cmds || ata_stats.wr_cmds != before.wr_cmds)) {
        char b[200]; int k = 0;
        #define LP(s_) { const char* q_ = s_; while (*q_) b[k++] = *q_++; }
        #define LN(v_) { char tmp_[24]; int l_ = 0; uint64_t x_ = (v_); if (!x_) tmp_[l_++] = '0'; while (x_) { tmp_[l_++] = (char)('0' + x_ % 10); x_ /= 10; } while (l_) b[k++] = tmp_[--l_]; }
        LP("[slow] syscall ") LN(num) LP(" took ") LN(took / 1000000) LP("Mc")
        LP(" | rd cmds=") LN(ata_stats.rd_cmds - before.rd_cmds) LP(" sec=") LN(ata_stats.rd_sectors - before.rd_sectors) LP(" ") LN((ata_stats.rd_cycles - before.rd_cycles) / 1000000) LP("Mc")
        LP(" | wr cmds=") LN(ata_stats.wr_cmds - before.wr_cmds) LP(" sec=") LN(ata_stats.wr_sectors - before.wr_sectors) LP(" ") LN((ata_stats.wr_cycles - before.wr_cycles) / 1000000) LP("Mc")
        LP(" dma=") LN(ata_stats.dma_cmds - before.dma_cmds) LP(" pio=") LN(ata_stats.pio_cmds - before.pio_cmds) LP("\n")
        #undef LP
        #undef LN
        vga_serial_write(b, (uint64_t)k);
    }
    return ret;
}
static inline void wrmsr(uint32_t msr,uint64_t val){
    __asm__ volatile("wrmsr"::"c"(msr),"a"((uint32_t)val),"d"((uint32_t)(val>>32)));
}
static inline uint64_t rdmsr(uint32_t msr){
    uint32_t lo,hi;
    __asm__ volatile("rdmsr":"=a"(lo),"=d"(hi):"c"(msr));
    return ((uint64_t)hi<<32)|lo;
}
extern void syscall_entry(void);
void syscall_init(void){
    fs_init();
    kernel_stack_top=(uint64_t)syscall_kernel_stack+sizeof(syscall_kernel_stack);
    uint64_t efer=rdmsr(0xC0000080);
    efer|=1; wrmsr(0xC0000080,efer);
    uint64_t star=((uint64_t)0x0008<<32)|((uint64_t)0x0018<<48);
    wrmsr(0xC0000081,star);
    wrmsr(0xC0000082,(uint64_t)syscall_entry);
    wrmsr(0xC0000084,0x200);
}
