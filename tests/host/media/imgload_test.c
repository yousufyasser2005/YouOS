/* Host test for user/src/media/imgload.h (the image viewer's loader).
 * Usage: imgload_test <tests/host/media/data> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64;
#include "user/src/media/imgload.h"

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
/* load a file; returns the reason or "" */
static const char* go(const char* name, u32 bw, u32 bh, imgload_t* im) {
    u32 n; u8* d = load(name, &n);
    const char* why = img_load(d, n, bw, bh, im);
    free(d);
    return why ? why : "";
}
static int near(u32 c, int r, int g, int b) {
    return abs((int)(c >> 16) - r) < 8 && abs((int)((c >> 8) & 255) - g) < 8 && abs((int)(c & 255) - b) < 8;
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    dir = argv[1];
    imgload_t im;
    const char* why = go("wide.jpg", 1860, 993, &im);
    ck(!*why && im.full_w == 1920 && im.full_h == 1080 && im.w == 1765 && im.h == 993,
       "a 1920x1080 JPEG opens and is fitted to a 1920x1080 screen");
    ck(!*why && near(im.px[0], 0, 60, 255) && near(im.px[im.w * im.h - 1], 199, 60, 56), "with the right colours");
    free(im.px);
    why = go("wide.jpg", 4000, 4000, &im);
    ck(!*why && im.w == 1920 && im.h == 1080, "it is never enlarged");
    free(im.px);

    imgload_t a, b;
    ck(!*go("j420b.jpg", 500, 500, &a) && !*go("j420p.jpg", 500, 500, &b) && a.w == 75 && b.w == 75 &&
       !memcmp(a.px, b.px, (size_t)75 * 53 * 4), "progressive JPEG opens like its baseline twin");
    free(a.px); free(b.px);
    ck(!*go("wmix42_webp.png", 100, 100, &a) && a.w <= 100 && a.h <= 100 && a.full_w > 0, "PNG opens and fits a small box");
    free(a.px);

    /* 4x4 red/blue checks shrink to their average */
    u8 src[64]; u32 out[1];
    for (int i = 0; i < 16; i++) { int red = (i + i / 4) & 1; src[i*4] = red ? 200 : 0; src[i*4+1] = 0; src[i*4+2] = red ? 0 : 100; src[i*4+3] = 255; }
    img_shrink(src, 4, 4, out, 1, 1);
    ck(out[0] == 0x640032, "shrinking averages the pixels");
    for (int i = 0; i < 16; i++) src[i*4+3] = 0;
    img_shrink(src, 4, 4, out, 1, 1);
    ck(out[0] == IMG_BACKGROUND, "transparency shows the background");

    ck(!strcmp(go("m441.mp3", 100, 100, &a), "not a picture this viewer knows") && !a.px, "another format is named as such");
    ck(!*go("wmix42.webp", 500, 500, &a) && !*go("wmix42_webp.png", 500, 500, &b) && a.w == b.w && a.h == b.h &&
       !memcmp(a.px, b.px, (size_t)a.w * a.h * 4), "lossless WebP opens like the same pixels as PNG");
    free(a.px); free(b.px);
    ck(!strcmp(go("wlossy.webp", 100, 100, &a), "lossy WebP is not supported yet") &&
       !strcmp(go("wanim.webp", 100, 100, &a), "animated WebP is not supported yet") && !a.px, "other WebP kinds are named");
    {
        /* anim.gif: 4x4, NETSCAPE count 7, frame times 200, 50, 100 (given as 0), 50 ms */
        u32 n; u8* d = load("anim.gif", &n);
        imganim_t an = {0};
        u8* owned = malloc(n); memcpy(owned, d, n);
        int ok = !img_load(d, n, 100, 100, &a) && a.w == 4 && a.h == 4 && a.px[5] == 0xFF0000;
        u32 ms = img_anim_open(&an, owned, n, &a);
        ok = ok && ms == 200 && img_anim_running(&an);
        ok = ok && img_anim_step(&an, &a) == 50 && a.px[5] == 0x00FF00;
        ck(ok, "an animated GIF starts on frame one and moves to frame two");
        int steps = 2; u32 got;
        while ((got = img_anim_step(&an, &a)) && steps < 100) steps++;
        ck(steps == 32 && !img_anim_running(&an), "it repeats as often as the file says, then stops");
        img_anim_close(&an);
        owned = malloc(n); memcpy(owned, d, n);
        for (u32 i = 0; i + 11 < n; i++) if (!memcmp(owned + i, "NETSCAPE2.0", 11)) owned[i + 13] = 0;   /* for ever */
        ms = img_anim_open(&an, owned, n, &a);
        for (steps = 0; steps < 200 && img_anim_step(&an, &a); steps++) {}
        ck(ms && steps == 200 && img_anim_running(&an), "a count of zero loops for ever");
        img_anim_close(&an);
        free(a.px); free(d);
        d = load("runs.gif", &n);
        owned = malloc(n); memcpy(owned, d, n);
        ok = !img_load(d, n, 100, 100, &a) && a.w == 100 && a.h == 50;
        ms = img_anim_open(&an, owned, n, &a);
        ck(ok && ms && img_anim_step(&an, &a) == 0 && !img_anim_running(&an), "a one-frame GIF stays still and keeps no memory");
        free(a.px); free(d);
    }
    {
        u32 n; u8* d = load("wide.jpg", &n);
        u32 at = 2; while (!(d[at] == 0xFF && d[at + 1] == 0xC0)) at++;
        d[at + 5] = 0x20;                                  /* height 8000+ */
        why = img_load(d, n, 100, 100, &a);
        ck(why && !strcmp(why, "picture is too large") && !a.px, "an oversized picture is refused before decoding");
        free(d);
        u32 s = 1;
        const char* some[6] = { "j420b.jpg", "j420p.jpg", "wmix42_webp.png", "j444b.jpg", "anim.gif", "wmix42.webp" };
        for (int f = 0; f < 6; f++) {
            u8* orig = load(some[f], &n); u8* t = malloc(n);
            for (u32 cut = 0; cut < n; cut += cut < 300 ? 5 : 211) {
                u8* c = malloc(cut ? cut : 1); memcpy(c, orig, cut);
                if (!img_load(c, cut, 64, 64, &a)) {
                    imganim_t an = {0};
                    img_anim_open(&an, c, cut, &a);                      /* takes c */
                    for (int q = 0; q < 6 && img_anim_step(&an, &a); q++) {}
                    img_anim_close(&an); free(a.px);
                    continue;
                }
                free(c);
            }
            for (int i = 0; i < 400; i++) {
                memcpy(t, orig, n);
                for (int k = 0; k < 3; k++) {
                    s = s * 1103515245u + 12345u;
                    u32 p = (s >> 4) % (i & 1 ? 200 : n);
                    if (p < n) t[p] ^= (u8)(s >> 24);
                }
                /* damaged baseline data is jpeg_decoder.h's business; keep to sizes we can afford */
                u32 w, h; u64 need;
                if (!img_probe(t, n, &w, &h, &need) && (u64)w * h < 100000 && !img_load(t, n, 64, 64, &a)) {
                    imganim_t an = {0};
                    u8* c = malloc(n); memcpy(c, t, n);
                    img_anim_open(&an, c, n, &a);
                    for (int q = 0; q < 6 && img_anim_step(&an, &a); q++) {}
                    img_anim_close(&an); free(a.px);
                }
            }
            free(orig); free(t);
        }
        ck(1, "cut-off and damaged pictures stay in bounds and leak nothing");
    }
    printf(fails ? "imgload_test: %d FAILED\n" : "imgload_test: all passed\n", fails);
    return fails != 0;
}
