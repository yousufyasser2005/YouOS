/*
 * DEFLATE as a stream: ask for output a piece at a time, input is pulled
 * through a callback. For data too big for inflate.h's whole-buffer call,
 * whose code tables it reuses. Freestanding; includer typedefs u8/u16/u32/u64.
 *
 *   zinf_init(z, fill, ctx);
 *   while ((n = zinf_read(z, out, sizeof out)) > 0) use n bytes;
 *   n == 0: the stream ended properly.  n < 0: damaged, cut off, or fill failed.
 */
#ifndef YOUOS_INFLATE_STREAM_H
#define YOUOS_INFLATE_STREAM_H

#include "../inflate.h"

/* Put up to cap bytes of compressed data in buf; 0 = no more, < 0 = failed. */
typedef int (*zinf_fill_fn)(void* ctx, u8* buf, u32 cap);

enum { ZINF_HEADER, ZINF_STORED, ZINF_CODED, ZINF_END, ZINF_BAD };

typedef struct {
    zinf_fill_fn fill;
    void* ctx;
    u8 in[4096];
    u32 in_pos, in_len;
    u32 bitbuf, bitcnt;
    int state, last;
    u32 stored, len, dist;         /* what is left of a stored block or a copy */
    u64 total;                     /* bytes produced so far */
    huff_tree_t lit, far;
    u8 window[32768];
} zinf_t;

static void zinf_init(zinf_t* z, zinf_fill_fn fill, void* ctx) {
    z->fill = fill; z->ctx = ctx;
    z->in_pos = z->in_len = 0; z->bitbuf = z->bitcnt = 0;
    z->state = ZINF_HEADER; z->last = 0;
    z->stored = z->len = z->dist = 0; z->total = 0;
}

static u32 zinf_bits(zinf_t* z, u32 n) {       /* n <= 16 */
    while (z->bitcnt < n) {
        if (z->in_pos == z->in_len) {
            int got = z->fill(z->ctx, z->in, sizeof z->in);
            if (got <= 0) { z->state = ZINF_BAD; return 0; }
            z->in_len = (u32)got; z->in_pos = 0;
        }
        z->bitbuf |= (u32)z->in[z->in_pos++] << z->bitcnt;
        z->bitcnt += 8;
    }
    u32 v = z->bitbuf & ((1u << n) - 1);
    z->bitbuf >>= n;
    z->bitcnt -= n;
    return v;
}

static int zinf_symbol(zinf_t* z, const huff_tree_t* t) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        code |= (int)zinf_bits(z, 1);
        int count = t->counts[len];
        if (code - first < count) return t->symbols[index + (code - first)];
        index += count;
        first = (first + count) << 1;
        code <<= 1;
    }
    return -1;
}

/* Read the two code tables at the head of a dynamic block. */
static int zinf_tables(zinf_t* z) {
    static const u8 order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    u32 nlit = zinf_bits(z, 5) + 257, nfar = zinf_bits(z, 5) + 1, ncl = zinf_bits(z, 4) + 4;
    u8 lens[320];
    for (int i = 0; i < 19; i++) lens[i] = 0;
    for (u32 i = 0; i < ncl; i++) lens[order[i]] = (u8)zinf_bits(z, 3);
    huff_tree_t cl;
    huff_build(&cl, lens, 19);
    u32 n = 0;
    while (n < nlit + nfar) {
        int s = zinf_symbol(z, &cl);
        if (s < 0 || z->state == ZINF_BAD) return -1;
        if (s < 16) { lens[n++] = (u8)s; continue; }
        if (s == 16 && !n) return -1;
        u8 val = s == 16 ? lens[n - 1] : 0;
        u32 rep = s == 16 ? 3 + zinf_bits(z, 2) : s == 17 ? 3 + zinf_bits(z, 3) : 11 + zinf_bits(z, 7);
        if (rep > nlit + nfar - n) return -1;
        while (rep--) lens[n++] = val;
    }
    huff_build(&z->lit, lens, (int)nlit);
    huff_build(&z->far, lens + nlit, (int)nfar);
    return 0;
}

static void zinf_block(zinf_t* z) {
    z->last = (int)zinf_bits(z, 1);
    u32 type = zinf_bits(z, 2);
    if (z->state == ZINF_BAD) return;
    if (type == 0) {
        z->bitbuf = 0; z->bitcnt = 0;          /* to the next byte */
        u32 n = zinf_bits(z, 16), inv = zinf_bits(z, 16);
        if (z->state == ZINF_BAD || n != (inv ^ 0xFFFF)) { z->state = ZINF_BAD; return; }
        z->stored = n;
        z->state = ZINF_STORED;
    } else if (type == 1) {
        u8 lens[288];
        for (int i = 0; i < 288; i++) lens[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        huff_build(&z->lit, lens, 288);
        for (int i = 0; i < 30; i++) lens[i] = 5;
        huff_build(&z->far, lens, 30);
        z->state = ZINF_CODED;
    } else if (type == 2 && zinf_tables(z) == 0 && z->state != ZINF_BAD) {
        z->state = ZINF_CODED;
    } else {
        z->state = ZINF_BAD;
    }
}

static long zinf_read(zinf_t* z, u8* out, u32 cap) {
    static const u16 len_base[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const u8 len_extra[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const u16 dist_base[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,
                                       4097,6145,8193,12289,16385,24577 };
    static const u8 dist_extra[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    u32 n = 0;
#define ZINF_PUT(c) do { u8 b_ = (u8)(c); out[n++] = b_; z->window[z->total++ & 32767] = b_; } while (0)
    while (n < cap && z->state != ZINF_END && z->state != ZINF_BAD) {
        if (z->len) {                                   /* finish a copy */
            ZINF_PUT(z->window[(z->total - z->dist) & 32767]);
            z->len--;
        } else if (z->state == ZINF_HEADER) {
            if (z->last) z->state = ZINF_END; else zinf_block(z);
        } else if (z->state == ZINF_STORED) {
            if (!z->stored) { z->state = ZINF_HEADER; continue; }
            u32 c = zinf_bits(z, 8);
            if (z->state == ZINF_BAD) break;
            ZINF_PUT(c);
            z->stored--;
        } else {
            int s = zinf_symbol(z, &z->lit);
            if (z->state == ZINF_BAD) break;
            if (s >= 0 && s < 256) { ZINF_PUT(s); continue; }
            if (s == 256) { z->state = ZINF_HEADER; continue; }
            if (s < 257 || s > 285) { z->state = ZINF_BAD; break; }
            u32 len = len_base[s - 257] + zinf_bits(z, len_extra[s - 257]);
            int d = zinf_symbol(z, &z->far);
            if (d < 0 || d > 29) { z->state = ZINF_BAD; break; }
            u32 dist = dist_base[d] + zinf_bits(z, dist_extra[d]);
            if (z->state == ZINF_BAD || dist > z->total) { z->state = ZINF_BAD; break; }
            z->len = len; z->dist = dist;
        }
    }
#undef ZINF_PUT
    if (z->state == ZINF_BAD) return -1;
    return (long)n;
}

#endif /* YOUOS_INFLATE_STREAM_H */
