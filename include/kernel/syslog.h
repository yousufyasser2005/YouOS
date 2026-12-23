#ifndef KERNEL_SYSLOG_H
#define KERNEL_SYSLOG_H
#include <stdint.h>

void syslog_init(void);
void syslog_ready(void);                 /* after the YCFS mount: load the saved log, start saving */
void syslog_tick(void);                  /* process context: save if there is something new (rate limited) */
void syslog_flush(void);                 /* process context: save now (mount, shutdown, reboot) */
void syslog_write(const char* tag, const char* msg);
int  syslog_read(void* buf, uint32_t size);
#endif
