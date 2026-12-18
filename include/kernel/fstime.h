/* fstime.h -- file time stamps.
 *
 * YCFS stores times as seconds since 1970-01-01 00:00:00 (the same number tools/ycfs.py has always written to
 * `mtime`). The kernel's clock is the CMOS real-time clock, which has no time zone: its reading is stored as
 * if it were UTC. Since v42 the desktop adds the chosen time-zone offset (yos.conf: tz_offset_min, user/src/tzone.h)
 * when it SHOWS a time, to the clock and to file times alike, so a file saved at "14:05" on the desktop clock still
 * shows 14:05 in the File Manager, whatever the zone.
 * 0 means "no time stamp" (files made before this field existed, or a clock that could not be read).
 *
 * Pure integer arithmetic with no libc and no system calls, so the kernel, the desktop and the host tests
 * all use this one copy. (Civil-date algorithms after H. Hinnant, valid for every year >= 1970.) */
#ifndef FSTIME_H
#define FSTIME_H

#define FST_DAY 86400ULL

static inline unsigned long long fst_from_civil(int y, int mo, int d, int h, int mi, int s) {
    if (y < 1970 || mo < 1 || mo > 12 || d < 1 || d > 31) return 0;
    long long yy = (long long)y - (mo <= 2 ? 1 : 0);
    long long era = yy / 400;                                   /* yy >= 1969 here, so no negative-division case */
    long long yoe = yy - era * 400;
    long long mp  = (mo > 2) ? (long long)mo - 3 : (long long)mo + 9;
    long long doy = (153 * mp + 2) / 5 + (long long)d - 1;
    long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    long long days = era * 146097 + doe - 719468;
    if (days < 0) return 0;
    return (unsigned long long)days * FST_DAY + (unsigned long long)(h * 3600 + mi * 60 + s);
}

static inline void fst_to_civil(unsigned long long t, int* y, int* mo, int* d, int* h, int* mi, int* s) {
    unsigned long long days = t / FST_DAY, rem = t % FST_DAY;
    unsigned long long z = days + 719468ULL;
    unsigned long long era = z / 146097ULL;
    unsigned long long doe = z - era * 146097ULL;
    unsigned long long yoe = (doe - doe / 1460ULL + doe / 36524ULL - doe / 146096ULL) / 365ULL;
    unsigned long long doy = doe - (365ULL * yoe + yoe / 4ULL - yoe / 100ULL);
    unsigned long long mp  = (5ULL * doy + 2ULL) / 153ULL;
    unsigned long long dd  = doy - (153ULL * mp + 2ULL) / 5ULL + 1ULL;
    unsigned long long mm  = (mp < 10ULL) ? mp + 3ULL : mp - 9ULL;
    unsigned long long yr  = yoe + era * 400ULL + (mm <= 2ULL ? 1ULL : 0ULL);
    *y = (int)yr; *mo = (int)mm; *d = (int)dd;
    *h = (int)(rem / 3600ULL); *mi = (int)((rem % 3600ULL) / 60ULL); *s = (int)(rem % 60ULL);
}

#endif
