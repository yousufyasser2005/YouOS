/* What the C library needs from the system: all of it is here, so a host test can stand in for it. */
#ifndef YOS_SYS_H
#define YOS_SYS_H
#include <stddef.h>
long  __yos_write(int fd, const void* buf, size_t len);   /* all of it, or -1 */
void* __yos_sbrk(long delta);                            /* (void*)-1 on failure */
void  __yos_exit(int status) __attribute__((noreturn));
void  __yos_args(char* buf, size_t size);                /* the program's argument, "" if none */
int   __yos_thread(void);                                /* a number that differs between live threads, never 0 */
void  __yos_wait(int* word, int value);                  /* as mutex_wait / mutex_wake (lib/mutex.h) */
void  __yos_wake(int* word, int count);
/* files (include/kernel/fsapi.h): >= 0, or minus an errno value */
long  __yos_fs(int op, unsigned long a, unsigned long b, unsigned long c);
long  __yos_read_term(void* buf, size_t len);            /* a line of what is typed, or -1 */
int   __yos_mkdir(const char* path);                     /* these three: 0, or negative */
int   __yos_unlink(const char* path);                    /* a file or an empty folder */
int   __yos_rename(const char* from, const char* to);    /* refuses a name that exists */
/* the network (include/kernel/netapi.h): >= 0, or minus an errno value */
long  __yos_net(int op, unsigned long a, unsigned long b, unsigned long c);
int   __yos_resolve(const char* name, unsigned char ip[4]);     /* NET_OK or a NET_ error; waits */
/* sockets are descriptors from here on (socket.c); files.c passes their read, write and close to these */
#define YOS_SOCK_BASE 512
#define YOS_IS_SOCK(fd) ((fd) >= YOS_SOCK_BASE && (fd) < YOS_SOCK_BASE + 64)
int   __yos_sock_close(int fd);
int   __yos_sock_getfl(int fd);
int   __yos_sock_setfl(int fd, long flags);
/* time */
unsigned long long __yos_rtc(void);                      /* UTC: year<<40|month<<32|day<<24|hour<<16|min<<8|sec, 0 = none */
unsigned long long __yos_clock(int op);                  /* CLOCK_OP_*: ticks, 100 a second */
void  __yos_sleep(unsigned long long ticks);
#endif
