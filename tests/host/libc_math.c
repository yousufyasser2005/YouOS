/* Every maths function over many arguments, printed as bits. tests/host/libc_test.sh builds this twice, with the
 * host's maths library and with ours, and compares the two (tests/host/libc_math_cmp.py). */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void d(const char* f, int i, double v) { uint64_t b; memcpy(&b, &v, 8); printf("%s %d d %llx\n", f, i, (unsigned long long)b); }
static void s(const char* f, int i, float v)  { uint32_t b; memcpy(&b, &v, 4); printf("%s %d f %x\n", f, i, b); }
static void n(const char* f, int i, long long v) { printf("%s %d i %llx\n", f, i, (unsigned long long)v); }

/* special values first, then pseudo-random ones of every size */
static double arg(int i) {
    static const double fixed[] = { 0.0, -0.0, 1, -1, 0.5, -0.5, 1.5, 2.5, -2.5, 10, 100, 710, -746, 1e22, 1e300, 1e-300, 5e-324,
                                    3.14159265358979323846, 0.9999999999999999, 1.0000000000000002, INFINITY, -INFINITY, NAN };
    int nf = (int)(sizeof(fixed) / sizeof(fixed[0]));
    if (i < nf) return fixed[i];
    uint64_t x = (uint64_t)i * 0x9e3779b97f4a7c15ull;
    x ^= x >> 29; x *= 0xbf58476d1ce4e5b9ull; x ^= x >> 32;
    double m = (double)(x >> 11) * 0x1p-53 * 2 - 1;               /* -1 .. 1 */
    static const double scale[] = { 1, 1, 4, 50, 800, 1e6, 1e-6, 1e18 };
    return m * scale[x & 7];
}

#define ONE(F) d(#F, i, F(x)); s(#F "f", i, F##f(xf));
#define TWO(F) d(#F, i, F(x, y)); s(#F "f", i, F##f(xf, yf));

int main(void) {
    for (int i = 0; i < 4000; i++) {
        volatile double x = arg(i), y = arg((i * 7 + 3) % 4000);
        volatile float xf = (float)x, yf = (float)y;
        ONE(acos) ONE(asin) ONE(atan) ONE(atanh) ONE(acosh) ONE(asinh) ONE(cbrt) ONE(ceil) ONE(cos) ONE(cosh) ONE(erf) ONE(erfc) ONE(exp) ONE(exp2) ONE(exp10) ONE(expm1) ONE(fabs) ONE(floor) ONE(lgamma) ONE(log) ONE(log10) ONE(log1p) ONE(log2) ONE(logb) ONE(rint) ONE(round) ONE(sin) ONE(sinh) ONE(sqrt) ONE(tan) ONE(tanh) ONE(tgamma) ONE(trunc)
        TWO(atan2) TWO(copysign) TWO(fdim) TWO(fmax) TWO(fmin) TWO(fmod) TWO(hypot) TWO(nextafter) TWO(pow) TWO(remainder)
        double a, b; float af, bf; int e = 0, ef = 0;
        sincos(x, &a, &b); d("sincos.s", i, a); d("sincos.c", i, b);
        sincosf(xf, &af, &bf); s("sincosf.s", i, af); s("sincosf.c", i, bf);
        d("frexp", i, frexp(x, &e)); if (isfinite(x)) n("frexp.e", i, e);
        s("frexpf", i, frexpf(xf, &ef)); if (isfinite(xf)) n("frexpf.e", i, ef);
        d("modf", i, modf(x, &a)); d("modf.i", i, a);
        d("scalbn", i, scalbn(x, i % 41 - 20)); s("scalbnf", i, scalbnf(xf, i % 41 - 20));
        d("ldexp", i, ldexp(x, i % 41 - 20)); s("ldexpf", i, ldexpf(xf, i % 41 - 20));
        d("fma", i, fma(x, y, 0.1)); s("fmaf", i, fmaf(xf, yf, 0.1f));
        if (fabs(x) < 1e18) { n("lrint", i, lrint(x)); n("llrint", i, llrint(x)); n("lround", i, lround(x)); n("llround", i, llround(x));
                              n("lrintf", i, lrintf(xf)); n("llrintf", i, llrintf(xf)); n("lroundf", i, lroundf(xf)); }
        n("class", i, (isnan(x) != 0) | (isinf(x) != 0) << 1 | (isfinite(x) != 0) << 2 | (signbit(x) != 0) << 3);
    }
    return 0;
}
