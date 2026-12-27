/*
 * WebP decoder, lossless (VP8L) only so far. Lossy (VP8) and animation are
 * reported as unsupported. Freestanding, integer only, no allocation; the
 * includer typedefs u8/u16/u32 first.
 *
 *   webp_info_t i = webp_decode_ex(data, len, rgba, scratch, cap, max_w, max_h);
 *
 * rgba needs max_w*max_h*4 bytes (same byte order as png_decoder.h output).
 * scratch needs WEBP_SCRATCH_FOR(max_w, max_h) and must be 4-byte aligned.
 */
#ifndef YOUOS_WEBP_H
#define YOUOS_WEBP_H

/* working pixels, the transform and meta-code images, and the prefix codes */
#define WEBP_SCRATCH_FOR(W, H) (5u * (W) * (H) + 4u * 1024u * 1024u)

enum {
    WEBP_OK = 0,
    WEBP_ERR_SIG,
    WEBP_ERR_TRUNCATED,
    WEBP_ERR_CORRUPT,
    WEBP_ERR_TOO_LARGE,
    WEBP_ERR_NOMEM,
    WEBP_ERR_LOSSY,
    WEBP_ERR_ANIMATED
};

typedef struct { u32 width, height; u8 error; } webp_info_t;

static const char* webp_error_str(u8 e) {
    switch (e) {
        case WEBP_OK: return "ok";
        case WEBP_ERR_SIG: return "not a WebP file";
        case WEBP_ERR_TRUNCATED: return "the WebP file is cut off";
        case WEBP_ERR_CORRUPT: return "the WebP file is damaged";
        case WEBP_ERR_TOO_LARGE: return "image too large for viewer";
        case WEBP_ERR_NOMEM: return "the image needs too much memory";
        case WEBP_ERR_LOSSY: return "lossy WebP is not supported yet";
        case WEBP_ERR_ANIMATED: return "animated WebP is not supported yet";
        default: return "unknown error";
    }
}

typedef struct { u16 count[16]; u16* symbol; u16 only; u8 single; } webp__code_t;
typedef struct { webp__code_t code[5]; } webp__group_t;   /* green, red, blue, alpha, distance */

typedef struct {
    const u8* data; u32 len, pos;
    u32 acc, bits;
    u8 eof;
    u8* scratch; u32 cap, used;
    int error;
} webp__ctx_t;

static void* webp__alloc(webp__ctx_t* c, u32 n) {
    u32 at = (c->used + 7u) & ~7u;
    if (at > c->cap || n > c->cap - at) { c->error = WEBP_ERR_NOMEM; return 0; }
    c->used = at + n;
    return c->scratch + at;
}

/* n <= 24 bits, least significant first. Past the end reads zeros. */
static u32 webp__bits(webp__ctx_t* c, u32 n) {
    while (c->bits < n) {
        u32 b = 0;
        if (c->pos < c->len) b = c->data[c->pos++];
        else c->eof = 1;
        c->acc |= b << c->bits;
        c->bits += 8;
    }
    u32 v = c->acc & ((1u << n) - 1);
    c->acc >>= n;
    c->bits -= n;
    return v;
}

/* ------------------------------ prefix codes ------------------------------ */

/* Canonical code from lengths. The code must be complete, or have one symbol
 * (which then takes no bits). */
static int webp__build(webp__ctx_t* c, webp__code_t* h, const u8* lens, u32 n) {
    u32 used = 0, last = 0;
    for (int i = 0; i < 16; i++) h->count[i] = 0;
    for (u32 i = 0; i < n; i++) if (lens[i]) { h->count[lens[i]]++; used++; last = i; }
    h->single = used == 1;
    h->only = (u16)last;
    h->symbol = 0;
    if (!used) return c->error = WEBP_ERR_CORRUPT;
    if (used == 1) return 0;
    int left = 1;
    for (int l = 1; l < 16; l++) {
        left = left * 2 - h->count[l];       /* once negative it stays negative */
    }
    if (left) return c->error = WEBP_ERR_CORRUPT;
    h->symbol = (u16*)webp__alloc(c, used * 2);
    if (!h->symbol) return c->error;
    u32 offs[16];
    offs[1] = 0;
    for (int l = 1; l < 15; l++) offs[l + 1] = offs[l] + h->count[l];
    for (u32 i = 0; i < n; i++) if (lens[i]) h->symbol[offs[lens[i]]++] = (u16)i;
    return 0;
}

static u32 webp__symbol(webp__ctx_t* c, const webp__code_t* h) {
    if (h->single) return h->only;
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)webp__bits(c, 1);
        int count = h->count[l];
        if (code - first < count) return h->symbol[index + code - first];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    c->error = WEBP_ERR_CORRUPT;              /* not reached: codes are complete */
    return 0;
}

#define WEBP__GREEN_MAX (256 + 24 + 2048)

static int webp__read_code(webp__ctx_t* c, webp__code_t* h, u32 alphabet) {
    static const u8 order[19] = { 17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
    u8 lens[WEBP__GREEN_MAX];
    for (u32 i = 0; i < alphabet; i++) lens[i] = 0;

    if (webp__bits(c, 1)) {                       /* one or two symbols, spelled out */
        u32 two = webp__bits(c, 1);
        u32 wide = webp__bits(c, 1);
        u32 s = webp__bits(c, wide ? 8 : 1);
        if (s >= alphabet) return c->error = WEBP_ERR_CORRUPT;
        lens[s] = 1;
        if (two) {
            s = webp__bits(c, 8);
            if (s >= alphabet) return c->error = WEBP_ERR_CORRUPT;
            lens[s] = 1;
        }
        return webp__build(c, h, lens, alphabet);
    }

    u8 clens[19];
    for (int i = 0; i < 19; i++) clens[i] = 0;
    u32 ncodes = 4 + webp__bits(c, 4);
    for (u32 i = 0; i < ncodes; i++) clens[order[i]] = (u8)webp__bits(c, 3);
    u32 mark = c->used;
    webp__code_t lc;
    if (webp__build(c, &lc, clens, 19)) return c->error;

    u32 budget = alphabet;
    if (webp__bits(c, 1)) {
        u32 nbits = 2 + 2 * webp__bits(c, 3);
        budget = 2 + webp__bits(c, nbits);
        if (budget > alphabet) return c->error = WEBP_ERR_CORRUPT;
    }
    u8 prev = 8;
    for (u32 s = 0; s < alphabet && budget; budget--) {
        u32 v = webp__symbol(c, &lc);
        if (v < 16) {
            lens[s++] = (u8)v;
            if (v) prev = (u8)v;
            continue;
        }
        u32 rep = v == 16 ? 3 + webp__bits(c, 2) : v == 17 ? 3 + webp__bits(c, 3)
                                                            : 11 + webp__bits(c, 7);
        u8 val = v == 16 ? prev : 0;
        if (rep > alphabet - s) return c->error = WEBP_ERR_CORRUPT;
        while (rep--) lens[s++] = val;
    }
    c->used = mark;                               /* drop the length code */
    return webp__build(c, h, lens, alphabet);
}

/* ------------------------------ image data ------------------------------ */

/* Value of a length or distance prefix symbol. */
static u32 webp__extend(webp__ctx_t* c, u32 sym) {
    if (sym < 4) return sym + 1;
    u32 extra = (sym - 2) >> 1;
    return ((2 + (sym & 1)) << extra) + webp__bits(c, extra) + 1;
}

/* Distance codes 1..120 name nearby pixels: high nibble rows up, low nibble
 * 8 minus the column offset. */
static const u8 webp__near[120] = {
    0x18,0x07,0x17,0x19,0x28,0x06,0x27,0x29,0x16,0x1a,0x26,0x2a,0x38,0x05,0x37,0x39,0x15,0x1b,0x36,0x3a,
    0x25,0x2b,0x48,0x04,0x47,0x49,0x14,0x1c,0x35,0x3b,0x46,0x4a,0x24,0x2c,0x58,0x45,0x4b,0x34,0x3c,0x03,
    0x57,0x59,0x13,0x1d,0x56,0x5a,0x23,0x2d,0x44,0x4c,0x55,0x5b,0x33,0x3d,0x68,0x02,0x67,0x69,0x12,0x1e,
    0x66,0x6a,0x22,0x2e,0x54,0x5c,0x43,0x4d,0x65,0x6b,0x32,0x3e,0x78,0x01,0x77,0x79,0x53,0x5d,0x11,0x1f,
    0x64,0x6c,0x42,0x4e,0x76,0x7a,0x21,0x2f,0x75,0x7b,0x31,0x3f,0x63,0x6d,0x52,0x5e,0x00,0x74,0x7c,0x41,
    0x4f,0x10,0x20,0x62,0x6e,0x30,0x73,0x7d,0x51,0x5f,0x40,0x72,0x7e,0x61,0x6f,0x50,0x71,0x7f,0x60,0x70
};

static u32 webp__sub(u32 size, u32 bits) { return (size + (1u << bits) - 1) >> bits; }

/* Decode a w x h entropy coded image into px. Only the main image (top) may use
 * several groups of codes. Working memory is released before returning. */
static int webp__image(webp__ctx_t* c, u32 w, u32 h, u32* px, int top) {
    u32 mark = c->used;
    u32 cache_bits = 0, cache_size = 0;
    u32* cache = 0;
    if (webp__bits(c, 1)) {
        cache_bits = webp__bits(c, 4);
        if (cache_bits < 1 || cache_bits > 11) return c->error = WEBP_ERR_CORRUPT;
        cache_size = 1u << cache_bits;
        cache = (u32*)webp__alloc(c, cache_size * 4);
        if (!cache) return c->error;
        for (u32 i = 0; i < cache_size; i++) cache[i] = 0;
    }

    u32 meta_bits = 0, meta_w = 0, ngroups = 1;
    u32* meta = 0;
    if (top && webp__bits(c, 1)) {
        meta_bits = 2 + webp__bits(c, 3);
        meta_w = webp__sub(w, meta_bits);
        u32 n = meta_w * webp__sub(h, meta_bits);
        meta = (u32*)webp__alloc(c, n * 4);
        if (!meta) return c->error;
        if (webp__image(c, meta_w, webp__sub(h, meta_bits), meta, 0)) return c->error;
        for (u32 i = 0; i < n; i++) {
            meta[i] = (meta[i] >> 8) & 0xFFFF;
            if (meta[i] >= ngroups) ngroups = meta[i] + 1;
        }
    }

    webp__group_t* groups = (webp__group_t*)webp__alloc(c, ngroups * (u32)sizeof(webp__group_t));
    if (!groups) return c->error;
    for (u32 g = 0; g < ngroups; g++) {
        static const u16 size[5] = { 256 + 24, 256, 256, 256, 40 };
        for (int k = 0; k < 5; k++) {
            if (webp__read_code(c, &groups[g].code[k], size[k] + (k ? 0 : cache_size))) return c->error;
            if (c->eof) return c->error = WEBP_ERR_TRUNCATED;
        }
    }

    u32 total = w * h, i = 0, x = 0, y = 0;
    while (i < total) {
        const webp__group_t* g = &groups[meta ? meta[(y >> meta_bits) * meta_w + (x >> meta_bits)] : 0];
        u32 s = webp__symbol(c, &g->code[0]);
        u32 count = 1, dist = 0, argb = 0;
        if (s < 256) {
            u32 r = webp__symbol(c, &g->code[1]);
            u32 b = webp__symbol(c, &g->code[2]);
            u32 a = webp__symbol(c, &g->code[3]);
            argb = (a << 24) | (r << 16) | (s << 8) | b;
        } else if (s < 256 + 24) {
            count = webp__extend(c, s - 256);
            u32 d = webp__extend(c, webp__symbol(c, &g->code[4]));
            if (d > 120) {
                dist = d - 120;
            } else {
                u32 e = webp__near[d - 1];
                int v = (int)((e >> 4) * w) + 8 - (int)(e & 15);
                dist = v < 1 ? 1 : (u32)v;
            }
            if (dist > i || count > total - i) return c->error = WEBP_ERR_CORRUPT;
        } else {
            argb = cache[s - 256 - 24];           /* s < 280 + cache_size */
        }
        if (c->eof) return c->error = WEBP_ERR_TRUNCATED;
        while (count--) {
            u32 v = dist ? px[i - dist] : argb;
            px[i++] = v;
            if (cache) cache[(0x1e35a7bdu * v) >> (32 - cache_bits)] = v;
            if (++x == w) { x = 0; y++; }
        }
    }
    c->used = mark;
    return 0;
}

/* ------------------------------ transforms ------------------------------ */

static u32 webp__add(u32 a, u32 b) {          /* per channel, modulo 256 */
    return (((a & 0xFF00FF00u) + (b & 0xFF00FF00u)) & 0xFF00FF00u) |
           (((a & 0x00FF00FFu) + (b & 0x00FF00FFu)) & 0x00FF00FFu);
}
static u32 webp__avg(u32 a, u32 b) { return (a & b) + (((a ^ b) & 0xFEFEFEFEu) >> 1); }
static int webp__clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

static u32 webp__predict(u32 mode, u32 l, u32 t, u32 tr, u32 tl) {
    u32 out = 0;
    switch (mode) {
        case 1: return l;
        case 2: return t;
        case 3: return tr;
        case 4: return tl;
        case 5: return webp__avg(webp__avg(l, tr), t);
        case 6: return webp__avg(l, tl);
        case 7: return webp__avg(l, t);
        case 8: return webp__avg(tl, t);
        case 9: return webp__avg(t, tr);
        case 10: return webp__avg(webp__avg(l, tl), webp__avg(t, tr));
        case 11: {
            int pl = 0, pt = 0;
            for (int k = 0; k < 32; k += 8) {
                int cl = (int)((l >> k) & 255), ct = (int)((t >> k) & 255), c = (int)((tl >> k) & 255);
                pl += ct > c ? ct - c : c - ct;
                pt += cl > c ? cl - c : c - cl;
            }
            return pl < pt ? l : t;
        }
        case 12:
        case 13:
            for (int k = 0; k < 32; k += 8) {
                int cl = (int)((l >> k) & 255), ct = (int)((t >> k) & 255), c = (int)((tl >> k) & 255);
                int v;
                if (mode == 12) v = cl + ct - c;
                else { int a = (cl + ct) / 2; v = a + (a - c) / 2; }
                out |= (u32)webp__clamp(v) << k;
            }
            return out;
        default: return 0xFF000000u;          /* 0, and the unused 14 and 15 */
    }
}

typedef struct { u32 type, bits, width; u32* data; u32 ncolors; } webp__transform_t;

static void webp__unpredict(const webp__transform_t* t, u32* px, u32 h) {
    u32 w = t->width, sw = webp__sub(w, t->bits);
    for (u32 y = 0; y < h; y++) {
        for (u32 x = 0; x < w; x++) {
            u32 i = y * w + x, p;
            if (!y) p = x ? px[i - 1] : 0xFF000000u;
            else if (!x) p = px[i - w];
            else {
                u32 mode = (t->data[(y >> t->bits) * sw + (x >> t->bits)] >> 8) & 15;
                /* right of the last column is the first pixel of this row */
                p = webp__predict(mode, px[i - 1], px[i - w], px[i - w + 1], px[i - w - 1]);
            }
            px[i] = webp__add(px[i], p);
        }
    }
}

static int webp__delta(u32 t, u32 v) { return ((int)(signed char)t * (int)(signed char)v) >> 5; }

static void webp__uncolor(const webp__transform_t* t, u32* px, u32 h) {
    u32 w = t->width, sw = webp__sub(w, t->bits);
    for (u32 y = 0; y < h; y++) {
        for (u32 x = 0; x < w; x++) {
            u32 m = t->data[(y >> t->bits) * sw + (x >> t->bits)];
            u32 v = px[y * w + x], g = (v >> 8) & 255;
            u32 r = (u32)((int)((v >> 16) & 255) + webp__delta(m & 255, g)) & 255;
            u32 b = (u32)((int)(v & 255) + webp__delta((m >> 8) & 255, g)
                                          + webp__delta((m >> 16) & 255, r)) & 255;
            px[y * w + x] = (v & 0xFF00FF00u) | (r << 16) | b;
        }
    }
}

/* Palette indices, several to a pixel for small palettes, widened in place.
 * Works backwards: a destination is never before its source. */
static void webp__unindex(const webp__transform_t* t, u32* px, u32 h) {
    u32 w = t->width, sw = webp__sub(w, t->bits);
    u32 per = 8u >> t->bits, mask = (1u << t->bits) - 1;
    for (u32 y = h; y-- > 0; ) {
        for (u32 x = w; x-- > 0; ) {
            u32 g = (px[y * sw + (x >> t->bits)] >> 8) & 255;
            u32 n = (g >> (per * (x & mask))) & ((1u << per) - 1);
            px[y * w + x] = n < t->ncolors ? t->data[n] : 0;
        }
    }
}

static int webp__lossless(webp__ctx_t* c, u32 w, u32 h, u32* px) {
    webp__transform_t tr[4];
    u32 ntr = 0, seen = 0, xsize = w;
    while (webp__bits(c, 1)) {
        webp__transform_t* t = &tr[ntr];
        t->type = webp__bits(c, 2);
        if (seen & (1u << t->type)) return c->error = WEBP_ERR_CORRUPT;
        seen |= 1u << t->type;                 /* so ntr stays at most 4 */
        ntr++;
        t->width = xsize; t->bits = 0; t->data = 0; t->ncolors = 0;
        if (t->type < 2) {
            t->bits = 2 + webp__bits(c, 3);
            u32 sw = webp__sub(xsize, t->bits), sh = webp__sub(h, t->bits);
            t->data = (u32*)webp__alloc(c, sw * sh * 4);
            if (!t->data || webp__image(c, sw, sh, t->data, 0)) return c->error;
        } else if (t->type == 3) {
            t->ncolors = 1 + webp__bits(c, 8);
            t->data = (u32*)webp__alloc(c, t->ncolors * 4);
            if (!t->data || webp__image(c, t->ncolors, 1, t->data, 0)) return c->error;
            for (u32 i = 1; i < t->ncolors; i++) t->data[i] = webp__add(t->data[i], t->data[i - 1]);
            t->bits = t->ncolors <= 2 ? 3 : t->ncolors <= 4 ? 2 : t->ncolors <= 16 ? 1 : 0;
            xsize = webp__sub(xsize, t->bits);
        }
    }
    if (webp__image(c, xsize, h, px, 1)) return c->error;
    while (ntr--) {
        const webp__transform_t* t = &tr[ntr];
        if (t->type == 0) webp__unpredict(t, px, h);
        else if (t->type == 1) webp__uncolor(t, px, h);
        else if (t->type == 2) {
            for (u32 i = 0; i < t->width * h; i++) {
                u32 g = (px[i] >> 8) & 255;
                px[i] = webp__add(px[i], (g << 16) | g);
            }
        } else webp__unindex(t, px, h);
    }
    return 0;
}

/* ------------------------------ container ------------------------------ */

static u32 webp__le32(const u8* p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}
static int webp__is(const u8* p, const char* s) {
    return p[0] == (u8)s[0] && p[1] == (u8)s[1] && p[2] == (u8)s[2] && p[3] == (u8)s[3];
}

static webp_info_t webp_decode_ex(const u8* data, u32 len, u8* out_rgba, u8* scratch, u32 cap,
                                  u32 max_w, u32 max_h) {
    webp_info_t info; info.width = 0; info.height = 0; info.error = WEBP_OK;
#define WEBP_FAIL(e) do { info.error = (u8)(e); return info; } while (0)
    if (len < 12 || !webp__is(data, "RIFF") || !webp__is(data + 8, "WEBP")) WEBP_FAIL(WEBP_ERR_SIG);

    const u8* body = 0;
    u32 body_len = 0;
    for (u32 at = 12; len - at >= 8; ) {
        const u8* id = data + at;
        u32 n = webp__le32(data + at + 4);
        if (webp__is(id, "ANIM") || webp__is(id, "ANMF")) WEBP_FAIL(WEBP_ERR_ANIMATED);
        if (webp__is(id, "VP8 ")) WEBP_FAIL(WEBP_ERR_LOSSY);
        if (n > len - at - 8) WEBP_FAIL(WEBP_ERR_TRUNCATED);
        if (webp__is(id, "VP8L")) { body = id + 8; body_len = n; break; }
        u32 step = 8 + n + (n & 1);                /* chunks are padded to even */
        if (step > len - at) break;
        at += step;
    }
    if (!body) WEBP_FAIL(WEBP_ERR_TRUNCATED);
    if (body_len < 5 || body[0] != 0x2F) WEBP_FAIL(WEBP_ERR_CORRUPT);

    webp__ctx_t c;
    c.data = body; c.len = body_len; c.pos = 1; c.acc = 0; c.bits = 0; c.eof = 0;
    c.scratch = scratch; c.cap = cap; c.used = 0; c.error = 0;
    u32 w = webp__bits(&c, 14) + 1;
    u32 h = webp__bits(&c, 14) + 1;
    webp__bits(&c, 1);                             /* "has alpha" is only a hint */
    if (webp__bits(&c, 3)) WEBP_FAIL(WEBP_ERR_CORRUPT);
    if (w > max_w || h > max_h) WEBP_FAIL(WEBP_ERR_TOO_LARGE);

    u32* px = (u32*)webp__alloc(&c, w * h * 4);
    if (!px || webp__lossless(&c, w, h, px)) WEBP_FAIL(c.error);
    for (u32 i = 0; i < w * h; i++) {
        u32 v = px[i];
        out_rgba[i * 4] = (u8)(v >> 16);
        out_rgba[i * 4 + 1] = (u8)(v >> 8);
        out_rgba[i * 4 + 2] = (u8)v;
        out_rgba[i * 4 + 3] = (u8)(v >> 24);
    }
    info.width = w;
    info.height = h;
    return info;
#undef WEBP_FAIL
}

#endif /* YOUOS_WEBP_H */
