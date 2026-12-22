/* Host test for rtc_write() in the real kernel/drivers/rtc.c (fake CMOS behind the port functions) and for the
 * clock editor in user/src/clockset.h. It cannot prove that real hardware accepts the writes. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
static unsigned char cmos[128], idx; static int writes, unsafe;
static inline void outb(unsigned short port, unsigned char v) {
    if (port == 0x70) { idx = v & 127; return; }
    if (idx != 0x0B) { writes++; if (!(cmos[0x0B] & 0x80)) unsafe++; }
    cmos[idx] = v;
}
static inline unsigned char inb(unsigned short port) { (void)port; return cmos[idx]; }
static int locked;
static inline unsigned long irq_save(void) { locked++; return 0; }
static inline void irq_restore(unsigned long f) { (void)f; locked--; }
#define RTC_HOST_TEST
#include "kernel/drivers/rtc.c"
#include "user/src/tzone.h"
#include "user/src/clockset.h"
static int failures;
#define expect(c, m) do { if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); failures++; } } while (0)
static int same(const rtc_time_t* a, const rtc_time_t* b) { return a->year == b->year && a->month == b->month && a->day == b->day && a->hour == b->hour && a->minute == b->minute && a->second == b->second; }
int main(void) {
    static const rtc_time_t T[] = { {2026,12,22,0,0,0}, {2026,1,31,12,5,9}, {2028,2,29,23,59,59}, {2000,1,1,11,0,0}, {2099,12,31,13,30,45} };
    static const char* const fmt[4] = { "BCD 12-hour", "BCD 24-hour", "binary 12-hour", "binary 24-hour" };
    for (int m = 0; m < 4; m++) {
        int ok = 1; unsigned char regb = (unsigned char)((m & 1 ? 0x02 : 0) | (m & 2 ? 0x04 : 0) | 0x10);
        for (int i = 0; i < 5; i++) {
            memset(cmos, 0, sizeof cmos); cmos[0x0B] = regb; rtc_time_t r;
            if (rtc_write(&T[i]) != 0 || rtc_read(&r) != 0 || !same(&r, &T[i]) || cmos[0x0B] != regb) ok = 0;
        }
        char msg[80]; snprintf(msg, sizeof msg, "%s: what is written reads back, register B is restored", fmt[m]); expect(ok, msg);
    }
    memset(cmos, 0, sizeof cmos); cmos[0x0B] = 0x00; rtc_time_t t = { 2026, 12, 22, 0, 15, 0 }; rtc_write(&t);
    expect(cmos[0x04] == 0x12 && cmos[0x02] == 0x15 && cmos[0x32] == 0x20 && cmos[0x09] == 0x26, "BCD 12-hour raw bytes: 00:15 is 12 AM, century 20, year 26");
    expect(cmos[0x06] == 3, "the weekday register is set: 2026-12-22 is a Tuesday (3)");
    expect(writes && !unsafe && !locked, "every field is written with the clock held (SET), interrupts restored");
    static const rtc_time_t bad[] = { {1999,12,31,0,0,0}, {2100,1,1,0,0,0}, {2026,0,1,0,0,0}, {2026,13,1,0,0,0}, {2026,2,29,0,0,0}, {2026,4,31,0,0,0}, {2026,1,0,0,0,0}, {2026,1,1,24,0,0}, {2026,1,1,0,60,0}, {2026,1,1,0,0,60} };
    int w0 = writes, ref = 1; for (int i = 0; i < 10; i++) if (rtc_write(&bad[i]) != -1) ref = 0;
    expect(ref && writes == w0, "dates and times that do not exist are refused and nothing is written");

    ClockEdit c; ce_open(&c, 2026, 1, 31, 23, 59);
    ce_step(&c, CE_MONTH, 1); expect(c.v[CE_MONTH] == 2 && c.v[CE_DAY] == 28, "editor: Jan 31 to February gives the 28th");
    ce_step(&c, CE_DAY, 1); expect(c.v[CE_DAY] == 1 && c.v[CE_MONTH] == 2, "editor: the day wraps without moving the month");
    ce_step(&c, CE_DAY, -1); ce_step(&c, CE_MIN, 1); expect(c.v[CE_DAY] == 28 && c.v[CE_MIN] == 0 && c.v[CE_HOUR] == 23, "editor: minutes wrap without carry");
    ce_step(&c, CE_HOUR, 1); expect(c.v[CE_HOUR] == 0, "editor: hours wrap");
    ce_open(&c, 2028, 2, 29, 0, 0); ce_step(&c, CE_YEAR, 1); expect(c.v[CE_YEAR] == 2029 && c.v[CE_DAY] == 28, "editor: a leap day is pulled back in a common year");
    ce_open(&c, 2098, 1, 1, 0, 0); ce_step(&c, CE_YEAR, 1); expect(c.v[CE_YEAR] == 2001, "editor: the years wrap at 2098");
    ce_open(&c, 1970, 1, 1, 0, 0); expect(c.v[CE_YEAR] == 2001, "editor: an absurd clock opens inside the range");
    ce_open(&c, 2027, 1, 1, 1, 30);
    expect(ce_utc_packed(&c, 120) == ((2026ULL << 40) | (12ULL << 32) | (31ULL << 24) | (23ULL << 16) | (30ULL << 8)), "editor: 01:30 at UTC+2 is 23:30 UTC the day before");
    expect(ce_utc_packed(&c, -210) == ((2027ULL << 40) | (1ULL << 32) | (1ULL << 24) | (5ULL << 16)), "editor: 01:30 at UTC-3:30 is 05:00 UTC");
    return failures ? 1 : 0;
}
