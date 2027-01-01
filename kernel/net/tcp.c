/* tcp.c -- see kernel/tcp.h (RFC 793, with the sender kept simple: one timer, slow start, fast retransmit). */
#include <kernel/tcp.h>
#include <kernel/ip.h>
#include <kernel/heap.h>

#define HZ          100
#define MSS_OURS    1460u
#define RTO_FIRST   (1 * HZ)
#define RTO_MAX     (16 * HZ)
#define TRIES       7                   /* then the connection is given up: about a minute and a half */
#define CONNECT_TRIES 5                 /* about half a minute */
#define TIME_WAIT_TICKS (2 * HZ)
#define ORPHAN_TICKS (30 * HZ)          /* a closed connection whose peer never finishes */

#define F_FIN 0x01
#define F_SYN 0x02
#define F_RST 0x04
#define F_PSH 0x08
#define F_ACK 0x10

enum { S_CLOSED, S_SYN_SENT, S_ESTABLISHED, S_FIN_WAIT_1, S_FIN_WAIT_2, S_CLOSING, S_TIME_WAIT, S_CLOSE_WAIT, S_LAST_ACK };

typedef struct {
    int      used, state, error;
    uint32_t owner;                     /* 0 = the program has closed it */
    uint8_t  ip[4];
    uint16_t port, lport;
    /* sending: tx holds the bytes from snd_una on */
    uint32_t snd_una, snd_nxt, snd_max, snd_wnd, cwnd, ssthresh, mss;
    uint32_t tx_head, tx_len;
    int      fin_wanted, dup_acks, tries;
    uint64_t rto, timer;                /* timer: when to act, 0 = not running */
    /* receiving */
    uint32_t rcv_nxt, rx_head, rx_len, advertised;
    int      peer_fin, no_read;
    uint64_t deadline;                  /* TIME_WAIT, orphans */
    uint8_t* rx;                        /* TCP_RX_CAP + TCP_TX_CAP bytes from the kernel heap */
    uint8_t* tx;
} conn_t;

static conn_t conns[TCP_MAX_CONNS];
static uint64_t now_;
static uint32_t port_counter;

extern uint64_t irq_get_ticks(void);
static uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t* p, uint32_t v) { put16(p, v >> 16); put16(p + 2, v); }
static int before(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; }

static uint16_t checksum(const uint8_t src[4], const uint8_t dst[4], const uint8_t* seg, uint32_t len) {
    uint32_t sum = (uint32_t)be16(src) + be16(src + 2) + be16(dst) + be16(dst + 2) + IP_PROTO_TCP + len;
    for (uint32_t i = 0; i + 1 < len; i += 2) sum += be16(seg + i);
    if (len & 1) sum += (uint32_t)seg[len - 1] << 8;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)~sum;
}

/* one segment; data is taken from the send ring at `off` bytes past snd_una */
static int emit(const uint8_t ip[4], uint16_t lport, uint16_t port, uint32_t seq, uint32_t ack, uint8_t flags,
                uint32_t window, const conn_t* c, uint32_t off, uint32_t n) {
    static uint8_t pkt[20 + 4 + MSS_OURS];
    uint32_t hdr = (flags & F_SYN) ? 24 : 20;
    put16(pkt, lport); put16(pkt + 2, port);
    put32(pkt + 4, seq); put32(pkt + 8, ack);
    pkt[12] = (uint8_t)((hdr / 4) << 4); pkt[13] = flags;
    put16(pkt + 14, window > 65535 ? 65535 : window);
    put32(pkt + 16, 0);                                          /* checksum, urgent */
    if (flags & F_SYN) { pkt[20] = 2; pkt[21] = 4; put16(pkt + 22, MSS_OURS); }
    for (uint32_t i = 0; i < n; i++) pkt[hdr + i] = c->tx[(c->tx_head + off + i) % TCP_TX_CAP];
    uint8_t ours[4];
    ip_get_our_ip(ours);
    put16(pkt + 16, checksum(ours, ip, pkt, hdr + n));
    return ip_send(ip, IP_PROTO_TCP, pkt, (uint16_t)(hdr + n));
}

static uint32_t rx_free(const conn_t* c) { return TCP_RX_CAP - c->rx_len; }

static int send_seg(conn_t* c, uint32_t seq, uint8_t flags, uint32_t off, uint32_t n) {
    if (flags & F_ACK) c->advertised = rx_free(c);
    return emit(c->ip, c->lport, c->port, seq, (flags & F_ACK) ? c->rcv_nxt : 0, flags, rx_free(c), c, off, n);
}
static void send_ack(conn_t* c) { send_seg(c, c->snd_nxt, F_ACK, 0, 0); }

static void finish(conn_t* c, int error) {
    c->state = S_CLOSED;
    c->timer = 0;
    if (error && !c->error) c->error = error;
}

/* sends whatever may go out now, and keeps the timer running while something is unanswered */
static void output(conn_t* c) {
    if (c->state == S_SYN_SENT) return;
    if (c->state == S_CLOSED || c->state == S_TIME_WAIT) return;
    for (;;) {
        uint32_t flight = c->snd_nxt - c->snd_una;
        if (flight > c->tx_len) break;                           /* the FIN is out */
        uint32_t unsent = c->tx_len - flight;
        uint32_t limit = c->cwnd < c->snd_wnd ? c->cwnd : c->snd_wnd;
        uint32_t room = limit > flight ? limit - flight : 0;
        uint32_t n = unsent < c->mss ? unsent : c->mss;
        if (n > room) n = room;
        int fin = c->fin_wanted == 1 && n == unsent;      /* 2: sent and acknowledged */
        if (!n && !fin) break;
        if (send_seg(c, c->snd_nxt, (uint8_t)(F_ACK | (n ? F_PSH : 0) | (fin ? F_FIN : 0)), flight, n) != 0) {
            c->timer = now_ + HZ / 10;                           /* the next hop is not known yet, or the card is busy */
            return;
        }
        c->snd_nxt += n + (fin ? 1 : 0);
        if (before(c->snd_max, c->snd_nxt)) c->snd_max = c->snd_nxt;
        if (fin) break;
    }
    if (!c->timer && (c->snd_nxt != c->snd_una || c->tx_len || c->fin_wanted == 1)) c->timer = now_ + c->rto;
}

static void free_buffers(conn_t* c) {
    if (c->rx) kfree(c->rx);
    c->rx = c->tx = 0;
    c->used = 0;
}

void tcp_init(void) {
    for (int i = 0; i < TCP_MAX_CONNS; i++) if (conns[i].used) free_buffers(&conns[i]);
}

/* memory is taken and given back only from system calls, never from the interrupt that brings frames */
int tcp_open(uint32_t owner) {
    int pick = -1, spare = -1;
    for (int i = 0; i < TCP_MAX_CONNS; i++) {
        conn_t* c = &conns[i];
        if (c->used && !c->owner && c->state == S_CLOSED) free_buffers(c);
        if (!c->used) { if (pick < 0) pick = i; }
        else if (!c->owner && c->state == S_TIME_WAIT) spare = i;
    }
    if (pick < 0 && spare >= 0) { free_buffers(&conns[spare]); pick = spare; }
    if (pick < 0) return -24;                                    /* EMFILE */
    uint8_t* mem = kmalloc(TCP_RX_CAP + TCP_TX_CAP);
    if (!mem) return -12;                                        /* ENOMEM */
    conn_t* c = &conns[pick];
    uint8_t* b = (uint8_t*)c;
    for (uint32_t i = 0; i < sizeof(*c); i++) b[i] = 0;
    c->used = 1;
    c->owner = owner;
    c->rx = mem;
    c->tx = mem + TCP_RX_CAP;
    return pick;
}

int tcp_owned(int c, uint32_t owner) { return c >= 0 && c < TCP_MAX_CONNS && conns[c].used && conns[c].owner == owner; }

int tcp_connect(int n, const uint8_t ip[4], uint16_t port, uint32_t seed) {
    conn_t* c = &conns[n];
    if (c->port) return c->state == S_SYN_SENT ? -114 : -106;    /* EALREADY, EISCONN */
    if (!port || !(ip[0] | ip[1] | ip[2] | ip[3])) return -111;  /* ECONNREFUSED */
    now_ = irq_get_ticks();
    uint32_t r = (seed ^ (uint32_t)now_ * 2654435761u) * 1103515245u + 12345u;
    /* a port no live connection has */
    for (;;) {
        uint16_t p = (uint16_t)(49152 + ((r >> 16) + port_counter++) % 16000);
        int taken = 0;
        for (int i = 0; i < TCP_MAX_CONNS; i++) taken |= conns[i].used && conns[i].lport == p;
        if (!taken) { c->lport = p; break; }
    }
    for (int i = 0; i < 4; i++) c->ip[i] = ip[i];
    c->port = port;
    c->snd_una = r * 22695477u + seed;
    c->snd_nxt = c->snd_max = c->snd_una + 1;
    c->mss = 536;
    c->rto = RTO_FIRST;
    c->state = S_SYN_SENT;
    c->timer = send_seg(c, c->snd_una, F_SYN, 0, 0) == 0 ? now_ + c->rto : now_ + HZ / 10;
    return -115;                                                 /* EINPROGRESS */
}

int64_t tcp_send(int n, const void* data, uint64_t len) {
    conn_t* c = &conns[n];
    if (c->error) return -c->error;
    if (c->state == S_SYN_SENT) return -11;
    if (!c->port) return -107;                                   /* ENOTCONN */
    if (c->fin_wanted || (c->state != S_ESTABLISHED && c->state != S_CLOSE_WAIT)) return -32;   /* EPIPE */
    uint32_t room = TCP_TX_CAP - c->tx_len;
    if (!len) return 0;
    if (!room) return -11;
    uint32_t take = len < room ? (uint32_t)len : room;
    for (uint32_t i = 0; i < take; i++) c->tx[(c->tx_head + c->tx_len + i) % TCP_TX_CAP] = ((const uint8_t*)data)[i];
    c->tx_len += take;
    now_ = irq_get_ticks();
    output(c);
    return take;
}

int64_t tcp_recv(int n, void* buf, uint64_t len) {
    conn_t* c = &conns[n];
    if (!c->port) return -107;
    if (c->no_read || !len) return 0;
    if (!c->rx_len) {
        if (c->peer_fin) return 0;
        if (c->error) return -c->error;
        return c->state == S_CLOSED ? 0 : -11;
    }
    uint32_t take = len < c->rx_len ? (uint32_t)len : c->rx_len;
    for (uint32_t i = 0; i < take; i++) ((uint8_t*)buf)[i] = c->rx[(c->rx_head + i) % TCP_RX_CAP];
    c->rx_head = (c->rx_head + take) % TCP_RX_CAP;
    c->rx_len -= take;
    /* tell a peer that was held back that there is room again */
    if ((c->state == S_ESTABLISHED || c->state == S_FIN_WAIT_1 || c->state == S_FIN_WAIT_2)
        && rx_free(c) >= c->advertised + 2 * MSS_OURS) send_ack(c);
    return take;
}

static void want_fin(conn_t* c) {
    if (c->fin_wanted) return;
    if (c->state == S_ESTABLISHED) c->state = S_FIN_WAIT_1;
    else if (c->state == S_CLOSE_WAIT) c->state = S_LAST_ACK;
    else return;
    c->fin_wanted = 1;
    now_ = irq_get_ticks();
    output(c);
}

int tcp_shutdown(int n, int how) {
    conn_t* c = &conns[n];
    if (!c->port || c->state == S_SYN_SENT) return -107;
    if (how == 0 || how == 2) { c->no_read = 1; c->rx_len = 0; }
    if (how == 1 || how == 2) want_fin(c);
    return 0;
}

void tcp_close(int n) {
    conn_t* c = &conns[n];
    if (!c->used) return;
    c->owner = 0;
    now_ = irq_get_ticks();
    if (c->state == S_SYN_SENT || !c->port) finish(c, 0);
    else if (c->state != S_CLOSED && c->state != S_TIME_WAIT && c->rx_len) {
        /* data nobody will read: the peer must not believe it was taken */
        send_seg(c, c->snd_nxt, F_RST | F_ACK, 0, 0);
        finish(c, 0);
    } else {
        c->no_read = 1;
        c->deadline = now_ + ORPHAN_TICKS;
        want_fin(c);
    }
    if (c->state == S_CLOSED) free_buffers(c);
}

void tcp_release(uint32_t owner) {
    for (int i = 0; i < TCP_MAX_CONNS; i++) if (conns[i].used && conns[i].owner == owner) tcp_close(i);
}

void tcp_status(int n, net_sock_t* out) {
    conn_t* c = &conns[n];
    out->events = 0;
    out->error = c->error;
    ip_get_our_ip(out->local_ip);
    for (int i = 0; i < 4; i++) out->peer_ip[i] = c->ip[i];
    out->local_port = c->lport;
    out->peer_port = c->port;
    int open = c->state == S_ESTABLISHED || c->state == S_CLOSE_WAIT;
    out->connected = c->port && c->state != S_SYN_SENT && c->state != S_CLOSED;
    if (c->rx_len || c->peer_fin || c->no_read || (c->port && c->state == S_CLOSED)) out->events |= NET_EV_IN;
    if ((open && !c->fin_wanted && c->tx_len < TCP_TX_CAP) || (c->port && c->state == S_CLOSED)) out->events |= NET_EV_OUT;
    if (c->error) out->events |= NET_EV_ERR;
    if (c->port && c->state == S_CLOSED) out->events |= NET_EV_HUP;
}

/* ── what arrives ─────────────────────────────────────────────── */
static void take_ack(conn_t* c, uint32_t ack, uint32_t window, uint32_t data_len) {
    if (before(c->snd_max, ack)) { send_ack(c); return; }         /* for something never sent */
    if (before(ack, c->snd_una)) return;                          /* old */
    uint32_t acked = ack - c->snd_una;
    if (acked) {
        uint32_t bytes = acked > c->tx_len ? c->tx_len : acked;
        int fin_acked = c->fin_wanted && acked > c->tx_len;
        c->tx_head = (c->tx_head + bytes) % TCP_TX_CAP;
        c->tx_len -= bytes;
        c->snd_una = ack;
        if (before(c->snd_nxt, ack)) c->snd_nxt = ack;
        c->snd_wnd = window;
        c->cwnd += c->cwnd < c->ssthresh ? c->mss : c->mss * c->mss / c->cwnd + 1;
        if (c->cwnd > TCP_TX_CAP) c->cwnd = TCP_TX_CAP;
        c->tries = 0;
        c->dup_acks = 0;
        c->rto = RTO_FIRST;
        c->timer = 0;                                             /* output() starts it again if needed */
        if (fin_acked) {
            c->fin_wanted = 2;                                    /* delivered */
            if (c->state == S_FIN_WAIT_1) c->state = S_FIN_WAIT_2;
            else if (c->state == S_CLOSING) { c->state = S_TIME_WAIT; c->deadline = now_ + TIME_WAIT_TICKS; }
            else if (c->state == S_LAST_ACK) finish(c, 0);
        }
    } else {
        int dup = !data_len && window == c->snd_wnd && c->snd_nxt != c->snd_una;
        c->snd_wnd = window;
        if (!window) c->tries = 0;                                /* the peer is there, only full */
        if (dup && ++c->dup_acks == 3 && c->tx_len) {             /* one segment is missing: send it at once */
            c->ssthresh = c->cwnd / 2 > 2 * c->mss ? c->cwnd / 2 : 2 * c->mss;
            c->cwnd = c->ssthresh;
            uint32_t n = c->tx_len < c->mss ? c->tx_len : c->mss;
            send_seg(c, c->snd_una, F_ACK | F_PSH, 0, n);
        }
    }
}

void tcp_handle_segment(const uint8_t src_ip[4], const uint8_t* d, uint16_t len) {
    if (len < 20) return;
    uint8_t ours[4];
    ip_get_our_ip(ours);
    if (checksum(src_ip, ours, d, len) != 0) return;
    uint16_t port = be16(d), lport = be16(d + 2);
    uint32_t seq = be32(d + 4), ack = be32(d + 8), window = be16(d + 14);
    uint32_t hdr = (uint32_t)(d[12] >> 4) * 4;
    uint8_t flags = d[13];
    if (hdr < 20 || hdr > len) return;
    const uint8_t* data = d + hdr;
    uint32_t n = len - hdr;
    now_ = irq_get_ticks();

    conn_t* c = 0;
    for (int i = 0; i < TCP_MAX_CONNS && !c; i++) {
        conn_t* t = &conns[i];
        if (t->used && t->state != S_CLOSED && t->lport == lport && t->port == port
            && be32(t->ip) == be32(src_ip)) c = t;
    }
    if (!c) {                                                     /* nobody here: say so */
        if (flags & F_RST) return;
        if (flags & F_ACK) emit(src_ip, lport, port, ack, 0, F_RST, 0, 0, 0, 0);
        else emit(src_ip, lport, port, 0, seq + n + !!(flags & F_SYN) + !!(flags & F_FIN), F_RST | F_ACK, 0, 0, 0, 0);
        return;
    }

    if (c->state == S_SYN_SENT) {
        if ((flags & F_ACK) && ack != c->snd_nxt) { if (!(flags & F_RST)) emit(src_ip, lport, port, ack, 0, F_RST, 0, 0, 0, 0); return; }
        if (flags & F_RST) { if (flags & F_ACK) finish(c, 111); return; }      /* ECONNREFUSED */
        if (!(flags & F_SYN) || !(flags & F_ACK)) return;
        for (uint32_t i = 20; i + 1 < hdr; ) {                    /* options: the segment size the peer takes */
            if (d[i] == 0) break;
            if (d[i] == 1) { i++; continue; }
            if (d[i + 1] < 2 || i + d[i + 1] > hdr) break;
            if (d[i] == 2 && d[i + 1] == 4) c->mss = be16(d + i + 2);
            i += d[i + 1];
        }
        if (c->mss > MSS_OURS) c->mss = MSS_OURS;
        if (c->mss < 64) c->mss = 64;
        c->rcv_nxt = seq + 1;
        c->snd_una = ack;
        c->snd_wnd = window;
        c->cwnd = 4 * c->mss;
        c->ssthresh = TCP_TX_CAP;
        c->tries = 0;
        c->rto = RTO_FIRST;
        c->timer = 0;
        c->state = S_ESTABLISHED;
        send_ack(c);
        return;
    }

    if (flags & F_RST) {
        /* only one that could be from the peer: inside the window */
        if (seq - c->rcv_nxt <= rx_free(c)) finish(c, c->state == S_TIME_WAIT ? 0 : 104);   /* ECONNRESET */
        return;
    }
    if (flags & F_SYN) { send_ack(c); return; }                   /* our ACK of the SYN was lost */
    if (!(flags & F_ACK)) return;

    take_ack(c, ack, window, n);
    if (c->state == S_CLOSED) return;

    uint32_t fin = (flags & F_FIN) ? 1 : 0;
    if (n || fin) {
        if (before(seq, c->rcv_nxt)) {                            /* seen before, at least in part */
            uint32_t old = c->rcv_nxt - seq;
            if (old > n) { n = 0; fin = 0; } else { data += old; n -= old; seq += old; }
        }
        if (seq != c->rcv_nxt || c->peer_fin) { send_ack(c); }    /* a gap: ask again */
        else {
            uint32_t take = n < rx_free(c) ? n : rx_free(c);
            if (c->no_read) {
                if (take && !c->owner) { send_seg(c, c->snd_nxt, F_RST | F_ACK, 0, 0); finish(c, 0); return; }
            } else {
                for (uint32_t i = 0; i < take; i++) c->rx[(c->rx_head + c->rx_len + i) % TCP_RX_CAP] = data[i];
                c->rx_len += take;
            }
            c->rcv_nxt += take;
            if (fin && take == n) {
                c->rcv_nxt++;
                c->peer_fin = 1;
                if (c->state == S_ESTABLISHED) c->state = S_CLOSE_WAIT;
                else if (c->state == S_FIN_WAIT_1) c->state = S_CLOSING;
                else if (c->state == S_FIN_WAIT_2) { c->state = S_TIME_WAIT; c->deadline = now_ + TIME_WAIT_TICKS; }
            }
            send_ack(c);
        }
    }
    output(c);
}

void tcp_tick(uint64_t now) {
    now_ = now;
    for (int i = 0; i < TCP_MAX_CONNS; i++) {
        conn_t* c = &conns[i];
        if (!c->used || c->state == S_CLOSED) continue;
        if (c->state == S_TIME_WAIT) { if (now >= c->deadline) finish(c, 0); continue; }
        if (!c->owner && now >= c->deadline) {
            send_seg(c, c->snd_nxt, F_RST | F_ACK, 0, 0);
            finish(c, 0);
            continue;
        }
        if (!c->timer || now < c->timer) continue;
        c->timer = 0;
        if (c->state != S_SYN_SENT && c->snd_nxt == c->snd_una) {
            if (!c->tx_len && !(c->fin_wanted == 1)) continue;
            if (c->tx_len && !c->snd_wnd) {                       /* ask a full peer with one byte */
                if (send_seg(c, c->snd_nxt, F_ACK, 0, 1) == 0) {
                    c->snd_nxt++;
                    if (before(c->snd_max, c->snd_nxt)) c->snd_max = c->snd_nxt;
                }
                c->timer = now + c->rto;
            } else output(c);                                     /* it could not be sent before */
            continue;
        }
        if (++c->tries > (c->state == S_SYN_SENT ? CONNECT_TRIES : TRIES)) { finish(c, 110); continue; }   /* ETIMEDOUT */
        if (c->rto < RTO_MAX && (c->state != S_SYN_SENT || c->tries > 1)) c->rto *= 2;
        if (c->state == S_SYN_SENT) {
            c->timer = send_seg(c, c->snd_una, F_SYN, 0, 0) == 0 ? now + c->rto : now + HZ / 10;
            continue;
        }
        /* again, from the oldest unanswered byte */
        c->ssthresh = c->cwnd / 2 > 2 * c->mss ? c->cwnd / 2 : 2 * c->mss;
        c->cwnd = c->mss;
        c->snd_nxt = c->snd_una;
        if (!c->snd_wnd) {
            if (send_seg(c, c->snd_nxt, F_ACK, 0, c->tx_len ? 1 : 0) == 0 && c->tx_len) c->snd_nxt++;
            c->timer = now + c->rto;
        } else output(c);
    }
}
