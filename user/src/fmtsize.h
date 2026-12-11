/* fmtsize.h -- how the file manager writes a size and a date. Pure functions: no drawing, no system calls, no
 * libc (userspace has none), so the desktop and tests/host/fmtsize_test.c compile the very same code.
 *
 * Two unit systems, one switch (fmz_set_binary):
 *   DECIMAL (the default, like the Linux and macOS file managers):  1 KB = 1000 B, labels B / KB / MB / GB / TB,
 *           so 20,000,000 bytes is "20.0 MB".
 *   BINARY: 1 KiB = 1024 B, labels B / KiB / MiB / GiB / TiB, so the same file is "19.0 MiB".
 * One decimal, cut (never rounded up) so that a value never reads as the next unit: 999,999 bytes is "999.9 KB",
 * not "1000.0 KB". Sizes are 64-bit. The old formatter only knew B and KB and printed the KB count with at most three
 * digits, so a 20 MB file showed as a few garbage kilobytes -- that is the bug this replaced. */
#ifndef FMTSIZE_H
#define FMTSIZE_H

#include "../../include/kernel/fstime.h"

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif

static int fmz_binary = 0;                                  /* 0 = decimal units (KB = 1000), 1 = binary (KiB = 1024) */
static inline void fmz_set_binary(int on) { fmz_binary = on ? 1 : 0; }
static inline int  fmz_is_binary(void)    { return fmz_binary; }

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

/* "0 B", "999 B", "1.5 KB", "20.0 MB", "1.2 GB", "3.4 TB" (binary mode: "1.5 KiB", "19.0 MiB" ...). `out` needs 16 bytes. */
static inline void fmz_size(unsigned long long sz, char* out) {
    static const char* const dec[5] = { "B", "KB", "MB", "GB", "TB" };
    static const char* const bin[5] = { "B", "KiB", "MiB", "GiB", "TiB" };
    const char* const* unit = fmz_binary ? bin : dec;
    unsigned long long base = fmz_binary ? 1024ULL : 1000ULL;
    int u = 0, pos = 0;
    if (sz < base) {
        pos = fmz_put_u64(out, 0, sz); out[pos++] = ' '; pos = fmz_put_str(out, pos, "B"); out[pos] = 0; return;
    }
    /* unit u is the largest with sz >= base^u; the decimal is floor(10 * (sz mod base^u) / base^u), exact (the
     * remainder is below 2^40 and times 10 fits easily in 64 bits) */
    unsigned long long p = base; u = 1;
    while (u < 4 && sz / p >= base) { p *= base; u++; }
    unsigned long long whole = sz / p;
    unsigned long long rem = sz % p;
    unsigned long long tenth = (rem * 10ULL) / p;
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
