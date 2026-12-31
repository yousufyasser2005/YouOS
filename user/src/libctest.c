/* libctest -- the C library. In a terminal window: "run libctest". It checks itself; the same file is also built
 * with the host's C library (tests/host), which proves the expected answers, and with ours on the host. */
#include <ctype.h>
#include <errno.h>
#include <fenv.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef LIBCTEST_HOST
#include "thread.h"
#endif

static int fails;
#define OK(c) do { if (!(c)) { printf("libctest: FAIL at line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static char out[600];
#define FMT(want, ...) do { snprintf(out, sizeof(out), __VA_ARGS__); if (strcmp(out, want)) { \
    printf("libctest: FAIL at line %d: got [%s] want [%s]\n", __LINE__, out, want); fails++; } } while (0)

static int by_value(const void* a, const void* b) { int x = *(const int*)a, y = *(const int*)b; return (x > y) - (x < y); }

static void text(void) {
    char b[64] = "hello";
    OK(strlen(b) == 5 && !strcmp(strcat(b, ", world"), "hello, world") && strchr(b, 'w') == b + 7 && strrchr(b, 'o') == b + 8);
    OK(strstr(b, "lo,") == b + 3 && !strstr(b, "xyz") && strspn(b, "hel") == 4 && strcspn(b, ",") == 5);
    OK(!strncmp(b, "help", 3) && strncmp(b, "help", 4) < 0 && memcmp("ab", "ac", 2) < 0);
    memmove(b + 2, b, 6); OK(!memcmp(b, "hehello,", 8));
    memset(b, 'x', 3); OK(!memcmp(b, "xxx", 3) && memchr(b, 'x', 8) == b && !memchr(b, 'q', 8));
    OK(toupper('a') == 'A' && tolower('Q') == 'q' && isdigit('7') && !isdigit('x') && isspace('\n') && isalpha('z'));
}

static void numbers(void) {
    char* end;
    OK(strtol("  -0x7f zz", &end, 0) == -127 && !strcmp(end, " zz"));
    OK(strtoll("9223372036854775807", 0, 10) == LLONG_MAX && strtoull("18446744073709551615", 0, 10) == ULLONG_MAX);
    errno = 0; OK(strtol("99999999999999999999", 0, 10) == LONG_MAX && errno == ERANGE);
    OK(strtoul("777", 0, 8) == 511 && atoi("42abc") == 42 && llabs(-5LL) == 5);
    OK(strtod("3.25e2x", &end) == 325.0 && *end == 'x' && strtod("-0.1", 0) == -0.1 && strtod("0x1.8p1", 0) == 3.0);
    OK(strtod("1.7976931348623157e308", 0) == 1.7976931348623157e308 && strtod("inf", 0) > 1e308);
    int v = 0; char w[16]; double d = 0;
    OK(sscanf("width=1920 name=abc 2.5", "width=%d name=%15s %lf", &v, w, &d) == 3 && v == 1920 && !strcmp(w, "abc") && d == 2.5);
}

static void formats(void) {
    FMT("-42|   -42|-42   |000042|+7", "%d|%6d|%-6d|%06d|%+d", -42, -42, -42, 42, 7);
    FMT("4294967295 ff 0XFF 777 A", "%u %x %#X %o %c", 4294967295u, 255, 255, 511, 'A');
    FMT("-9223372036854775808 18446744073709551615 123456789012", "%lld %llu %zu", LLONG_MIN, ULLONG_MAX, (size_t)123456789012ULL);
    FMT("hi|   hi|hi   |hel|(a)", "%s|%5s|%-5s|%.3s|(%.*s)", "hi", "hi", "hi", "hello", 1, "abc");
    FMT("3.141593 3.14 -0.500 1e+06 1.234560e-07", "%f %.2f %.3f %g %e", 3.14159265358979, 3.14159, -0.5, 1e6, 1.23456e-7);
    FMT("0.10000000000000000555 100 inf -inf nan", "%.20f %g %f %f %f", 0.1, 100.0, 1.0 / 0.0, -1.0 / 0.0, __builtin_nan(""));
    FMT("    12.50|12.50    |50%", "%9.2f|%-9.2f|%d%%", 12.5, 12.5, 50);
    char small[8];
    OK(snprintf(small, sizeof(small), "%s", "much too long") == 13 && !strcmp(small, "much to"));
    char* big = 0;
    OK(asprintf(&big, "%0500d", 7) == 500 && strlen(big) == 500 && big[499] == '7'); free(big);
}

static void memory(void) {
    int n[200], key;
    for (int i = 0; i < 200; i++) n[i] = (i * 73) % 200;
    qsort(n, 200, sizeof(int), by_value);
    int sorted = 1; for (int i = 0; i < 200; i++) sorted &= n[i] == i;
    key = 137; OK(sorted && *(int*)bsearch(&key, n, 200, sizeof(int), by_value) == 137);
    char* s = strdup("copy"); OK(s && !strcmp(s, "copy")); free(s);

    static const size_t aligns[] = { 8, 16, 32, 64, 256, 4096 };
    unsigned char* p[48];
    int good = 1;
    for (int i = 0; i < 48; i++) {
        void* v = 0;
        size_t a = aligns[i % 6], len = 1 + (size_t)(i * 997) % 5000;
        if (posix_memalign(&v, a, len) || ((uintptr_t)v & (a - 1))) { good = 0; v = 0; len = 0; }
        p[i] = v;
        if (v) memset(v, i, len);
    }
    OK(good);
    for (int i = 0; i < 48; i += 2) { size_t len = 1 + (size_t)(i * 997) % 5000; good &= p[i] && p[i][0] == i && p[i][len - 1] == i; free(p[i]); }
    for (int i = 1; i < 48; i += 2) {
        size_t len = 1 + (size_t)(i * 997) % 5000;
        unsigned char* q = realloc(p[i], len + 3000);
        good &= q && q[0] == i && q[len - 1] == i;
        free(q);
    }
    OK(good);
    void* v = 0;
    OK(posix_memalign(&v, 24, 8) == EINVAL);
    unsigned char* z = calloc(1000, 100); int zero = 1; for (int i = 0; i < 100000; i++) zero &= !z[i]; OK(z && zero); free(z);
}

/* within a few units of the last place; volatile, so that the compiler does not work the answer out itself */
static int near(double got, double want) { return fabs(got - want) <= fabs(want) * 1e-15; }
static int nearf(float got, float want) { return fabsf(got - want) <= fabsf(want) * 5e-7f; }

static void maths(void) {
    volatile double half = 0.5, one = 1, two = 2, three = 3, big = 1e22, neg = -2.5;
    volatile float fh = 0.5f, f2 = 2, f3 = 3;
    OK(near(sin(one), 0.8414709848078965) && near(cos(one), 0.5403023058681398) && near(tan(one), 1.5574077246549023));
    OK(near(sin(big), -0.8522008497671888));                    /* needs the long reduction by pi */
    OK(near(asin(half), 0.5235987755982989) && near(acos(half), 1.0471975511965979) && near(atan(one), 0.7853981633974483));
    OK(near(atan2(one, -one), 2.356194490192345) && near(sinh(one), 1.1752011936438014) && near(cosh(one), 1.5430806348152437) && near(tanh(half), 0.46211715726000974));
    OK(near(exp(one), 2.718281828459045) && exp2(three) == 8 && near(log(two), 0.6931471805599453) && near(log10(two), 0.3010299956639812) && log2(two * two * two) == 3);
    OK(near(pow(two, half), 1.4142135623730951) && pow(three, three) == 27 && near(cbrt(two), 1.2599210498948732) && hypot(three, two * two) == 5 && sqrt(two * two) == 2);
    OK(nearf(sinf(fh), 0.47942555f) && nearf(sinhf(fh), 0.5210953f) && nearf(tanf(fh), 0.54630250f) && nearf(atanf(fh), 0.4636476f) && nearf(atan2f(fh, f2), 0.24497867f));
    OK(nearf(powf(f2, fh), 1.4142135f) && nearf(cbrtf(f2), 1.2599211f) && nearf(log2f(f3), 1.5849625f) && nearf(ldexpf(f3, 4), 48));
    double s, c; float sf, cf; int e;
    sincos(one, &s, &c); sincosf(fh, &sf, &cf);
    OK(near(s, 0.8414709848078965) && near(c, 0.5403023058681398) && nearf(sf, 0.47942555f) && nearf(cf, 0.87758255f));
    OK(floor(neg) == -3 && ceil(neg) == -2 && trunc(neg) == -2 && round(neg) == -3 && rint(neg) == -2 && fabs(neg) == 2.5);
    OK(frexp(three * two * two, &e) == 0.75 && e == 4 && scalbn(three, 4) == 48 && fmod(three, two) == 1);
    OK(lrint(neg) == -2 && llrint(neg) == -2 && lround(neg) == -3 && lrintf(fh) == 0 && llrintf(f3) == 3);
    OK(isnan(sqrt(neg)) && isinf(exp(big)) && !isfinite(log(one - one)) && signbit(neg));
    long double third = one / (long double)three;
    OK(fabsl(sinl(third) - 0.32719469679615224417L) < 1e-18L);
    /* the rounding direction, for both of the processor's floating point units */
    OK(fegetround() == FE_TONEAREST && fesetround(FE_UPWARD) == 0);
    volatile double up = one / three; volatile long double upl = one / (long double)three; long r = lrint(half);
    OK(fesetround(FE_DOWNWARD) == 0);
    volatile double down = one / three; volatile long double downl = one / (long double)three;
    OK(fesetround(FE_TONEAREST) == 0 && up > down && upl > downl && r == 1);
    feclearexcept(FE_ALL_EXCEPT);
    volatile double q = one / (one - one);
    OK(fetestexcept(FE_DIVBYZERO) && isinf(q) && feclearexcept(FE_ALL_EXCEPT) == 0 && !fetestexcept(FE_DIVBYZERO));
}

/* several threads printing and allocating at once */
static long worker(void* arg) {
    char line[64], want[64];
    for (int i = 0; i < 300; i++) {
        snprintf(line, sizeof(line), "t%ld-%d %.3f", (long)arg, i, i / 8.0);
        char* a = strdup(line);
        snprintf(want, sizeof(want), "t%ld-%d %.3f", (long)arg, i, i / 8.0);
        if (!a || strcmp(a, want)) return 0;
        free(a);
    }
    for (int i = 0; i < 5; i++) printf("%s%ld", "libctest: thread ", (long)arg), putchar('\n');
    return 1;
}

int main(void) {
    printf("libctest: running\n");
    text(); numbers(); formats(); memory(); maths();
#ifndef LIBCTEST_HOST
    int t[3]; long r = 0;
    for (int i = 0; i < 3; i++) t[i] = thread_create(worker, (void*)(long)(i + 1));
    for (int i = 0; i < 3; i++) OK(t[i] > 0 && thread_join(t[i], &r) == 0 && r == 1);
    /* more than a terminal's queue holds at once: nothing may be lost */
    for (int i = 0; i < 200; i++) printf("libctest: line %03d of 200 ................................................\n", i + 1);
#else
    OK(worker((void*)1L) == 1);
#endif
    fprintf(stderr, "libctest: stderr\n");
    if (!fails) printf("libctest: OK\n");
#ifndef LIBCTEST_HOST
    /* and into the serial log */
    const char* verdict = fails ? "libctest: FAIL\n" : "libctest: OK\n";
    sys_dbglog(verdict, strlen(verdict));
#endif
    return fails != 0;
}
