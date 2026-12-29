#ifndef KERNEL_NETAPI_H
#define KERNEL_NETAPI_H
/* What SYS_NET exchanges with programs (also included by user/lib/net.h). */
#include <stdint.h>

#define NET_RESOLVE  0     /* (const char* name, uint8_t ip[4]) -> NET_OK or an error below; waits, at most 5 s */
#define NET_INFO     1     /* (net_info_t*) -> 0, or NET_NO_NETWORK when there is no network card */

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
#endif
