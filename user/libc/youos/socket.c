/* TCP sockets, poll, select and getaddrinfo, over SYS_NET (include/kernel/netapi.h). The kernel never waits, so the
 * waiting is here, in steps of 10 ms. IPv4, client side: no bind, listen, accept, and no UDP. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include "../../../include/kernel/netapi.h"
#include "sys.h"

static struct { int nonblock; long recv_ticks, send_ticks; } opt[64];     /* ticks of 10 ms, 0 = no limit */

static long net(int op, int fd, unsigned long b, unsigned long c) {
    return __yos_net(op, (unsigned long)(fd - YOS_SOCK_BASE), b, c);
}
static int fail(long r) { errno = (int)-r; return -1; }
static int status(int fd, net_sock_t* st) {
    if (!YOS_IS_SOCK(fd)) { errno = fd >= 0 ? ENOTSOCK : EBADF; return -1; }
    long r = net(NET_STATUS, fd, (unsigned long)st, 0);
    return r < 0 ? fail(r) : 0;
}
/* one step of waiting; 0 when the time is up */
static int wait_step(long* waited, long limit) {
    if (limit && *waited >= limit) return 0;
    __yos_sleep(1);
    (*waited)++;
    return 1;
}

int socket(int domain, int type, int protocol) {
    if (domain != AF_INET) { errno = EAFNOSUPPORT; return -1; }
    if ((type & ~(SOCK_NONBLOCK | SOCK_CLOEXEC)) != SOCK_STREAM || (protocol && protocol != IPPROTO_TCP)) {
        errno = EPROTONOSUPPORT;
        return -1;
    }
    long r = __yos_net(NET_OPEN, 0, 0, 0);
    if (r < 0) return fail(r);
    memset(&opt[r], 0, sizeof(opt[r]));
    opt[r].nonblock = !!(type & SOCK_NONBLOCK);
    return YOS_SOCK_BASE + (int)r;
}
int __yos_sock_close(int fd) {
    long r = net(NET_CLOSE, fd, 0, 0);
    return r < 0 ? fail(r) : 0;
}
int __yos_sock_getfl(int fd) {
    net_sock_t st;
    if (status(fd, &st)) return -1;
    return O_RDWR | (opt[fd - YOS_SOCK_BASE].nonblock ? O_NONBLOCK : 0);
}
int __yos_sock_setfl(int fd, long flags) {
    net_sock_t st;
    if (status(fd, &st)) return -1;
    opt[fd - YOS_SOCK_BASE].nonblock = !!(flags & O_NONBLOCK);
    return 0;
}

int connect(int fd, const struct sockaddr* addr, socklen_t len) {
    net_sock_t st;
    if (status(fd, &st)) return -1;
    const struct sockaddr_in* in = (const struct sockaddr_in*)addr;
    if (len < sizeof(*in) || in->sin_family != AF_INET) { errno = EAFNOSUPPORT; return -1; }
    long r = net(NET_CONNECT, fd, (unsigned long)&in->sin_addr, ntohs(in->sin_port));
    if (r != -EINPROGRESS) return r < 0 ? fail(r) : 0;
    int i = fd - YOS_SOCK_BASE;
    if (opt[i].nonblock) { errno = EINPROGRESS; return -1; }
    long waited = 0;
    for (;;) {
        if (status(fd, &st)) return -1;
        if (st.error) { errno = st.error; return -1; }
        if (st.connected) return 0;
        if (!wait_step(&waited, opt[i].send_ticks)) { errno = EINPROGRESS; return -1; }
    }
}

ssize_t send(int fd, const void* buf, size_t len, int flags) {
    net_sock_t st;
    if (status(fd, &st)) return -1;
    int i = fd - YOS_SOCK_BASE, dont = opt[i].nonblock || (flags & MSG_DONTWAIT);
    size_t done = 0;
    long waited = 0;
    while (done < len) {                                  /* a blocking send takes everything */
        long r = net(NET_SEND, fd, (unsigned long)((const char*)buf + done), len - done);
        if (r > 0) { done += (size_t)r; waited = 0; continue; }
        if (r != -EAGAIN) return done ? (ssize_t)done : fail(r);
        if (dont || !wait_step(&waited, opt[i].send_ticks)) return done ? (ssize_t)done : fail(-EAGAIN);
    }
    return (ssize_t)done;
}
ssize_t recv(int fd, void* buf, size_t len, int flags) {
    net_sock_t st;
    if (status(fd, &st)) return -1;
    if (flags & (MSG_PEEK | MSG_OOB)) { errno = EOPNOTSUPP; return -1; }
    int i = fd - YOS_SOCK_BASE, dont = opt[i].nonblock || (flags & MSG_DONTWAIT);
    size_t done = 0;
    long waited = 0;
    for (;;) {
        long r = net(NET_RECV, fd, (unsigned long)((char*)buf + done), len - done);
        if (r > 0) { done += (size_t)r; waited = 0; if (done == len || !(flags & MSG_WAITALL)) break; continue; }
        if (!r) break;
        if (r != -EAGAIN) return done ? (ssize_t)done : fail(r);
        if (dont || !wait_step(&waited, opt[i].recv_ticks)) return done ? (ssize_t)done : fail(-EAGAIN);
    }
    return (ssize_t)done;
}
ssize_t sendto(int fd, const void* buf, size_t len, int flags, const struct sockaddr* to, socklen_t tolen) {
    (void)to; (void)tolen;                                /* a connected stream has one destination */
    return send(fd, buf, len, flags);
}
static void address(struct sockaddr* to, socklen_t* len, const uint8_t ip[4], uint16_t port) {
    struct sockaddr_in in = { .sin_family = AF_INET, .sin_port = htons(port) };
    memcpy(&in.sin_addr, ip, 4);
    memcpy(to, &in, *len < sizeof(in) ? *len : sizeof(in));
    *len = sizeof(in);
}
int getpeername(int fd, struct sockaddr* restrict addr, socklen_t* restrict len) {
    net_sock_t st;
    if (status(fd, &st)) return -1;
    if (!st.connected) { errno = ENOTCONN; return -1; }
    address(addr, len, st.peer_ip, st.peer_port);
    return 0;
}
int getsockname(int fd, struct sockaddr* restrict addr, socklen_t* restrict len) {
    net_sock_t st;
    if (status(fd, &st)) return -1;
    address(addr, len, st.local_ip, st.local_port);
    return 0;
}
ssize_t recvfrom(int fd, void* restrict buf, size_t len, int flags, struct sockaddr* restrict from, socklen_t* restrict fromlen) {
    ssize_t n = recv(fd, buf, len, flags);
    if (n >= 0 && from && fromlen) getpeername(fd, from, fromlen);
    return n;
}
int shutdown(int fd, int how) {
    net_sock_t st;
    if (status(fd, &st)) return -1;
    long r = net(NET_SHUTDOWN, fd, (unsigned long)how, 0);
    return r < 0 ? fail(r) : 0;
}

int setsockopt(int fd, int level, int name, const void* val, socklen_t len) {
    net_sock_t st;
    if (status(fd, &st)) return -1;
    int i = fd - YOS_SOCK_BASE;
    if (level == SOL_SOCKET && (name == SO_RCVTIMEO || name == SO_SNDTIMEO)) {
        if (len < sizeof(struct timeval)) { errno = EINVAL; return -1; }
        const struct timeval* tv = val;
        long ticks = tv->tv_sec * 100 + (tv->tv_usec + 9999) / 10000;
        if (name == SO_RCVTIMEO) opt[i].recv_ticks = ticks;
        else opt[i].send_ticks = ticks;
        return 0;
    }
    /* accepted and without effect: nothing is held back to be sent, and the buffers have one size */
    if (level == SOL_SOCKET && (name == SO_REUSEADDR || name == SO_KEEPALIVE || name == SO_RCVBUF || name == SO_SNDBUF)) return 0;
    if (level == IPPROTO_TCP && name == TCP_NODELAY) return 0;
    errno = ENOPROTOOPT;
    return -1;
}
int getsockopt(int fd, int level, int name, void* restrict val, socklen_t* restrict len) {
    net_sock_t st;
    if (status(fd, &st)) return -1;
    int v;
    if (level == SOL_SOCKET && name == SO_ERROR) v = st.error;
    else if (level == SOL_SOCKET && name == SO_TYPE) v = SOCK_STREAM;
    else if (level == SOL_SOCKET && (name == SO_RCVBUF || name == SO_SNDBUF)) v = 32768;
    else if (level == IPPROTO_TCP && name == TCP_NODELAY) v = 1;
    else { errno = ENOPROTOOPT; return -1; }
    memcpy(val, &v, *len < sizeof(v) ? *len : sizeof(v));
    *len = sizeof(v);
    return 0;
}

/* ---- waiting for several: files and the terminal are always ready ---- */
static int ready(int fd, int want) {
    if (YOS_IS_SOCK(fd)) {
        net_sock_t st;
        if (net(NET_STATUS, fd, (unsigned long)&st, 0) < 0) return POLLNVAL;
        return (int)st.events & (want | POLLERR | POLLHUP);
    }
    if (fcntl(fd, F_GETFL) < 0) return POLLNVAL;
    return want & (POLLIN | POLLOUT);
}
int poll(struct pollfd* fds, nfds_t n, int timeout_ms) {
    long waited = 0, limit = timeout_ms > 0 ? (timeout_ms + 9) / 10 : 0;
    int e = errno;
    for (;;) {
        int hits = 0;
        for (nfds_t i = 0; i < n; i++) {
            fds[i].revents = fds[i].fd < 0 ? 0 : (short)ready(fds[i].fd, fds[i].events);
            if (fds[i].revents) hits++;
        }
        errno = e;
        if (hits || !timeout_ms || !wait_step(&waited, limit)) return hits;
    }
}
int select(int n, fd_set* restrict r, fd_set* restrict w, fd_set* restrict x, struct timeval* restrict tv) {
    if (n < 0 || n > FD_SETSIZE) { errno = EINVAL; return -1; }
    long limit = tv ? tv->tv_sec * 100 + (tv->tv_usec + 9999) / 10000 : 0, waited = 0;
    fd_set want_r, want_w, got_r, got_w;
    FD_ZERO(&want_r); FD_ZERO(&want_w);
    if (r) want_r = *r;
    if (w) want_w = *w;
    int e = errno;
    for (;;) {
        int hits = 0;
        FD_ZERO(&got_r); FD_ZERO(&got_w);
        for (int fd = 0; fd < n; fd++) {
            int want = (FD_ISSET(fd, &want_r) ? POLLIN : 0) | (FD_ISSET(fd, &want_w) ? POLLOUT : 0);
            if (!want) continue;
            int got = ready(fd, want);
            if (got & POLLNVAL) { errno = EBADF; return -1; }
            if ((want & POLLIN) && (got & (POLLIN | POLLERR | POLLHUP))) { FD_SET(fd, &got_r); hits++; }
            if ((want & POLLOUT) && (got & (POLLOUT | POLLERR))) { FD_SET(fd, &got_w); hits++; }
        }
        errno = e;
        if (hits || (tv && !limit) || !wait_step(&waited, limit)) {
            if (r) *r = got_r;
            if (w) *w = got_w;
            if (x) FD_ZERO(x);
            return hits;
        }
    }
}

/* ---- names: IPv4 addresses only ---- */
int getaddrinfo(const char* restrict host, const char* restrict serv, const struct addrinfo* restrict hint,
                struct addrinfo** restrict res) {
    int family = hint ? hint->ai_family : AF_UNSPEC, flags = hint ? hint->ai_flags : 0, type = hint ? hint->ai_socktype : 0;
    if (!host && !serv) return EAI_NONAME;
    if (family != AF_UNSPEC && family != AF_INET) return EAI_FAMILY;
    if (type && type != SOCK_STREAM) return EAI_SOCKTYPE;
    unsigned long port = 0;
    if (serv) {
        char* end;
        port = strtoul(serv, &end, 10);
        if (end == serv || *end) port = !strcmp(serv, "http") ? 80 : !strcmp(serv, "https") ? 443 : 0x10000;
        if (port > 65535) return EAI_SERVICE;
    }
    unsigned char ip[4] = { 127, 0, 0, 1 };
    if (!host) { if (flags & AI_PASSIVE) memset(ip, 0, 4); }
    else {
        struct in_addr a;
        if (inet_pton(AF_INET, host, &a) == 1) memcpy(ip, &a, 4);
        else if (flags & AI_NUMERICHOST) return EAI_NONAME;
        else {
            int r = __yos_resolve(host, ip);
            if (r != NET_OK) return r == NET_NOT_FOUND || r == NET_BAD_NAME ? EAI_NONAME
                                  : r == NET_TIMEOUT || r == NET_BUSY ? EAI_AGAIN : EAI_FAIL;
        }
    }
    struct { struct addrinfo ai; struct sockaddr_in in; } *p = calloc(1, sizeof(*p));
    if (!p) return EAI_MEMORY;
    p->in.sin_family = AF_INET;
    p->in.sin_port = htons((uint16_t)port);
    memcpy(&p->in.sin_addr, ip, 4);
    p->ai.ai_family = AF_INET;
    p->ai.ai_socktype = SOCK_STREAM;
    p->ai.ai_protocol = IPPROTO_TCP;
    p->ai.ai_addrlen = sizeof(p->in);
    p->ai.ai_addr = (struct sockaddr*)&p->in;
    *res = &p->ai;
    return 0;
}
void freeaddrinfo(struct addrinfo* p) { free(p); }
