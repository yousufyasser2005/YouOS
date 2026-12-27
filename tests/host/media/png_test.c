/* Host test for user/src/media/png_full.h. Usage: png_test <fixture dir> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64;
#include "user/src/media/png_full.h"

static int fails = 0;
static void ck(int c, const char* m) { printf("  %s  %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }
static const char* dir;
static u8* load(const char* name, const char* ext, u32* len) {
    char path[512]; snprintf(path, sizeof path, "%s/%s%s", dir, name, ext);
    FILE* f = fopen(path, "rb"); if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    u8* p = malloc(n ? n : 1); if (fread(p, 1, n, f) != (size_t)n) exit(1);
    fclose(f); *len = (u32)n; return p;
}
/* decode into exact-size buffers, so the sanitizer sees any overrun */
static int run(const u8* d, u32 len, u32 mw, u32 mh, u32 cap, u8** out) {
    u8* o = malloc((size_t)mw * mh * 4); u8* s = malloc(cap ? cap : 1);
    png_info_t i = pngx_decode_ex(d, len, o, s, cap, mw, mh);
    free(s);
    if (out) *out = o; else free(o);
    return i.error;
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    dir = argv[1];
    char path[512]; snprintf(path, sizeof path, "%s/cases.txt", dir);
    FILE* f = fopen(path, "r"); if (!f) return 1;
    char name[64]; u32 w, h; int n = 0, bad = 0;
    while (fscanf(f, "%63s %u %u", name, &w, &h) == 3) {
        u32 len, wl; u8* d = load(name, ".png", &len); u8* want = load(name, ".rgba", &wl); u8* got;
        int e = run(d, len, w, h, PNGX_SCRATCH_FOR(w, h), &got);
        if (e || wl != w * h * 4 || memcmp(got, want, wl)) { printf("        %s: error %d\n", name, e); bad++; }
        free(d); free(want); free(got); n++;
    }
    fclose(f);
    char msg[96]; snprintf(msg, sizeof msg, "%d images: every colour type, depth, interlace and tRNS", n);
    ck(n > 50 && !bad, msg);

    u32 len; u8* d = load("t2_d8_i0", ".png", &len);
    u32 cap = PNGX_SCRATCH_FOR(37, 23);
    ck(run(d, len, 36, 23, cap, 0) == PNG_ERR_TOO_LARGE, "size limit is respected");
    ck(run(d, len, 37, 23, 100, 0) == PNG_ERR_TOO_LARGE, "scratch limit is respected");
    ck(run((const u8*)"not a png at all", 16, 9, 9, cap, 0) == PNG_ERR_SIG, "other data is refused");
    free(d);

    d = load("split", ".png", &len);        /* 9264 bytes of rows, then the joined data */
    ck(run(d, len, 64, 48, 9264 + 10, 0) == PNG_ERR_TOO_LARGE, "no room to join split image data is reported");
    free(d);
    d = load("badindex", ".png", &len);
    ck(run(d, len, 2, 1, cap, 0) == PNG_ERR_UNSUPPORTED_TYPE, "palette index outside the palette is refused");
    free(d);
    d = load("badfilter", ".png", &len);
    ck(run(d, len, 2, 1, cap, 0) == PNG_ERR_BAD_FILTER, "unknown row filter is refused");
    free(d);

    u32 seed = 1;
    const char* some[5] = { "t3_d4_i1_trns", "t0_d1_i0", "t6_d16_i1", "split", "small_5x2" };
    for (int k = 0; k < 5; k++) {
        u32 n2; u8* orig = load(some[k], ".png", &n2);
        for (u32 cut = 0; cut < n2; cut += cut < 80 ? 1 : 53) {
            u8* t = malloc(cut ? cut : 1); memcpy(t, orig, cut);
            run(t, cut, 64, 64, 40000, 0); free(t);
        }
        u8* t = malloc(n2);
        for (int i = 0; i < 1500; i++) {
            memcpy(t, orig, n2);
            for (int b = 0; b < 3; b++) {
                seed = seed * 1103515245u + 12345u;
                u32 at = (seed >> 4) % n2;
                if (i & 1) at = 8 + (seed >> 4) % 40;           /* aim at the header */
                t[at] ^= (u8)(seed >> 24);
            }
            run(t, n2, 64, 64, 40000, 0);
        }
        free(t); free(orig);
    }
    ck(1, "truncated and bit-flipped files stay in bounds");
    printf(fails ? "png_test: %d FAILED\n" : "png_test: all passed\n", fails);
    return fails != 0;
}
