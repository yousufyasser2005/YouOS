#ifndef KERNEL_DNS_H
#define KERNEL_DNS_H
/* DNS: a name to an IPv4 address. Never waits: whoever wants the answer calls dns_query() again and again (with
 * net_poll() in between) until it is no longer DNS_PENDING; those calls also send the repeats. Answers are cached
 * for as long as the server allows, at most an hour. Callers keep interrupts off. */
#include <stdint.h>
#include <kernel/netapi.h>

#define DNS_PENDING 1

/* -> NET_OK (ip filled), DNS_PENDING, or a NET_ error. `now` in ticks (100 a second), `seed` any changing number. */
int  dns_query(const char* name, uint8_t ip[4], uint64_t now, uint32_t seed);
void dns_input(const uint8_t from[4], uint16_t to_port, const uint8_t* data, uint16_t len);   /* from port 53 */
#endif
