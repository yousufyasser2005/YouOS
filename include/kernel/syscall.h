#ifndef KERNEL_SYSCALL_H
#define KERNEL_SYSCALL_H
#include <stdint.h>

#define SYS_EXIT       0
#define SYS_WRITE      1
#define SYS_READ       2
#define SYS_GETPID     3
#define SYS_YIELD      4
#define SYS_SLEEP      5
#define SYS_OPEN        6
#define SYS_CLOSE       7
#define SYS_FREAD       8
#define SYS_SHUTDOWN    9
#define SYS_REBOOT     10
#define SYS_EXEC       11
#define SYS_FBINFO     12
#define SYS_FBWRITE    13
#define SYS_KEYPOLL    14
#define SYS_TICKS      15
#define SYS_MOUSEREAD  16
#define SYS_READDIR    17
#define SYS_SAVEFILE   18

#define SYS_STAT    19
#define SYS_MKDIR   20
#define SYS_UNLINK  21
#define SYS_MSGPOST  22
#define SYS_MSGRECV  23
#define SYS_MQCREATE 24
#define SYS_RENAME   25
#define SYS_READDIR2 26
#define SYS_READCRASH  27
#define SYS_READSYSLOG 28
#define SYS_MOUSEDBG    29
#define SYS_MOUSEWHEEL  30
#define SYS_SET_SESSION_UID 31
#define SYS_YOUDO 32
#define SYS_CHMOD 33
#define SYS_CHOWN 34
#define SYS_FILEINFO 35
#define SYS_PLAY_PCM 36
#define SYS_PCM_DONE 37
#define SYS_AC97_DEBUG 38
#define SYS_PCM_CAN_SUBMIT 39
#define SYS_PLAY_STREAM 40
#define SYS_STREAM_ACTIVE 41
#define SYS_GET_EXEC_ARG 42

/* Non-blocking spawn/wait pair -- Phase 1 of true concurrent
 * multi-program execution. sys_spawn() is like sys_exec() but returns
 * the child's pid immediately instead of blocking; sys_wait_nonblock()
 * checks (and reaps, if dead) a pid previously returned by sys_spawn()
 * without ever blocking. See spawn_common()/sys_spawn()/
 * sys_wait_nonblock() in syscall.c for the full contract. */
#define SYS_SPAWN         43
#define SYS_WAIT_NONBLOCK 44

/* Forcibly terminates another process -- see process_kill()'s comment
 * in scheduler.c for the full contract. */
#define SYS_KILL          45

/* Free physical page count -- see sys_meminfo()'s comment in
 * syscall.c. */
#define SYS_MEMINFO       46

/* Total physical page count -- pairs with SYS_MEMINFO so userspace can
 * compute a real used/total percentage (desktop's "MEM" sidebar stat
 * was, until now, a hardcoded string -- see sys_mem_total()'s comment
 * in syscall.c). */
#define SYS_MEM_TOTAL     47

/* Live CPU-busy percentage (0-100) for the interval since the previous
 * call -- see scheduler_get_cpu_percent()'s comment in scheduler.c for
 * how this is actually measured (a real idle task, not a since-boot
 * average). Added alongside SYS_MEM_TOTAL for the same reason: desktop's
 * "CPU" sidebar stat was also a hardcoded string. */
#define SYS_CPUINFO       48

/* Number of currently-used ipc.c queue slots out of IPC_MAX_QUEUES (16)
 * -- added alongside the queue-leak fix (ipc_destroy(), now called from
 * process_reap() for windowed processes) so it can actually be verified
 * rather than trusted: open several "newterm" windows and confirm this
 * count goes back down after closing them, instead of climbing forever.
 * See ipc_used_count()'s comment in ipc.c. */
#define SYS_IPCINFO       49

/* Number of process_t entries currently tracked in process_list --
 * live processes AND not-yet-reaped zombies both count. Added
 * specifically to verify the orphan-reparenting fix
 * (reap_orphaned_zombies(), scheduler.c) with an exact integer, free of
 * the allocator noise that makes a single orphan's ~20-page leak hard
 * to distinguish from ordinary fluctuation in sys_meminfo()'s free-page
 * count alone (unlike the much larger, cumulative memory-leak
 * verification, or the exact-count IPC queue test). See
 * scheduler_process_count()'s comment in scheduler.c. */
#define SYS_PROCCOUNT     50

/* Wall-clock time from the CMOS RTC, packed into one u64:
 *   year<<40 | month<<32 | day<<24 | hour<<16 | minute<<8 | second
 * Returns 0 if the RTC is unreadable (year is never 0 on success). */
#define SYS_RTC           51

/* lseek()/fstat-size for open files (see vfs_seek()/vfs_size()).
 * SYS_FSEEK(fd, offset(int64), whence 0=SET 1=CUR 2=END) -> new offset or -1.
 * SYS_FSIZE(fd) -> file size in bytes, or -1. */
#define SYS_FSEEK         52
#define SYS_FSIZE         53

/* SYS_SAVECHUNK(path, buf, len, offset): write one piece of a /ycfs file.
 * offset 0 creates the file (or empties an existing one); later offsets
 * continue it. Returns bytes written or -1. */
#define SYS_SAVECHUNK     54

/* SYS_DBGLOG(buf, len): write text to the serial console ONLY (never drawn
 * on the framebuffer). Max 512 bytes per call. */
#define SYS_DBGLOG        55

/* SYS_IOINFO(): which disk-driver modes are active. bit0 = interrupt-driven waits (a process
 * waiting for the disk sleeps and others run), bit1 = DMA writes, bit2 = DMA reads. */
#define SYS_IOINFO        56

/* SYS_KEYEV() -> packed key press with modifiers (see keyev.h).
 * SYS_CLIPSET(buf,len,type) -> sequence number or -1; SYS_CLIPGET(buf,max) -> full length;
 * SYS_CLIPINFO(&len,&type,&seq) (see clipboard.h). */
#define SYS_KEYEV         57
#define SYS_CLIPSET       58
#define SYS_CLIPGET       59
#define SYS_CLIPINFO      60

/* SYS_TTYFG(owner_pid) -> pid of the foreground job of the terminal owned by that process (the newest live program
 * that inherited its terminal or was started by it with exec), or 0 if there is none. See kernel/ttyfg.h. */
#define SYS_TTYFG         61

/* SYS_READDIR3(path, FsEnt* buf, max, skip) -> number of entries, or -1. Like READDIR2 but each entry is a 64-byte FsEnt
 * (fsent.h): 64-bit size, modified and created time. Only /ycfs paths; any other path returns -1, and the caller
 * falls back to READDIR2. `skip` entries at the start are left out, so any folder can be read page by page. */
#define SYS_READDIR3      62
/* SYS_FSSEQ() -> the /ycfs change counter (starts at 1, grows on every create / write / delete / rename). A program
 * that keeps a listing or an index compares it with the value it saw to know when to re-read. */
#define SYS_FSSEQ         63
/* SYS_FSSTAT(FsStat* out) -> 0, or -1 when out is NULL. Fills in how full /ycfs is (fsstat.h: block size, total and free
 * blocks, total and free inodes). Takes no lock and does no disk access, so it is safe to call every frame. */
#define SYS_FSSTAT        64
/* SYS_UNLINKV(packed, len, count) -> how many of the `count` paths packed (NUL-terminated, back to back) in `packed` were
 * removed, from the start of the list; the next one was refused as SYS_UNLINK would refuse it. -1 for bad arguments
 * (unlinkv.h has the exact rules). Files and empty folders, at most 32 paths / 8192 bytes. /ycfs paths go through ONE
 * journaled transaction and one flush, so 32 deletes cost about what one does (12 disk writes instead of ~400). */
#define SYS_UNLINKV       65

/* SYS_RTCSET(packed) -> 0, or -1. Sets the CMOS clock; `packed` is UTC in SYS_RTC's format. */
#define SYS_RTCSET        66
/* SYS_MODS() -> the modifier keys held right now: 1 Shift, 2 Ctrl, 4 Alt. For clicks; key events carry their own. */
#define SYS_MODS          67
#define SYS_SBRK       68
/* SYS_AUDIO(op, a, b): one stream of signed 16-bit 48000 Hz stereo, owned by one program; it stops when that program
 * ends. -1: no sound card, or another program is playing. */
#define SYS_AUDIO      69
#define AUDIO_WRITE    0   /* (samples, count of int16 values) -> how many were taken, 0 = full; never blocks */
#define AUDIO_PLAYED   1   /* -> values heard since the stream started */
#define AUDIO_STOP     2   /* drop what is queued and start again from 0 */
#define AUDIO_PAUSE    3   /* (1 = pause, 0 = carry on) */
#define AUDIO_VOLUME   4   /* (0..100, or -1 to ask) -> the volume */
/* SYS_THREAD(op, a, b, c): threads of the calling program; user programs use lib/thread.h. */
#define SYS_THREAD     70
#define THREAD_CREATE  0   /* (stub, fn, arg) -> thread id, or -1. stub is entered with fn and arg on its stack */
#define THREAD_EXIT    1   /* (value) ends this thread; in the main thread, the program */
#define THREAD_JOIN    2   /* (id, uint64 *value or 0) waits for it and frees it -> 0, or -1 */
#define THREAD_WAIT    3   /* (int *addr, value) sleep while *addr == value (lib/mutex.h) */
#define THREAD_WAKE    4   /* (int *addr, count) wake sleepers of this program on addr -> how many */
/* SYS_NET(op, a, b): operations and results in kernel/netapi.h; user programs use lib/net.h. */
#define SYS_NET        71
/* SYS_FS(op, a, b, c): files for the C library; SYS_CLOCK(op): time since boot. Both in kernel/fsapi.h. */
#define SYS_FS         72
#define SYS_CLOCK      73
#define SYSCALL_COUNT  74

void syscall_init(void);
#endif
