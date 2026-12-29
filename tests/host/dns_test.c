/* The real kernel/net/dns.c against a pretend server. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kernel/dns.h>
#include <kernel/dhcp.h>

static net_config_t cfg = { {10,0,2,15}, {255,255,255,0}, {10,0,2,2}, {10,0,2,3}, 600 };
const net_config_t* net_config(void) { return &cfg; }
static uint8_t q[600]; static int qlen, sends, arp_missing; static uint16_t qport;
int udp_send(const uint8_t d[4], uint16_t dp, uint16_t sp, const void* p, uint16_t n) {
    if (arp_missing) { arp_missing--; return -1; }
    if (memcmp(d, cfg.dns, 4) || dp != 53) return -1;
    memcpy(q, p, n); qlen = n; qport = sp; sends++; return 0;
}
static uint8_t r[600]; static int rlen;
/* the query turned into a reply; records: 0 = one A, 1 = CNAME then A (compressed names), 2 = none */
static void build(int kind, int rcode, uint32_t ttl) {
    memcpy(r, q, qlen); rlen = qlen;
    r[2] = 0x81; r[3] = (uint8_t)(0x80 | rcode);
    r[7] = kind == 1 ? 2 : kind == 0 ? 1 : 0;
    uint8_t t[4] = { (uint8_t)(ttl >> 24), (uint8_t)(ttl >> 16), (uint8_t)(ttl >> 8), (uint8_t)ttl };
    if (kind == 1) {
        uint8_t c[] = {0xC0, 12, 0, 5, 0, 1, 0, 0, 0, 60, 0, 6, 3, 'w', 'e', 'b', 0xC0, 12};
        memcpy(r + rlen, c, sizeof(c)); rlen += sizeof(c);
    }
    if (kind != 2) {
        uint8_t a[] = {0xC0, 12, 0, 1, 0, 1, t[0], t[1], t[2], t[3], 0, 4, 93, 184, 216, 34};
        memcpy(r + rlen, a, sizeof(a)); rlen += sizeof(a);
    }
}
static void send_reply(void) { dns_input(cfg.dns, qport, r, (uint16_t)rlen); }

static int fails;
#define OK(c, what) do { if (c) printf("  ok %s\n", what); else { printf("  FAIL %s (line %d)\n", what, __LINE__); fails++; } } while (0)

int main(void) {
    uint8_t ip[4];
    uint64_t t = 1000;
    OK(dns_query("10.1.2.3", ip, t, 1) == NET_OK && ip[0] == 10 && ip[3] == 3 && !sends, "an address written as numbers needs no server");
    OK(dns_query("bad name", ip, t, 1) == NET_BAD_NAME && dns_query("", ip, t, 1) == NET_BAD_NAME && dns_query("a..b", ip, t, 1) == NET_BAD_NAME && dns_query(".", ip, t, 1) == NET_BAD_NAME, "names that are not names are refused");
    char longn[400]; memset(longn, 'a', 399); longn[399] = 0;
    char label[80]; memset(label, 'a', 64); label[64] = 0;
    OK(dns_query(longn, ip, t, 1) == NET_BAD_NAME && dns_query(label, ip, t, 1) == NET_BAD_NAME && !sends, "too long ones too");

    OK(dns_query("Example.COM.", ip, t, 7) == DNS_PENDING && sends == 1, "a name is asked for");
    OK(qlen == 29 && q[2] == 1 && q[5] == 1 && !memcmp(q + 12, "\7example\3com\0\0\1\0\1", 17) && qport >= 49152, "as a proper query for an IPv4 address");
    OK(dns_query("example.com", ip, t + 50, 7) == DNS_PENDING && sends == 1, "asking again meanwhile sends nothing");
    build(0, 0, 100);
    uint8_t other[4] = {10, 0, 2, 9};
    dns_input(other, qport, r, rlen); dns_input(cfg.dns, qport + 1, r, rlen);
    r[1]++; send_reply(); r[1]--; r[13] = 'x'; send_reply(); r[13] = 'e'; r[2] = 1; send_reply();
    OK(dns_query("example.com", ip, t + 60, 7) == DNS_PENDING, "replies from elsewhere, to another port, id or name, are ignored");
    r[2] = 0x81; send_reply();
    OK(dns_query("example.com", ip, t + 70, 7) == NET_OK && ip[0] == 93 && ip[3] == 34, "the real one is taken");
    OK(dns_query("EXAMPLE.com", ip, t + 9000, 7) == NET_OK && sends == 1, "and remembered");
    OK(dns_query("example.com", ip, t + 20000, 7) == DNS_PENDING && sends == 2, "until the server's time runs out");
    build(1, 0, 100); send_reply();
    OK(dns_query("example.com", ip, t + 20001, 7) == NET_OK && ip[1] == 184, "an alias on the way to the address is followed");

    t = 100000; dns_query("nowhere.invalid", ip, t, 3); build(2, 3, 0); send_reply();
    OK(dns_query("nowhere.invalid", ip, t + 5, 3) == NET_NOT_FOUND, "a name that does not exist");
    dns_query("empty.test", ip, t, 3); build(2, 0, 0); send_reply();
    OK(dns_query("empty.test", ip, t + 5, 3) == NET_NOT_FOUND, "a name with no address");
    dns_query("flaky.test", ip, t, 3); build(2, 2, 0); send_reply();
    OK(dns_query("flaky.test", ip, t + 5, 3) == DNS_PENDING, "a server failure is not an answer");

    t = 200000; int before = sends;
    int res = DNS_PENDING; uint64_t i;
    for (i = 0; res == DNS_PENDING && i < 2000; i++) res = dns_query("silent.test", ip, t + i, 3);
    OK(res == NET_TIMEOUT && sends == before + 3 && i >= 500 && i <= 502, "no answer: three tries, then a time-out after 5 s");
    t = 300000; arp_missing = 2; before = sends;
    dns_query("arp.test", ip, t, 3); dns_query("arp.test", ip, t + 10, 3); dns_query("arp.test", ip, t + 20, 3);
    OK(sends == before + 1, "while the gateway is being looked up it tries again quickly");

    t = 400000; char nm[16]; int pend = 0;
    for (int k = 0; k < 8; k++) { sprintf(nm, "h%d.test", k); pend += dns_query(nm, ip, t, 3) == DNS_PENDING; }
    OK(pend == 8 && dns_query("h9.test", ip, t, 3) == NET_BUSY, "eight lookups at once, a ninth waits its turn");
    OK(dns_query("h9.test", ip, t + 2000, 3) == DNS_PENDING, "abandoned ones make room");

    srand(11);
    for (int k = 0; k < 20000; k++) {
        t += 700;
        if (dns_query("fuzz.example.org", ip, t, k) != DNS_PENDING) { t += 1000000; dns_query("fuzz.example.org", ip, t, k); }
        build(k % 3, 0, 100);
        for (int m = rand() % 6; m >= 0; m--) r[2 + rand() % (rlen - 2)] = (uint8_t)rand();
        int cut = rand() % 4 ? rlen : rand() % rlen;
        uint8_t* exact = malloc(cut ? cut : 1); memcpy(exact, r, cut);      /* so that reading past the end is seen */
        dns_input(cfg.dns, qport, exact, (uint16_t)cut);
        free(exact);
    }
    OK(1, "20000 damaged replies: nothing read out of bounds");

    memset(cfg.dns, 0, 4);
    OK(dns_query("new.test", ip, t, 1) == NET_NO_NETWORK, "with no DNS server it says so");
    printf(fails ? "FAILED\n" : "passed\n");
    return fails != 0;
}
