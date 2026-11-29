/* fmtsize.h -- how the file manager writes a size and a date. Pure functions: no drawing, no system calls, no
 * libc (userspace has none), so the desktop and tests/host/fmtsize_test.c compile the very same code.
 *
 * Sizes use 1024-based units written KB / MB / GB / TB, one decimal, cut (never rounded up) so that a value never
 * reads as the next unit: 1048575 bytes is "1023.9 KB", not "1024.0 KB". Sizes are 64-bit: 20 MB is "20.0 MB".
 * The old formatter only knew B and KB and printed the KB count with at most three digits, so a 20 MB file
 * showed as a few garbage kilobytes -- that is the bug this replaces. */
#ifndef FMTSIZE_H
#define FMTSIZE_H

#include "../../include/kernel/fstime.h"

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif

/* Writes the decimal digits of v at out[pos...], returns the new position. */
static inline int fmz_put_u64(char* out, int pos, unsigned long long v) {
    char tmp[24]; int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v > 0) { tmp[n++] = (char)('0' + (int)(v % 10ULL)); v /= 10ULL; }
    while (n > 0) out[pos++] = tmp[--n];
    return pos;
}
static inline int fmz_put_str(char* out, int pos, const char* s) {
    while (*s) out[pos++] = *s++;
    return pos;
}
/* Writes v as exactly `width` digits with leading zeros. */
static inline int fmz_put_pad(char* out, int pos, unsigned long long v, int width) {
    for (int i = width - 1; i >= 0; i--) {
        out[pos + i] = (char)('0' + (int)(v % 10ULL)); v /= 10ULL;
    }
    return pos + width;
}

/* "0 B", "999 B", "1.5 KB", "20.0 MB", "1.2 GB", "3.4 TB". `out` needs 16 bytes. */
static inline void fmz_size(unsigned long long sz, char* out) {
    static const char* const unit[5] = { "B", "KB", "MB", "GB", "TB" };
    int u = 0, pos = 0;
    if (sz < 1024ULL) {
        pos = fmz_put_u64(out, 0, sz); out[pos++] = ' '; pos = fmz_put_str(out, pos, "B"); out[pos] = 0; return;
    }
    /* unit u is the largest with sz >= 1024^u; the decimal is floor(10 * (sz mod 1024^u) / 1024^u), exact (the
     * remainder is below 2^40 and times 10 fits easily in 64 bits) */
    while (u < 4 && (sz >> (10 * (u + 1))) > 0ULL) u++;
    unsigned long long whole = sz >> (10 * u);
    unsigned long long rem = sz & ((1ULL << (10 * u)) - 1ULL);
    unsigned long long tenth = (rem * 10ULL) >> (10 * u);
    pos = fmz_put_u64(out, 0, whole); out[pos++] = '.'; out[pos++] = (char)('0' + (int)tenth);
    out[pos++] = ' '; pos = fmz_put_str(out, pos, unit[u]); out[pos] = 0;
}

/* The size column: a folder has no size of its own, so it reads "dir" (as the old list did); a file always
 * shows its real size, including "0 B" for an empty file (the old code called every size-0 entry "dir"). */
static inline void fmz_entry_size(unsigned long long sz, int is_dir, char* out) {
    if (is_dir) { out[0] = 'd'; out[1] = 'i'; out[2] = 'r'; out[3] = 0; return; }
    fmz_size(sz, out);
}

/* The exact size for the details panel: "20,971,521 bytes" / "1 byte". `out` needs 40 bytes. */
static inline void fmz_size_exact(unsigned long long sz, char* out) {
    char dig[24]; int n = fmz_put_u64(dig, 0, sz), pos = 0;
    for (int i = 0; i < n; i++) {
        if (i > 0 && ((n - i) % 3) == 0) out[pos++] = ',';
        out[pos++] = dig[i];
    }
    out[pos++] = ' ';
    pos = fmz_put_str(out, pos, sz == 1ULL ? "byte" : "bytes"); out[pos] = 0;
}

/* "2026-11-22 14:05"; "-" when the time is unknown (0). `out` needs 20 bytes. */
static inline void fmz_date(unsigned long long t, char* out) {
    if (t == 0) { out[0] = '-'; out[1] = 0; return; }
    int y, mo, d, h, mi, s; fst_to_civil(t, &y, &mo, &d, &h, &mi, &s);
    int pos = fmz_put_pad(out, 0, (unsigned long long)y, 4); out[pos++] = '-';
    pos = fmz_put_pad(out, pos, (unsigned long long)mo, 2); out[pos++] = '-';
    pos = fmz_put_pad(out, pos, (unsigned long long)d, 2);  out[pos++] = ' ';
    pos = fmz_put_pad(out, pos, (unsigned long long)h, 2);  out[pos++] = ':';
    pos = fmz_put_pad(out, pos, (unsigned long long)mi, 2); out[pos] = 0;
}

/* The same with seconds, for the details panel: "2026-11-22 14:05:09". `out` needs 24 bytes. */
static inline void fmz_date_full(unsigned long long t, char* out) {
    if (t == 0) { out[0] = '-'; out[1] = 0; return; }
    int y, mo, d, h, mi, s; fst_to_civil(t, &y, &mo, &d, &h, &mi, &s);
    fmz_date(t, out);
    int pos = 16; out[pos++] = ':'; pos = fmz_put_pad(out, pos, (unsigned long long)s, 2); out[pos] = 0;
    (void)y; (void)mo; (void)d; (void)h; (void)mi;
}

/* Created time for display: files made before the field existed have none, so show their modified time. */
static inline unsigned long long fmz_created_or_modified(unsigned long long ctime, unsigned long long mtime) {
    return ctime ? ctime : mtime;
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#endif
