/* Host test for user/src/media/jpeg_full.h. Usage: jpeg_test <tests/host/media/data> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64;
#include "user/src/media/jpeg_full.h"

static int fails = 0;
static void ck(int c, const char* m) { printf("  %s  %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }
static const char* dir;
static u8* load(const char* name, u32* len) {
    char path[512]; snprintf(path, sizeof path, "%s/%s.jpg", dir, name);
    FILE* f = fopen(path, "rb"); if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    u8* p = malloc(n); if (fread(p, 1, n, f) != (size_t)n) exit(1);
    fclose(f); *len = (u32)n; return p;
}
static jpeg_info_t run(const u8* d, u32 len, u32 mw, u32 mh, u8* out) {
    u32 cap = JPEGX_SCRATCH_FOR(mw, mh);
    u8* s = malloc(cap); u8* o = out ? out : malloc((size_t)mw * mh * 4);
    jpeg_info_t i = jpegx_decode_ex(d, len, o, s, cap, mw, mh);
    free(s); if (!out) free(o);
    return i;
}
static u32 find(const u8* d, u32 n, u8 marker) {
    for (u32 i = 0; i + 1 < n; i++) if (d[i] == 0xFF && d[i + 1] == marker) return i;
    printf("  FAIL  marker %02x missing\n", marker); exit(1);
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    dir = argv[1];
    static const struct { const char* name; u32 w, h; } k[7] = {
        {"j444",40,24},{"j422",57,33},{"j420",75,53},{"jgrey",31,45},{"jtiny",1,1},{"jflat",160,120},{"jrst",66,50} };
    static u8 want[256 * 256 * 4], got[256 * 256 * 4], scr[JPEG_SCRATCH_FOR(256, 256)];
    for (int c = 0; c < 7; c++) {
        char name[32], msg[96]; u32 bn, pn;
        snprintf(name, sizeof name, "%sb", k[c].name); u8* b = load(name, &bn);
        snprintf(name, sizeof name, "%sp", k[c].name); u8* p = load(name, &pn);
        jpeg_info_t r = jpeg_decode_ex(b, bn, want, scr, sizeof scr, 256, 256);
        u32 size = k[c].w * k[c].h * 4;
        int ok = r.error == 0 && r.width == k[c].w && r.height == k[c].h && p[find(p, pn, 0xC2) + 1] == 0xC2;
        memset(got, 0x5A, sizeof got);
        jpeg_info_t i = run(p, pn, k[c].w, k[c].h, got);
        ok = ok && i.error == 0 && i.width == k[c].w && i.height == k[c].h && !memcmp(got, want, size);
        memset(got, 0x5A, sizeof got);
        i = run(b, bn, 256, 256, got);
        ok = ok && i.error == 0 && !memcmp(got, want, size);
        snprintf(msg, sizeof msg, "%s: progressive matches baseline byte for byte", k[c].name);
        ck(ok, msg);
        free(b); free(p);
    }

    u32 n; u8* d = load("j420p", &n);
    ck(run(d, n, 74, 53, 0).error == JPEG_ERR_TOO_LARGE, "size limit is respected");
    {
        static u8 half[75 * 53 * 4];
        jpeg_info_t i = run(d, n / 2, 75, 53, half);
        ck(i.error == JPEG_ERR_TRUNCATED && i.width == 75 && half[75 * 53 * 4 - 1] == 255,
           "a cut-off progressive file still gives a picture");
    }
    {
        u8* t = malloc(n);
        u32 sof = find(d, n, 0xC2), sos = find(d, n, 0xDA);
        memcpy(t, d, n); t[sof + 12] = 200;
        ck(run(t, n, 75, 53, 0).error == JPEG_ERR_BAD_COMPONENTS, "bad quant table number is refused");
        memcpy(t, d, n); t[sos + 6] = 0xF0;
        ck(run(t, n, 75, 53, 0).error == JPEG_ERR_BAD_COMPONENTS, "bad Huffman table number is refused");
        memcpy(t, d, n);                   /* turn every Huffman table into a comment */
        for (u32 i = 0; i + 1 < n; i++) if (t[i] == 0xFF && t[i + 1] == 0xC4) t[i + 1] = 0xFE;
        ck(run(t, n, 75, 53, 0).error == JPEG_ERR_BAD_HUFFMAN, "a scan without its Huffman table is refused");
        free(t);
        u32 bn; u8* b = load("j420b", &bn);
        u32 bsof = find(b, bn, 0xC0), bsos = find(b, bn, 0xDA);
        u8* u = malloc(bn);
        memcpy(u, b, bn); u[bsof + 12] = 200;
        int e1 = run(u, bn, 75, 53, 0).error;
        memcpy(u, b, bn); u[bsos + 6] = 0xF0;
        int e2 = run(u, bn, 75, 53, 0).error;
        ck(e1 == JPEG_ERR_BAD_COMPONENTS && e2 == JPEG_ERR_BAD_COMPONENTS,
           "the same is caught before a baseline file reaches jpeg_decoder.h");
        static u8 big[75 * 53 * 4];
        memcpy(u, b, bn); u[bsof + 12] = 200;
        e1 = jpeg_decode_ex(u, bn, big, scr, sizeof scr, 75, 53).error;
        memcpy(u, b, bn); u[bsos + 6] = 0xF0;
        e2 = jpeg_decode_ex(u, bn, big, scr, sizeof scr, 75, 53).error;
        ck(e1 == JPEG_ERR_BAD_COMPONENTS && e2 == JPEG_ERR_BAD_COMPONENTS,
           "jpeg_decoder.h refuses bad table numbers itself");
        memcpy(u, b, bn);                  /* every DC table value becomes "read 200 bits" */
        for (u32 at = find(u, bn, 0xC4); at + 21 < bsos; ) {
            u32 seg = ((u32)u[at + 2] << 8) | u[at + 3];
            if (u[at + 1] != 0xC4) break;
            if (!(u[at + 4] >> 4)) for (u32 q = at + 21; q < at + 2 + seg; q++) u[q] = 200;
            at += 2 + seg;
        }
        ck(jpeg_decode_ex(u, bn, big, scr, sizeof scr, 75, 53).error == JPEG_ERR_BAD_HUFFMAN,
           "jpeg_decoder.h refuses an impossible bit count from a damaged table");
        free(u); free(b);
    }
    free(d);

    u32 seed = 1;
    const char* some[4] = { "j420p", "jrstp", "jflatp", "jgreyp" };
    for (int f = 0; f < 4; f++) {
        u32 m; u8* orig = load(some[f], &m);
        for (u32 cut = 0; cut < m; cut += cut < 300 ? 3 : 61) {
            u8* t = malloc(cut ? cut : 1); memcpy(t, orig, cut);
            run(t, cut, 160, 120, 0); free(t);
        }
        u8* t = malloc(m);
        for (int i = 0; i < 1000; i++) {
            memcpy(t, orig, m);
            for (int b = 0; b < 3; b++) {
                seed = seed * 1103515245u + 12345u;
                u32 at = 2 + (seed >> 4) % (m - 2);
                t[at] ^= (u8)(seed >> 24);
            }
            /* damaged baseline files would exercise jpeg_decoder.h, not this file */
            if (t[find(orig, m, 0xC2) + 1] == 0xC2) run(t, m, 160, 120, 0);
        }
        free(t); free(orig);
    }
    ck(1, "truncated and bit-flipped progressive files stay in bounds");
    printf(fails ? "jpeg_test: %d FAILED\n" : "jpeg_test: all passed\n", fails);
    return fails != 0;
}
