/* Clocks, sleeping and the time zone. The clock holds UTC to the second; the zone is the desktop's setting
 * (/ycfs/yos.conf: tz_offset_min). Time since boot moves in steps of 10 ms. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <sched.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "../musl/src/time/time_impl.h"
#include "../../../include/kernel/fsapi.h"
#include "sys.h"

#define TICK_NS 10000000LL

/* ---- zone ---- */
const char __utc[] = "UTC";
static char zone_name[] = "+00:00";
static long zone_seconds;
static int zone_read;
char* __tzname[2] = { zone_name, zone_name };
long __timezone;
int __daylight;
weak_alias(__tzname, tzname);
weak_alias(__timezone, timezone);
weak_alias(__daylight, daylight);

void tzset(void) {
    static const char key[] = "tz_offset_min=";
    char text[4096];
    int minutes = 0, e = errno;
    int fd = open("/ycfs/yos.conf", O_RDONLY);
    if (fd >= 0) {
        ssize_t n = read(fd, text, sizeof(text) - 1);
        close(fd);
        text[n > 0 ? n : 0] = 0;
        for (const char* p = text; p; p = strchr(p, '\n'), p = p ? p + 1 : 0)
            if (!strncmp(p, key, sizeof(key) - 1)) {
                p += sizeof(key) - 1;
                int sign = *p == '-' ? p++, -1 : 1, v = 0;
                while (*p >= '0' && *p <= '9' && v < 10000) v = v * 10 + (*p++ - '0');
                if (v <= 14 * 60) minutes = sign * v;
                break;
            }
    }
    errno = e;
    int a = minutes < 0 ? -minutes : minutes;
    zone_name[0] = minutes < 0 ? '-' : '+';
    zone_name[1] = '0' + a / 600; zone_name[2] = '0' + a / 60 % 10;
    zone_name[4] = '0' + a % 60 / 10; zone_name[5] = '0' + a % 10;
    zone_seconds = minutes * 60L;
    __timezone = -zone_seconds;
    zone_read = 1;
}
/* what musl's localtime and mktime ask; there is no summer time */
void __secs_to_zone(long long t, int local, int* isdst, long* off, long* oppoff, const char** name) {
    (void)t; (void)local;
    if (!zone_read) tzset();
    *isdst = 0;
    *off = zone_seconds;
    if (oppoff) *oppoff = zone_seconds;
    *name = zone_name;
}
const char* __tm_to_tzname(const struct tm* tm) {
    return tm->__tm_zone == __utc ? __utc : tm->__tm_zone == zone_name ? zone_name : "";
}

/* ---- clocks ---- */
static long long rtc_seconds(void) {
    unsigned long long p = __yos_rtc();
    if (!p) return -1;
    struct tm tm = { .tm_year = (int)(p >> 40) - 1900, .tm_mon = (int)(p >> 32 & 255) - 1, .tm_mday = (int)(p >> 24 & 255),
                     .tm_hour = (int)(p >> 16 & 255), .tm_min = (int)(p >> 8 & 255), .tm_sec = (int)(p & 255) };
    return __tm_to_secs(&tm);
}
int __clock_gettime(clockid_t id, struct timespec* ts) {
    long long ticks = (long long)__yos_clock(id == CLOCK_PROCESS_CPUTIME_ID || id == CLOCK_THREAD_CPUTIME_ID ? CLOCK_OP_CPU : CLOCK_OP_UPTIME);
    long long ns = ticks * TICK_NS;
    if (id == CLOCK_REALTIME || id == CLOCK_REALTIME_COARSE) {
        /* the clock's seconds, with the ticks between them; set again when the two part (the clock was changed) */
        static long long base;
        long long now = rtc_seconds();
        if (now < 0) { errno = EIO; return -1; }
        long long est = base + ns;
        if (!base || est / 1000000000 < now - 1 || est / 1000000000 > now + 1) { base = now * 1000000000 - ns; est = base + ns; }
        ns = est;
    } else if (id != CLOCK_MONOTONIC && id != CLOCK_MONOTONIC_RAW && id != CLOCK_MONOTONIC_COARSE && id != CLOCK_BOOTTIME
               && id != CLOCK_PROCESS_CPUTIME_ID && id != CLOCK_THREAD_CPUTIME_ID) {
        errno = EINVAL;
        return -1;
    }
    ts->tv_sec = ns / 1000000000;
    ts->tv_nsec = ns % 1000000000;
    return 0;
}
weak_alias(__clock_gettime, clock_gettime);
int clock_getres(clockid_t id, struct timespec* ts) {
    (void)id;
    if (ts) { ts->tv_sec = 0; ts->tv_nsec = TICK_NS; }
    return 0;
}
int gettimeofday(struct timeval* restrict tv, void* restrict tz) {
    (void)tz;
    struct timespec ts;
    if (__clock_gettime(CLOCK_REALTIME, &ts)) return -1;
    tv->tv_sec = ts.tv_sec;
    tv->tv_usec = ts.tv_nsec / 1000;
    return 0;
}
time_t time(time_t* t) {
    struct timespec ts;
    if (__clock_gettime(CLOCK_REALTIME, &ts)) return -1;
    if (t) *t = ts.tv_sec;
    return ts.tv_sec;
}
clock_t clock(void) { return (clock_t)__yos_clock(CLOCK_OP_CPU) * (CLOCKS_PER_SEC / 100); }

/* ---- sleeping: whole ticks, rounded up ---- */
int nanosleep(const struct timespec* req, struct timespec* rem) {
    if (req->tv_sec < 0 || req->tv_nsec < 0 || req->tv_nsec >= 1000000000) { errno = EINVAL; return -1; }
    __yos_sleep((unsigned long long)req->tv_sec * 100 + (unsigned long long)(req->tv_nsec + TICK_NS - 1) / TICK_NS);
    if (rem) rem->tv_sec = rem->tv_nsec = 0;
    return 0;
}
unsigned sleep(unsigned s) { __yos_sleep((unsigned long long)s * 100); return 0; }
int usleep(unsigned us) {
    __yos_sleep((us + 9999ULL) / 10000);
    return 0;
}

/* ---- what FFmpeg asks about the machine ---- */
unsigned long getauxval(unsigned long item) { (void)item; errno = ENOENT; return 0; }
int sched_getaffinity(pid_t pid, size_t size, cpu_set_t* set) {
    (void)pid;
    CPU_ZERO_S(size, set);
    CPU_SET_S(0, size, set);
    return 0;
}
