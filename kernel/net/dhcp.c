/* dhcp.c -- see kernel/dhcp.h (RFC 2131). Messages are broadcast both ways, renewals included, so no ARP is needed
 * to reach the server. tests/host/dhcp_test.c runs it against a mock server. */
#include <kernel/dhcp.h>
#include <kernel/udp.h>
#include <kernel/ip.h>
#include <kernel/arp.h>
#include <kernel/rtl8139.h>
#include <kernel/syslog.h>

#define HZ 100
enum { OFF, SELECTING, REQUESTING, BOUND, RENEWING };
enum { DISCOVER = 1, OFFER = 2, REQUEST = 3, ACK = 5, NAK = 6 };

static int state = OFF, have_lease, tries;
static uint32_t xid;
static uint64_t clock_now, next_send, renew_at, expire_at;
static uint8_t offered[4], server[4];
static net_config_t cfg;

static void copy4(uint8_t* d, const uint8_t* s) { for (int i = 0; i < 4; i++) d[i] = s[i]; }

static void apply(void) { ip_init(cfg.ip, cfg.netmask, cfg.gateway); arp_set_ip(cfg.ip); }

const net_config_t* net_config(void) { return &cfg; }
int dhcp_bound(void) { return have_lease; }

void net_set_static(const uint8_t ip[4], const uint8_t mask[4], const uint8_t gw[4], const uint8_t dns[4]) {
    copy4(cfg.ip, ip); copy4(cfg.netmask, mask); copy4(cfg.gateway, gw); copy4(cfg.dns, dns);
    cfg.lease_seconds = 0;
    apply();
}

static void forget(void) {
    static const uint8_t none[4];
    have_lease = 0;
    net_set_static(none, none, none, none);
}

static void send(int type) {
    static uint8_t m[300];
    static const uint8_t everyone[4] = {255, 255, 255, 255};
    for (int i = 0; i < (int)sizeof(m); i++) m[i] = 0;
    m[0] = 1; m[1] = 1; m[2] = 6;                         /* request, Ethernet, 6-byte address */
    for (int i = 0; i < 4; i++) m[4 + i] = (uint8_t)(xid >> (24 - 8 * i));
    m[10] = 0x80;                                         /* please answer by broadcast */
    if (state == RENEWING) copy4(m + 12, cfg.ip);         /* "the address I have" */
    rtl8139_get_mac(m + 28);
    m[236] = 99; m[237] = 130; m[238] = 83; m[239] = 99;  /* magic cookie */
    int p = 240;
    m[p++] = 53; m[p++] = 1; m[p++] = (uint8_t)type;
    if (state == REQUESTING) {                            /* which offer is being taken; not when renewing */
        m[p++] = 50; m[p++] = 4; copy4(m + p, offered); p += 4;
        m[p++] = 54; m[p++] = 4; copy4(m + p, server);  p += 4;
    }
    m[p++] = 55; m[p++] = 4; m[p++] = 1; m[p++] = 3; m[p++] = 6; m[p++] = 51;   /* mask, router, DNS, lease */
    m[p++] = 255;
    udp_send(everyone, 67, 68, m, sizeof(m));
}

static void begin(void) {
    state = SELECTING; tries = 0;
    xid = xid * 1103515245u + 12345u;
    next_send = clock_now;
}

void dhcp_start(uint64_t now) {
    uint8_t mac[6];
    rtl8139_get_mac(mac);
    xid = ((uint32_t)mac[2] << 24 | (uint32_t)mac[3] << 16 | (uint32_t)mac[4] << 8 | mac[5]) ^ (uint32_t)now;
    have_lease = 0;
    clock_now = now;
    begin();
    dhcp_tick(now);
}

/* seconds until the next try: 1, 2, 4 ... 64 */
static uint64_t backoff(void) { return (uint64_t)HZ << (tries < 6 ? tries : 6); }

void dhcp_tick(uint64_t now) {
    clock_now = now;
    if (state == OFF) return;
    if (have_lease && cfg.lease_seconds != 0xFFFFFFFFu && now >= expire_at) {
        syslog_write("DHCP", "lease expired");
        forget();
        begin();
    }
    if (state == BOUND) {
        if (cfg.lease_seconds == 0xFFFFFFFFu || now < renew_at) return;
        state = RENEWING; next_send = now;
    }
    if (now < next_send) return;
    if (state == REQUESTING && tries >= 4) begin();       /* the server went quiet: ask around again */
    next_send = now + (state == RENEWING ? 60 * HZ : backoff());
    tries++;
    send(state == SELECTING ? DISCOVER : REQUEST);
}

void dhcp_input(const uint8_t* d, uint16_t len) {
    if (state == OFF || len < 240 || d[0] != 2) return;
    uint32_t id = (uint32_t)d[4] << 24 | (uint32_t)d[5] << 16 | (uint32_t)d[6] << 8 | d[7];
    uint8_t mac[6];
    rtl8139_get_mac(mac);
    for (int i = 0; i < 6; i++) if (d[28 + i] != mac[i]) return;
    if (id != xid || d[236] != 99 || d[237] != 130 || d[238] != 83 || d[239] != 99) return;

    int type = 0;
    uint8_t mask[4] = {255, 255, 255, 0}, router[4] = {0}, dns[4] = {0}, from[4] = {0};
    uint32_t lease = 3600;
    for (int p = 240; p < len && d[p] != 255; ) {
        if (d[p] == 0) { p++; continue; }                 /* padding */
        if (p + 2 > len || p + 2 + d[p + 1] > len) return;
        uint8_t opt = d[p], n = d[p + 1];
        const uint8_t* v = d + p + 2;
        if (opt == 53 && n >= 1) type = v[0];
        if (opt == 1 && n >= 4) copy4(mask, v);
        if (opt == 3 && n >= 4) copy4(router, v);
        if (opt == 6 && n >= 4) copy4(dns, v);
        if (opt == 54 && n >= 4) copy4(from, v);
        if (opt == 51 && n >= 4) lease = (uint32_t)v[0] << 24 | (uint32_t)v[1] << 16 | (uint32_t)v[2] << 8 | v[3];
        p += 2 + n;
    }

    if (state == SELECTING && type == OFFER && (d[16] | d[17] | d[18] | d[19])) {
        copy4(offered, d + 16); copy4(server, from);
        state = REQUESTING; tries = 1; next_send = clock_now + HZ;
        send(REQUEST);
    } else if ((state == REQUESTING || state == RENEWING) && type == ACK && (d[16] | d[17] | d[18] | d[19])) {
        copy4(cfg.ip, d + 16); copy4(cfg.netmask, mask); copy4(cfg.gateway, router); copy4(cfg.dns, dns);
        if (lease != 0xFFFFFFFFu && lease < 60) lease = 60;
        cfg.lease_seconds = lease;
        have_lease = 1;
        renew_at  = clock_now + (uint64_t)(lease / 2) * HZ;
        expire_at = clock_now + (uint64_t)lease * HZ;
        state = BOUND; tries = 0;
        apply();
        syslog_write("DHCP", "lease taken");
    } else if ((state == REQUESTING || state == RENEWING) && type == NAK) {
        syslog_write("DHCP", "server refused the address");
        if (have_lease) forget();
        begin();
    }
}
