/* Host test for user/src/media/gif.h. Usage: gif_test <tests/host/media/data> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32;
#include "user/src/media/gif.h"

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
static gif_t g;

/* the palette of make_gif_fixtures.py */
static int colour_is(const u8* p, u32 i) {
    return p[0] == (u8)(i * 37) && p[1] == (u8)(i * 91 + 5) && p[2] == (u8)(i * 53 + 9) && p[3] == 255;
}
static u8 noise_at(u32 n) {
    static u32 s = 1, at = 0; static u8 v;
    if (n < at) { s = 1; at = 0; }
    while (at <= n) { s = s * 1103515245u + 12345u; v = (u8)(s >> 16); at++; }
    return v;
}
static u8 want(int kind, u32 x, u32 y) {
    if (kind == 0) return noise_at(y * 160 + x);
    if (kind == 1) return (u8)(x * 3 + y);
    return (u8)((y / 9) % 4);
}
static void still(const char* name, int kind, u32 w, u32 h) {
    u32 len; u8* d = load(name, &len); char msg[96];
    int ok = gif_open(&g, d, len, w, h) == GIF_OK && g.width == w && g.height == h;
    u8* c = malloc(w * h * 4);             /* exact size: the sanitizer guards it */
    ok = ok && gif_next_frame(&g, c, 0, 0) == GIF_OK;
    for (u32 y = 0; y < h && ok; y++) for (u32 x = 0; x < w && ok; x++)
        ok = colour_is(c + (y * w + x) * 4, want(kind, x, y));
    ok = ok && gif_next_frame(&g, c, 0, 0) == GIF_END && gif_next_frame(&g, c, 0, 0) == GIF_END;
    snprintf(msg, sizeof msg, "%s decodes pixel for pixel", name);
    ck(ok, msg); free(c); free(d);
}

/* canvas as 16 letters: R G B W, n = the local colour, . = transparent */
static int shows(const u8* c, const char* s) {
    for (int i = 0; i < 16; i++) {
        const u8* p = c + i * 4; char k = '?';
        if (!p[3]) k = '.';
        else if (p[0] == 255 && !p[1] && !p[2]) k = 'R';
        else if (!p[0] && p[1] == 255 && !p[2]) k = 'G';
        else if (!p[0] && !p[1] && p[2] == 255) k = 'B';
        else if (p[0] == 255 && p[1] == 255 && p[2] == 255) k = 'W';
        else if (p[0] == 9 && p[1] == 8 && p[2] == 7) k = 'n';
        if (k != s[i]) { printf("        pixel %d is %c, wanted %c\n", i, k, s[i]); return 0; }
    }
    return 1;
}

static void walk(const u8* d, u32 len) {
    static u8 c[512 * 512 * 4], s[512 * 512 * 4];
    if (gif_open(&g, d, len, 512, 512) != GIF_OK) return;
    for (int i = 0; i < 20 && gif_next_frame(&g, c, s, 0) == GIF_OK; i++) {}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    dir = argv[1];
    still("noise.gif", 0, 160, 120);
    still("interlaced.gif", 1, 61, 47);
    still("runs.gif", 2, 200, 100);

    u32 len; u8* d = load("anim.gif", &len);
    static u8 c[64], s[64]; u32 ms = 0;
    static const char* step[4] = {
        "RRRRRRRRRRRRRRRR",
        "RRRRRGRRRRGRRRRR",   /* index 3 was transparent */
        "BBRRR..RR..RRRRR",   /* previous area cleared */
        "RRRRR..RR..RRRRn",   /* blue undone, own palette, clipped */
    };
    static const u32 delays[4] = { 200, 50, 100, 50 };
    ck(gif_open(&g, d, len, 4, 4) == GIF_OK, "animation opens");
    for (int round = 0; round < 2; round++) {
        int ok = 1;
        for (int i = 0; i < 4; i++)
            ok = ok && gif_next_frame(&g, c, s, &ms) == GIF_OK && shows(c, step[i]) && ms == delays[i];
        ok = ok && gif_next_frame(&g, c, s, &ms) == GIF_END && g.loops == 7;
        ck(ok, round ? "same frames after rewind" : "frames, delays, disposal, transparency and loop count");
        gif_rewind(&g);
    }
    {
        int ok = 1;
        for (int i = 0; i < 4; i++) ok = ok && gif_next_frame(&g, c, 0, 0) == GIF_OK;
        ck(ok && shows(c, "BBRRR..RR..RRRRn"), "without a save buffer the frame stays");
    }
    {
        /* 2x1 canvas, 2 colours; the image data ends properly after one pixel */
        static const u8 shortimg[] = { 'G','I','F','8','9','a', 2,0, 1,0, 0x80,0,0, 255,0,0, 0,0,0,
            0x2C, 0,0,0,0, 2,0,1,0, 0, 2, 2, 0x44, 0x01, 0, 0x3B };
        u8 two[8];
        ck(gif_open(&g, shortimg, sizeof shortimg, 2, 1) == GIF_OK &&
           gif_next_frame(&g, two, 0, 0) == GIF_ERR_CORRUPT && two[3] == 255 && !two[7],
           "too few pixels is an error even when the file ends properly");
        u8 wide[sizeof shortimg];
        memcpy(wide, shortimg, sizeof shortimg); wide[24] = 3;          /* frame wider than the limit */
        ck(gif_open(&g, wide, sizeof wide, 2, 1) == GIF_OK &&
           gif_next_frame(&g, two, 0, 0) == GIF_ERR_TOO_LARGE, "oversized frame is refused");
    }
    ck(gif_open(&g, d, len, 3, 4) == GIF_ERR_TOO_LARGE, "size limit is respected");
    ck(gif_open(&g, (const u8*)"hello, not a gif", 16, 9, 9) == GIF_ERR_SIG, "other data is refused");
    free(d);

    d = load("noise.gif", &len);
    static u8 big[160 * 120 * 4];
    ck(gif_open(&g, d, len / 2, 160, 120) == GIF_OK && gif_next_frame(&g, big, 0, 0) == GIF_ERR_CORRUPT
       && big[3] == 255 && big[sizeof big - 1] == 0, "a cut-off file gives an error and the part decoded");
    free(d);

    {
        d = load("anim.gif", &len);
        for (u32 n = 0; n <= len; n++) {
            u8* t = malloc(n ? n : 1); memcpy(t, d, n); walk(t, n); free(t);
        }
        u32 seed = 1;
        const char* files[2] = { "anim.gif", "runs.gif" };
        for (int f = 0; f < 2; f++) {
            u32 n; u8* orig = load(files[f], &n); u8* t = malloc(n);
            for (int i = 0; i < 4000; i++) {
                memcpy(t, orig, n);
                for (int k = 0; k < 3; k++) {
                    seed = seed * 1103515245u + 12345u;
                    u32 at = (seed >> 4) % n;
                    if (at >= 6 && at < 10) at += 7;            /* keep the canvas small */
                    t[at] ^= (u8)(seed >> 24);
                }
                walk(t, n);
            }
            free(t); free(orig);
        }
        ck(1, "truncated and bit-flipped files stay in bounds");
        free(d);
    }
    printf(fails ? "gif_test: %d FAILED\n" : "gif_test: all passed\n", fails);
    return fails != 0;
}
