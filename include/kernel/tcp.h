/* tcp.c -- TCP, client side (active open): several connections, sending again what is lost, both kinds of close.
 * Data that arrives ahead of its turn is dropped and asked for again. Nothing here waits: callers keep interrupts
 * off and call again (kernel/netapi.h has what programs see). tests/host/tcp_test.c runs it against a scripted peer.
 * Results are >= 0, or minus an errno value. */
#ifndef KERNEL_TCP_H
#define KERNEL_TCP_H
#include <stdint.h>
#include <kernel/netapi.h>

#define TCP_MAX_CONNS 8
#define TCP_RX_CAP    32768u
#define TCP_TX_CAP    32768u

void tcp_init(void);
int  tcp_open(uint32_t owner);                                  /* -> a connection number, 0.. */
int  tcp_owned(int c, uint32_t owner);
int  tcp_connect(int c, const uint8_t ip[4], uint16_t port, uint32_t seed);      /* -EINPROGRESS once started */
int64_t tcp_send(int c, const void* data, uint64_t len);        /* what fits the buffer; -EAGAIN when full */
int64_t tcp_recv(int c, void* buf, uint64_t len);               /* 0 = the peer has finished; -EAGAIN = not yet */
int  tcp_shutdown(int c, int how);                              /* 0 = reading, 1 = writing, 2 = both */
void tcp_close(int c);                  /* the program is done with it: what is queued is still delivered */
void tcp_release(uint32_t owner);       /* a program is gone */
void tcp_status(int c, net_sock_t* out);

void tcp_handle_segment(const uint8_t src_ip[4], const uint8_t* data, uint16_t len);     /* from ip.c */
void tcp_tick(uint64_t now);            /* from net_poll(): timers */
#endif
