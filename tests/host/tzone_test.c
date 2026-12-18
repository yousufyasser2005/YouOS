/* Host test for user/src/tzone.h: the offset list, stepping, labels, clamping and the UTC -> local conversion
 * (with a property test and a dump that tools can compare with Python's datetime). */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "user/src/tzone.h"
static int fails = 0, checks = 0;
static void ck(int c, const char *m) { checks++; if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); fails++; } }
static void civ(int y, int mo, int d, int h, int mi, int s, int off, char *out) {
    int a, b, c, e, f, g; tz_civil(y, mo, d, h, mi, s, off, &a, &b, &c, &e, &f, &g);
    sprintf(out, "%04d-%02d-%02d %02d:%02d:%02d", a, b, c, e, f, g);
}
int main(int argc, char **argv) {
    char t[64];
    /* ---- the list ---- */
    ck(TZ_COUNT == 38 && tz_table[0].min == TZ_MIN_MIN && tz_table[TZ_COUNT - 1].min == TZ_MAX_MIN, "38 offsets, from UTC-12:00 to UTC+14:00");
    { int ok = 1; for (int i = 1; i < TZ_COUNT; i++) if (tz_table[i].min <= tz_table[i - 1].min) ok = 0; ck(ok, "the list is strictly increasing (sorted, no duplicates)"); }
    { int ok = 1; for (int i = 0; i < TZ_COUNT; i++) if (tz_table[i].min % 15 != 0 || !tz_valid(tz_table[i].min)) ok = 0; ck(ok, "every offset is a multiple of 15 minutes and inside the allowed range"); }
    { int ok = 1; for (int i = 0; i < TZ_COUNT; i++) { int n = (int)strlen(tz_table[i].where); if (n < 3 || n > 30) ok = 0; } ck(ok, "every example-places text is 3..30 characters (fits the narrowest card)"); }
    ck(tz_index_of(0) == 14 && tz_index_of(120) == 16 && tz_index_of(330) == 22 && tz_index_of(345) == 23 && tz_index_of(-210) == 10 && tz_index_of(-720) == 0 && tz_index_of(840) == TZ_COUNT - 1, "known offsets sit at their places (UTC, Cairo +2, India +5:30, Nepal +5:45, Newfoundland -3:30, both ends)");
    ck(tz_index_of(1) == -1 && tz_index_of(-1) == -1 && tz_index_of(900) == -1 && tz_index_of(15) == -1 && tz_index_of(-721) == -1, "offsets that are not listed are not found");
    ck(!strcmp(tz_where(120), "Cairo, Athens, Johannesburg") && !strcmp(tz_where(0), "London, Lisbon, Reykjavik") && !strcmp(tz_where(7), ""), "example places: Cairo for +2, London for UTC, nothing for an unlisted offset");

    /* ---- clamp / valid ---- */
    ck(tz_clamp(0) == 0 && tz_clamp(-720) == -720 && tz_clamp(840) == 840 && tz_clamp(-721) == -720 && tz_clamp(841) == 840 && tz_clamp(100000) == 840 && tz_clamp(-100000) == -720, "clamp keeps -720..840 and pins everything else to the nearest end");
    ck(tz_valid(-720) && tz_valid(840) && tz_valid(0) && !tz_valid(-721) && !tz_valid(841), "valid is exactly -720..840");

    /* ---- stepping ---- */
    ck(tz_step(0, 1) == 60 && tz_step(0, -1) == -60 && tz_step(120, 1) == 180 && tz_step(120, -1) == 60 && tz_step(300, 1) == 330 && tz_step(330, 1) == 345 && tz_step(345, 1) == 360 && tz_step(-240, -1) == -300 && tz_step(-240, 1) == -210, "+ / - go to the next listed offset (through the half-hour and quarter-hour zones)");
    ck(tz_step(840, 1) == 840 && tz_step(-720, -1) == -720 && tz_step(840, -1) == 780 && tz_step(-720, 1) == -660, "at the ends the picker stays; the other direction works");
    ck(tz_step(0, 0) == 0 && tz_step(120, 0) == 120, "direction 0 changes nothing");
    ck(tz_step(20, 1) == 60 && tz_step(20, -1) == 0 && tz_step(-20, 1) == 0 && tz_step(-20, -1) == -60 && tz_step(1000, -1) == 840 && tz_step(1000, 1) == 1000 && tz_step(-1000, 1) == -720 && tz_step(-1000, -1) == -1000, "an unlisted offset (hand-edited file) steps to the nearest listed one on that side");
    ck(!tz_can_step(840, 1) && tz_can_step(840, -1) && !tz_can_step(-720, -1) && tz_can_step(-720, 1) && tz_can_step(0, 1) && tz_can_step(0, -1), "can_step is false only at the ends (for greying the buttons)");
    { int m = -720, n = 0; while (tz_can_step(m, 1) && n < 100) { m = tz_step(m, 1); n++; } ck(m == 840 && n == TZ_COUNT - 1, "stepping up from the bottom visits every offset exactly once and ends at the top");
      n = 0; while (tz_can_step(m, -1) && n < 100) { m = tz_step(m, -1); n++; } ck(m == -720 && n == TZ_COUNT - 1, "and stepping down comes back the same way"); }

    /* ---- labels ---- */
    { struct { int m; const char *s; } c[] = { { 0, "UTC" }, { 120, "UTC+02:00" }, { -180, "UTC-03:00" }, { 330, "UTC+05:30" }, { 345, "UTC+05:45" }, { -210, "UTC-03:30" }, { 840, "UTC+14:00" }, { -720, "UTC-12:00" }, { 60, "UTC+01:00" }, { 525, "UTC+08:45" }, { -570, "UTC-09:30" }, { 15, "UTC+00:15" }, { -15, "UTC-00:15" } };
      int ok = 1; for (unsigned i = 0; i < sizeof c / sizeof *c; i++) { char b[TZ_LABEL_MAX + 4]; memset(b, 'Z', sizeof b); int n = tz_label(b, c[i].m); if (strcmp(b, c[i].s) || n != (int)strlen(c[i].s) || b[TZ_LABEL_MAX] != 'Z') ok = 0; }
      ck(ok, "labels: UTC, UTC+02:00, UTC-03:30, UTC+05:45, UTC-00:15 ... exact text and length, no write past the end"); }
    { int ok = 1; for (int m = TZ_MIN_MIN; m <= TZ_MAX_MIN; m++) { char b[TZ_LABEL_MAX]; if (tz_label(b, m) >= TZ_LABEL_MAX) ok = 0; } ck(ok, "every offset in range fits TZ_LABEL_MAX"); }

    /* ---- file time stamps ---- */
    ck(tz_shift(0, 120) == 0 && tz_shift(0, -720) == 0, "no time stamp (0) stays 'no time stamp' whatever the zone");
    ck(tz_shift(1000000, 120) == 1007200 && tz_shift(1000000, -120) == 992800 && tz_shift(1000000, 0) == 1000000 && tz_shift(1000000, 345) == 1000000 + 345 * 60, "a time stamp moves by offset x 60 seconds");
    ck(tz_shift(100, -720) == 1 && tz_shift(1, -1) == 1 && tz_shift(43200, -720) == 1 && tz_shift(43201, -720) == 1, "a time near 1970 never wraps below the start: it becomes the earliest time (1), never a huge number");
    ck(tz_shift(43260, -720) == 60, "...and just above the limit the real value is kept");

    /* ---- UTC civil -> local civil ---- */
    civ(2026, 12, 17, 10, 25, 10, 120, t); ck(!strcmp(t, "2026-12-17 12:25:10"), "UTC 10:25:10 in Cairo (+2) is 12:25:10");
    civ(2026, 12, 17, 10, 25, 10, 0, t); ck(!strcmp(t, "2026-12-17 10:25:10"), "offset 0 changes nothing");
    civ(2026, 12, 31, 23, 30, 0, 120, t); ck(!strcmp(t, "2027-01-01 01:30:00"), "forward over New Year: 2026-12-31 23:30 +2 -> 2027-01-01 01:30");
    civ(2027, 1, 1, 0, 30, 0, -120, t); ck(!strcmp(t, "2026-12-31 22:30:00"), "backward over New Year: 2027-01-01 00:30 -2 -> 2026-12-31 22:30");
    civ(2027, 2, 28, 23, 0, 0, 120, t); ck(!strcmp(t, "2027-03-01 01:00:00"), "forward over the end of February in a normal year (28 days)");
    civ(2028, 2, 28, 23, 0, 0, 120, t); ck(!strcmp(t, "2028-02-29 01:00:00"), "forward from the 28th in a leap year lands on the 29th");
    civ(2028, 2, 29, 23, 0, 0, 120, t); ck(!strcmp(t, "2028-03-01 01:00:00"), "forward from the leap day lands on March 1");
    civ(2028, 3, 1, 0, 30, 0, -60, t); ck(!strcmp(t, "2028-02-29 23:30:00"), "backward from March 1 in a leap year lands on the leap day");
    civ(2027, 3, 1, 0, 30, 0, -60, t); ck(!strcmp(t, "2027-02-28 23:30:00"), "backward from March 1 in a normal year lands on the 28th");
    civ(2100, 2, 28, 23, 30, 0, 60, t); ck(!strcmp(t, "2100-03-01 00:30:00"), "2100 is not a leap year (century rule)");
    civ(2000, 2, 28, 23, 30, 0, 60, t); ck(!strcmp(t, "2000-02-29 00:30:00"), "2000 is a leap year (400 rule)");
    civ(2026, 4, 30, 23, 59, 59, 1, t); ck(!strcmp(t, "2026-05-01 00:00:59"), "a one-minute offset carries the minutes and the month");
    civ(2026, 6, 15, 12, 0, 0, 345, t); ck(!strcmp(t, "2026-06-15 17:45:00"), "Nepal (+5:45)");
    civ(2026, 6, 15, 12, 0, 0, -210, t); ck(!strcmp(t, "2026-06-15 08:30:00"), "Newfoundland (-3:30)");
    civ(2026, 6, 15, 23, 0, 0, 840, t); ck(!strcmp(t, "2026-06-16 13:00:00"), "the top zone (+14:00)");
    civ(2026, 6, 15, 5, 0, 0, -720, t); ck(!strcmp(t, "2026-06-14 17:00:00"), "the bottom zone (-12:00) goes back a day");
    civ(2038, 1, 19, 3, 14, 7, 120, t); ck(!strcmp(t, "2038-01-19 05:14:07"), "past the 32-bit time limit (2038) it keeps working");
    { int a, b, c, d, e, f;
      tz_civil(1969, 12, 31, 23, 0, 0, 120, &a, &b, &c, &d, &e, &f); ck(a == 1969 && b == 12 && c == 31 && d == 23 && e == 0 && f == 0, "a date before 1970 (garbage clock) is passed through unchanged");
      tz_civil(2026, 13, 5, 1, 2, 3, 120, &a, &b, &c, &d, &e, &f); ck(a == 2026 && b == 13 && c == 5 && d == 1 && e == 2 && f == 3, "month 13 (garbage) is passed through unchanged");
      tz_civil(2026, 5, 5, 25, 2, 3, 120, &a, &b, &c, &d, &e, &f); ck(a == 2026 && b == 5 && c == 5 && d == 25 && e == 2 && f == 3, "hour 25 (garbage) is passed through unchanged");
      tz_civil(2026, 5, 5, 1, 61, 3, 120, &a, &b, &c, &d, &e, &f); ck(d == 1 && e == 61, "minute 61 (garbage) is passed through unchanged");
      tz_civil(2026, 5, 5, 1, 2, 60, 120, &a, &b, &c, &d, &e, &f); ck(f == 60 && d == 1, "second 60 (garbage) is passed through unchanged");
      tz_civil(2026, 5, 5, -1, 2, 3, 120, &a, &b, &c, &d, &e, &f); ck(d == -1, "a negative hour (garbage) is passed through unchanged"); }

    /* ---- property test: against plain seconds arithmetic, and the round trip ---- */
    { srand(42); int ok = 1, ok2 = 1, ok3 = 1;
      for (int i = 0; i < 40000; i++) {
        unsigned long long t0 = 86400ULL * 366 + ((unsigned long long)rand() * 7919ULL + (unsigned long long)rand()) % 4000000000ULL; int off = tz_table[rand() % TZ_COUNT].min;
        int y, mo, d, h, mi, s, y2, mo2, d2, h2, mi2, s2, y3, mo3, d3, h3, mi3, s3;
        fst_to_civil(t0, &y, &mo, &d, &h, &mi, &s); tz_civil(y, mo, d, h, mi, s, off, &y2, &mo2, &d2, &h2, &mi2, &s2);
        if (fst_from_civil(y2, mo2, d2, h2, mi2, s2) != (unsigned long long)((long long)t0 + off * 60LL)) ok = 0;
        tz_civil(y2, mo2, d2, h2, mi2, s2, -off, &y3, &mo3, &d3, &h3, &mi3, &s3);
        if (y3 != y || mo3 != mo || d3 != d || h3 != h || mi3 != mi || s3 != s) ok2 = 0;
        if (tz_shift(t0, off) != (unsigned long long)((long long)t0 + off * 60LL)) ok3 = 0;
      }
      ck(ok, "40000 random times x offsets: the local civil time is exactly UTC seconds + offset x 60");
      ck(ok2, "...and applying the opposite offset returns the original time (round trip)");
      ck(ok3, "...and tz_shift agrees with the same arithmetic"); }

    /* a dump other tools can compare with Python's datetime (when asked: tzone_test dump) */
    if (argc > 1 && !strcmp(argv[1], "dump")) { srand(7); for (int i = 0; i < 3000; i++) { unsigned long long t0 = 86400ULL * 400 + ((unsigned long long)rand() * 6007ULL + (unsigned long long)rand()) % 3000000000ULL; int off = tz_table[rand() % TZ_COUNT].min; int y, mo, d, h, mi, s, a, b, c, e, f, g;
        fst_to_civil(t0, &y, &mo, &d, &h, &mi, &s); tz_civil(y, mo, d, h, mi, s, off, &a, &b, &c, &e, &f, &g); printf("DUMP %llu %d %04d-%02d-%02d %02d:%02d:%02d\n", t0, off, a, b, c, e, f, g); } }
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
