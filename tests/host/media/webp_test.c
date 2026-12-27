/* Host test for user/src/media/webp.h. Usage: webp_test <tests/host/media/data> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64;
#include "user/src/media/png_full.h"
#include "user/src/media/webp.h"

static int fails = 0;
static void ck(int c, const char* m) { printf("  %s  %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }
static const char* dir;
static u8* load(const char* name, u32* len) {
    char path[512]; snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE* f = fopen(path, "rb"); if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    u8* p = malloc(n); if (fread(p, 1, n, f) != (size_t)n) exit(1);
    fclose(f); *len = (u32)n; return p;
}
/* exact-size buffers, so the sanitizer sees any overrun */
static webp_info_t run(const u8* d, u32 len, u32 mw, u32 mh, u32 cap, u8* out) {
    u8* s = malloc(cap ? cap : 1); u8* o = out ? out : malloc((size_t)mw * mh * 4);
    webp_info_t i = webp_decode_ex(d, len, o, s, cap, mw, mh);
    free(s); if (!out) free(o);
    return i;
}

#define MW 320
#define MH 240

/* A tiny VP8L writer, to build streams libwebp would never produce. */
typedef struct { u8 b[512]; u32 n; } bw_t;
static void put(bw_t* w, u32 v, u32 bits) {
    for (u32 i = 0; i < bits; i++, w->n++) {          /* sets and clears: tests rewind */
        u8 m = (u8)(1 << (w->n & 7));
        if (v >> i & 1) w->b[20 + w->n / 8] |= m;
        else w->b[20 + w->n / 8] &= (u8)~m;
    }
}
static void start(bw_t* w) {                 /* 2x1 picture */
    memset(w, 0, sizeof *w);
    put(w, 1, 14); put(w, 0, 14); put(w, 0, 4);
}
static void one(bw_t* w, u32 s) { put(w, 1, 1); put(w, 0, 1); put(w, 1, 1); put(w, s, 8); }
/* begin a spelled-out code; len[] are the lengths for code-length symbols 17,18,0,1,2 */
static void spelled(bw_t* w, const int* len) {
    put(w, 0, 1); put(w, 1, 4);
    for (int i = 0; i < 5; i++) put(w, (u32)len[i], 3);
}
static const int zero_one[5] = { 0, 0, 1, 1, 0 };          /* each length is one bit */
static void lengths01(bw_t* w, u32 alphabet, u32 a, u32 b, u32 c) {
    spelled(w, zero_one); put(w, 0, 1);
    for (u32 s = 0; s < alphabet; s++) put(w, s == a || s == b || s == c, 1);
}
static int finish(bw_t* w, u8* out4) {
    u32 body = 1 + (w->n + 7) / 8, total = 20 + body - 1;
    u8* f = w->b;
    memmove(f + 21, f + 20, body - 1);
    memcpy(f, "RIFF\0\0\0\0WEBPVP8L", 16);
    f[16] = (u8)body; f[17] = (u8)(body >> 8); f[18] = f[19] = 0; f[20] = 0x2F;
    u8 px[16];
    webp_info_t i = run(f, total + 1, 2, 1, 1 << 16, px);
    if (out4) memcpy(out4, px, 4);
    return i.error;
}
static void head(bw_t* w) { start(w); put(w, 0, 3); }        /* no transform, cache or groups */
static void rest(bw_t* w, int from) {
    static const u32 v[5] = { 7, 8, 9, 255, 0 };
    for (int i = from; i < 5; i++) one(w, v[i]);
}

static void damaged(void) {
    bw_t w; u8 p[4];
    head(&w); rest(&w, 0);
    int e = finish(&w, p);
    ck(!e && p[0] == 8 && p[1] == 7 && p[2] == 9 && p[3] == 255, "hand-built stream decodes");

    head(&w); lengths01(&w, 280, 0, 1, 999); rest(&w, 1);
    ck(finish(&w, 0) == WEBP_OK, "hand-built spelled-out code decodes");
    head(&w); lengths01(&w, 280, 0, 1, 2); rest(&w, 1);
    ck(finish(&w, 0) == WEBP_ERR_CORRUPT, "over-full code is refused");

    static const int zero_two[5] = { 0, 0, 1, 0, 1 };      /* length 0 or length 2 */
    head(&w); spelled(&w, zero_two); put(&w, 0, 1);
    for (u32 s = 0; s < 280; s++) put(&w, s < 2, 1);
    rest(&w, 1);
    ck(finish(&w, 0) == WEBP_ERR_CORRUPT, "incomplete code is refused");

    head(&w); rest(&w, 0); w.n -= 11;                        /* redo the distance code */
    put(&w, 1, 1); put(&w, 1, 1); put(&w, 1, 1); put(&w, 0, 8); put(&w, 200, 8);
    ck(finish(&w, 0) == WEBP_ERR_CORRUPT, "symbol outside the alphabet is refused");

    head(&w); rest(&w, 0); w.n -= 11;
    put(&w, 1, 1); put(&w, 1, 1); put(&w, 1, 1); put(&w, 200, 8); put(&w, 0, 8);
    ck(finish(&w, 0) == WEBP_ERR_CORRUPT, "also when it is the first of two");

    head(&w); lengths01(&w, 280, 0, 257, 999);
    one(&w, 8); one(&w, 9); one(&w, 255); one(&w, 1);
    put(&w, 0, 1); put(&w, 1, 1);                            /* a pixel, then copy two */
    ck(finish(&w, 0) == WEBP_ERR_CORRUPT, "copy past the last pixel is refused");

    head(&w); rest(&w, 0); w.n -= 11;
    spelled(&w, zero_one); put(&w, 1, 1); put(&w, 2, 3); put(&w, 39, 6);     /* 41 of 40 */
    for (u32 s = 0; s < 40; s++) put(&w, s < 2, 1);
    ck(finish(&w, 0) == WEBP_ERR_CORRUPT, "too many code lengths is refused");

    static const int one_rep[5] = { 0, 1, 0, 1, 0 };       /* length 1, or a run of zeros */
    head(&w); rest(&w, 0); w.n -= 11;
    spelled(&w, one_rep); put(&w, 0, 1);
    put(&w, 0, 1); put(&w, 0, 1); put(&w, 1, 1); put(&w, 127, 7);
    ck(finish(&w, 0) == WEBP_ERR_CORRUPT, "run past the alphabet is refused");

    head(&w); lengths01(&w, 280, 0, 256, 999); rest(&w, 1); put(&w, 1, 1);
    ck(finish(&w, 0) == WEBP_ERR_CORRUPT, "copy from before the picture is refused");

    start(&w); put(&w, 1, 1); put(&w, 3, 2); put(&w, 16, 8);          /* 17 colours */
    put(&w, 0, 1); rest(&w, 0);                                       /* the palette */
    put(&w, 0, 3); one(&w, 200); rest(&w, 1);                         /* index 200 */
    memset(p, 1, 4);
    e = finish(&w, p);
    ck(!e && !p[0] && !p[1] && !p[2] && !p[3], "palette index outside the palette is transparent");
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    dir = argv[1];
    static const char* names[10] = { "wmix52", "wmix42", "wmix204", "wpal2", "wpal4", "wpal16",
                                     "wpal200", "wone", "wgroups", "wicc" };
    static u8 want[MW * MH * 4], got[MW * MH * 4], scr[PNGX_SCRATCH_FOR(MW, MH)];
    for (int k = 0; k < 10; k++) {
        char file[64], msg[96]; u32 n, pn;
        snprintf(file, sizeof file, "%s.webp", names[k]); u8* d = load(file, &n);
        snprintf(file, sizeof file, "%s_webp.png", names[k]); u8* p = load(file, &pn);
        png_info_t r = pngx_decode_ex(p, pn, want, scr, sizeof scr, MW, MH);
        webp_info_t i = run(d, n, MW, MH, WEBP_SCRATCH_FOR(MW, MH), got);
        int ok = !r.error && !i.error && i.width == r.width && i.height == r.height &&
                 !memcmp(got, want, (size_t)i.width * i.height * 4);
        snprintf(msg, sizeof msg, "%s matches libwebp pixel for pixel%s", names[k], i.error ? " (error)" : "");
        ck(ok, msg);
        free(d); free(p);
    }

    u32 n; u8* d = load("wmix42.webp", &n);
    webp_info_t full = run(d, n, MW, MH, WEBP_SCRATCH_FOR(MW, MH), 0);
    ck(run(d, n, full.width - 1, full.height, WEBP_SCRATCH_FOR(MW, MH), 0).error == WEBP_ERR_TOO_LARGE,
       "size limit is respected");
    ck(run(d, n, MW, MH, 2000, 0).error == WEBP_ERR_NOMEM, "scratch limit is respected");
    ck(run(d, n - 9, MW, MH, WEBP_SCRATCH_FOR(MW, MH), 0).error == WEBP_ERR_TRUNCATED, "a cut-off file is reported");
    ck(run((const u8*)"RIFF....WAVEfmt ", 16, 9, 9, 100, 0).error == WEBP_ERR_SIG, "another RIFF file is refused");
    free(d);
    d = load("wlossy.webp", &n);
    ck(run(d, n, MW, MH, 100000, 0).error == WEBP_ERR_LOSSY, "lossy WebP is reported");
    free(d);
    d = load("wanim.webp", &n);
    ck(run(d, n, MW, MH, 100000, 0).error == WEBP_ERR_ANIMATED, "animated WebP is reported");
    free(d);

    damaged();

    u32 seed = 1;
    for (int k = 0; k < 10; k++) {
        char file[64]; snprintf(file, sizeof file, "%s.webp", names[k]);
        u8* orig = load(file, &n);
        u32 cap = WEBP_SCRATCH_FOR(MW, MH);
        u8* s = malloc(cap); u8* o = malloc(MW * MH * 4);
        for (u32 cut = 0; cut < n; cut += cut < 80 ? 1 : 97) {
            u8* t = malloc(cut ? cut : 1); memcpy(t, orig, cut);
            webp_decode_ex(t, cut, o, s, cap, MW, MH); free(t);
        }
        u8* t = malloc(n);
        for (int i = 0; i < 700; i++) {
            memcpy(t, orig, n);
            for (int b = 0; b < 3; b++) {
                seed = seed * 1103515245u + 12345u;
                u32 at = (seed >> 4) % n;
                if (i & 1) at = 20 + (seed >> 4) % 60;       /* aim at transforms and codes */
                if (at < n) t[at] ^= (u8)(seed >> 24);
            }
            webp_decode_ex(t, n, o, s, cap, MW, MH);
        }
        free(t); free(orig); free(s); free(o);
    }
    ck(1, "truncated and bit-flipped files stay in bounds");
    printf(fails ? "webp_test: %d FAILED\n" : "webp_test: all passed\n", fails);
    return fails != 0;
}
