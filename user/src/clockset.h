/* clockset.h -- the "Set date and time" editor (Settings -> Date & time). The fields are LOCAL time; the hardware
 * clock keeps UTC, so ce_utc_packed() takes the time-zone offset off again. Include after tzone.h. Pure code.
 * Test: tests/host/clockset_test.c. */
#pragma once
enum { CE_YEAR = 0, CE_MONTH, CE_DAY, CE_HOUR, CE_MIN, CE_FIELDS };
#define CE_YEAR_MIN 2001          /* one year inside the kernel's 2000..2099, so a time zone never pushes UTC outside it */
#define CE_YEAR_MAX 2098
typedef struct { int open, failed; int v[CE_FIELDS]; } ClockEdit;

static int ce_month_days(int y, int m) {
    static const int d[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    return d[m - 1] + (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0));
}
static int ce_lo(int f) { return f == CE_YEAR ? CE_YEAR_MIN : (f == CE_MONTH || f == CE_DAY) ? 1 : 0; }
static int ce_hi(const ClockEdit* c, int f) {
    return f == CE_YEAR ? CE_YEAR_MAX : f == CE_MONTH ? 12 : f == CE_DAY ? ce_month_days(c->v[CE_YEAR], c->v[CE_MONTH]) : f == CE_HOUR ? 23 : 59;
}
static void ce_fix(ClockEdit* c) {             /* each field into its range; the day last, it depends on the others */
    for (int f = 0; f < CE_FIELDS; f++) {
        if (c->v[f] < ce_lo(f)) c->v[f] = ce_lo(f);
        if (c->v[f] > ce_hi(c, f)) c->v[f] = ce_hi(c, f);
    }
}
static void ce_open(ClockEdit* c, int y, int mo, int d, int h, int mi) {
    c->open = 1; c->failed = 0;
    c->v[CE_YEAR] = y; c->v[CE_MONTH] = mo < 1 ? 1 : mo > 12 ? 12 : mo; c->v[CE_DAY] = d; c->v[CE_HOUR] = h; c->v[CE_MIN] = mi;
    ce_fix(c);
}
/* One step up or down, wrapping around at the ends; no carry into the next field. */
static void ce_step(ClockEdit* c, int f, int dir) {
    int v = c->v[f] + dir;
    if (v > ce_hi(c, f)) v = ce_lo(f);
    if (v < ce_lo(f)) v = ce_hi(c, f);
    c->v[f] = v; c->failed = 0;
    ce_fix(c);
}
/* The edited local time (seconds 0) as UTC, packed like SYS_RTC: year<<40 | month<<32 | day<<24 | h<<16 | m<<8 | s. */
static unsigned long long ce_utc_packed(const ClockEdit* c, int off_min) {
    int y, mo, d, h, mi, s;
    tz_civil(c->v[CE_YEAR], c->v[CE_MONTH], c->v[CE_DAY], c->v[CE_HOUR], c->v[CE_MIN], 0, -off_min, &y, &mo, &d, &h, &mi, &s);
    return ((unsigned long long)y << 40) | ((unsigned long long)mo << 32) | ((unsigned long long)d << 24) |
           ((unsigned long long)h << 16) | ((unsigned long long)mi << 8) | (unsigned long long)s;
}
