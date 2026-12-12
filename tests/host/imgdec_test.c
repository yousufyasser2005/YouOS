/* Host test for the image decoders with caller-set limits (wallpapers):
 *   png_decode_ex / jpeg_decode_ex in user/src/{png,jpeg}_decoder.h
 * PNGs are built here with stored-deflate blocks and every filter type, so the test
 * needs no external tool. JPEGs are fixtures made once with Pillow from the smooth
 * function below (tests/host/data), decoded at the 1920x1080 cap and compared with it.
 * Usage: imgdec_test <data dir> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64;
#include "user/src/png_decoder.h"
#include "user/src/jpeg_decoder.h"

static int fails = 0, checks = 0;
static void ck(int c, const char *m) { checks++; if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); fails++; } }
#define CHECK(c, m) ck((c), (m))
static u8 *out, *scr;

/* Build a PNG with stored deflate blocks, every row using filter (y%5). */
static u32 build(u8*png,const u8*pix,u32 w,u32 h,int ch,int bad_filter){
    u32 n=0; static const u8 sig[8]={0x89,'P','N','G','\r','\n',0x1A,'\n'};
    memcpy(png,sig,8);n=8;
    u32 stride=w*ch; u32 flen=(stride+1)*h;
    u8*f=malloc(flen);
    for(u32 y=0;y<h;y++){
        int ft=bad_filter?7:(int)(y%5); u8*r=f+y*(stride+1); r[0]=ft;
        for(u32 x=0;x<stride;x++){
            u8 raw=pix[y*stride+x];
            u8 a=x>=(u32)ch?pix[y*stride+x-ch]:0, b=y?pix[(y-1)*stride+x]:0, c=(y&&x>=(u32)ch)?pix[(y-1)*stride+x-ch]:0;
            u8 pr=0; if(ft==1)pr=a; else if(ft==2)pr=b; else if(ft==3)pr=(u8)(((u32)a+b)/2);
            else if(ft==4){int p=(int)a+b-c,pa=abs(p-a),pb=abs(p-b),pc=abs(p-c);pr=(pa<=pb&&pa<=pc)?a:(pb<=pc?b:c);}
            r[1+x]=(u8)(raw-pr);
        }
    }
    /* zlib: header + stored blocks + (ignored) adler */
    u8*z=malloc(flen+flen/60000*5+64);u32 zn=0;z[zn++]=0x78;z[zn++]=0x01;
    for(u32 o=0;o<flen;){u32 c=flen-o>65535?65535:flen-o;z[zn++]=(o+c==flen);z[zn++]=c&255;z[zn++]=c>>8;z[zn++]=(~c)&255;z[zn++]=((~c)>>8)&255;memcpy(z+zn,f+o,c);zn+=c;o+=c;}
    z[zn++]=0;z[zn++]=0;z[zn++]=0;z[zn++]=0;
    u8 ih[13]={w>>24,w>>16,w>>8,w,h>>24,h>>16,h>>8,h,8,(u8)(ch==4?6:2),0,0,0};
    #define CH(t,d,l) {png[n++]=(l)>>24;png[n++]=(l)>>16;png[n++]=(l)>>8;png[n++]=(l);memcpy(png+n,t,4);n+=4;memcpy(png+n,d,l);n+=l;n+=4;}
    CH("IHDR",ih,13); CH("IDAT",z,zn); CH("IEND",z,0);
    free(f);free(z);return n;
}

static void roundtrip(u32 w, u32 h, int ch, u32 mw, u32 mh, int expect_err, const char *name) {
    u32 stride = w * ch; u8 *pix = malloc(stride * h);
    u32 seed = w * 7 + h * 13 + ch; for (u32 i = 0; i < stride * h; i++) { seed = seed * 1103515245 + 12345; pix[i] = (u8)(seed >> 16); }
    u8 *png = malloc(stride * h + stride * h / 50 + 4096);
    u32 n = build(png, pix, w, h, ch, 0);
    memset(out, 0xEE, (size_t)mw * mh * 4 + 64);
    /* the 1024x768 cases go through the legacy entry point the viewer and video use */
    png_info_t i = (mw == 1024 && mh == 768) ? png_decode(png, n, out, scr, mw * mh * 4 + mh)
                                             : png_decode_ex(png, n, out, scr, mw * mh * 4 + mh, mw, mh);
    if (expect_err) ck(i.error == expect_err, name);
    else {
        int ok = i.error == 0 && i.width == w && i.height == h;
        for (u32 y = 0; y < h && ok; y++) for (u32 x = 0; x < w && ok; x++) {
            u8 r = pix[y*stride + x*ch], g = pix[y*stride + x*ch + 1], b = pix[y*stride + x*ch + 2], a = ch == 4 ? pix[y*stride + x*ch + 3] : 255;
            u8 *d = out + ((size_t)y * w + x) * 4; if (d[0] != r || d[1] != g || d[2] != b || d[3] != a) ok = 0; }
        for (int k = 0; k < 64; k++) if (out[(size_t)mw * mh * 4 + k] != 0xEE) ok = 0;
        ck(ok, name);
    }
    free(pix); free(png);
}

static u8 *rd(const char *dir, const char *f, u32 *n) {
    char p[512]; snprintf(p, sizeof p, "%s/%s", dir, f);
    FILE *fp = fopen(p, "rb"); if (!fp) { printf("  FAIL  missing fixture %s\n", p); exit(2); }
    fseek(fp, 0, SEEK_END); *n = (u32)ftell(fp); fseek(fp, 0, SEEK_SET);
    u8 *b = malloc(*n + 1); if (fread(b, 1, *n, fp) != *n) exit(2); fclose(fp); return b;
}
static void expected(int x, int y, int *r, int *g, int *b) {
    *r = (int)(127 + 127 * sin(x / 90.0)); *g = (int)(127 + 127 * sin(y / 70.0 + x / 300.0)); *b = (int)((x + y) * 255 / 3000);
}
static void jpeg_fixture(const char *dir, const char *file, const char *name, u32 scap, u32 CW, u32 CH) {
    u32 n; u8 *j = rd(dir, file, &n);
    memset(out, 0xEE, (size_t)CW * CH * 4 + 64); memset(scr + scap, 0xDD, 64);
    jpeg_info_t i = jpeg_decode_ex(j, n, out, scr, scap, CW, CH);
    char m[160];
    snprintf(m, sizeof m, "%s decodes at the cap", name); ck(i.error == 0 && i.width == 1920 && i.height == 1080, m);
    long maxd = 0, sum = 0;
    for (u32 y = 0; y < 1080; y += 3) for (u32 x = 0; x < 1920; x += 3) {
        int r, g, b; expected((int)x, (int)y, &r, &g, &b); u8 *d = out + ((size_t)y * 1920 + x) * 4;
        int e = abs(d[0] - r); if (abs(d[1] - g) > e) e = abs(d[1] - g); if (abs(d[2] - b) > e) e = abs(d[2] - b);
        if (e > maxd) maxd = e; sum += e; if (d[3] != 255) maxd = 999;
    }
    long mean_x100 = sum * 100 / (640L * 360);
    snprintf(m, sizeof m, "%s pixels match the source (worst %ld, mean %ld.%02ld)", name, maxd, mean_x100 / 100, mean_x100 % 100);
    ck(maxd <= 8 && mean_x100 < 180, m);
    int g1 = 1; for (int q = 0; q < 64; q++) if (scr[scap + q] != 0xDD) g1 = 0;
    for (int q = 0; q < 64; q++) if (out[(size_t)CW * CH * 4 + q] != 0xEE) g1 = 0;
    snprintf(m, sizeof m, "%s: no write beyond scratch or output", name); ck(g1, m);
    free(j);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "tests/host/data";
    out = malloc(1920 * 1080 * 4 + 64); u32 scap = JPEG_SCRATCH_FOR(1920u, 1080u);
    scr = malloc(scap + 64 > 1920 * 1080 * 4 + 1080 + 64 ? scap + 64 : 1920 * 1080 * 4 + 1080 + 64);

    roundtrip(7, 11, 3, 1024, 768, 0, "PNG RGB 7x11, all five filter types");
    roundtrip(7, 11, 4, 1024, 768, 0, "PNG RGBA 7x11, all five filter types");
    roundtrip(1, 1, 3, 1024, 768, 0, "PNG 1x1");
    roundtrip(1920, 1080, 3, 1920, 1080, 0, "PNG RGB 1920x1080 at the cap");
    roundtrip(1920, 1000, 4, 1920, 1080, 0, "PNG RGBA 1920x1000, nothing beyond the caller buffer");
    roundtrip(1921, 10, 3, 1920, 1080, PNG_ERR_TOO_LARGE, "PNG one pixel too wide is rejected");
    roundtrip(10, 1081, 3, 1920, 1080, PNG_ERR_TOO_LARGE, "PNG one pixel too tall is rejected");
    roundtrip(1025, 10, 3, 1024, 768, PNG_ERR_TOO_LARGE, "PNG legacy limits still reject 1025 wide");
    roundtrip(1024, 768, 3, 1024, 768, 0, "PNG legacy limits accept 1024x768");
    { u32 w = 5, h = 5; u8 pix[75]; memset(pix, 0, sizeof pix); u8 *png = malloc(4096); u32 n = build(png, pix, w, h, 3, 1);
      png_info_t i = png_decode_ex(png, n, out, scr, 1920 * 1080 * 4 + 1080, 1920, 1080); CHECK(i.error == PNG_ERR_BAD_FILTER, "PNG bad filter byte is rejected");
      i = png_decode(png, 0, out, scr, 100); CHECK(i.error == PNG_ERR_TRUNCATED, "PNG empty input is rejected");
      i = png_decode(png, 5, out, scr, 100); CHECK(i.error == PNG_ERR_TRUNCATED, "PNG 5 bytes is rejected"); free(png); }

    jpeg_fixture(dir, "img_1920x1080_420.jpg", "JPEG 4:2:0", scap, 1920, 1080);
    jpeg_fixture(dir, "img_1920x1080_444.jpg", "JPEG 4:4:4", scap, 1920, 1080);
    jpeg_fixture(dir, "img_1920x1080_422.jpg", "JPEG 4:2:2", scap, 1920, 1080);
    { u32 n; u8 *j = rd(dir, "img_1920x1080_420.jpg", &n);
      jpeg_info_t i = jpeg_decode_ex(j, n, out, scr, scap, 1919, 1080); CHECK(i.error == JPEG_ERR_TOO_LARGE, "JPEG width cap-1 rejects 1920 wide");
      i = jpeg_decode_ex(j, n, out, scr, scap, 1920, 1079); CHECK(i.error == JPEG_ERR_TOO_LARGE, "JPEG height cap-1 rejects 1080 tall");
      i = jpeg_decode(j, n, out, scr, scap); CHECK(i.error == JPEG_ERR_TOO_LARGE, "JPEG legacy entry stays capped at 1024x768");
      i = jpeg_decode_ex(j, n, out, scr, 1000, 1920, 1080); CHECK(i.error == JPEG_ERR_NOMEM, "JPEG too little scratch gives NOMEM, not an overrun");
      CHECK(JPEG_SCRATCH_FOR(1920u, 1080u) >= 9u * 1920u * 1088u / 2u, "JPEG scratch formula rounds 1080 up to 1088");
      free(j);
      j = rd(dir, "img_gray_333x222.jpg", &n); i = jpeg_decode_ex(j, n, out, scr, scap, 1920, 1080); CHECK(i.error == 0 && i.width == 333 && i.height == 222, "JPEG grayscale 333x222"); free(j); }
    printf("%d checks\n", checks);
    return fails != 0;
}
