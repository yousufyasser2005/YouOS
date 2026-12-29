/* The real kernel/net/dhcp.c against a pretend server. */
#include <stdio.h>
#include <string.h>
#include <kernel/dhcp.h>

static uint8_t req[300]; static int sends, to_ip_ok;
static uint8_t cur_ip[4], cur_gw[4];
static const uint8_t mac[6] = {0x52, 0x54, 0, 0x12, 0x34, 0x56};
void rtl8139_get_mac(uint8_t m[6]) { memcpy(m, mac, 6); }
void syslog_write(const char* s, const char* m) { (void)s; (void)m; }
void ip_init(const uint8_t a[4], const uint8_t m[4], const uint8_t g[4]) { (void)m; memcpy(cur_ip, a, 4); memcpy(cur_gw, g, 4); }
void arp_set_ip(const uint8_t a[4]) { (void)a; }
int udp_send(const uint8_t d[4], uint16_t dp, uint16_t sp, const void* p, uint16_t n) {
    to_ip_ok = d[0] == 255 && d[3] == 255 && dp == 67 && sp == 68 && n == 300;
    memcpy(req, p, n); sends++; return 0;
}
static int opt(int code, uint8_t* out) {
    for (int p = 240; p < 300 && req[p] != 255; p += 2 + req[p + 1])
        if (req[p] == code) { if (out) memcpy(out, req + p + 2, req[p + 1]); return 1; }
    return 0;
}
static int type(void) { uint8_t t = 0; opt(53, &t); return t; }
static void reply(int t, uint32_t lease, int spoil) {
    uint8_t m[300]; memset(m, 0, sizeof(m));
    m[0] = 2; m[1] = 1; m[2] = 6; memcpy(m + 4, req + 4, 4); memcpy(m + 28, mac, 6);
    uint8_t you[4] = {192, 168, 7, 42}; memcpy(m + 16, you, 4);
    m[236] = 99; m[237] = 130; m[238] = 83; m[239] = 99;
    int p = 240;
    uint8_t o[] = {53, 1, (uint8_t)t, 54, 4, 192, 168, 7, 1, 1, 4, 255, 255, 0, 0, 3, 4, 192, 168, 7, 1, 0, 6, 8, 192, 168, 7, 3, 8, 8, 8, 8,
                   51, 4, (uint8_t)(lease >> 24), (uint8_t)(lease >> 16), (uint8_t)(lease >> 8), (uint8_t)lease, 255};
    memcpy(m + p, o, sizeof(o));
    int len = 300;
    if (spoil == 1) m[4]++;                 /* another transaction */
    if (spoil == 2) m[28]++;                /* another machine */
    if (spoil == 3) m[241] = 200;           /* an option that runs past the end */
    if (spoil == 4) len = 100;
    dhcp_input(m, (uint16_t)len);
}

static int fails;
#define OK(c, what) do { if (c) printf("  ok %s\n", what); else { printf("  FAIL %s (line %d)\n", what, __LINE__); fails++; } } while (0)

int main(void) {
    uint8_t v[4];
    dhcp_start(1000);
    OK(sends == 1 && type() == 1 && to_ip_ok && req[10] == 0x80 && !memcmp(req + 28, mac, 6), "starts by broadcasting a DISCOVER");
    dhcp_tick(1099); OK(sends == 1, "waits a second");
    dhcp_tick(1100); dhcp_tick(1200); dhcp_tick(1300); OK(sends == 3 && type() == 1, "then asks again, less and less often");
    for (int s = 1; s <= 4; s++) reply(2, 600, s);
    OK(sends == 3 && !dhcp_bound(), "replies that are not ours, or are damaged, change nothing");
    reply(2, 600, 0);
    OK(sends == 4 && type() == 3 && opt(50, v) && v[3] == 42 && opt(54, v) && v[3] == 1, "answers an OFFER with a REQUEST for it");
    dhcp_tick(1301);
    reply(5, 600, 0);
    const net_config_t* c = net_config();
    OK(dhcp_bound() && c->ip[3] == 42 && c->netmask[1] == 255 && c->netmask[2] == 0 && c->gateway[3] == 1 && c->dns[3] == 3 && c->lease_seconds == 600, "the ACK gives address, netmask, gateway, first DNS server and lease");
    OK(cur_ip[3] == 42 && cur_gw[3] == 1, "and they are put to use");
    int n = sends; dhcp_tick(1301 + 299 * 100); OK(sends == n, "quiet until half the lease");
    uint64_t half = 1301 + 300 * 100;
    dhcp_tick(half + 1);
    OK(sends == n + 1 && type() == 3 && req[12] == 192 && req[15] == 42 && !opt(50, 0) && !opt(54, 0), "then renews with the address it has");
    reply(5, 600, 0);
    n = sends; dhcp_tick(half + 200 * 100); OK(sends == n && cur_ip[3] == 42, "a renewed lease starts over");
    dhcp_tick(half + 1 + 600 * 100 + 100);
    OK(!dhcp_bound() && cur_ip[0] == 0 && type() == 1, "a lease nobody renews expires: address dropped, asking again");
    reply(2, 600, 0); reply(6, 0, 0);
    OK(!dhcp_bound() && sends > n, "a refused REQUEST goes back to asking");
    dhcp_tick(1000000); reply(2, 0xFFFFFFFFu, 0);
    int k = sends; for (int i = 1; i <= 5; i++) dhcp_tick(1000000 + i * 20000);
    OK(sends > k && type() == 1, "a server that stops answering a REQUEST: start over");
    reply(2, 0xFFFFFFFFu, 0); reply(5, 0xFFFFFFFFu, 0);
    k = sends; dhcp_tick(1u << 30);
    OK(dhcp_bound() && sends == k, "an endless lease is never renewed");
    printf(fails ? "FAILED\n" : "passed\n");
    return fails != 0;
}
