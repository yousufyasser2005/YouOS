#ifndef USER_NET_H
#define USER_NET_H
/* Names to addresses, and what this machine's addresses are. Sockets are in the C library (<sys/socket.h>).
 *
 *   int net_resolve(const char* name, uint8_t ip[4])  -> NET_OK, or NET_NOT_FOUND / NET_TIMEOUT / NET_BAD_NAME /
 *       NET_NO_NETWORK / NET_BUSY. Waits for the answer (at most 5 s): call it from a thread in a program that
 *       must stay responsive. "10.0.2.2" is accepted as it is.
 *   int net_info(net_info_t* out)                     -> 0, or NET_NO_NETWORK */
#include "syscall.h"
#include "../../include/kernel/netapi.h"

#define SYS_NET 71
static inline int net_resolve(const char* name, uint8_t ip[4]) {
    return (int)_sc(SYS_NET, NET_RESOLVE, (uint64_t)name, (uint64_t)ip, 0, 0); }
static inline int net_info(net_info_t* out) {
    return (int)_sc(SYS_NET, NET_INFO, (uint64_t)out, 0, 0, 0); }
#endif
