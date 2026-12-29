/* dns.c -- see kernel/dns.h (RFC 1035, A records only). tests/host/dns_test.c runs it against a mock server. */
#include <kernel/dns.h>
#include <kernel/dhcp.h>
#include <kernel/udp.h>

#define HZ        100
#define ENTRIES   8
#define NAME_MAX_ 253
enum { FREE, ASKING, FOUND, FAILED };

typedef struct {
    char     name[NAME_MAX_ + 1];       /* lower case, no trailing dot */
    int      state, error, sent;
    uint16_t id, port;
    uint64_t next_send, until;          /* ASKING: give up; FOUND / FAILED: forget */
    uint8_t  ip[4];
} entry_t;
static entry_t table[ENTRIES];

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* "1.2.3.4" needs no server */
static int literal(const char* s, uint8_t ip[4]) {
    for (int i = 0; i < 4; i++) {
        int v = 0, digits = 0;
        while (*s >= '0' && *s <= '9' && digits < 4) { v = v * 10 + (*s++ - '0'); digits++; }
        if (!digits || v > 255 || (i < 3 ? *s != '.' : *s != 0)) return 0;
        ip[i] = (uint8_t)v;
        s++;
    }
    return 1;
}

/* checks and copies; labels of 1..63 letters, digits, '-' or '_' */
static int clean(const char* in, char* out) {
    int n = 0, label = 0;
    for (; in[n]; n++) {
        if (n >= NAME_MAX_ + 1) return 0;
        int c = lower((unsigned char)in[n]);
        if (c == '.') { if (!label) return 0; label = 0; }
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_') { if (++label > 63) return 0; }
        else return 0;
        if (n < NAME_MAX_) out[n] = (char)c;
    }
    if (n && in[n - 1] == '.') n--;                     /* "example.com." */
    if (n < 1 || n > NAME_MAX_) return 0;
    out[n] = 0;
    return 1;
}

static int same(const char* a, const char* b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

static int ask(const entry_t* e) {
    static uint8_t q[12 + NAME_MAX_ + 2 + 4];
    for (int i = 0; i < 12; i++) q[i] = 0;
    q[0] = (uint8_t)(e->id >> 8); q[1] = (uint8_t)e->id;
    q[2] = 1;                                           /* recursion wanted */
    q[5] = 1;                                           /* one question */
    int p = 12;
    for (const char* s = e->name; *s; ) {
        int n = 0;
        while (s[n] && s[n] != '.') n++;
        q[p++] = (uint8_t)n;
        for (int i = 0; i < n; i++) q[p++] = (uint8_t)s[i];
        s += n;
        if (*s == '.') s++;
    }
    q[p++] = 0;
    q[p++] = 0; q[p++] = 1;                             /* type A */
    q[p++] = 0; q[p++] = 1;                             /* class IN */
    return udp_send(net_config()->dns, 53, e->port, q, (uint16_t)p);
}

int dns_query(const char* name, uint8_t ip[4], uint64_t now, uint32_t seed) {
    char n[NAME_MAX_ + 1];
    if (literal(name, ip)) return NET_OK;
    if (!clean(name, n)) return NET_BAD_NAME;
    const uint8_t* server = net_config()->dns;
    if (!(server[0] | server[1] | server[2] | server[3])) return NET_NO_NETWORK;

    entry_t* e = 0;
    entry_t* spare = 0;
    for (int i = 0; i < ENTRIES; i++) {
        entry_t* t = &table[i];
        if (t->state != FREE && now >= t->until) {
            if (t->state == ASKING) { t->state = FAILED; t->error = NET_TIMEOUT; t->until = now + HZ; }
            else t->state = FREE;
        }
        if (t->state != FREE && same(t->name, n)) e = t;
        /* a place for a new name: an empty one, else the answer that expires first */
        if (t->state != ASKING && (!spare || (spare->state != FREE && (t->state == FREE || t->until < spare->until)))) spare = t;
    }
    if (!e) {
        if (!spare) return NET_BUSY;
        e = spare;
        for (int i = 0; ; i++) { e->name[i] = n[i]; if (!n[i]) break; }
        uint32_t r = (seed ^ (uint32_t)now * 2654435761u) * 1103515245u + 12345u;
        e->id = (uint16_t)(r >> 16);
        e->port = (uint16_t)(49152 + (r & 0x3FFF));
        e->state = ASKING; e->sent = 0; e->next_send = now; e->until = now + 5 * HZ;
    }
    if (e->state == FOUND) { for (int i = 0; i < 4; i++) ip[i] = e->ip[i]; return NET_OK; }
    if (e->state == FAILED) return e->error;
    if (e->sent < 3 && now >= e->next_send) {
        if (ask(e) == 0) { e->sent++; e->next_send = now + (uint64_t)e->sent * HZ; }
        else e->next_send = now + HZ / 10;              /* the next hop's address is not known yet (ARP) */
    }
    return DNS_PENDING;
}

/* past a name in a reply (it may end in a pointer); 0 if it runs off the end */
static int skip_name(const uint8_t* d, int len, int p) {
    while (p < len) {
        if (!d[p]) return p + 1;
        if ((d[p] & 0xC0) == 0xC0) return p + 2 <= len ? p + 2 : 0;
        if (d[p] & 0xC0) return 0;
        p += 1 + d[p];
    }
    return 0;
}

/* does the reply's question repeat ours? */
static int question_is(const uint8_t* d, int len, const char* name, int* end) {
    int p = 12;
    while (p < len && d[p]) {
        int n = d[p++];
        if (n > 63 || p + n > len) return 0;
        for (int i = 0; i < n; i++, p++, name++) if (lower(d[p]) != *name) return 0;
        if (*name == '.') name++;
        else if (*name) return 0;
    }
    if (*name || p + 5 > len || d[p + 1] || d[p + 2] != 1 || d[p + 3] || d[p + 4] != 1) return 0;
    *end = p + 5;
    return 1;
}

void dns_input(const uint8_t from[4], uint16_t to_port, const uint8_t* d, uint16_t len) {
    const uint8_t* server = net_config()->dns;
    for (int i = 0; i < 4; i++) if (from[i] != server[i]) return;
    if (len < 12 || !(d[2] & 0x80) || d[4] || d[5] != 1) return;       /* a reply, to one question */
    for (int k = 0; k < ENTRIES; k++) {
        entry_t* e = &table[k];
        int p;
        if (e->state != ASKING || e->port != to_port || e->id != (uint16_t)(d[0] << 8 | d[1])) continue;
        if (!question_is(d, len, e->name, &p)) continue;
        int rcode = d[3] & 15, answers = d[6] << 8 | d[7];
        if (rcode && rcode != 3) return;                /* the server is in trouble: ask again */
        /* the first address; any aliases (CNAME) on the way to it come in the same reply */
        for (int a = 0; !rcode && a < answers; a++) {
            p = skip_name(d, len, p);
            if (!p || p + 10 > len) return;
            int type = d[p] << 8 | d[p + 1], class_ = d[p + 2] << 8 | d[p + 3], n = d[p + 8] << 8 | d[p + 9];
            uint32_t ttl = (uint32_t)d[p + 4] << 24 | (uint32_t)d[p + 5] << 16 | (uint32_t)d[p + 6] << 8 | d[p + 7];
            p += 10;
            if (p + n > len) return;
            if (type == 1 && class_ == 1 && n == 4) {
                for (int i = 0; i < 4; i++) e->ip[i] = d[p + i];
                if (ttl < 5) ttl = 5;
                if (ttl > 3600) ttl = 3600;
                e->state = FOUND;
                e->until += (uint64_t)ttl * HZ;         /* at least ttl from now: until was "give up at" */
                return;
            }
            p += n;
        }
        e->state = FAILED; e->error = NET_NOT_FOUND;
        e->until += 30 * HZ;
        return;
    }
}
