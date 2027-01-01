/* The real kernel/net/tcp.c against a scripted peer: ip_send() hands its segments here, and the peer's go in through
 * tcp_handle_segment(). The clock is ours. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <kernel/tcp.h>
#include <kernel/ip.h>

static const uint8_t US[4] = {10, 0, 2, 15}, THEM[4] = {93, 184, 216, 34};
static uint64_t ticks = 1000;
static int allocated, fail_send;
uint64_t irq_get_ticks(void) { return ticks; }
void* kmalloc(size_t n) { allocated++; return malloc(n); }
void kfree(void* p) { allocated--; free(p); }
void ip_get_our_ip(uint8_t o[4]) { memcpy(o, US, 4); }

typedef struct { uint16_t sport, dport, window, mss; uint32_t seq, ack, n; uint8_t flags, data[1460]; } seg_t;
#define QN 4096
static seg_t q[QN];
static int qh, qt, checks, fails;
#define OK(c) do { checks++; if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define FIN 1
#define SYN 2
#define RST 4
#define ACK 16

static uint16_t sum(const uint8_t* a, const uint8_t* b, const uint8_t* d, int n) {
    uint32_t s = 6 + n;
    for (int i = 0; i < 4; i += 2) s += (a[i] << 8 | a[i + 1]) + (b[i] << 8 | b[i + 1]);
    for (int i = 0; i < n; i++) s += i & 1 ? d[i] : d[i] << 8;
    while (s >> 16) s = (s & 0xFFFF) + (s >> 16);
    return (uint16_t)~s;
}
static uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static void put32(uint8_t* p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

int ip_send(const uint8_t dst[4], uint8_t proto, const void* p, uint16_t len) {
    const uint8_t* d = p;
    if (fail_send) return -1;
    OK(proto == 6 && !memcmp(dst, THEM, 4) && sum(US, dst, d, len) == 0);
    seg_t* s = &q[qt++ % QN];
    int hdr = (d[12] >> 4) * 4;
    s->sport = d[0] << 8 | d[1]; s->dport = d[2] << 8 | d[3];
    s->seq = be32(d + 4); s->ack = be32(d + 8); s->flags = d[13]; s->window = d[14] << 8 | d[15];
    s->mss = hdr == 24 ? d[22] << 8 | d[23] : 0;
    s->n = len - hdr;
    memcpy(s->data, d + hdr, s->n);
    return 0;
}
static int next(seg_t* s) { if (qh == qt) return 0; *s = q[qh++ % QN]; return 1; }
static void drop_all(void) { qh = qt; }

/* the peer */
static uint16_t lport, pport = 80, pwindow = 60000;
static uint32_t pseq, pack;
static void peer_raw(uint8_t flags, uint32_t seq, uint32_t ack, const void* data, int n, int corrupt) {
    uint8_t d[1500] = {0};
    int hdr = (flags & SYN) ? 24 : 20;
    d[0] = pport >> 8; d[1] = pport; d[2] = lport >> 8; d[3] = lport;
    put32(d + 4, seq); put32(d + 8, ack);
    d[12] = (hdr / 4) << 4; d[13] = flags; d[14] = pwindow >> 8; d[15] = pwindow;
    if (flags & SYN) { d[20] = 2; d[21] = 4; d[22] = 1460 >> 8; d[23] = 1460 & 255; }
    if (n) memcpy(d + hdr, data, n);
    uint16_t c = sum(THEM, US, d, hdr + n);
    d[16] = c >> 8; d[17] = c;
    if (corrupt) d[hdr - 1 + n] ^= 1;
    tcp_handle_segment(THEM, d, hdr + n);
}
static void peer(uint8_t flags, const void* data, int n) {
    peer_raw(flags, pseq, pack, data, n, 0);
    pseq += n + !!(flags & SYN) + !!(flags & FIN);
}
static void run(int t) { while (t--) tcp_tick(++ticks); }

static int establish(void) {
    seg_t s;
    drop_all();
    int c = tcp_open(1);
    OK(c >= 0 && tcp_connect(c, THEM, pport, 7) == -115);
    OK(next(&s) && s.flags == SYN && s.mss == 1460 && s.dport == pport && s.sport >= 49152);
    lport = s.sport; pack = s.seq + 1; pseq = 5000; pwindow = 60000;
    peer(SYN | ACK, 0, 0);
    OK(next(&s) && s.flags == ACK && s.seq == pack && s.ack == pseq);
    return c;
}
static net_sock_t st(int c) { net_sock_t s; tcp_status(c, &s); return s; }

static uint8_t big[200000], got[200000];

static void basics(void) {
    seg_t s;
    char buf[4000];
    int c = establish();
    OK(st(c).connected && (st(c).events & NET_EV_OUT) && !(st(c).events & NET_EV_IN));
    OK(tcp_connect(c, THEM, 80, 1) == -106 && tcp_recv(c, buf, 10) == -11 && tcp_owned(c, 1) && !tcp_owned(c, 2));
    /* data out, lost once, sent again */
    OK(tcp_send(c, "hello", 5) == 5 && next(&s) && s.n == 5 && s.seq == pack && !memcmp(s.data, "hello", 5));
    run(50); OK(!next(&s));
    run(60); OK(next(&s) && s.n == 5 && s.seq == pack);
    pack += 5; peer(ACK, 0, 0);
    run(1000); OK(!next(&s));
    /* data in; a damaged segment does not count, one ahead of its turn is asked for again */
    peer_raw(ACK, pseq, pack, "abc", 3, 1); OK(!next(&s) && tcp_recv(c, buf, 10) == -11);
    peer_raw(ACK, pseq + 3, pack, "def", 3, 0); OK(next(&s) && s.ack == pseq && tcp_recv(c, buf, 10) == -11);
    peer(ACK, "abc", 3); OK(next(&s) && s.ack == pseq);
    peer_raw(ACK, pseq - 2, pack, "bcdef", 5, 0); pseq += 3; OK(next(&s) && s.ack == pseq);
    OK(tcp_recv(c, buf, 100) == 6 && !memcmp(buf, "abcdef", 6));
    /* a full window is announced, and announced open again once read */
    drop_all();
    int n = 0;
    while (n < (int)TCP_RX_CAP) { int k = TCP_RX_CAP - n > 1460 ? 1460 : TCP_RX_CAP - n; peer(ACK, big + n, k); n += k; }
    while (qt - qh > 1) next(&s);
    OK(next(&s) && s.window == 0 && s.ack == pseq);
    peer_raw(ACK, pseq, pack, "x", 1, 0); OK(next(&s) && s.ack == pseq && s.window == 0);
    OK(tcp_recv(c, got, sizeof got) == TCP_RX_CAP && !memcmp(got, big, TCP_RX_CAP) && next(&s) && s.window == TCP_RX_CAP);
    /* the peer closes first */
    peer(FIN | ACK, 0, 0); OK(next(&s) && s.ack == pseq);
    OK(tcp_recv(c, buf, 10) == 0 && (st(c).events & NET_EV_IN));
    OK(tcp_send(c, "bye", 3) == 3 && next(&s) && s.n == 3); pack += 3; peer(ACK, 0, 0);
    tcp_close(c); OK(next(&s) && (s.flags & FIN)); pack++; peer(ACK, 0, 0);
    OK(!next(&s));
    int d = tcp_open(1); OK(d >= 0 && allocated == 1); tcp_close(d); OK(allocated == 0);
}

static void closing(void) {
    seg_t s;
    char buf[100];
    /* we close first; what was queued still goes, then the FIN */
    int c = establish();
    OK(tcp_send(c, "last", 4) == 4); next(&s);
    OK(tcp_shutdown(c, 1) == 0 && tcp_send(c, "no", 2) == -32);
    OK(next(&s) && (s.flags & FIN) && s.seq == pack + 4);
    pack += 5; peer(ACK, 0, 0);
    peer(ACK, "reply", 5); OK(next(&s) && tcp_recv(c, buf, 100) == 5);
    peer(FIN | ACK, 0, 0); OK(next(&s) && s.ack == pseq && tcp_recv(c, buf, 100) == 0);
    run(300); tcp_close(c); OK(allocated == 0);
    /* both at once */
    c = establish();
    tcp_shutdown(c, 1); OK(next(&s) && (s.flags & FIN));
    peer(FIN | ACK, 0, 0); OK(next(&s));          /* their FIN crosses ours: ours not yet acknowledged */
    pack++; peer(ACK, 0, 0); run(300); tcp_close(c); OK(allocated == 0);
    /* closed with data nobody read: reset */
    c = establish(); peer(ACK, "unread", 6); next(&s); tcp_close(c);
    OK(next(&s) && (s.flags & RST) && allocated == 0);
    /* a peer that never finishes is given up after a while */
    c = establish(); tcp_close(c); OK(next(&s) && (s.flags & FIN)); pack++; peer(ACK, 0, 0);
    run(3100); OK(next(&s) && (s.flags & RST));
    drop_all(); peer(ACK, "late", 4); OK(next(&s) && (s.flags & RST));
    c = tcp_open(1); tcp_close(c); OK(allocated == 0);
}

static void failures(void) {
    seg_t s;
    char buf[10];
    int c = tcp_open(1);
    OK(tcp_send(c, "x", 1) == -107 && tcp_recv(c, buf, 1) == -107 && tcp_shutdown(c, 2) == -107);
    tcp_connect(c, THEM, pport, 3); next(&s); lport = s.sport; pack = s.seq + 1;
    peer_raw(RST | ACK, 0, pack + 9, 0, 0, 0); OK(!st(c).error);          /* not an answer to our SYN */
    peer_raw(RST | ACK, 0, pack, 0, 0, 0);
    OK(st(c).error == 111 && (st(c).events & NET_EV_HUP) && tcp_send(c, "x", 1) == -111 && tcp_recv(c, buf, 1) == -111);
    tcp_close(c);
    c = tcp_open(1); drop_all(); tcp_connect(c, THEM, pport, 3);
    int syns = 0;
    for (int i = 0; i < 6000 && !st(c).error; i++) { run(1); while (next(&s)) syns += s.flags == SYN; }
    OK(st(c).error == 110 && syns == 6);
    tcp_close(c);
    /* the next hop is not known yet */
    c = tcp_open(1); drop_all(); fail_send = 1; tcp_connect(c, THEM, pport, 3); fail_send = 0;
    run(11); OK(next(&s) && s.flags == SYN); tcp_close(c);
    c = establish(); peer_raw(RST, pseq + 100000, 0, 0, 0, 0); OK(!st(c).error);
    peer_raw(RST, pseq, 0, 0, 0, 0); OK(st(c).error == 104); tcp_close(c);
    /* nobody answers data */
    c = establish(); tcp_send(c, "x", 1);
    for (int i = 0; i < 20000 && !st(c).error; i++) { run(1); drop_all(); }
    OK(st(c).error == 110); tcp_close(c);
    /* a full peer is asked now and then, for as long as it answers */
    c = establish(); pwindow = 0; peer(ACK, 0, 0);
    OK(tcp_send(c, "wait", 4) == 4 && !next(&s));
    for (int i = 0; i < 40; i++) { run(1700); while (next(&s)) peer_raw(ACK, pseq, pack, 0, 0, 0); }
    OK(!st(c).error);
    pwindow = 1000; peer_raw(ACK, pseq, pack, 0, 0, 0); run(1700);
    int sent = 0; while (next(&s)) sent += s.n; OK(sent >= 3); tcp_close(c);
    run(5000); drop_all();
    /* places */
    tcp_init();
    for (int i = 0; i < TCP_MAX_CONNS; i++) OK(tcp_open(5) == i);
    OK(tcp_open(5) == -24);
    tcp_release(5); OK(allocated == 0 && tcp_open(6) == 0);
    tcp_release(6);
}

/* both directions at once over a bad link: everything must arrive, in order, once */
static void lossy(int seed, int drop) {
    static uint8_t theirs[200000], back[200000];
    srand(seed);
    int c = establish();
    for (int i = 0; i < (int)sizeof big; i++) { big[i] = rand(); theirs[i] = rand(); }
    uint32_t base_out = pack, base_in = pseq, peer_got = 0, peer_sent = 0, peer_acked = 0, our_got = 0, our_put = 0;
    int our_window = TCP_RX_CAP;
    const uint32_t N = sizeof big;
    int rounds = 0;
    while ((peer_got < N || our_got < N) && rounds++ < 200000 && !st(c).error) {
        if (our_put < N) { uint32_t k = 1 + rand() % 5000; if (k > N - our_put) k = N - our_put; int64_t w = tcp_send(c, big + our_put, k); if (w > 0) our_put += w; }
        if (rand() % 3) { int64_t r = tcp_recv(c, back + our_got, 1 + rand() % 9000); if (r > 0) our_got += r; }
        /* our segments reach the peer, which keeps what is next in order */
        seg_t s, held;
        int have = 0, answer = 0;
        while (next(&s)) {
            if (rand() % 100 < drop) continue;
            if (rand() % 10 == 0 && !have) { held = s; have = 1; continue; }         /* out of order */
            for (int pass = 0; pass < 2; pass++) {
                uint32_t off = s.seq - base_out;
                if (s.n && off <= peer_got && off + s.n > peer_got) { uint32_t skip = peer_got - off, k = s.n - skip;
                    if (peer_got + k <= N) { for (uint32_t i = 0; i < k; i++) got[peer_got + i] = s.data[skip + i]; peer_got += k; } }
                uint32_t a = s.ack - base_in;
                if (a > peer_acked && a <= N) peer_acked = a;
                our_window = s.window;
                if (s.n) { answer = 1; pack = base_out + peer_got; if (rand() % 100 >= drop) peer_raw(ACK, base_in + peer_sent, pack, 0, 0, 0); }
                if (!have) break;
                s = held; have = 0;
            }
        }
        (void)answer;
        /* the peer sends what our window takes; it starts again from what we acknowledged now and then */
        if (rand() % 20 == 0) peer_sent = peer_acked;
        for (int i = 0; i < 4 && peer_sent < N && (int)(peer_sent - peer_acked) < our_window; i++) {
            uint32_t k = 1 + rand() % 1460;
            if (k > N - peer_sent) k = N - peer_sent;
            if (rand() % 100 >= drop) peer_raw(ACK, base_in + peer_sent, base_out + peer_got, theirs + peer_sent, k, rand() % 50 == 0);
            peer_sent += k;
        }
        run(1 + rand() % 8);
    }
    OK(!st(c).error && peer_got == N && our_got == N);
    OK(!memcmp(got, big, N) && !memcmp(back, theirs, N));
    tcp_init();
    drop_all();
}

static void garbage(void) {
    srand(11);
    int c = establish();
    for (int i = 0; i < 20000; i++) {
        int n = rand() % 100;
        uint8_t* d = malloc(n ? n : 1);
        for (int k = 0; k < n; k++) d[k] = rand();
        if (n >= 20) {                                   /* mostly with a right checksum and ports, to get further */
            d[0] = pport >> 8; d[1] = pport; d[2] = lport >> 8; d[3] = lport; d[16] = d[17] = 0;
            uint16_t s = sum(THEM, US, d, n); d[16] = s >> 8; d[17] = s;
        }
        tcp_handle_segment(THEM, d, n);
        free(d);
        drop_all();
    }
    tcp_close(c); tcp_init(); drop_all();
}

int main(void) {
    for (int i = 0; i < (int)sizeof big; i++) big[i] = i * 7 + (i >> 8);
    basics(); closing(); failures();
    for (int seed = 1; seed <= 4; seed++) lossy(seed, seed * 5);
    garbage();
    OK(allocated == 0);
    printf("%s: %d checks, %d failed\n", fails ? "FAIL" : "ok", checks, fails);
    return fails != 0;
}
