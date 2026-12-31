#pragma once
#include <stdint.h>

/* Syscall numbers */
#define SYS_EXIT      0
#define SYS_SBRK       68
#define SYS_WRITE     1
#define SYS_READ      2
#define SYS_GETPID    3
#define SYS_YIELD     4
#define SYS_SLEEP     5
#define SYS_OPEN      6
#define SYS_CLOSE     7
#define SYS_FREAD     8
#define SYS_SHUTDOWN  9
#define SYS_REBOOT    10
#define SYS_EXEC      11
#define SYS_FBINFO    12
#define SYS_FBWRITE   13

/* 6-argument syscall wrapper */
static inline uint64_t _sc(uint64_t n, uint64_t a, uint64_t b,
                            uint64_t c, uint64_t d, uint64_t e) {
    uint64_t r;
    register uint64_t r10 __asm__("r10") = d;
    register uint64_t r8  __asm__("r8")  = e;
    __asm__ volatile("syscall"
        : "=a"(r)
        : "0"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8)
        : "rcx", "r11", "memory");
    return r;
}

static inline void    sys_exit(int c)
    { _sc(SYS_EXIT, (uint64_t)c, 0, 0, 0, 0); }
static inline int64_t sys_write(int fd, const void* b, uint64_t l)
    { return (int64_t)_sc(SYS_WRITE, (uint64_t)fd, (uint64_t)b, l, 0, 0); }
static inline int64_t sys_read(int fd, void* b, uint64_t l)
    { return (int64_t)_sc(SYS_READ, (uint64_t)fd, (uint64_t)b, l, 0, 0); }
static inline int     sys_open(const char* p, int f)
    { return (int)_sc(SYS_OPEN, (uint64_t)p, (uint64_t)f, 0, 0, 0); }
static inline int     sys_close(int fd)
    { return (int)_sc(SYS_CLOSE, (uint64_t)fd, 0, 0, 0, 0); }
static inline int64_t sys_fread(int fd, void* b, uint64_t l)
    { return (int64_t)_sc(SYS_FREAD, (uint64_t)fd, (uint64_t)b, l, 0, 0); }
static inline int     sys_getpid(void)
    { return (int)_sc(SYS_GETPID, 0, 0, 0, 0, 0); }
static inline void    sys_yield(void)
    { _sc(SYS_YIELD, 0, 0, 0, 0, 0); }
static inline void    sys_sleep(uint64_t t)
    { _sc(SYS_SLEEP, t, 0, 0, 0, 0); }
/* Move the end of this program's heap by `delta` bytes; returns the old end, or (void*)-1. Use lib/heap.h. */
static inline void*   sys_sbrk(int64_t delta)
    { return (void*)_sc(SYS_SBRK, (uint64_t)delta, 0, 0, 0, 0); }
static inline void    sys_shutdown(void)
    { _sc(SYS_SHUTDOWN, 0, 0, 0, 0, 0); }
static inline void    sys_reboot(void)
    { _sc(SYS_REBOOT, 0, 0, 0, 0, 0); }
/* Blocking exec: runs `name` from the initrd and waits for it to exit.
 * Returns 0 on a clean exit, a negative code if it never launched at
 * all (-1 not found, -2 elf_load failed, -4 process_create failed), or
 * 2 if it launched fine but was killed by a crash the kernel recovered
 * from (see crash_handle()'s comment in crash.c) -- distinct from the
 * negative launch-error codes so a caller checking `r < 0` for "failed
 * to launch" is unaffected unless it specifically also checks for 2,
 * the way shell.c's "exec" command does. */
static inline int64_t sys_exec(const char* name)
    { return (int64_t)_sc(SYS_EXEC, (uint64_t)name, 0, 0, 0, 0); }
static inline int64_t sys_fbinfo(uint64_t* buf)
    { return (int64_t)_sc(SYS_FBINFO, (uint64_t)buf, 0, 0, 0, 0); }
static inline int64_t sys_fbwrite(uint64_t x, uint64_t y, uint64_t w,
                                   uint64_t h, void* pixels)
    { return (int64_t)_sc(SYS_FBWRITE, x, y, w, h, (uint64_t)pixels); }
#define SYS_KEYPOLL  14
#define SYS_TICKS    15
static inline int64_t sys_keypoll(void)
    { return (int64_t)_sc(SYS_KEYPOLL, 0, 0, 0, 0, 0); }
static inline uint64_t sys_ticks(void)
    { return _sc(SYS_TICKS, 0, 0, 0, 0, 0); }

/* syscall 16 — mouse: out[0]=X  out[1]=Y  out[2]=buttons */
static inline long sys_mouseread(unsigned long long *out) {
    return _sc(16, (long)out, 0, 0, 0, 0);
}
static inline long sys_mousedbg(unsigned long long *out) {
    return _sc(29, (long)out, 0, 0, 0, 0);
}
static inline long sys_mousewheel(void) {
    return _sc(30, 0, 0, 0, 0, 0);
}

/* syscall 17 — readdir: fills entries[], returns count
 * entry layout: name[32], size(u32), is_dir(u8) = 37 bytes each */
#define DIRENT_SIZE 37
static inline long sys_readdir(void* buf, long max) {
    return (long)_sc(17, (uint64_t)buf, (uint64_t)max, 0, 0, 0);
}

/* syscall 18 — save file: write buf[0..size] to /disk/<filename> */
static inline long sys_save_file(unsigned long long path,
                                  unsigned long long buf,
                                  unsigned long long size){
    return (long)_sc(18,path,buf,size,0,0);
}
/* syscalls 19-21: stat / mkdir / unlink */
#define SYS_STAT   19
#define SYS_MKDIR  20
#define SYS_UNLINK 21
static inline int sys_stat(const char* path, unsigned int* sz, unsigned char* isd) {
    return (int)_sc(SYS_STAT,(uint64_t)path,(uint64_t)sz,(uint64_t)isd,0,0); }
static inline int sys_mkdir(const char* path) {
    return (int)_sc(SYS_MKDIR,(uint64_t)path,0,0,0,0); }
static inline int sys_unlink(const char* path) {
    return (int)_sc(SYS_UNLINK,(uint64_t)path,0,0,0,0); }
/* syscalls 22-24: IPC message queues */
#define SYS_MSGPOST  22
#define SYS_MSGRECV  23
#define SYS_MQCREATE 24
static inline int sys_mqcreate(const char* name){
    return (int)_sc(SYS_MQCREATE,(uint64_t)name,0,0,0,0); }
static inline int sys_msgpost(const char* name,const void* data,unsigned int len){
    return (int)_sc(SYS_MSGPOST,(uint64_t)name,(uint64_t)data,(uint64_t)len,0,0); }
static inline int sys_msgrecv(const char* name,void* data,unsigned int* len,unsigned int* from){
    return (int)_sc(SYS_MSGRECV,(uint64_t)name,(uint64_t)data,(uint64_t)len,(uint64_t)from,0); }
/* syscall 25: rename */
#define SYS_RENAME 25
static inline int sys_rename(const char* old_path, const char* new_path){
    return (int)_sc(SYS_RENAME,(uint64_t)old_path,(uint64_t)new_path,0,0,0); }
/* syscall 26: readdir2 — list subdirectory by path */
#define SYS_READDIR2 26
static inline long sys_readdir2(const char* path, void* buf, long max){
    return (long)_sc(SYS_READDIR2,(uint64_t)path,(uint64_t)buf,(uint64_t)max,0,0); }
/* syscalls 27-28: crash log + syslog */
#define SYS_READCRASH  27
#define SYS_READSYSLOG 28
static inline int sys_readcrash(void* buf, unsigned int sz){
    return (int)_sc(SYS_READCRASH,(uint64_t)buf,(uint64_t)sz,0,0,0); }
static inline int sys_readsyslog(void* buf, unsigned int sz){
    return (int)_sc(SYS_READSYSLOG,(uint64_t)buf,(uint64_t)sz,0,0,0); }
#define SYS_SET_SESSION_UID 31
static inline int sys_set_session_uid(unsigned int uid, unsigned int gid){
    return (int)_sc(SYS_SET_SESSION_UID,(uint64_t)uid,(uint64_t)gid,0,0,0); }
#define SYS_YOUDO 32
static inline int sys_youdo(int on){
    return (int)_sc(SYS_YOUDO,(uint64_t)on,0,0,0,0); }
#define SYS_CHMOD 33
#define SYS_CHOWN 34
#define SYS_FILEINFO 35
static inline int sys_chmod(const char* path, unsigned int perm){
    return (int)_sc(SYS_CHMOD,(uint64_t)path,(uint64_t)perm,0,0,0); }
static inline int sys_chown(const char* path, unsigned int uid, unsigned int gid){
    return (int)_sc(SYS_CHOWN,(uint64_t)path,(uint64_t)uid,(uint64_t)gid,0,0); }
static inline int sys_fileinfo(const char* path, unsigned int* uid, unsigned int* gid, unsigned short* perm){
    return (int)_sc(SYS_FILEINFO,(uint64_t)path,(uint64_t)uid,(uint64_t)gid,(uint64_t)perm,0); }
#define SYS_PLAY_PCM 36
#define SYS_PCM_DONE 37
static inline int sys_play_pcm(const short* samples, unsigned int count, unsigned int rate, unsigned int channels){
    return (int)_sc(SYS_PLAY_PCM,(uint64_t)samples,(uint64_t)count,(uint64_t)rate,(uint64_t)channels,0); }
static inline int sys_pcm_done(void){
    return (int)_sc(SYS_PCM_DONE,0,0,0,0,0); }
#define SYS_AC97_DEBUG 38
#define SYS_PCM_CAN_SUBMIT 39
static inline int sys_pcm_can_submit(void){
    return (int)_sc(SYS_PCM_CAN_SUBMIT,0,0,0,0,0); }
static inline unsigned int sys_ac97_debug_idx(unsigned int which, unsigned int idx){
    return (unsigned int)_sc(SYS_AC97_DEBUG,(uint64_t)which,(uint64_t)idx,0,0,0); }
#define SYS_PLAY_STREAM 40
#define SYS_STREAM_ACTIVE 41
static inline int sys_play_stream(const short* samples, unsigned int count, unsigned int rate, unsigned int channels){
    return (int)_sc(SYS_PLAY_STREAM,(uint64_t)samples,(uint64_t)count,(uint64_t)rate,(uint64_t)channels,0); }
static inline int sys_stream_active(void){
    return (int)_sc(SYS_STREAM_ACTIVE,0,0,0,0,0); }
static inline unsigned int sys_ac97_debug(unsigned int which){
    return (unsigned int)_sc(SYS_AC97_DEBUG,(uint64_t)which,0,0,0,0); }
static inline unsigned int sys_stream_played_samples(void){
    return sys_ac97_debug(12); }

/* Files with POSIX behaviour and time since boot (include/kernel/fsapi.h): the C library uses them. */
#define SYS_FS    72
#define SYS_CLOCK 73

/* syscall 69 -- the sound stream: signed 16-bit, 48000 Hz, stereo (left, right, ...). `count` and positions are in
 * int16 values (96000 = one second). One program owns it at a time, and it stops when that program ends.
 *   audio_write   does not block: takes what fits (about 1.3 s) and returns how many; 0 = full, -1 = no sound card
 *                 or another program is playing. The first write starts playback; if it runs empty there is
 *                 silence and the next write carries on.
 *   audio_played  values heard since the stream started; never goes back
 *   audio_stop    drops what is queued and resets the position: call it before a new song
 *   audio_pause   1 = pause, 0 = carry on from the same place
 *   audio_volume  0..100 sets it (for all sound), -1 only asks */
#define SYS_AUDIO 69
static inline int audio_write(const short* samples, unsigned int count){
    return (int)_sc(SYS_AUDIO,0,(uint64_t)samples,(uint64_t)count,0,0); }
static inline unsigned int audio_played(void){
    return (unsigned int)_sc(SYS_AUDIO,1,0,0,0,0); }
static inline int audio_stop(void){
    return (int)_sc(SYS_AUDIO,2,0,0,0,0); }
static inline int audio_pause(int on){
    return (int)_sc(SYS_AUDIO,3,(uint64_t)on,0,0,0); }
static inline int audio_volume(int percent){
    return (int)_sc(SYS_AUDIO,4,(uint64_t)(int64_t)percent,0,0,0); }

/* syscall 42 -- get_exec_arg: fetch the optional argument string this
 * process was sys_exec'd with (e.g. a script path for "mpy"). Empty
 * string if none was given. Returns the string length written. */
#define SYS_GET_EXEC_ARG 42
static inline int64_t sys_get_exec_arg(char* buf, uint64_t bufsize) {
    return (int64_t)_sc(SYS_GET_EXEC_ARG, (uint64_t)buf, bufsize, 0, 0, 0);
}

/* Same SYS_EXEC number as sys_exec(), just also passing an argument
 * string through the previously-unused a2 slot. */
static inline int64_t sys_exec_arg(const char* name, const char* arg) {
    return (int64_t)_sc(SYS_EXEC, (uint64_t)name, (uint64_t)arg, 0, 0, 0);
}

/* Non-blocking spawn/wait pair -- Phase 1 of true concurrent
 * multi-program execution. sys_spawn() starts `name` and returns its
 * pid immediately (or a negative sys_exec()-style error code) instead
 * of blocking until it exits. The caller must later poll
 * sys_wait_nonblock() on that pid -- it returns -2 while still
 * running, -1 if the pid is invalid/already reaped, or 0 once it's
 * exited (reaping it as a side effect of that 0 return). Skipping
 * sys_wait_nonblock() forever leaks that child's resources the same
 * way never calling sys_exec() would, if sys_exec() ever stopped
 * reaping on its own. */
#define SYS_SPAWN         43
#define SYS_WAIT_NONBLOCK 44
static inline int64_t sys_spawn(const char* name) {
    return (int64_t)_sc(SYS_SPAWN, (uint64_t)name, 0, 0, 0, 0);
}
static inline int64_t sys_spawn_arg(const char* name, const char* arg) {
    return (int64_t)_sc(SYS_SPAWN, (uint64_t)name, (uint64_t)arg, 0, 0, 0);
}
static inline int64_t sys_wait_nonblock(int64_t pid) {
    return (int64_t)_sc(SYS_WAIT_NONBLOCK, (uint64_t)pid, 0, 0, 0, 0);
}

/* Phase 2: spawn with fd 0/1/2 redirected through this process's own
 * "term_out_<pid>"/"term_in_<pid>" IPC queues instead of the single
 * shared console -- read/write them directly with sys_msgrecv()/
 * sys_msgpost() using that same naming convention (see
 * term_queue_name() in syscall.c). Still non-blocking / still needs
 * sys_wait_nonblock() to reap, exactly like plain sys_spawn(). */
static inline int64_t sys_spawn_windowed(const char* name) {
    return (int64_t)_sc(SYS_SPAWN, (uint64_t)name, 0, 1, 0, 0);
}
static inline int64_t sys_spawn_windowed_arg(const char* name, const char* arg) {
    return (int64_t)_sc(SYS_SPAWN, (uint64_t)name, (uint64_t)arg, 1, 0, 0);
}

/* Spawn `name` IN THIS PROCESS'S TERMINAL: the child prints into the same window and reads what is typed there
 * (so the caller should be waiting, not reading). Meant for a shell running a program in the foreground; Ctrl+C in
 * the window then stops it. Falls back to a plain spawn if the caller has no terminal. Reap with
 * sys_wait_nonblock(): it returns 0 on a normal end, 2 if the program crashed and was recovered. */
#define SYS_TTYFG 61
static inline int64_t sys_spawn_tty(const char* name) {
    return (int64_t)_sc(SYS_SPAWN, (uint64_t)name, 0, 2, 0, 0);
}
static inline int64_t sys_spawn_tty_arg(const char* name, const char* arg) {
    return (int64_t)_sc(SYS_SPAWN, (uint64_t)name, (uint64_t)arg, 2, 0, 0);
}
/* The foreground job of the terminal owned by process `owner`: the newest live program that inherited its terminal
 * or was started by it with exec; 0 if there is none. The desktop uses this to deliver Ctrl+C. */
static inline int64_t sys_tty_fg(int64_t owner) {
    return (int64_t)_sc(SYS_TTYFG, (uint64_t)owner, 0, 0, 0, 0);
}

/* Extended listing of a /ycfs folder into `buf` (an array of FsEnt, fsent.h): 64-bit sizes, modified and created
 * time, leaving out the first `skip` entries (read big folders in pages). Returns the entry count, or -1 (not /ycfs, no such folder, no permission): then use sys_readdir2. */
#define SYS_READDIR3 62
#define SYS_FSSEQ    63
#define SYS_FSSTAT   64
#define SYS_UNLINKV  65
static inline long sys_readdir3(const char* path, void* buf, long max, long skip) {
    return (long)_sc(SYS_READDIR3, (uint64_t)path, (uint64_t)buf, (uint64_t)max, (uint64_t)skip, 0);
}
/* The /ycfs change counter: it moves whenever anything is created, written, deleted or renamed. */
static inline uint64_t sys_fsseq(void) {
    return _sc(SYS_FSSEQ, 0, 0, 0, 0, 0);
}
/* How full /ycfs is: fills the 64-byte FsStat of include/kernel/fsstat.h. Returns 0, or -1 on failure (an older kernel
 * answers -1 for the unknown call number too). No lock, no disk access. */
static inline long sys_fsstat(void* out) {
    return (long)_sc(SYS_FSSTAT, (uint64_t)out, 0, 0, 0, 0);
}
/* Delete several files / empty folders in one call (include/kernel/unlinkv.h has the format: `count` NUL-terminated paths
 * packed back to back in `len` bytes, at most 32 paths and 8192 bytes). Returns how many were removed from the start of the
 * list (the next one was refused, as sys_unlink would refuse it), or -1 (bad arguments, or an older kernel that does not
 * know the call: then delete one by one with sys_unlink). /ycfs paths cost about one delete's disk writes for the lot. */
static inline long sys_unlink_many(const char* packed, uint64_t len, uint64_t count) {
    return (long)_sc(SYS_UNLINKV, (uint64_t)packed, len, count, 0, 0);
}

/* Forcibly terminates another process. Returns 0 on success, -1 if no
 * such pid, -2 if already dead, -3 for pid 1 (refused), -4 if pid is
 * your own (use a normal `return`/exit from main() instead -- this
 * function only flips a flag and returns, which is wrong for ending
 * yourself). See process_kill()'s comment in scheduler.c for the full
 * contract. Doesn't reap -- call sys_wait_nonblock() afterward, same
 * as for a process that exited on its own. */
#define SYS_KILL 45
static inline int64_t sys_kill(int64_t pid) {
    return (int64_t)_sc(SYS_KILL, (uint64_t)pid, 0, 0, 0, 0);
}

/* Returns free physical pages (each 4096 bytes). Added while auditing
 * the process-reap memory leak so free memory can actually be
 * observed and a spawn/kill or spawn/exit cycle's pages confirmed
 * given back, not just trusted. See sys_meminfo()'s comment in
 * syscall.c. */
#define SYS_MEMINFO 46
static inline uint64_t sys_meminfo(void) {
    return _sc(SYS_MEMINFO, 0, 0, 0, 0, 0);
}

/* Total physical page count -- pairs with sys_meminfo() so a real
 * used/total percentage can be computed. See sys_mem_total()'s comment
 * in syscall.c. */
#define SYS_MEM_TOTAL 47
static inline uint64_t sys_mem_total(void) {
    return _sc(SYS_MEM_TOTAL, 0, 0, 0, 0, 0);
}

/* Live CPU-busy percentage (0-100) for the interval since the previous
 * call. See scheduler_get_cpu_percent()'s comment in scheduler.c for
 * how this is actually measured. */
#define SYS_CPUINFO 48
static inline uint64_t sys_cpuinfo(void) {
    return _sc(SYS_CPUINFO, 0, 0, 0, 0, 0);
}

/* Used IPC queue slots out of 16 -- see sys_ipcinfo()'s comment in
 * syscall.c (the newterm queue-leak fix, made observable). */
#define SYS_IPCINFO 49
static inline uint64_t sys_ipcinfo(void) {
    return _sc(SYS_IPCINFO, 0, 0, 0, 0, 0);
}

/* Exact count of process_t entries currently tracked (live + zombie).
 * See sys_procinfo()'s comment in syscall.c (verifying the
 * orphan-reparenting fix with a noise-free number). */
#define SYS_PROCCOUNT 50
static inline uint64_t sys_procinfo(void) {
    return _sc(SYS_PROCCOUNT, 0, 0, 0, 0, 0);
}

/* Wall-clock time from the CMOS RTC, packed:
 *   year<<40 | month<<32 | day<<24 | hour<<16 | minute<<8 | second
 * 0 = RTC unreadable. */
#define SYS_RTC 51
static inline uint64_t sys_rtc(void) {
    return _sc(SYS_RTC, 0, 0, 0, 0, 0);
}
/* Set the clock: UTC in sys_rtc's format. 0, or -1 when refused. */
#define SYS_MODS 67
#define MOD_SHIFT 1
#define MOD_CTRL  2
static inline int sys_mods(void) {
    return (int)_sc(SYS_MODS, 0, 0, 0, 0, 0);
}
#define SYS_RTCSET 66
static inline int64_t sys_rtcset(uint64_t packed) {
    return (int64_t)_sc(SYS_RTCSET, packed, 0, 0, 0, 0);
}
static inline uint64_t sys_rtc_debug(int mode) {
    return _sc(SYS_RTC, (uint64_t)mode + 1, 0, 0, 0, 0);
}

/* lseek()/size for open files. whence: 0=SET 1=CUR 2=END. The position
 * is clamped to [0, size]. fseek returns the new offset or -1; fsize
 * returns the size in bytes or -1. */
#define SYS_FSEEK 52
#define SYS_FSIZE 53
#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif
static inline int64_t sys_fseek(int64_t fd, int64_t off, int whence) {
    return (int64_t)_sc(SYS_FSEEK, (uint64_t)fd, (uint64_t)off, (uint64_t)whence, 0, 0);
}
static inline int64_t sys_fsize(int64_t fd) {
    return (int64_t)_sc(SYS_FSIZE, (uint64_t)fd, 0, 0, 0, 0);
}

/* Write one piece of a /ycfs file: offset 0 creates the file (or empties
 * an existing one), later offsets continue it. Returns bytes written or -1. */
#define SYS_KEYEV 57
#define SYS_CLIPSET 58
#define SYS_CLIPGET 59
#define SYS_CLIPINFO 60
/* A key press with its modifiers: 0 = none. Layout in include/kernel/keyev.h. */
#define KEYEV_SHIFT (1ull << 24)
#define KEYEV_CTRL  (1ull << 25)
#define KEYEV_ALT   (1ull << 26)
#define KEYEV_VALID (1ull << 63)
static inline uint64_t sys_keyev(void) { return _sc(SYS_KEYEV, 0, 0, 0, 0, 0); }
/* System clipboard (kernel/clipboard.c). type 1 = text. */
static inline int64_t sys_clip_set(const void* d, uint64_t len, uint64_t type) { return (int64_t)_sc(SYS_CLIPSET, (uint64_t)d, len, type, 0, 0); }
static inline int64_t sys_clip_get(void* d, uint64_t max) { return (int64_t)_sc(SYS_CLIPGET, (uint64_t)d, max, 0, 0, 0); }
static inline void    sys_clip_info(uint32_t* len, uint32_t* type, uint32_t* seq) { _sc(SYS_CLIPINFO, (uint64_t)len, (uint64_t)type, (uint64_t)seq, 0, 0); }

#define SYS_IOINFO 56
static inline uint64_t sys_ioinfo(void) { return _sc(SYS_IOINFO, 0, 0, 0, 0, 0); }

#define SYS_DBGLOG 55
/* Serial-only debug text (not drawn on screen). */
static inline int64_t sys_dbglog(const char* buf, uint64_t len) {
    return (int64_t)_sc(SYS_DBGLOG, (uint64_t)buf, len, 0, 0, 0);
}

#define SYS_SAVECHUNK 54
static inline int64_t sys_save_chunk(const char* path, const void* buf, uint64_t len, uint64_t offset) {
    return (int64_t)_sc(SYS_SAVECHUNK, (uint64_t)path, (uint64_t)buf, len, offset, 0);
}
