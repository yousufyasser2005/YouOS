/* fetch -- "run fetch http://example.com/file" in a terminal window: gets it over HTTP and saves it in /ycfs, under
 * the name at the end of the address (index.html if there is none; a name in use gets a number). No https. */
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

/* one request. -> 0 done, 1 go to `url` instead, -1 failed (said why) */
static int get(char* url, size_t url_size) {
    if (strncmp(url, "http://", 7)) { printf("fetch: only http:// addresses (https needs encryption, not there yet)\n"); return -1; }
    char host[256], port[8] = "80";
    const char* p = url + 7;
    size_t n = strcspn(p, ":/");
    if (!n || n >= sizeof(host)) { printf("fetch: no host in %s\n", url); return -1; }
    memcpy(host, p, n); host[n] = 0;
    p += n;
    if (*p == ':') { n = strcspn(++p, "/"); if (n >= sizeof(port)) n = sizeof(port) - 1; memcpy(port, p, n); port[n] = 0; p += strcspn(p, "/"); }
    const char* path = *p ? p : "/";

    struct addrinfo* ai;
    int e = getaddrinfo(host, port, 0, &ai);
    if (e) { printf("fetch: %s: %s\n", host, gai_strerror(e)); return -1; }
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct timeval limit = { 30, 0 };
    if (s >= 0) { setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit)); }
    if (s < 0 || connect(s, ai->ai_addr, ai->ai_addrlen)) { perror("fetch: connect"); if (s >= 0) close(s); freeaddrinfo(ai); return -1; }
    freeaddrinfo(ai);
    FILE* net = fdopen(s, "r");
    if (!net) { perror("fetch"); close(s); return -1; }
    char req[1600];
    int len = snprintf(req, sizeof(req), "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: YouOS-fetch\r\nConnection: close\r\n\r\n", path, host);
    if (len >= (int)sizeof(req) || send(s, req, (size_t)len, 0) != len) { perror("fetch: send"); fclose(net); return -1; }

    char line[1024];
    int code = 0;
    long long want = -1;
    char where[1024] = "";
    if (!fgets(line, sizeof(line), net) || sscanf(line, "HTTP/%*s %d", &code) != 1) { printf("fetch: no HTTP answer\n"); fclose(net); return -1; }
    printf("%s", line);
    while (fgets(line, sizeof(line), net) && strcmp(line, "\r\n") && strcmp(line, "\n")) {
        if (!strncasecmp(line, "Content-Length:", 15)) want = atoll(line + 15);
        if (!strncasecmp(line, "Location:", 9)) sscanf(line + 9, " %1023s", where);
    }
    if (code >= 301 && code <= 308 && *where) {
        fclose(net);
        if (where[0] == '/') { char next[1500]; snprintf(next, sizeof(next), "http://%s:%s%s", host, port, where); snprintf(url, url_size, "%s", next); }
        else snprintf(url, url_size, "%s", where);
        printf("fetch: moved to %s\n", url);
        return 1;
    }
    if (code != 200) { fclose(net); return -1; }

    /* the name: what follows the last '/', without a query */
    char base[48] = "", name[64];
    const char* last = strrchr(path, '/');
    if (last) snprintf(base, sizeof(base), "%.*s", (int)strcspn(last + 1, "?#"), last + 1);
    if (!*base || !strcmp(base, ".") || !strcmp(base, "..")) strcpy(base, "index.html");
    struct stat st;
    snprintf(name, sizeof(name), "%s", base);
    for (int i = 2; !stat(name, &st) && i < 100; i++) snprintf(name, sizeof(name), "%d-%s", i, base);
    if (!stat(name, &st)) { printf("fetch: too many files called %s\n", base); fclose(net); return -1; }
    FILE* out = fopen(name, "w");
    if (!out) { perror("fetch: cannot save"); fclose(net); return -1; }

    static char buf[65536];
    long long total = 0;
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    size_t got;
    int bad = 0;
    while (!bad && (got = fread(buf, 1, sizeof(buf), net)) > 0) {
        bad = fwrite(buf, 1, got, out) != got;
        total += (long long)got;
    }
    bad |= ferror(net) || (want >= 0 && total != want);
    bad |= fclose(out) != 0;
    fclose(net);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    long long ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000;
    if (bad) { printf("fetch: cut short after %lld bytes; %s removed\n", total, name); unlink(name); return -1; }
    printf("fetch: saved /ycfs/%s, %lld bytes, %lld ms, %lld KB/s\n", name, total, ms, total * 1000 / 1024 / (ms ? ms : 1));
    return 0;
}

int main(int argc, char** argv) {
    static char url[1500];
    snprintf(url, sizeof(url), "%s", argc > 1 ? argv[1] : "http://example.com/");
    if (!strstr(url, "://")) { char t[1500]; snprintf(t, sizeof(t), "http://%s", url); strcpy(url, t); }
    for (int i = 0; i < 5; i++) {
        int r = get(url, sizeof(url));
        if (r <= 0) return r ? 1 : 0;
    }
    printf("fetch: moved too many times\n");
    return 1;
}
