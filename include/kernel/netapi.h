#ifndef KERNEL_NETAPI_H
#define KERNEL_NETAPI_H
/* What SYS_NET exchanges with programs (also included by user/lib/net.h). */
#include <stdint.h>

#define NET_RESOLVE  0     /* (const char* name, uint8_t ip[4]) -> NET_OK or an error below; waits, at most 5 s */
#define NET_INFO     1     /* (net_info_t*) -> 0, or NET_NO_NETWORK when there is no network card */

/* TCP sockets (kernel/net/tcp.c). None of these waits: the C library does. >= 0, or minus an errno value. */
#define NET_OPEN     2     /* () -> a socket number, 0.. */
#define NET_CONNECT  3     /* (s, const uint8_t ip[4], port) -> -EINPROGRESS */
#define NET_SEND     4     /* (s, buf, len) -> bytes taken, -EAGAIN when the buffer is full */
#define NET_RECV     5     /* (s, buf, len) -> bytes, 0 = the peer has finished, -EAGAIN = nothing yet */
#define NET_SHUTDOWN 6     /* (s, how 0/1/2) */
#define NET_CLOSE    7     /* (s) */
#define NET_STATUS   8     /* (s, net_sock_t*) */

#define NET_EV_IN   1      /* the same numbers as POLLIN, POLLOUT, POLLERR, POLLHUP */
#define NET_EV_OUT  4
#define NET_EV_ERR  8
#define NET_EV_HUP  16

#define NET_OK            0
#define NET_NOT_FOUND    -1     /* the name does not exist, or has no IPv4 address */
#define NET_TIMEOUT      -2     /* the server did not answer */
#define NET_BAD_NAME     -3
#define NET_NO_NETWORK   -4     /* no card, or no address / DNS server */
#define NET_BUSY         -5     /* too many lookups at once */

typedef struct {
    uint8_t  ip[4], netmask[4], gateway[4], dns[4], mac[6];
    uint8_t  dhcp;              /* 1 = the addresses came from DHCP */
} net_info_t;

typedef struct {
    uint32_t events;            /* NET_EV_* */
    int32_t  error;             /* why the connection failed, an errno value, or 0 */
    uint8_t  local_ip[4], peer_ip[4];
    uint16_t local_port, peer_port;
    uint32_t connected;
} net_sock_t;
#endif
