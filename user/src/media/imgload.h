/*
 * Load a JPEG, PNG, GIF or lossless WebP for showing: memory is sized to the picture (malloc),
 * big pictures are averaged down to fit a box, and only the fitted copy is
 * kept. The includer typedefs u8/u16/u32/u64/s64 and links malloc/free.
 *
 *   imgload_t im;  const char* why = img_load(file, len, box_w, box_h, &im);
 *   if (!why) { ... im.px: im.w * im.h pixels 0x00RRGGBB ... free(im.px); }
 */
#ifndef YOUOS_IMGLOAD_H
#define YOUOS_IMGLOAD_H

#include <stddef.h>
#include "jpeg_full.h"
#include "png_full.h"
#include "gif.h"
#include "webp.h"

void* malloc(size_t n);            /* lib/heap.h on YouOS, libc in host tests */
void  free(void* p);

#define IMG_MAX_W 4096u
#define IMG_MAX_H 4096u
#define IMG_MAX_PIXELS (4096u * 3072u)
#define IMG_BACKGROUND 0x0D1117u   /* shows through transparency */
#define IMG_GIF_W 1920u            /* an animation is re-drawn all the time: keep it moderate */
#define IMG_GIF_H 1080u

typedef struct { u32* px; u32 w, h, full_w, full_h; } imgload_t;

static u32 img_be16(const u8* p) { return ((u32)p[0] << 8) | p[1]; }

/* Size from the header, and the scratch the decoder will need. */
static const char* img_probe(const u8* d, u32 len, u32* w, u32* h, u64* scratch) {
    if (len >= 33 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G') {
        *w = png_be32(d + 16); *h = png_be32(d + 20);
        u32 depth = d[24], type = d[25];
        u32 ch = type == 2 ? 3 : type == 4 ? 2 : type == 6 ? 4 : 1;
        if (!*w || !*h || depth > 16) return "damaged PNG header";
        if (*w > IMG_MAX_W || *h > IMG_MAX_H) return "picture is too large";
        /* unpacked rows (Adam7 adds a few bytes per row) and the joined data */
        *scratch = ((u64)*w * ch * depth / 8 + 1) * *h + 8ull * *h + 64 + len;
        return 0;
    }
    if (len >= 4 && d[0] == 0xFF && d[1] == 0xD8) {
        for (u32 at = 2; at + 9 < len; ) {
            if (d[at] != 0xFF) return "damaged JPEG";
            u8 m = d[at + 1];
            if (m == 0xFF) { at++; continue; }
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
                *h = img_be16(d + at + 5); *w = img_be16(d + at + 7);
                if (!*w || !*h) return "damaged JPEG";
                if (*w > IMG_MAX_W || *h > IMG_MAX_H) return "picture is too large";
                *scratch = m == 0xC2 ? JPEGX_SCRATCH_FOR(*w, *h) : JPEG_SCRATCH_FOR(*w, *h) * 2ull;
                return 0;                   /* baseline 4:4:4 needs 6 bytes a pixel */
            }
            at += 2 + img_be16(d + at + 2);
        }
        return "damaged JPEG";
    }
    if (len >= 10 && d[0] == 'G' && d[1] == 'I' && d[2] == 'F') {
        *w = gif_le16(d + 6); *h = gif_le16(d + 8);
        *scratch = 0;
        if (!*w || !*h) return "damaged GIF";
        if (*w > IMG_GIF_W || *h > IMG_GIF_H) return "picture is too large";
        return 0;
    }
    if (len >= 16 && webp__is(d, "RIFF") && webp__is(d + 8, "WEBP")) {
        for (u32 at = 12; len - at >= 8; ) {
            u32 n = webp__le32(d + at + 4);
            if (webp__is(d + at, "VP8 ")) return webp_error_str(WEBP_ERR_LOSSY);
            if (webp__is(d + at, "ANIM") || webp__is(d + at, "ANMF")) return webp_error_str(WEBP_ERR_ANIMATED);
            if (webp__is(d + at, "VP8L")) {
                if (len - at < 13) break;
                u32 bits = webp__le32(d + at + 9);
                *w = (bits & 0x3FFF) + 1; *h = ((bits >> 14) & 0x3FFF) + 1;
                if (*w > IMG_MAX_W || *h > IMG_MAX_H) return "picture is too large";
                *scratch = WEBP_SCRATCH_FOR((u64)*w, *h);
                return 0;
            }
            if (n > len - at - 8 || (n & 1) + n > len - at - 8) break;
            at += 8 + n + (n & 1);
        }
        return "damaged WebP";
    }
    return "not a picture this viewer knows";
}

/* The largest size with the same shape that fits the box; never enlarged. */
static void img_fit(u32 w, u32 h, u32 bw, u32 bh, u32* ow, u32* oh) {
    *ow = w; *oh = h;
    if (w <= bw && h <= bh) return;
    if ((u64)w * bh > (u64)h * bw) { *ow = bw; *oh = (u32)((u64)h * bw / w); }
    else                           { *oh = bh; *ow = (u32)((u64)w * bh / h); }
    if (!*ow) *ow = 1;
    if (!*oh) *oh = 1;
}

/* Each output pixel is the average of the input pixels it covers. */
static void img_shrink(const u8* rgba, u32 w, u32 h, u32* out, u32 ow, u32 oh) {
    const u8 br = (IMG_BACKGROUND >> 16) & 255, bg = (IMG_BACKGROUND >> 8) & 255, bb = IMG_BACKGROUND & 255;
    for (u32 y = 0; y < oh; y++) {
        u32 y0 = (u32)((u64)y * h / oh), y1 = (u32)((u64)(y + 1) * h / oh);
        for (u32 x = 0; x < ow; x++) {
            u32 x0 = (u32)((u64)x * w / ow), x1 = (u32)((u64)(x + 1) * w / ow);
            u32 r = 0, g = 0, b = 0, n = (x1 - x0) * (y1 - y0);
            for (u32 sy = y0; sy < y1; sy++) {
                const u8* p = rgba + ((u64)sy * w + x0) * 4;
                for (u32 sx = x0; sx < x1; sx++, p += 4) {
                    u32 a = p[3];
                    if (a == 255) { r += p[0]; g += p[1]; b += p[2]; continue; }
                    r += (p[0] * a + br * (255 - a)) / 255;
                    g += (p[1] * a + bg * (255 - a)) / 255;
                    b += (p[2] * a + bb * (255 - a)) / 255;
                }
            }
            out[y * ow + x] = ((r / n) << 16) | ((g / n) << 8) | (b / n);
        }
    }
}

/* 0 on success, else the reason. */
static const char* img_load(const u8* data, u32 len, u32 box_w, u32 box_h, imgload_t* im) {
    u32 w = 0, h = 0;
    u64 need = 0;
    im->px = 0; im->w = im->h = im->full_w = im->full_h = 0;
    const char* why = img_probe(data, len, &w, &h, &need);
    if (why) return why;
    if ((u64)w * h > IMG_MAX_PIXELS) return "picture is too large";

    u8* rgba = (u8*)malloc((size_t)w * h * 4);
    u8* scratch = (u8*)malloc(data[0] == 'G' ? sizeof(gif_t) : (size_t)need);
    if (!rgba || !scratch) { free(rgba); free(scratch); return "not enough memory"; }

    if (data[0] == 'G') {                               /* the first frame */
        gif_t* g = (gif_t*)scratch;
        int rc = gif_open(g, data, len, IMG_GIF_W, IMG_GIF_H);
        if (rc == GIF_OK) rc = gif_next_frame(g, rgba, 0, 0);
        if (rc != GIF_OK) why = gif_error_str(rc);
    } else if (data[0] == 'R') {
        webp_info_t i = webp_decode_ex(data, len, rgba, scratch, (u32)need, w, h);
        if (i.error != WEBP_OK) why = webp_error_str(i.error);
        w = i.width; h = i.height;
    } else if (data[0] == 0xFF) {
        jpeg_info_t i = jpegx_decode_ex(data, len, rgba, scratch, (u32)need, w, h);
        /* a progressive file cut short still has a whole, coarser picture */
        if (i.error != JPEG_OK && !(i.error == JPEG_ERR_TRUNCATED && i.width)) why = jpeg_error_str(i.error);
        w = i.width; h = i.height;
    } else {
        png_info_t i = pngx_decode_ex(data, len, rgba, scratch, (u32)need, w, h);
        if (i.error != PNG_OK) why = pngx_error_str(i.error);
        w = i.width; h = i.height;
    }
    free(scratch);
    if (!why && (!w || !h || !box_w || !box_h)) why = "nothing to show";
    if (!why) {
        u32 ow, oh;
        img_fit(w, h, box_w, box_h, &ow, &oh);
        im->px = (u32*)malloc((size_t)ow * oh * 4);
        if (!im->px) why = "not enough memory";
        else {
            img_shrink(rgba, w, h, im->px, ow, oh);
            im->w = ow; im->h = oh; im->full_w = w; im->full_h = h;
        }
    }
    free(rgba);
    return why;
}

/* ---- GIF animation ---- */

typedef struct {
    u8* file;                      /* owned while running */
    gif_t* g;
    u8 *canvas, *saved;
    u32 plays;                     /* times the whole animation is shown, 0 = for ever */
} imganim_t;

static void img_anim_close(imganim_t* a) {
    free(a->file); free(a->g); free(a->canvas); free(a->saved);
    a->file = 0; a->g = 0; a->canvas = a->saved = 0; a->plays = 0;
}

static int img_anim_running(const imganim_t* a) { return a->g != 0; }

/* Draw the next frame into im (which img_load made from the same file).
 * Returns how long to show it in ms, or 0 when there is nothing more: a still
 * picture, the last repeat, or damage. The animation is then closed. */
static u32 img_anim_step(imganim_t* a, imgload_t* im) {
    if (!a->g) return 0;
    u32 ms = 0;
    int rc = gif_next_frame(a->g, a->canvas, a->saved, &ms);
    if (rc == GIF_END && a->g->frames > 1 && a->plays != 1) {
        if (a->plays) a->plays--;
        gif_rewind(a->g);
        rc = gif_next_frame(a->g, a->canvas, a->saved, &ms);
    }
    if (rc != GIF_OK) { img_anim_close(a); return 0; }
    img_shrink(a->canvas, a->g->width, a->g->height, im->px, im->w, im->h);
    return ms;
}

/* Start animating a file that img_load has just shown. Takes the file buffer
 * over in every case. Returns the first frame's time, 0 if it stays still. */
static u32 img_anim_open(imganim_t* a, u8* file, u32 len, imgload_t* im) {
    img_anim_close(a);
    a->file = file;
    if (len < 6 || file[0] != 'G' || !im->px) { img_anim_close(a); return 0; }
    size_t n = (size_t)im->full_w * im->full_h * 4;
    a->g = (gif_t*)malloc(sizeof(gif_t));
    a->canvas = (u8*)malloc(n);
    a->saved = (u8*)malloc(n);
    if (!a->g || !a->canvas || !a->saved || gif_open(a->g, file, len, IMG_GIF_W, IMG_GIF_H) != GIF_OK) {
        img_anim_close(a);
        return 0;
    }
    u32 ms = img_anim_step(a, im);
    if (a->g) a->plays = a->g->loops == 0 ? 0 : a->g->loops == 1 ? 1 : a->g->loops + 1;
    return ms;
}

#endif /* YOUOS_IMGLOAD_H */
