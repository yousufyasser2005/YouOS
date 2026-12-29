#ifndef KERNEL_DHCP_H
#define KERNEL_DHCP_H
/* DHCP client: gets the address, netmask, gateway and DNS server from the network and keeps the lease. A state
 * machine that never waits: net_poll() feeds it packets (dhcp_input) and time (dhcp_tick, 100 ticks a second). */
#include <stdint.h>

typedef struct {
    uint8_t ip[4], netmask[4], gateway[4], dns[4];
    uint32_t lease_seconds;            /* 0xFFFFFFFF = for ever, 0 = not from DHCP */
} net_config_t;

void dhcp_start(uint64_t now);
void dhcp_tick(uint64_t now);
void dhcp_input(const uint8_t* data, uint16_t len);   /* the payload of a datagram to UDP port 68 */
int  dhcp_bound(void);
/* Set the addresses by hand (the fallback when no server answers); the client keeps asking. */
void net_set_static(const uint8_t ip[4], const uint8_t netmask[4], const uint8_t gateway[4], const uint8_t dns[4]);
const net_config_t* net_config(void);
#endif
