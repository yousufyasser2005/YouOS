/* Host test for the wallpaper loader and the settings store inside the REAL desktop.c (syscalls stubbed).
 * An in-memory disk serves files; the real decoders, the real cover-scaling, the real cfg_load / cfg_save and the real
 * File Manager menu run on top of it. Cannot prove how the pixels look on screen (use FM_DUMP_DIR) or kernel behaviour.
 * Usage: wall_cfg_test <data dir with the JPEG fixtures> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "include/kernel/fsent.h"
#include "include/kernel/fstime.h"

typedef struct { char path[160]; unsigned char* data; int len; } MemFile;
static MemFile MF[64]; static int NMF;
typedef struct { int f, pos, used; } Fd;
static Fd FDS[8];
static uint64_t fake_ticks = 1000; static int n_saved; static int fake_chunk = 65536; static int n_reads;
static char dbg_all[16384]; static int dbg_len;
static void put(const char* path, const void* data, int len) {
    int slot = -1;
    for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) { slot = i; break; }
    if (slot < 0) for (int i = 0; i < NMF; i++) if (!MF[i].path[0]) { slot = i; break; }          /* reuse a dropped slot */
    if (slot < 0) { if (NMF >= (int)(sizeof MF / sizeof MF[0])) { printf("  FAIL  (test setup) fake disk full\n"); exit(2); } slot = NMF++; MF[slot].data = 0; }
    free(MF[slot].data); MF[slot].data = malloc((size_t)len + 1); memcpy(MF[slot].data, data, (size_t)len); MF[slot].len = len;
    snprintf(MF[slot].path, sizeof MF[slot].path, "%s", path);
}
static MemFile* get(const char* path) { for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) return &MF[i]; return 0; }
static void drop(const char* path) { for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) { MF[i].path[0] = 0; } }
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)d; (void)e;
    if (n == 6) { const char* p = (const char*)a; for (int i = 0; i < NMF; i++) if (MF[i].path[0] && !strcmp(MF[i].path, p)) { for (int q = 0; q < 8; q++) if (!FDS[q].used) { FDS[q].used = 1; FDS[q].f = i; FDS[q].pos = 0; return (uint64_t)(50 + q); } } return (uint64_t)-1; }
    if (n == 7) { if (a >= 50 && a < 58) FDS[a - 50].used = 0; return 0; }
    if (n == 8) { if (a < 50 || a >= 58 || !FDS[a - 50].used) return 0; n_reads++; Fd* f = &FDS[a - 50]; MemFile* m = &MF[f->f]; int left = m->len - f->pos, c2 = (int)c < left ? (int)c : left; if (c2 > fake_chunk) c2 = fake_chunk; /* a real read may return less than asked */ if (c2 > 0) { memcpy((void*)b, m->data + f->pos, (size_t)c2); f->pos += c2; } fake_ticks += 1; return (uint64_t)c2; }
    if (n == 18) { put((const char*)a, (const void*)b, (int)c); n_saved++; return 0; }
    if (n == 15) return fake_ticks;
    if (n == 55) { int c2 = (int)b; if (dbg_len + c2 < (int)sizeof dbg_all - 1) { memcpy(dbg_all + dbg_len, (const char*)a, (size_t)c2); dbg_len += c2; dbg_all[dbg_len] = 0; } return 0; }
    if (n == 62) {                                   /* SYS_READDIR3: /ycfs holds one folder and three files */
        FsEnt* out = (FsEnt*)b; if (strcmp((const char*)a, "/ycfs") || (int)d > 0) return 0;
        const char* nm[] = { "photo.PNG", "notes.txt", "folder.png", "lake.jpg" }; int isd[] = { 0, 0, 1, 0 };
        for (int i = 0; i < 4; i++) { memset(&out[i], 0, sizeof(FsEnt)); strncpy(out[i].name, nm[i], 31); out[i].is_dir = (unsigned char)isd[i]; out[i].size = 100; }
        return 4;
    }
    if (n == 63) return 1;
    if (n == 26) return (uint64_t)-1;
    return 0;
}
#define main desktop_real_main
#include DESKTOP_SRC
#undef main

static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
static const char* DATA;
#define TLINE_(i) (tlines[i])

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


static u32 checksum(void) { u32 h = 2166136261u; for (int i = 0; i < (int)(FB_W * FB_H); i++) { h ^= wallpaper_pixels[i]; h *= 16777619u; } return h; }
static int near(u32 c, int r, int g, int b, int tol) { return abs((int)((c >> 16) & 255) - r) <= tol && abs((int)((c >> 8) & 255) - g) <= tol && abs((int)(c & 255) - b) <= tol; }
static unsigned char* mkpng(int w, int h, int ch, int alpha_fn, int* n) {       /* pixel (x,y) = (4x, 7y, 128[, alpha]) */
    unsigned char* pix = malloc((size_t)w * h * ch); for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { unsigned char* q = pix + ((size_t)y * w + x) * ch; q[0] = (unsigned char)(x * 4); q[1] = (unsigned char)(y * 7); q[2] = 128; if (ch == 4) q[3] = (unsigned char)alpha_fn; }
    unsigned char* png = malloc((size_t)w * h * ch + (size_t)w * h * ch / 50 + 4096); *n = (int)build(png, pix, (u32)w, (u32)h, ch, 0); free(pix); return png;
}
static unsigned char* mkbmp(int w, int h, int bpp, int* n) {                      /* top-left pixel red, bottom-left blue */
    int rb = (w * (bpp / 8) + 3) & ~3; int sz = 54 + rb * h; unsigned char* b = calloc(1, (size_t)sz); b[0] = 'B'; b[1] = 'M';
    *(uint32_t*)(b + 2) = (uint32_t)sz; *(uint32_t*)(b + 10) = 54; *(uint32_t*)(b + 14) = 40; *(int32_t*)(b + 18) = w; *(int32_t*)(b + 22) = h; *(uint16_t*)(b + 26) = 1; *(uint16_t*)(b + 28) = (uint16_t)bpp;
    for (int row = 0; row < h; row++) for (int x = 0; x < w; x++) { unsigned char* q = b + 54 + (size_t)row * rb + x * (bpp / 8); int top = (h - 1 - row) == 0; q[0] = top ? 0 : 255; q[1] = 0; q[2] = top ? 255 : 0; }
    *n = sz; return b;
}
static unsigned char* mkbmp_pat(int w, int h, int* n) {                        /* pixel (x,y): R = x, G = y (scaled to 0..255), B = 77 */
    int rb = (w * 3 + 3) & ~3; int sz = 54 + rb * h; unsigned char* b = calloc(1, (size_t)sz); b[0] = 'B'; b[1] = 'M';
    *(uint32_t*)(b + 2) = (uint32_t)sz; *(uint32_t*)(b + 10) = 54; *(uint32_t*)(b + 14) = 40; *(int32_t*)(b + 18) = w; *(int32_t*)(b + 22) = h; *(uint16_t*)(b + 26) = 1; *(uint16_t*)(b + 28) = 24;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { unsigned char* q = b + 54 + (size_t)(h - 1 - y) * rb + x * 3; q[0] = 77; q[1] = (unsigned char)(y * 255 / (h - 1)); q[2] = (unsigned char)(x * 255 / (w - 1)); }
    *n = sz; return b;
}
static int pat_ok(int w, int h) {       /* the screen is 1280x720; cover scaling of a w x h picture */
    double sc = 1280.0 / w > 720.0 / h ? 1280.0 / w : 720.0 / h, offx = (w - 1280.0 / sc) / 2, offy = (h - 720.0 / sc) / 2; int good = 1;
    for (int k = 0; k < 40; k++) { int sx = (k * 97) % 1280, sy = (k * 61) % 720; double ux = offx + (sx + 0.5) / sc - 0.5, uy = offy + (sy + 0.5) / sc - 0.5;
        if (ux < 0) ux = 0; if (uy < 0) uy = 0; if (ux > w - 1) ux = w - 1; if (uy > h - 1) uy = h - 1;
        if (!near(wallpaper_pixels[sy * 1280 + sx], (int)(ux * 255 / (w - 1)), (int)(uy * 255 / (h - 1)), 77, 6)) good = 0; }
    return good;
}
static void reset_globals(void) { cfg_accent = 0x58A6FF; cfg_24h = 1; cfg_showsecs = 1; wall_path[0] = 0; wallpaper_loaded = 0; for (int i = 0; i < N_ICONS; i++) { icons[i].x = 60; icons[i].y = 80 + 100 * i; } }
static const char* conf(void) { MemFile* m = get("/ycfs/yos.conf"); static char t[CS_TEXT_MAX + 16]; if (!m) return 0; memcpy(t, m->data, (size_t)m->len); t[m->len] = 0; return t; }
static void le32w(unsigned char* p, unsigned v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

int main(int argc, char** argv) {
    setbuf(stdout, 0); DATA = argc > 1 ? argv[1] : "tests/host/data";
    FB_W = 1280; FB_H = 720; g_now_ticks = 1000; reset_globals(); cs_init(&g_cfg);
    int n;
    /* ---------- picture formats ---------- */
    { unsigned char* p = mkpng(64, 36, 3, 0, &n); put("/ycfs/a.png", p, n); free(p);
      int nn0 = 0; notif_count = 0; expect(wall_set("/ycfs/a.png") == 1 && wallpaper_loaded == 1 && !strcmp(wall_path, "/ycfs/a.png"), "a PNG becomes the wallpaper and its path is remembered");
      expect(notif_count == nn0 + 1 && !strcmp(notif_title[nn0], "Wallpaper"), "a notification says the wallpaper changed");
      u32 c = wallpaper_pixels[360 * 1280 + 640]; expect(near(c, 126, 122, 128, 10), "cover scaling: the middle of a 64x36 picture lands in the middle of the 1280x720 screen");
      expect(near(wallpaper_pixels[2 * 1280 + 2], 0, 0, 128, 6), "the top-left corner shows the picture's top-left");
      expect(strstr(dbg_all, "[wall] /ycfs/a.png: applied in ") != 0 && strstr(dbg_all, "(64x36)") != 0, "the serial log says '[wall] <path>: applied in N ms (64x36)'"); }
    { unsigned char* p = mkpng(32, 18, 4, 0, &n); put("/ycfs/alpha.png", p, n); free(p);
      expect(wall_set("/ycfs/alpha.png") == 1, "an RGBA PNG loads"); 
#ifdef HAVE_WALL_DECODE_ANY     /* the new decoders: the dark backdrop shows through, as in the viewer */
      expect(near(wallpaper_pixels[360 * 1280 + 640], 13, 17, 23, 4), "a fully transparent pixel shows the dark backdrop"); }
#else
      expect(near(wallpaper_pixels[360 * 1280 + 640], 62, 62, 128, 12), "transparency is ignored: a fully transparent pixel still shows its colour"); }
#endif
    { int bn; unsigned char* b = mkbmp(16, 9, 24, &bn); put("/ycfs/b.bmp", b, bn); free(b);
      expect(wall_set("/ycfs/b.bmp") == 1, "a 24-bit BMP loads");
      expect(near(wallpaper_pixels[1 * 1280 + 1], 255, 0, 0, 40) && near(wallpaper_pixels[718 * 1280 + 1], 0, 0, 255, 40), "BMP rows are stored bottom-up: the LAST stored row (red) is the top of the picture, the first (blue) the bottom"); }
    { char p[300]; snprintf(p, sizeof p, "%s/img_1920x1080_420.jpg", DATA); FILE* f = fopen(p, "rb"); if (!f) { printf("  FAIL  missing fixture\n"); return 2; }
      fseek(f, 0, SEEK_END); int jn = (int)ftell(f); fseek(f, 0, SEEK_SET); unsigned char* j = malloc((size_t)jn + 7 * 1024 * 1024); if (fread(j, 1, (size_t)jn, f) != (size_t)jn) return 2; fclose(f);
      put("/ycfs/lake.jpg", j, jn);
      expect(wall_set("/ycfs/lake.jpg") == 1 && wallpaper_loaded, "a 1920x1080 JPEG becomes the wallpaper");
      expect(strstr(dbg_all, "(1920x1080)") != 0, "...the log shows its size");
      { int x = 400, y = 300, sx = x * 1920 / 1280, sy = y * 1080 / 720; int r = (int)(127 + 127 * sin(sx / 90.0)), g = (int)(127 + 127 * sin(sy / 70.0 + sx / 300.0)), bl = (int)((sx + sy) * 255 / 3000);
        expect(near(wallpaper_pixels[y * 1280 + x], r, g, bl, 12), "the JPEG's pixels arrive where the source function says (scaled 1920x1080 -> 1280x720)"); }
      u32 good = checksum(); char keep[224]; snprintf(keep, sizeof keep, "%s", wall_path);

      /* ---------- refusals leave the current wallpaper alone ---------- */
      int n0 = 0; notif_count = 0;
      expect(wall_set("/ycfs/nope.png") == 0 && notif_count == n0 + 1 && !strcmp(notif_msg[n0], "cannot open the file") && !strcmp(notif_title[n0], "Cannot use as wallpaper"), "a missing file: refused with 'cannot open the file'");
      expect(checksum() == good && !strcmp(wall_path, keep) && wallpaper_loaded, "...and the wallpaper, its path and the loaded flag are untouched");
      put("/ycfs/t.txt", "hello world, this is text", 25); notif_count = 0; n0 = 0;
      expect(wall_set("/ycfs/t.txt") == 0 && !strcmp(notif_msg[n0], "not a BMP, PNG or JPEG picture") && checksum() == good, "a text file: 'not a BMP, PNG or JPEG picture' (found by content, not name)");
      put("/ycfs/tiny.png", "abc", 3); notif_count = 0; n0 = 0; expect(wall_set("/ycfs/tiny.png") == 0 && !strcmp(notif_msg[n0], "file is empty or too short") && checksum() == good, "a 3-byte file: 'file is empty or too short'");
      { unsigned char* p = mkpng(1921, 4, 3, 0, &n); put("/ycfs/wide.png", p, n); free(p); notif_count = 0; n0 = 0;
#ifdef HAVE_WALL_DECODE_ANY
        expect(wall_set("/ycfs/wide.png") == 1, "a PNG one pixel wider than the cap is shrunk to fit");
#else
        expect(wall_set("/ycfs/wide.png") == 0 && !strcmp(notif_msg[n0], "picture is larger than 1920 x 1080 pixels") && checksum() == good, "a PNG one pixel wider than the cap: 'picture is larger than 1920 x 1080 pixels'");
#endif
        p = mkpng(1920, 1080, 3, 0, &n); put("/ycfs/max.png", p, n); free(p); notif_count = 0; n0 = 0;
        expect(wall_set("/ycfs/max.png") == 1 && notif_count == n0 + 1, "a PNG of exactly 1920x1080 is accepted");
        wall_set("/ycfs/lake.jpg"); good = checksum(); }
      { int half = jn / 2; put("/ycfs/cut.jpg", j, half); notif_count = 0; n0 = 0; int st = wall_set("/ycfs/cut.jpg");
        expect(st == 0 && notif_count == n0 + 1 && checksum() == good && !strcmp(wall_path, "/ycfs/lake.jpg"), "a JPEG cut in half: refused, and the wallpaper stays EXACTLY as it was (decoding never touched it)"); }
      { memset(j + jn, 0, 7 * 1024 * 1024); put("/ycfs/fat.png", "\x89PNG\r\n\x1a\n", 8); unsigned char* big = calloc(1, 6 * 1024 * 1024 + 1); memcpy(big, "\x89PNG\r\n\x1a\n", 8); put("/ycfs/fat.png", big, 6 * 1024 * 1024 + 1);
        notif_count = 0; n0 = 0; fake_chunk = 6 * 1024 * 1024 - 54;   /* the read after the 54-byte header ends exactly ON the limit: one more byte must still be looked for */
        expect(wall_set("/ycfs/fat.png") == 0 && !strcmp(notif_msg[n0], "file is larger than 6 MiB") && checksum() == good, "a file of 6 MiB + 1 byte is refused: 'file is larger than 6 MiB' (even when a read ends exactly at the limit)"); fake_chunk = 65536;
        memcpy(big, j, (size_t)jn); put("/ycfs/edge.jpg", big, 6 * 1024 * 1024); notif_count = 0; n0 = 0;
        expect(wall_set("/ycfs/edge.jpg") == 1, "a JPEG file of exactly 6 MiB (picture + trailing bytes) is accepted"); free(big); }
      { int bn; unsigned char* b = mkbmp(8, 6, 32, &bn); put("/ycfs/b32.bmp", b, bn); free(b); notif_count = 0; n0 = 0; wall_set("/ycfs/lake.jpg"); good = checksum();
        expect(wall_set("/ycfs/b32.bmp") == 0 && !strncmp(notif_msg[n0 + 1], "BMP must be 24-bit", 18) && checksum() == good, "a 32-bit BMP: refused with the reason");
        b = mkbmp(8, 6, 24, &bn); *(int32_t*)(b + 18) = 1921; put("/ycfs/bw.bmp", b, bn); free(b); notif_count = 0; n0 = 0;
        expect(wall_set("/ycfs/bw.bmp") == 0 && !strcmp(notif_msg[n0], "picture is larger than 1920 x 1080 pixels") && checksum() == good, "a BMP wider than the cap: refused");
        b = mkbmp(8, 6, 24, &bn); *(uint32_t*)(b + 30) = 1; put("/ycfs/bz.bmp", b, bn); free(b); notif_count = 0; n0 = 0;
        expect(wall_set("/ycfs/bz.bmp") == 0 && !strncmp(notif_msg[n0], "BMP must be 24-bit and uncompressed", 20) && checksum() == good, "a compressed BMP: refused");
        b = mkbmp(8, 6, 24, &bn); *(uint32_t*)(b + 10) = 2 * 1024 * 1024; put("/ycfs/bo.bmp", b, bn); free(b); notif_count = 0; n0 = 0;
        expect(wall_set("/ycfs/bo.bmp") == 0 && !strcmp(notif_msg[n0], "BMP header looks damaged") && checksum() == good, "a BMP whose pixel data 'starts' 2 MiB in: refused as damaged, no endless skipping");
        b = mkbmp(8, 6, 24, &bn); *(int32_t*)(b + 22) = -6; put("/ycfs/btop.bmp", b, bn); free(b); notif_count = 0; n0 = 0;
        expect(wall_set("/ycfs/btop.bmp") == 0 && !strncmp(notif_msg[n0], "top-down or empty BMP", 20) && checksum() == good, "a top-down BMP (negative height): refused with the reason");
        b = mkbmp(8, 6, 24, &bn); put("/ycfs/bcut.bmp", b, bn - 20); free(b); notif_count = 0; n0 = 0;
        expect(wall_set("/ycfs/bcut.bmp") == 0 && !strcmp(notif_msg[n0], "BMP is cut short") && checksum() == good, "a BMP cut short: refused, wallpaper untouched"); }
      free(j); }
    expect(strstr(dbg_all, "FAILED (cannot open the file) after ") != 0, "failures are logged: '[wall] path: FAILED (reason) after N ms'");

    expect(fm_is_image_name("a.BMP") && fm_is_image_name("a.jpeg") && fm_is_image_name("a.Jpg") && fm_is_image_name("a.png") && !fm_is_image_name("a.gif") && !fm_is_image_name("png") && !fm_is_image_name("a.pngx"), "image names: bmp png jpg jpeg in any case; gif and look-alikes are not");
    /* ---------- a BMP read through the 1 MiB buffer: chunk boundaries, padding, few read calls ---------- */
    { int bn; unsigned char* b = mkbmp_pat(999, 700, &bn); put("/ycfs/pat.bmp", b, bn);       /* 2.1 MB, 2997-byte rows + 3 pad bytes */
      fake_chunk = 65536; n_reads = 0; expect(wall_set("/ycfs/pat.bmp") == 1, "a 999x700 BMP (2.1 MB, rows padded to 3000 bytes) loads through 64 KB reads");
      expect(pat_ok(999, 700), "...every sampled pixel is right, so rows that straddle buffer refills and the row padding are read correctly");
      wall_clear(); fake_chunk = 1 << 20; n_reads = 0; wall_set("/ycfs/pat.bmp"); int reads = n_reads;
      expect(pat_ok(999, 700) && reads <= 6, "with a disk that returns what is asked, the whole 2.1 MB takes a handful of read calls (it used to take about 1400)");
      { char m[120]; snprintf(m, sizeof m, "(read calls used: %d)", reads); expect(reads >= 3, m); }
      wall_set("/ycfs/lake.jpg"); u32 good = checksum(); fake_chunk = 65536;
      /* a file that ends exactly where the buffer ends */
      { unsigned char* c = malloc(54 + (1 << 20)); memcpy(c, b, 54 + (1 << 20)); put("/ycfs/edge.bmp", c, 54 + (1 << 20)); free(c); notif_count = 0;
        expect(wall_set("/ycfs/edge.bmp") == 0 && !strcmp(notif_msg[0], "BMP is cut short") && checksum() == good, "a BMP that ends exactly on a buffer boundary: 'BMP is cut short', wallpaper untouched"); }
      { notif_count = 0; put("/ycfs/nopad.bmp", b, bn - 3);
        expect(wall_set("/ycfs/nopad.bmp") == 1 && pat_ok(999, 700), "a BMP whose very last row lacks its 3 padding bytes still loads (as before)"); }
      { notif_count = 0; put("/ycfs/short1.bmp", b, bn - 3 - 2997 / 2); wall_set("/ycfs/lake.jpg"); good = checksum();
        expect(wall_set("/ycfs/short1.bmp") == 0 && !strcmp(notif_msg[1], "BMP is cut short") && checksum() == good, "a BMP missing half of its last row: refused, wallpaper untouched"); }
      { unsigned char* c = calloc(1, (size_t)bn + 700); memcpy(c, b, 54); memcpy(c + 54 + 700, b + 54, (size_t)bn - 54); *(uint32_t*)(c + 10) = 54 + 700; put("/ycfs/off.bmp", c, bn + 700); free(c); notif_count = 0; wall_set("/ycfs/lake.jpg"); good = checksum();
        expect(wall_set("/ycfs/off.bmp") == 1 && checksum() != good && pat_ok(999, 700), "a BMP with 700 bytes (a palette, say) between the header and the pixels: the gap is skipped and the picture is right"); }
      free(b); }
    /* ---------- reset ---------- */
    { wall_set("/ycfs/a.png"); int n0 = 0; notif_count = 0; wall_clear(); expect(!wallpaper_loaded && wall_path[0] == 0 && notif_count == n0 + 1, "wall_clear: back to the default, path forgotten, a notification");
      expect(conf() && strstr(conf(), "\nwallpaper=\n") != 0, "...and the saved file says 'wallpaper=' (empty)"); }

    /* ---------- terminal ---------- */
    { trow = 0; tcmd_fs("wallpaper"); expect(trow >= 3 && strstr(TLINE_(0), "default (built-in)") != 0, "'wallpaper' shows the current one");
      trow = 0; tcmd_fs("wallpaper /ycfs/a.png"); expect(wallpaper_loaded && !strcmp(wall_path, "/ycfs/a.png") && !strcmp(TLINE_(0), "wallpaper changed"), "'wallpaper /ycfs/a.png' sets it");
      wall_clear(); trow = 0; tcmd_fs("wallpaper a.png"); expect(wallpaper_loaded && !strcmp(wall_path, "/ycfs/a.png"), "a name without '/' is taken relative to /ycfs");
      put("/ycfs/none.png", "\x89PNG", 4); wall_clear(); trow = 0; tcmd_fs("wallpaper none.png"); expect(strstr(TLINE_(0), "not changed") != 0 && !wallpaper_loaded, "a file whose name merely starts with 'none' is not mistaken for the reset word");
      trow = 0; tcmd_fs("wallpaper none"); expect(!wallpaper_loaded && wall_path[0] == 0, "'wallpaper none' resets");
      trow = 0; tcmd_fs("wallpaper /ycfs/nope.png"); expect(!wallpaper_loaded && strstr(TLINE_(0), "not changed") != 0, "a bad path says it was not changed"); }

    /* ---------- File Manager menu and action ---------- */
    { open_files(); int Wn = focused; fm_current = Wn; wins[Wn].x = 60; wins[Wn].y = 40; fm_goto(FMV_FOLDER, 0, "", 1);
      int ip = -1, it = -1, id = -1, il = -1; for (int i = 0; i < fm_count; i++) { if (!strcmp(fm_entries[i].name, "photo.PNG")) ip = i; if (!strcmp(fm_entries[i].name, "notes.txt")) it = i; if (!strcmp(fm_entries[i].name, "folder.png")) id = i; if (!strcmp(fm_entries[i].name, "lake.jpg")) il = i; }
      expect(ip >= 0 && it >= 0 && id >= 0 && il >= 0, "(setup) the fake folder lists a PNG, a text file, a folder named .png and a JPEG");
      FmMenuItem mi[FMV_MENU_MAX]; int mn;
      mn = fm_menu_build(mi, 0, ip); expect(mn == 11 && mi[0].id == FMX_OPEN && mi[1].id == FMX_WALLPAPER && mi[1].enabled, "a picture (even PHOTO.PNG in capitals): the menu has 'Set as wallpaper' right under 'Open'");
      expect(!strcmp(fmv_menu_label(FMX_WALLPAPER), "Set as wallpaper"), "...with that label");
      { FmMenuItem base[FMV_MENU_MAX], pic[FMV_MENU_MAX]; int bn = fm_menu_build(base, 0, it), pn = fm_menu_build(pic, 0, ip), same = pn == bn + 1, k = 0;
        for (int i = 0; i < pn && same; i++) { if (pic[i].id == FMX_WALLPAPER) continue; if (k >= bn || pic[i].id != base[k].id || pic[i].enabled != base[k].enabled) same = 0; k++; }
        expect(same && k == bn, "apart from 'Set as wallpaper' the picture menu is exactly the normal menu, in the same order, with the same enabled states"); }
      mn = fm_menu_build(mi, 0, it); int has = 0; for (int i = 0; i < mn; i++) if (mi[i].id == FMX_WALLPAPER) has = 1; expect(!has && mn == 10, "a text file: no wallpaper entry");
      mn = fm_menu_build(mi, 0, id); has = 0; for (int i = 0; i < mn; i++) if (mi[i].id == FMX_WALLPAPER) has = 1; expect(!has, "a FOLDER named folder.png: no wallpaper entry");
      mn = fm_menu_build(mi, 0, -1); has = 0; for (int i = 0; i < mn; i++) if (mi[i].id == FMX_WALLPAPER) has = 1; expect(!has && mn == 10, "nothing selected: no wallpaper entry");
      { unsigned char* p = mkpng(64, 36, 3, 0, &n); put("/ycfs/photo.PNG", p, n); put("/ycfs/notes.txt", p, n); put("/ycfs/folder.png", p, n); free(p); }   /* the text file and the folder hold a valid picture, so an unguarded action WOULD succeed */
      wall_clear(); int ns = n_saved; fm_selected = ip; fm_do_action(FMX_WALLPAPER); expect(wallpaper_loaded && !strcmp(wall_path, "/ycfs/photo.PNG"), "the action applies the selected picture by its real path");
      wall_clear(); ns = n_saved; fm_selected = it; fm_do_action(FMX_WALLPAPER); expect(!wallpaper_loaded && n_saved == ns, "the action on a text file does nothing");
      fm_selected = id; fm_do_action(FMX_WALLPAPER); expect(!wallpaper_loaded, "the action on a folder does nothing"); }

    /* ---------- notification text wraps instead of running off the toast / the card ---------- */
    { FB_W = 1920; FB_H = 1080;
      const char* msgs[] = { "unsupported JPEG type (need baseline sequential)", "picture is larger than 1920 x 1080 pixels", "short one",
                             "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW" };   /* 62 wide letters: the worst case */
      for (int m = 0; m < 4; m++) { int two = m != 2;
          notif_count = 0; notif_add("Cannot use as wallpaper", msgs[m]); notif_popup_active = 1;
          for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = 0x123456; draw_notif_popup();
          int x0 = NOTIF_POPUP_X, y0 = NOTIF_POPUP_Y, leak = 0, line2 = 0, line1 = 0;
          for (int y = 0; y < 120; y++) for (int x = x0 + NOTIF_POPUP_W + 6; x < x0 + NOTIF_POPUP_W + 400 && x < (int)FB_W; x++) if (buf[(y0 + y) * (int)FB_W + x] != 0x123456) leak++;
          for (int y = y0 + 50; y < y0 + 66; y++) for (int x = x0 + 50; x < x0 + 290; x++) if (buf[y * (int)FB_W + x] == DIM) line2++;
          for (int y = y0 + 34; y < y0 + 50; y++) for (int x = x0 + 50; x < x0 + 290; x++) if (buf[y * (int)FB_W + x] == DIM) line1++;
          char nm[160]; snprintf(nm, sizeof nm, "toast, message %d: nothing is drawn to the right of the toast", m + 1); expect(leak == 0, nm);
          snprintf(nm, sizeof nm, "toast, message %d: %s", m + 1, two ? "the second line is drawn" : "a short message uses one line only"); expect(line1 > 20 && (two ? line2 > 20 : line2 == 0), nm);
          { int below = 0; for (int y = y0 + 66; y < y0 + NOTIF_POPUP_H; y++) for (int x = x0 + 50; x < x0 + 290; x++) if (buf[y * (int)FB_W + x] == DIM) below++;
            snprintf(nm, sizeof nm, "toast, message %d: nothing is drawn below the second line (no third line)", m + 1); expect(below == 0, nm); }
          int rb = 0; for (int y = 0; y < 80; y++) for (int x = x0 + NOTIF_POPUP_W - 28; x < x0 + NOTIF_POPUP_W - 24; x++) if (buf[(y0 + y) * (int)FB_W + x] == DIM) rb++;
          snprintf(nm, sizeof nm, "toast, message %d: the text stops before the close button", m + 1); expect(rb == 0, nm);
          notif_center_open = 1; for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = 0x123456; draw_notif_center();
          int cx = NC_X, cy = NC_Y, ry = cy + 90, leak2 = 0, near_btn = 0, l2 = 0;
          for (int y = cy; y < cy + NC_H; y++) for (int x = cx + NC_W + 4; x < cx + NC_W + 400 && x < (int)FB_W; x++) if (buf[y * (int)FB_W + x] != 0x123456) leak2++;
          for (int y = ry; y < ry + 56; y++) for (int x = cx + NC_W - 48; x < cx + NC_W - 44; x++) if (buf[y * (int)FB_W + x] == DIM) near_btn++;
          for (int y = ry + 47; y < ry + 54; y++) for (int x = cx + 56; x < cx + 330; x++) if (buf[y * (int)FB_W + x] == DIM) l2++;   /* a one-line message ends at ry+46, a second line fills ry+38..54 */
          int below_card = 0, title_low = 0; for (int y = ry + 56; y < ry + 64; y++) for (int x = cx + 56; x < cx + 330; x++) if (buf[y * (int)FB_W + x] == DIM) below_card++;
          for (int y = ry + 5; y < ry + 10; y++) for (int x = cx + 56; x < cx + 330; x++) if (buf[y * (int)FB_W + x] == TEXT) title_low++;   /* rows only a raised title reaches */
          snprintf(nm, sizeof nm, "panel card, message %d: nothing is drawn right of the panel", m + 1); expect(leak2 == 0, nm);
          snprintf(nm, sizeof nm, "panel card, message %d: the text stops before the remove button", m + 1); expect(near_btn == 0, nm);
          snprintf(nm, sizeof nm, "panel card, message %d: %s", m + 1, m < 2 ? "the second line fits inside the card" : "a short message keeps the one-line layout"); expect(two ? l2 > 20 : l2 == 0, nm);
          snprintf(nm, sizeof nm, "panel card, message %d: nothing is drawn below the card", m + 1); expect(below_card == 0, nm);
          snprintf(nm, sizeof nm, "panel card, message %d: %s", m + 1, two ? "the title is raised so the first line does not cover its lower rows (two-line layout)" : "the title keeps its one-line position"); expect(two ? title_low > 0 : title_low == 0, nm);
          notif_center_open = 0; notif_popup_active = 0; }
      notif_count = 0; FB_W = 1280; FB_H = 720; }

    /* ---------- settings file ---------- */
    reset_globals(); cs_init(&g_cfg); drop("/ycfs/yos.conf"); n_saved = 0;
    cfg_accent = 0x3FB950; cfg_24h = 0; cfg_showsecs = 0; icons[2].x = 123; icons[2].y = -45;
    { unsigned char* p = mkpng(64, 36, 3, 0, &n); put("/ycfs/a.png", p, n); free(p); wall_set("/ycfs/a.png"); }
    { const char* t = conf(); expect(t != 0 && strstr(t, "\nversion=1\n") && strstr(t, "\naccent=3FB950\n") && strstr(t, "\nclock24=0\n") && strstr(t, "\nclock_secs=0\n") && strstr(t, "\nicon2.x=123\n") && strstr(t, "\nicon2.y=-45\n") && strstr(t, "\nwallpaper=/ycfs/a.png\n") && strstr(t, "\n#end\n"), "cfg_save writes yos.conf as readable key=value text, ending with #end"); }
    { int ns = n_saved; cfg_save(); cfg_save(); expect(n_saved == ns, "saving again with nothing changed writes nothing"); cfg_accent = 0xBC8CFF; cfg_save(); expect(n_saved == ns + 1 && strstr(conf(), "accent=BC8CFF"), "one changed setting is one write"); }
    reset_globals(); cs_init(&g_cfg); wall_path[0] = 0; wallpaper_loaded = 0; cfg_load();
    expect(cfg_accent == 0xBC8CFF && cfg_24h == 0 && cfg_showsecs == 0 && icons[2].x == 123 && icons[2].y == -45, "cfg_load restores accent, clock and icon positions");
    expect(wallpaper_loaded && !strcmp(wall_path, "/ycfs/a.png"), "...and loads the saved wallpaper again");
    { int ns = n_saved; cfg_save(); expect(n_saved == ns, "after a clean load the first save writes nothing (the file is already right)"); }
    /* unknown keys survive */
    put("/ycfs/yos.conf", "version=2\naccent=111111\nfuture.thing=7\nicon0.x=77\n#end\n", 52); reset_globals(); cs_init(&g_cfg); cfg_load();
    expect(cfg_accent == 0x111111 && icons[0].x == 77 && icons[0].y == 80, "a file with fewer keys loads; missing keys keep their defaults");
    cfg_accent = 0x222222; cfg_save();
    expect(strstr(conf(), "future.thing=7") && strstr(conf(), "version=2\n") && strstr(conf(), "accent=222222"), "a key from a NEWER build and its version number survive a load and save");
    /* a COMPLETE set of keys that only lost its #end line is rewritten too */
    { reset_globals(); cs_init(&g_cfg); put("/ycfs/yos.conf", "x=1\n", 4); cfg_accent = 0x777777; cfg_save(); char t[CS_TEXT_MAX + 16]; snprintf(t, sizeof t, "%s", conf()); char* e = strstr(t, "#end\n"); *e = 0; put("/ycfs/yos.conf", t, (int)strlen(t));
      reset_globals(); cs_init(&g_cfg); cfg_load(); int ns = n_saved; cfg_save(); expect(n_saved == ns + 1 && strstr(conf(), "\n#end\n") != 0, "a file with every key but no #end line is rewritten complete at the next save (not left cut short)"); }
    /* a cut-short file heals */
    put("/ycfs/yos.conf", "version=1\naccent=444444\n", 24); reset_globals(); cs_init(&g_cfg); dbg_len = 0; dbg_all[0] = 0; cfg_load();
    expect(cfg_accent == 0x444444 && strstr(dbg_all, "NO #end") != 0, "a file cut short is used as far as it goes, and the log says so");
    cfg_save(); expect(strstr(conf(), "\n#end\n") != 0, "the next save writes it out complete");
    /* junk */
    { char junk[400]; for (int i = 0; i < 400; i++) junk[i] = (char)("=#\n ab\r\t"[(i * 7 + i / 5) & 7]); put("/ycfs/yos.conf", junk, 400); reset_globals(); cs_init(&g_cfg); cfg_load();
      expect(cfg_accent == 0x58A6FF && cfg_24h == 1 && !wallpaper_loaded, "a garbage file loads without harm: defaults everywhere"); }
    /* wallpaper file missing at boot */
    put("/ycfs/yos.conf", "version=1\nwallpaper=/ycfs/gone.jpg\n#end\n", 40); reset_globals(); cs_init(&g_cfg); { int n0 = 0; notif_count = 0; cfg_load();
      expect(!wallpaper_loaded && !strcmp(wall_path, "/ycfs/gone.jpg") && notif_count == n0 + 1 && !strcmp(notif_title[n0], "Wallpaper not loaded"), "a missing wallpaper file at start-up: default shown, one notification, the CHOICE is kept");
      cfg_accent = 0x555555; cfg_save(); expect(strstr(conf(), "wallpaper=/ycfs/gone.jpg") != 0, "...and a later save does not forget the choice (the disk may just have been busy)"); }
    /* migration from the old binary file */
    drop("/ycfs/yos.conf"); { unsigned char blob[60]; memset(blob, 0, sizeof blob); le32w(blob, 0xC0DE5E17u); le32w(blob + 4, 0xFFBC8CFFu); le32w(blob + 8, 0); le32w(blob + 12, 1);
      for (int i = 0; i < 5; i++) { le32w(blob + 16 + 4 * i, 300 + i); le32w(blob + 36 + 4 * i, 400 + i); } le32w(blob + 56, 1); put("/ycfs/yos.cfg", blob, 60);
      { int bn; unsigned char* b = mkbmp(8, 6, 24, &bn); put("/ycfs/wall.bmp", b, bn); free(b); }
      reset_globals(); cs_init(&g_cfg); dbg_len = 0; dbg_all[0] = 0; cfg_load();
      expect(strstr(dbg_all, "migrated yos.cfg to yos.conf") != 0, "no yos.conf but an old yos.cfg: it is migrated (and the log says so)");
      expect(cfg_accent == 0xBC8CFF && cfg_24h == 0 && cfg_showsecs == 1 && icons[4].x == 304 && icons[4].y == 404, "migrated: accent, clock flags and icon positions");
      expect(wallpaper_loaded && !strcmp(wall_path, "/ycfs/wall.bmp"), "migrated: wallpaper_on=1 loads /ycfs/wall.bmp");
      expect(conf() == 0, "nothing is written until the next save..."); cfg_save(); expect(conf() && strstr(conf(), "accent=BC8CFF") && strstr(conf(), "wallpaper=/ycfs/wall.bmp"), "...then yos.conf appears with the migrated values");
      expect(get("/ycfs/yos.cfg") && get("/ycfs/yos.cfg")->len == 60, "the old yos.cfg is left untouched"); }
    drop("/ycfs/yos.conf"); { unsigned char blob[60]; memset(blob, 0, sizeof blob); le32w(blob, 0xC0DE5E17u); put("/ycfs/yos.cfg", blob, 60); reset_globals(); cs_init(&g_cfg); cfg_load(); expect(!wallpaper_loaded && wall_path[0] == 0, "migrated with wallpaper_on=0: no wallpaper"); }
    drop("/ycfs/yos.conf"); put("/ycfs/yos.cfg", "short", 5); reset_globals(); cs_init(&g_cfg); cfg_load(); expect(cfg_accent == 0x58A6FF, "a damaged old yos.cfg is ignored: defaults");
    /* the conf survives if both exist: conf wins */
    put("/ycfs/yos.conf", "version=1\naccent=0000FF\n#end\n", 29); { unsigned char blob[60]; memset(blob, 0, sizeof blob); le32w(blob, 0xC0DE5E17u); le32w(blob + 4, 0x00FF00u); put("/ycfs/yos.cfg", blob, 60); reset_globals(); cs_init(&g_cfg); cfg_load(); expect(cfg_accent == 0x0000FF, "when both files exist, yos.conf wins over the old yos.cfg"); }

    /* optional pictures for looking at (FM_DUMP_DIR=/tmp/dump): the settings window with and without a wallpaper, the menu on a picture */
    { const char* dir = getenv("FM_DUMP_DIR");
      if (dir) {
        FB_W = 1280; FB_H = 720;
        for (int pass = 0; pass < 3; pass++) {
            if (pass == 1) { wall_set("/ycfs/lake.jpg"); } if (pass == 2) { wall_set("/ycfs/a.png"); }
            wall_set(pass == 0 ? "/ycfs/a.png" : pass == 1 ? "/ycfs/lake.jpg" : "/ycfs/a.png");
            if (pass == 0) wall_clear();
            wallpaper();
            open_settings(); int si = settings_win_idx; wins[si].x = 80; wins[si].y = 60; draw_settings_content(si);
            char nm[300], path[300]; snprintf(nm, sizeof nm, "settings_%d", pass); snprintf(path, sizeof path, "%s/%s.ppm", dir, nm);
            FILE* f = fopen(path, "wb"); if (f) { fprintf(f, "P6\n%d %d\n255\n", 1280, 720); for (int i = 0; i < 1280 * 720; i++) { u32 c = buf[i]; fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); } fclose(f); }
            wins[si].visible = 0;
        }
        wall_set("/ycfs/lake.jpg"); wallpaper(); open_files(); int Wn = focused; fm_current = Wn; wins[Wn].x = 300; wins[Wn].y = 120; fm_goto(FMV_FOLDER, 0, "", 1);
        int ip = -1; for (int i = 0; i < fm_count; i++) if (!strcmp(fm_entries[i].name, "photo.PNG")) ip = i; fm_selected = ip;
        rect(wins[Wn].x, wins[Wn].y, wins[Wn].w, TITLEBAR_H, 0x21262D); text(wins[Wn].x + 12, wins[Wn].y + 6, "File Manager", TEXT, 0x21262D); draw_files_content(Wn);
        { FmLayout L; fm_layout(Wn, &L); FmRect r; if (fmv_item_rect(&L, fm_count, fm_scroll, ip, &r)) { mouse_x = wins[Wn].x + r.x + r.w / 2; mouse_y = wins[Wn].y + TITLEBAR_H + r.y + r.h / 2; fm_rclick(Wn); wallpaper(); draw_files_content(Wn); } }
        { FB_W = 1920; FB_H = 1080; wall_set("/ycfs/lake.jpg"); wallpaper(); notif_count = 0;
          notif_add("Wallpaper", "Wallpaper changed"); notif_add("Cannot use as wallpaper", "picture is larger than 1920 x 1080 pixels");
          notif_add("Cannot use as wallpaper", "unsupported JPEG type (need baseline sequential)"); notif_popup_active = 1; notif_center_open = 1;
          draw_notif_center(); draw_notif_popup();
          char np[300]; snprintf(np, sizeof np, "%s/notif.ppm", dir); FILE* nf = fopen(np, "wb");
          if (nf) { int cx0 = NC_X - 40, cw = NC_W + 80, cy0 = NC_Y - 20, ch = NC_H + 20, px0 = NOTIF_POPUP_X - 20, pw = NOTIF_POPUP_W + 40;
            fprintf(nf, "P6\n%d %d\n255\n", cw + pw, ch + 120); 
            for (int y = 0; y < ch + 120; y++) for (int x = 0; x < cw + pw; x++) { u32 c = 0; if (x < cw && y < ch) c = buf[(cy0 + y) * (int)FB_W + cx0 + x]; else if (x >= cw && y < 120) c = buf[(0 + y) * (int)FB_W + px0 + (x - cw)];
              fputc((c >> 16) & 255, nf); fputc((c >> 8) & 255, nf); fputc(c & 255, nf); }
            fclose(nf); }
          notif_center_open = 0; notif_popup_active = 0; FB_W = 1280; FB_H = 720; }
        char path[300]; snprintf(path, sizeof path, "%s/menu.ppm", dir); FILE* f = fopen(path, "wb"); if (f) { fprintf(f, "P6\n%d %d\n255\n", 1280, 720); for (int i = 0; i < 1280 * 720; i++) { u32 c = buf[i]; fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); } fclose(f); }
      } }
    /* ---- file-size units live in yos.conf (v40) ---- */
    printf("== file-size units in yos.conf\n");
#define FRESH() do { drop("/ycfs/yos.conf"); drop("/ycfs/yos.cfg"); drop("/ycfs/yos.units"); reset_globals(); cs_init(&g_cfg); fmz_set_binary(0); dbg_len = 0; dbg_all[0] = 0; } while (0)
    { FRESH(); cfg_load(); expect(!fmz_is_binary(), "no files at all: decimal");
      cfg_save(); expect(conf() && strstr(conf(), "\nunits=dec\n"), "the first save writes units=dec");
      FRESH(); put("/ycfs/yos.conf", "version=1\nunits=bin\n#end\n", 25); cfg_load();
      expect(fmz_is_binary() && !strstr(dbg_all, "migrated yos.units"), "units=bin in yos.conf: binary, nothing migrated");
      FRESH(); put("/ycfs/yos.conf", "version=1\nunits=BIN\n#end\n", 25); cfg_load(); expect(fmz_is_binary(), "units=BIN (any case) is binary");
      FRESH(); put("/ycfs/yos.conf", "version=1\nunits=dec\n#end\n", 25); put("/ycfs/yos.units", "b", 1); cfg_load();
      expect(!fmz_is_binary() && !strstr(dbg_all, "migrated yos.units"), "the key wins: units=dec with an old yos.units saying binary stays decimal, no migration");
      FRESH(); put("/ycfs/yos.conf", "version=1\nunits=banana\n#end\n", 28); cfg_load(); expect(!fmz_is_binary(), "an unreadable value falls back to decimal (and the old file is not consulted: the key exists)");
      cfg_save(); expect(conf() && strstr(conf(), "\nunits=dec\n") && !strstr(conf(), "banana"), "...and the next save repairs it to units=dec");
      FRESH(); put("/ycfs/yos.conf", "version=1\naccent=444444\n#end\n", 29); put("/ycfs/yos.units", "b", 1); cfg_load();
      expect(fmz_is_binary() && cfg_accent == 0x444444 && strstr(dbg_all, "[cfg] migrated yos.units to yos.conf"), "yos.conf without a units key + old yos.units 'b': binary, migration logged, other keys intact");
      { int ns = n_saved; cfg_save(); expect(n_saved == ns + 1 && strstr(conf(), "\nunits=bin\n") && strstr(conf(), "\naccent=444444\n"), "the migration is written at the next save (units=bin next to the old keys)"); }
      expect(get("/ycfs/yos.units") && get("/ycfs/yos.units")->len == 1 && get("/ycfs/yos.units")->data[0] == 'b', "the old file is left untouched");
      drop("/ycfs/yos.units"); reset_globals(); cs_init(&g_cfg); fmz_set_binary(0); cfg_load(); expect(fmz_is_binary(), "with the old file gone the choice still comes back from yos.conf");
      FRESH(); put("/ycfs/yos.units", "d", 1); cfg_load(); expect(!fmz_is_binary() && strstr(dbg_all, "migrated yos.units"), "no yos.conf, old yos.units 'd': decimal, migrated");
      FRESH(); put("/ycfs/yos.units", "", 0); cfg_load(); expect(!fmz_is_binary() && !strstr(dbg_all, "migrated yos.units"), "an empty old file is ignored (not migrated)");
      FRESH(); cfg_load(); cfg_save(); put("/ycfs/yos.units", "d", 1);
      { int ns = n_saved; units_set(1, 1); expect(fmz_is_binary() && n_saved == ns + 1 && strstr(conf(), "\nunits=bin\n"), "units_set(binary, save) writes yos.conf with units=bin (one write)");
        expect(get("/ycfs/yos.units")->len == 1 && get("/ycfs/yos.units")->data[0] == 'd', "...and never touches the old yos.units file");
        units_set(1, 1); expect(n_saved == ns + 1, "choosing the same units again writes nothing");
        units_set(0, 1); expect(!fmz_is_binary() && n_saved == ns + 2 && strstr(conf(), "\nunits=dec\n"), "switching back is one more write: units=dec");
        units_set(1, 0); expect(fmz_is_binary() && n_saved == ns + 2, "units_set(.., 0) changes the state without writing"); }
      units_set(1, 1); reset_globals(); cs_init(&g_cfg); fmz_set_binary(0); cfg_load(); expect(fmz_is_binary(), "units chosen in this session come back after a restart (key beats the stale old file 'd')"); }
#undef FRESH
    printf("%d checks\n", checks);
    return failures != 0;
}
