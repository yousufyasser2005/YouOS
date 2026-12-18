/* tzone.h - time zones as a fixed offset from UTC (v42). Pure integer code: no libc, no system calls, so the desktop
 * and tests/host/tzone_test.c compile the very same functions.
 *
 * The hardware clock (and every file time stamp) is kept in UTC; the desktop adds the chosen offset when it SHOWS a time.
 * There is no daylight-saving rule table: in summer, pick the next offset up (that is all a rule table would do).
 * The offset is a number of minutes, tz_clamp keeps it in -720 .. +840 (UTC-12:00 .. UTC+14:00); the list below holds
 * the offsets real places use (all multiples of 15 minutes), so the picker steps through meaningful values only. */
#ifndef TZONE_H
#define TZONE_H

#include "../../include/kernel/fstime.h"

#define TZ_MIN_MIN (-720)
#define TZ_MAX_MIN 840
#define TZ_LABEL_MAX 12                 /* "UTC+05:45" plus the terminator, with room to spare */

typedef struct { int min; const char *where; } TzEntry;
static const TzEntry tz_table[] = {
    { -720, "Baker Island" },            { -660, "Pago Pago" },                 { -600, "Honolulu" },
    { -570, "Marquesas Islands" },       { -540, "Anchorage" },                 { -480, "Los Angeles, Vancouver" },
    { -420, "Denver, Phoenix" },         { -360, "Chicago, Mexico City" },      { -300, "New York, Toronto, Lima" },
    { -240, "Santiago, Caracas" },       { -210, "St. John's" },                { -180, "Sao Paulo, Buenos Aires" },
    { -120, "South Georgia" },           {  -60, "Azores" },                    {    0, "London, Lisbon, Reykjavik" },
    {   60, "Paris, Berlin, Lagos" },    {  120, "Cairo, Athens, Johannesburg" }, {  180, "Riyadh, Moscow, Istanbul" },
    {  210, "Tehran" },                  {  240, "Dubai, Baku" },               {  270, "Kabul" },
    {  300, "Karachi, Tashkent" },       {  330, "Mumbai, Colombo" },           {  345, "Kathmandu" },
    {  360, "Dhaka, Almaty" },           {  390, "Yangon" },                    {  420, "Bangkok, Jakarta" },
    {  480, "Beijing, Singapore, Perth" }, {  525, "Eucla" },                   {  540, "Tokyo, Seoul" },
    {  570, "Adelaide, Darwin" },        {  600, "Sydney, Brisbane" },          {  630, "Lord Howe Island" },
    {  660, "Noumea, Solomon Islands" }, {  720, "Auckland, Fiji" },            {  765, "Chatham Islands" },
    {  780, "Tonga, Samoa" },            {  840, "Kiritimati" },
};
#define TZ_COUNT ((int)(sizeof tz_table / sizeof tz_table[0]))

static inline int tz_clamp(int m) { return m < TZ_MIN_MIN ? TZ_MIN_MIN : m > TZ_MAX_MIN ? TZ_MAX_MIN : m; }
static inline int tz_valid(int m) { return m >= TZ_MIN_MIN && m <= TZ_MAX_MIN; }

/* Index of exactly this offset in tz_table, or -1. */
static inline int tz_index_of(int m) { for (int i = 0; i < TZ_COUNT; i++) if (tz_table[i].min == m) return i; return -1; }

/* The next listed offset above (dir > 0) or below (dir < 0) m; m itself when there is none (the ends of the list).
 * m need not be in the list (a hand-edited file): the step then goes to the nearest listed offset on that side. */
static inline int tz_step(int m, int dir) {
    if (dir > 0) { for (int i = 0; i < TZ_COUNT; i++) if (tz_table[i].min > m) return tz_table[i].min; return m; }
    if (dir < 0) { for (int i = TZ_COUNT - 1; i >= 0; i--) if (tz_table[i].min < m) return tz_table[i].min; return m; }
    return m;
}
/* Can the picker still go up / down from m? (For greying the buttons.) */
static inline int tz_can_step(int m, int dir) { return tz_step(m, dir) != m; }

/* "UTC", "UTC+02:00", "UTC-03:30": writes into out (TZ_LABEL_MAX bytes) and returns the length. */
static inline int tz_label(char *out, int m) {
    int n = 0; out[n++] = 'U'; out[n++] = 'T'; out[n++] = 'C';
    if (m != 0) {
        int a = m < 0 ? -m : m;
        out[n++] = m < 0 ? '-' : '+';
        out[n++] = (char)('0' + a / 600 % 10); out[n++] = (char)('0' + a / 60 % 10); out[n++] = ':';
        out[n++] = (char)('0' + a % 60 / 10); out[n++] = (char)('0' + a % 10);
    }
    out[n] = 0; return n;
}
/* Example places for a listed offset, "" for an offset that is not in the list. */
static inline const char *tz_where(int m) { int i = tz_index_of(m); return i < 0 ? "" : tz_table[i].where; }

/* A file time stamp (seconds since 1970, in UTC) as local seconds. 0 means "no time stamp" and stays 0; a result that
 * would fall before 1970 is returned as 1 (the earliest time), never as a wrapped huge number. */
static inline unsigned long long tz_shift(unsigned long long t, int off_min) {
    if (t == 0) return 0;
    long long v = (long long)t + (long long)off_min * 60LL;
    return v < 1 ? 1ULL : (unsigned long long)v;
}

/* A UTC date and time of day as local date and time of day. Input that is not a real date from 1970 on (a clock that
 * answered garbage) is passed through unchanged. All output pointers are required. */
static inline void tz_civil(int y, int mo, int d, int h, int mi, int s, int off_min,
                            int *oy, int *omo, int *od, int *oh, int *omi, int *os) {
    unsigned long long t = fst_from_civil(y, mo, d, h, mi, s);
    if (t == 0 || h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 59) { *oy = y; *omo = mo; *od = d; *oh = h; *omi = mi; *os = s; return; }
    fst_to_civil(tz_shift(t, off_min), oy, omo, od, oh, omi, os);
}

#endif
