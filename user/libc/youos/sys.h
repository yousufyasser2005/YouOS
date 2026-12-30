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
#endif
