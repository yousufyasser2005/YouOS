/*
 * GIF87a / GIF89a decoder with animation. Freestanding: no libc, no allocation.
 * The includer typedefs u8/u16/u32 first, as for png_decoder.h.
 *
 * Frames are composed onto a caller canvas of width*height RGBA pixels (same
 * byte order as png_decoder.h output). Alpha is 0 where nothing was drawn.
 *
 *   static gif_t g;                          about 17 KB, keep it off the stack
 *   gif_open(&g, data, len, max_w, max_h);   then size the canvas from g.width/height
 *   while (gif_next_frame(&g, canvas, saved, &delay_ms) == GIF_OK) show it
 *   gif_rewind(&g);                          to loop
 *
 * saved is a second canvas-sized buffer for "restore to previous" frames. It may
 * be NULL; such frames then stay on the canvas.
 */
#ifndef YOUOS_GIF_H
#define YOUOS_GIF_H

enum {
    GIF_OK = 0,
    GIF_END,                       /* no more frames */
    GIF_ERR_SIG,
    GIF_ERR_TOO_LARGE,
    GIF_ERR_CORRUPT,               /* includes a cut-off file */
    GIF_ERR_NO_PALETTE
};

#define GIF_CODES 4096

typedef struct {
    const u8* data;
    u32 len, pos, first_block;
    u32 width, height, max_w, max_h;
    const u8* global_pal;
    u32 global_n;
    u32 loops;                     /* NETSCAPE loop count; 0 = for ever, 1 = none given */
    u32 frames;                    /* frames returned since the last rewind */
    u8  dispose;                   /* what to do with the previous frame's area */
    u32 dx, dy, dw, dh;
    u16 prefix[GIF_CODES];
    u8  suffix[GIF_CODES];
    u8  stack[GIF_CODES + 1];
} gif_t;

static const char* gif_error_str(int e) {
    switch (e) {
        case GIF_OK: return "ok";
        case GIF_END: return "no more frames";
        case GIF_ERR_SIG: return "not a GIF file";
        case GIF_ERR_TOO_LARGE: return "image too large for viewer";
        case GIF_ERR_CORRUPT: return "the GIF is damaged or cut off";
        case GIF_ERR_NO_PALETTE: return "the GIF has no colour table";
        default: return "unknown error";
    }
}

static u32 gif_le16(const u8* p) { return (u32)p[0] | ((u32)p[1] << 8); }

static void gif_rewind(gif_t* g) {
    g->pos = g->first_block;
    g->frames = 0;
}

static int gif_open(gif_t* g, const u8* data, u32 len, u32 max_w, u32 max_h) {
    g->data = data; g->len = len; g->max_w = max_w; g->max_h = max_h;
    g->width = g->height = 0; g->global_pal = 0; g->global_n = 0; g->loops = 1;
    g->first_block = 0;
    gif_rewind(g);
    if (len < 13 || data[0] != 'G' || data[1] != 'I' || data[2] != 'F' || data[3] != '8' ||
        (data[4] != '7' && data[4] != '9') || data[5] != 'a') return GIF_ERR_SIG;
    u32 w = gif_le16(data + 6), h = gif_le16(data + 8);
    if (!w || !h) return GIF_ERR_CORRUPT;
    if (w > max_w || h > max_h) return GIF_ERR_TOO_LARGE;
    g->width = w; g->height = h;
    u32 pos = 13;
    if (data[10] & 0x80) {
        g->global_n = 2u << (data[10] & 7);
        if (g->global_n * 3 > len - pos) return GIF_ERR_CORRUPT;
        g->global_pal = data + pos;
        pos += g->global_n * 3;
    }
    g->first_block = g->pos = pos;
    return GIF_OK;
}

/* Skip a chain of data sub-blocks including its zero terminator. */
static int gif_skip_blocks(gif_t* g) {
    for (;;) {
        if (g->pos >= g->len) return GIF_ERR_CORRUPT;
        u32 n = g->data[g->pos++];
        if (!n) return GIF_OK;
        if (n > g->len - g->pos) { g->pos = g->len; return GIF_ERR_CORRUPT; }
        g->pos += n;
    }
}

typedef struct { u32 acc, bits, left; } gif_bits_t;

static int gif_code(gif_t* g, gif_bits_t* b, u32 width) {
    while (b->bits < width) {
        if (!b->left) {
            if (g->pos >= g->len || !g->data[g->pos]) return -1;
            b->left = g->data[g->pos++];
        }
        if (g->pos >= g->len) return -1;
        b->acc |= (u32)g->data[g->pos++] << b->bits;
        b->bits += 8;
        b->left--;
    }
    u32 code = b->acc & ((1u << width) - 1);
    b->acc >>= width;
    b->bits -= width;
    return (int)code;
}

typedef struct {
    u8* canvas;
    const u8* pal;
    u32 pal_n;
    int transparent;               /* index, or -1 */
    u32 fx, fy, fw, fh;            /* frame area as stored */
    u32 x, y, pass;
    int interlaced;
    u32 remaining;
} gif_draw_t;

static void gif_put(gif_t* g, gif_draw_t* d, u8 index) {
    static const u8 start[4] = { 0, 4, 2, 1 }, step[4] = { 8, 8, 4, 2 };
    u32 cx = d->fx + d->x, cy = d->fy + d->y;
    if (cx < g->width && cy < g->height && (int)index != d->transparent && index < d->pal_n) {
        u8* p = d->canvas + (cy * g->width + cx) * 4;
        p[0] = d->pal[index * 3]; p[1] = d->pal[index * 3 + 1]; p[2] = d->pal[index * 3 + 2];
        p[3] = 255;
    }
    d->remaining--;
    if (++d->x < d->fw) return;
    d->x = 0;
    if (!d->interlaced) { d->y++; return; }
    d->y += step[d->pass];
    while (d->y >= d->fh && d->pass < 3) d->y = start[++d->pass];
}

static int gif_lzw(gif_t* g, gif_draw_t* d) {
    if (g->pos >= g->len) return GIF_ERR_CORRUPT;
    u32 min = g->data[g->pos++];
    if (min < 2 || min > 8) return GIF_ERR_CORRUPT;
    u32 clear = 1u << min, eoi = clear + 1;
    u32 next = clear + 2, width = min + 1;
    int prev = -1;
    u8 first = 0;
    gif_bits_t bits = { 0, 0, 0 };

    while (d->remaining) {
        int got = gif_code(g, &bits, width);
        if (got < 0) break;
        u32 code = (u32)got;
        if (code == clear) { next = clear + 2; width = min + 1; prev = -1; continue; }
        if (code == eoi) break;
        if (prev < 0) {
            if (code >= clear) return GIF_ERR_CORRUPT;
            first = (u8)code; prev = (int)code;
            gif_put(g, d, first);
            continue;
        }
        if (code > next) return GIF_ERR_CORRUPT;
        u32 in = code, n = 0;
        if (code == next) { g->stack[n++] = first; code = (u32)prev; }
        while (code >= clear) {    /* prefix[c] < c, so this ends */
            g->stack[n++] = g->suffix[code];
            code = g->prefix[code];
        }
        first = (u8)code;
        g->stack[n++] = first;
        if (next < GIF_CODES) {
            g->prefix[next] = (u16)prev;
            g->suffix[next] = first;
            next++;
            if (next == (1u << width) && width < 12) width++;
        }
        prev = (int)in;
        while (n && d->remaining) gif_put(g, d, g->stack[--n]);
    }

    /* drop whatever is left of the image data */
    g->pos += bits.left < g->len - g->pos ? bits.left : g->len - g->pos;
    int rc = gif_skip_blocks(g);
    return d->remaining ? GIF_ERR_CORRUPT : rc;
}

/* Copy or clear the previous frame's area (already clipped to the canvas). */
static void gif_area(gif_t* g, u8* dst, const u8* src) {
    for (u32 y = g->dy; y < g->dy + g->dh; y++)
        for (u32 i = (y * g->width + g->dx) * 4, end = i + g->dw * 4; i < end; i++)
            dst[i] = src ? src[i] : 0;
}

/* Compose the next frame onto canvas. On GIF_ERR_CORRUPT the canvas may hold a
 * partly drawn frame. delay_ms may be NULL. */
static int gif_next_frame(gif_t* g, u8* canvas, u8* saved, u32* delay_ms) {
    u32 delay = 0;
    u8 dispose = 0;
    int transparent = -1;

    for (;;) {
        if (g->pos >= g->len) return GIF_ERR_CORRUPT;
        u8 tag = g->data[g->pos++];
        if (tag == 0x3B) { g->pos--; return g->frames ? GIF_END : GIF_ERR_CORRUPT; }
        if (tag == 0x21) {
            if (g->pos >= g->len) return GIF_ERR_CORRUPT;
            u8 label = g->data[g->pos++];
            const u8* p = g->data + g->pos;
            u32 have = g->len - g->pos;
            if (label == 0xF9 && have >= 6 && p[0] == 4) {
                dispose = (p[1] >> 2) & 7;
                delay = gif_le16(p + 2) * 10;
                transparent = (p[1] & 1) ? p[4] : -1;
            } else if (label == 0xFF && have >= 16 && p[0] == 11 && p[12] == 3 && p[13] == 1) {
                const char* id = "NETSCAPE2.0";
                u32 i = 0;
                while (i < 11 && p[1 + i] == (u8)id[i]) i++;
                if (i == 11) g->loops = gif_le16(p + 14);
            }
            if (gif_skip_blocks(g) != GIF_OK) return GIF_ERR_CORRUPT;
            continue;
        }
        if (tag != 0x2C || g->len - g->pos < 9) return GIF_ERR_CORRUPT;

        const u8* p = g->data + g->pos;
        g->pos += 9;
        gif_draw_t d;
        d.canvas = canvas;
        d.fx = gif_le16(p); d.fy = gif_le16(p + 2);
        d.fw = gif_le16(p + 4); d.fh = gif_le16(p + 6);
        if (!d.fw || !d.fh) return GIF_ERR_CORRUPT;
        if (d.fw > g->max_w || d.fh > g->max_h) return GIF_ERR_TOO_LARGE;
        d.pal = g->global_pal; d.pal_n = g->global_n;
        if (p[8] & 0x80) {
            d.pal_n = 2u << (p[8] & 7);
            if (d.pal_n * 3 > g->len - g->pos) return GIF_ERR_CORRUPT;
            d.pal = g->data + g->pos;
            g->pos += d.pal_n * 3;
        }
        if (!d.pal) return GIF_ERR_NO_PALETTE;
        d.transparent = transparent;
        d.interlaced = (p[8] >> 6) & 1;
        d.x = d.y = d.pass = 0;
        d.remaining = d.fw * d.fh;

        if (!g->frames) {
            for (u32 i = 0; i < g->width * g->height * 4; i++) canvas[i] = 0;
        } else if (g->dispose == 2) {
            gif_area(g, canvas, 0);
        } else if (g->dispose == 3 && saved) {
            gif_area(g, canvas, saved);
        }
        g->dispose = dispose;
        g->dx = d.fx < g->width ? d.fx : g->width;
        g->dy = d.fy < g->height ? d.fy : g->height;
        g->dw = d.fw < g->width - g->dx ? d.fw : g->width - g->dx;
        g->dh = d.fh < g->height - g->dy ? d.fh : g->height - g->dy;
        if (dispose == 3 && saved) gif_area(g, saved, canvas);

        int rc = gif_lzw(g, &d);
        if (rc != GIF_OK) return rc;
        g->frames++;
        if (delay_ms) *delay_ms = delay <= 10 ? 100 : delay;   /* as browsers do */
        return GIF_OK;
    }
}

#endif /* YOUOS_GIF_H */
