/* nslookup -- "run nslookup example.com" in a terminal window: this machine's addresses, then the address of the
 * name. Without a name it looks up example.com. */
#include "../lib/syscall.h"
#include "../lib/net.h"

static char line[400];
static int len;
static void put(const char* s) { while (*s && len < 398) line[len++] = *s++; }
static void put_ip(const uint8_t ip[4]) {
    for (int i = 0; i < 4; i++) {
        char d[4]; int n = 0, v = ip[i];
        do { d[n++] = (char)('0' + v % 10); v /= 10; } while (v);
        while (n) { char c[2] = { d[--n], 0 }; put(c); }
        if (i < 3) put(".");
    }
}
static void end(void) { line[len++] = '\n'; sys_write(1, line, (uint64_t)len); sys_dbglog(line, (uint64_t)len); len = 0; }

int main(void) {
    char name[256];
    name[0] = 0;
    sys_get_exec_arg(name, sizeof(name));
    if (!name[0]) { const char* d = "example.com"; int i = 0; do name[i] = d[i]; while (d[i++]); }

    net_info_t n;
    if (net_info(&n) != 0) { put("no network card"); end(); return 1; }
    put("address "); put_ip(n.ip); put(n.dhcp ? " (DHCP)" : " (no DHCP)"); put(", gateway "); put_ip(n.gateway);
    put(", DNS "); put_ip(n.dns); end();

    uint8_t ip[4];
    uint64_t t0 = sys_ticks();
    int r = net_resolve(name, ip);
    put(name);
    if (r == NET_OK) { put(" is "); put_ip(ip); }
    else if (r == NET_NOT_FOUND) put(": no such name");
    else if (r == NET_TIMEOUT) put(": the DNS server did not answer");
    else if (r == NET_BAD_NAME) put(": not a valid name");
    else if (r == NET_NO_NETWORK) put(": no network");
    else put(": failed");
    if (sys_ticks() - t0 >= 100) put(" (slow)");
    end();
    return r != NET_OK;
}
