/* Host test for user/src/fmtsize.h and include/kernel/fstime.h: how sizes and dates are written. */
#include <stdio.h>
#include <string.h>
#include "user/src/fmtsize.h"
static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
static char buf[64];
static int is(const char* got, const char* want) { return strcmp(got, want) == 0; }
#define SZ(v) (fmz_size((unsigned long long)(v), buf), buf)
#define KB(n) ((unsigned long long)(n) << 10)
#define MB(n) ((unsigned long long)(n) << 20)
#define GB(n) ((unsigned long long)(n) << 30)

int main(void) {
    setbuf(stdout, 0);
    expect(!fmz_is_binary(), "the default is decimal units (like the host's file manager)");
    printf("== sizes, decimal units (1 KB = 1000 bytes)\n");
    fmz_set_binary(0);
    expect(is(SZ(0), "0 B") && is(SZ(1), "1 B") && is(SZ(999), "999 B"), "0, 1 and 999 bytes");
    expect(is(SZ(1000), "1.0 KB"), "1000 bytes is 1.0 KB");
    expect(is(SZ(1024), "1.0 KB"), "1024 bytes is 1.0 KB (a thousand-based tenth: 1.024)");
    expect(is(SZ(1500), "1.5 KB") && is(SZ(100000), "100.0 KB"), "1500 bytes is 1.5 KB, 100,000 is 100.0 KB");
    expect(is(SZ(999999), "999.9 KB"), "999,999 bytes reads 999.9 KB (cut, never 1000.0 KB)");
    expect(is(SZ(1000000), "1.0 MB"), "1,000,000 is 1.0 MB");
    expect(is(SZ(20000000ULL), "20.0 MB"), "20,000,000 bytes reads 20.0 MB (your big.bin: matches what the host shows)");
    expect(is(SZ(20000001ULL), "20.0 MB"), "one byte more is still 20.0 MB");
    expect(is(SZ(400000000ULL), "400.0 MB"), "400,000,000 bytes (large.bin) reads 400.0 MB");
    expect(is(SZ(20971520ULL), "20.9 MB"), "20,971,520 (exactly 20 MiB) reads 20.9 MB in decimal");
    expect(is(SZ(999999999ULL), "999.9 MB"), "999,999,999 reads 999.9 MB");
    expect(is(SZ(1000000000ULL), "1.0 GB") && is(SZ(1500000000ULL), "1.5 GB"), "1 GB and 1.5 GB");
    expect(is(SZ(4294967295ULL), "4.2 GB") && is(SZ(4294967296ULL), "4.2 GB"), "the 32-bit limit and the byte after it read 4.2 GB: sizes above 32 bits work");
    expect(is(SZ(1000000000000ULL), "1.0 TB"), "1 TB");
    expect(is(SZ(~0ULL), "18446744.0 TB"), "the largest possible size does not overflow");
    expect(is(SZ(3099999ULL), "3.0 MB") && is(SZ(3100000ULL), "3.1 MB"), "the tenth boundary is exact: 3,099,999 is 3.0 MB, 3,100,000 is 3.1 MB");
    {   unsigned long long seed = 88172645463325252ULL; int bad = 0, n = 0;
        for (int i = 0; i < 200000; i++) {
            seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17;
            int bits = (int)(seed % 64ULL) + 1; unsigned long long v = (seed >> 3) & (bits >= 64 ? ~0ULL : ((1ULL << bits) - 1ULL));
            if (v < 1000ULL) continue;
            int u = 1; unsigned __int128 d = 1000;
            while (u < 4 && v >= d * 1000) { d *= 1000; u++; }
            unsigned long long whole = (unsigned long long)(v / d), tenth = (unsigned long long)(((unsigned __int128)v * 10 / d) % 10);
            char want[32]; static const char* un[] = { "B", "KB", "MB", "GB", "TB" };
            snprintf(want, sizeof want, "%llu.%llu %s", whole, tenth, un[u]);
            fmz_size(v, buf); n++; if (strcmp(buf, want)) { if (bad++ < 3) printf("    got %s want %s for %llu\n", buf, want, v); }
        }
        expect(bad == 0 && n > 100000, "200000 random sizes all match an independent 128-bit calculation (decimal)");
    }
    printf("== sizes, binary units (1 KiB = 1024 bytes)\n");
    fmz_set_binary(1);
    expect(fmz_is_binary(), "the switch to binary works");
    expect(is(SZ(0), "0 B") && is(SZ(1023), "1023 B"), "0 and 1023 bytes");
    expect(is(SZ(1024), "1.0 KiB") && is(SZ(1536), "1.5 KiB") && is(SZ(KB(100)), "100.0 KiB"), "1024 is 1.0 KiB, 1536 is 1.5 KiB, 100 KiB");
    expect(is(SZ(MB(1) - 1), "1023.9 KiB"), "one byte under 1 MiB is 1023.9 KiB (cut, never 1024.0 KiB)");
    expect(is(SZ(MB(1)), "1.0 MiB") && is(SZ(MB(20)), "20.0 MiB") && is(SZ(MB(400)), "400.0 MiB"), "1, 20 and 400 MiB");
    expect(is(SZ(20000000ULL), "19.0 MiB"), "the same 20,000,000 byte file reads 19.0 MiB in binary");
    expect(is(SZ(400000000ULL), "381.4 MiB"), "and 400,000,000 bytes reads 381.4 MiB");
    expect(is(SZ(MB(1023) + KB(1023)), "1023.9 MiB") && is(SZ(GB(1)), "1.0 GiB") && is(SZ(GB(1) + MB(512)), "1.5 GiB"), "just under 1 GiB, 1 GiB, 1.5 GiB");
    expect(is(SZ(4294967295ULL), "3.9 GiB") && is(SZ(4294967296ULL), "4.0 GiB"), "4294967295 bytes is 3.9 GiB, 4 GiB is 4.0 GiB");
    expect(is(SZ(1ULL << 40), "1.0 TiB") && is(SZ(~0ULL), "16777215.9 TiB"), "1 TiB and the largest size");
    expect(is(SZ(MB(3) + 104857ULL), "3.0 MiB") && is(SZ(MB(3) + 104858ULL), "3.1 MiB"), "the tenth boundary is exact (0.1 MiB = 104857.6 bytes)");
    {   unsigned long long seed = 88172645463325252ULL; int bad = 0, n = 0;
        for (int i = 0; i < 200000; i++) {
            seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17;
            int bits = (int)(seed % 64ULL) + 1; unsigned long long v = (seed >> 3) & (bits >= 64 ? ~0ULL : ((1ULL << bits) - 1ULL));
            if (v < 1024ULL) continue;
            int u = 0; while (u < 4 && v >= ((unsigned __int128)1 << (10 * (u + 1)))) u++;
            unsigned __int128 d = (unsigned __int128)1 << (10 * u);
            unsigned long long whole = (unsigned long long)(v / d), tenth = (unsigned long long)(((unsigned __int128)v * 10 / d) % 10);
            char want[32]; static const char* un[] = { "B", "KiB", "MiB", "GiB", "TiB" };
            snprintf(want, sizeof want, "%llu.%llu %s", whole, tenth, un[u]);
            fmz_size(v, buf); n++; if (strcmp(buf, want)) { if (bad++ < 3) printf("    got %s want %s for %llu\n", buf, want, v); }
        }
        expect(bad == 0 && n > 100000, "200000 random sizes all match an independent 128-bit calculation (binary)");
    }
    fmz_set_binary(0);                                       /* the rest of the file runs in the default mode */
    expect(is(SZ(20000000ULL), "20.0 MB") && !fmz_is_binary(), "switching back to decimal works");

    printf("== size column (folder vs file)\n");
    fmz_entry_size(0, 1, buf); expect(is(buf, "dir"), "a folder reads dir");
    fmz_entry_size(123456, 1, buf); expect(is(buf, "dir"), "a folder reads dir whatever size it holds");
    fmz_entry_size(0, 0, buf); expect(is(buf, "0 B"), "an EMPTY FILE reads 0 B, not dir (the old code called every size-0 entry dir)");
    fmz_entry_size(20000000ULL, 0, buf); expect(is(buf, "20.0 MB"), "a file shows its size");

    printf("== exact size\n");
    fmz_size_exact(0, buf); expect(is(buf, "0 bytes"), "0 bytes");
    fmz_size_exact(1, buf); expect(is(buf, "1 byte"), "1 byte (singular)");
    fmz_size_exact(2, buf); expect(is(buf, "2 bytes"), "2 bytes");
    fmz_size_exact(999, buf); expect(is(buf, "999 bytes"), "999 has no separator");
    fmz_size_exact(1000, buf); expect(is(buf, "1,000 bytes"), "1,000 gets a separator");
    fmz_size_exact(20971521ULL, buf); expect(is(buf, "20,971,521 bytes"), "20,971,521 bytes");
    fmz_size_exact(100000, buf); expect(is(buf, "100,000 bytes"), "100,000 (separator not shifted)");
    fmz_size_exact(1234567890123ULL, buf); expect(is(buf, "1,234,567,890,123 bytes"), "a 13-digit size");
    fmz_size_exact(~0ULL, buf); expect(is(buf, "18,446,744,073,709,551,615 bytes"), "the largest size");

    printf("== calendar arithmetic (fstime.h)\n");
    expect(fst_from_civil(1970, 1, 1, 0, 0, 0) == 0, "1970-01-01 00:00:00 is 0");
    expect(fst_from_civil(2026, 11, 22, 14, 5, 9) == 1795356309ULL, "2026-11-22 14:05:09");
    expect(fst_from_civil(2000, 2, 29, 23, 59, 59) == 951868799ULL, "2000-02-29 (a leap day: divisible by 400)");
    expect(fst_from_civil(2100, 3, 1, 0, 0, 0) == 4107542400ULL, "2100-03-01 (2100 is not a leap year)");
    expect(fst_from_civil(2038, 1, 19, 3, 14, 7) == 2147483647ULL, "the 32-bit signed limit, 2038-01-19");
    expect(fst_from_civil(2106, 2, 7, 6, 28, 15) == 4294967295ULL, "the 32-bit unsigned limit, 2106-02-07");
    expect(fst_from_civil(1999, 12, 31, 23, 59, 59) == 946684799ULL, "the last second of 1999");
    expect(fst_from_civil(2400, 2, 29, 12, 0, 0) == 13574606400ULL, "far future leap day");
    expect(fst_from_civil(1969, 12, 31, 0, 0, 0) == 0, "before 1970 is refused (0 = no time stamp)");
    expect(fst_from_civil(2026, 13, 1, 0, 0, 0) == 0 && fst_from_civil(2026, 0, 1, 0, 0, 0) == 0, "month 0 and 13 are refused");
    expect(fst_from_civil(2026, 1, 0, 0, 0, 0) == 0 && fst_from_civil(2026, 1, 32, 0, 0, 0) == 0, "day 0 and 32 are refused");
    {   /* every day from 1970 to 2450, walked one day at a time with its own calendar counter */
        int y = 1970, mo = 1, d = 1, bad = 0, days = 0; unsigned long long t = 0;
        static const int ml[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
        while (y < 2450) {
            int yy, mm, dd, hh, mi, ss;
            fst_to_civil(t + 3661ULL, &yy, &mm, &dd, &hh, &mi, &ss);
            if (yy != y || mm != mo || dd != d || hh != 1 || mi != 1 || ss != 1) { if (bad++ < 3) printf("    to_civil wrong at %d-%d-%d\n", y, mo, d); }
            if (fst_from_civil(y, mo, d, 1, 1, 1) != t + 3661ULL) { if (bad++ < 3) printf("    from_civil wrong at %d-%d-%d\n", y, mo, d); }
            int leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
            int len = ml[mo - 1] + (mo == 2 && leap);
            if (++d > len) { d = 1; if (++mo > 12) { mo = 1; y++; } }
            t += 86400ULL; days++;
        }
        expect(bad == 0 && days > 175000, "all 175,000+ days from 1970 to 2450 convert both ways correctly");
    }
    {   int y, mo, d, h, mi, s; fst_to_civil(86399ULL, &y, &mo, &d, &h, &mi, &s);
        expect(y == 1970 && mo == 1 && d == 1 && h == 23 && mi == 59 && s == 59, "the last second of the first day"); }

    printf("== dates as text\n");
    fmz_date(0, buf); expect(is(buf, "-"), "no time stamp reads -");
    fmz_date(1795356309ULL, buf); expect(is(buf, "2026-11-22 14:05"), "2026-11-22 14:05");
    fmz_date(951868799ULL, buf); expect(is(buf, "2000-02-29 23:59"), "2000-02-29 23:59");
    fmz_date(fst_from_civil(2026, 1, 5, 7, 3, 0), buf); expect(is(buf, "2026-01-05 07:03"), "single digits are zero-padded");
    fmz_date(1ULL, buf); expect(is(buf, "1970-01-01 00:00"), "one second after the epoch");
    fmz_date_full(1795356309ULL, buf); expect(is(buf, "2026-11-22 14:05:09"), "with seconds");
    fmz_date_full(fst_from_civil(2026, 1, 5, 7, 3, 4), buf); expect(is(buf, "2026-01-05 07:03:04"), "seconds are zero-padded");
    fmz_date_full(0, buf); expect(is(buf, "-"), "no time stamp with seconds reads -");
    expect(fmz_created_or_modified(5, 9) == 5, "created time is shown when there is one");
    expect(fmz_created_or_modified(0, 9) == 9, "an old file without created time shows its modified time");
    expect(fmz_created_or_modified(0, 0) == 0, "no times at all stays unknown");

    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
