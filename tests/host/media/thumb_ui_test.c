/* Grid thumbnails through the REAL desktop.c: the formats only the new decoders read. Files come from data/. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "include/kernel/fsent.h"
#include "include/kernel/fstime.h"
static unsigned char file[1 << 20]; static long flen, fpos; static const char* dir;
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)d; (void)e;
    if (n == 6) { char p[400]; snprintf(p, sizeof p, "%s/%s", dir, strrchr((const char*)a, '/') + 1); FILE* f = fopen(p, "rb"); if (!f) return (uint64_t)-1;
                  flen = (long)fread(file, 1, sizeof file, f); fclose(f); fpos = 0; return 50; }
    if (n == 8) { long k = flen - fpos; if (k > (long)c) k = (long)c; if (k > 999) k = 999; memcpy((void*)b, file + fpos, (size_t)k); fpos += k; return (uint64_t)k; }
    return 0;
}
#define main desktop_real_main
#include DESKTOP_SRC
#undef main
static int failures = 0;
#define expect(c, msg) do { if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
static ThEnt* thumb(const char* name, const char* real) {
    char path[224]; snprintf(path, sizeof path, "/ycfs/%s", name);
    char p[400]; snprintf(p, sizeof p, "%s/%s", dir, real ? real : name); FILE* f = fopen(p, "rb"); long size = 0; if (f) { fseek(f, 0, SEEK_END); size = ftell(f); fclose(f); }
    static unsigned long long t = 1; ThEnt* d = th_request(&g_th, path, (unsigned long long)size, t++, 0);
    mouse_btn = 0; fm_thumb_update(); return d;
}
int main(int argc, char** argv) {
    setbuf(stdout, 0); dir = argv[1]; FB_W = 1024; FB_H = 768; (void)argc;
    static const char* good[] = { "j420p.jpg", "j420b.jpg", "anim.gif", "interlaced.gif", "wmix42.webp", "wpal16.webp", "wgroups_webp.png" };
    for (int i = 0; i < 7; i++) { ThEnt* d = thumb(good[i], 0); char m[96]; snprintf(m, sizeof m, "%s gets a thumbnail (%dx%d)", good[i], d->w, d->h);
        expect(d->state == TH_READY && d->w > 0 && d->w <= TH_W && d->h > 0 && d->h <= TH_H, m); }
    ThEnt* a = thumb("j420p.jpg", 0); ThEnt* b = thumb("j420b.jpg", 0); long diff = 0; for (int y = 0; y < a->h; y++) for (int x = 0; x < a->w; x++) diff += labs((long)(a->pix[y * TH_W + x] & 255) - (long)(b->pix[y * TH_W + x] & 255));
    expect(a->w == b->w && a->h == b->h && diff / (a->w * a->h) < 8, "the progressive JPEG looks like its baseline twin");
    expect(thumb("wlossy.webp", 0)->state == TH_FAILED, "lossy WebP keeps the icon");
    expect(thumb("seek.mp3", 0)->state == TH_FAILED, "something that is not a picture too");
    expect(ch_has_thumb("A.GIF") && ch_has_thumb("b.webp") && !ch_name_ok(CH_F_IMAGE, "a.gif"), "the chooser still offers only what the wallpaper can load");
    return failures != 0;
}
