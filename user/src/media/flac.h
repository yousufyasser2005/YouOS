/*
 * FLAC decoder: mono or stereo, up to 24 bits, streamed. Integer only, no libc,
 * no allocation. The includer typedefs u8/u16/u32/u64/s64.
 *
 *   flac_t* f = (about 140 KB: static or malloc, never the stack)
 *   if (flac_open(f, read, ctx) != FLAC_OK) ...   f->rate, f->channels, f->total
 *   while ((n = flac_read(f, out, frames)) > 0)   n frames of 16-bit, interleaved
 *   n == 0: end.  n < 0: -FLAC_ERR_*.
 *
 * Every frame's CRC is checked before any of it is returned. Deeper samples
 * keep their top 16 bits.
 */
#ifndef YOUOS_FLAC_H
#define YOUOS_FLAC_H

#include <stdint.h>

#define FLAC_MAX_BLOCK 16384u

/* Up to cap bytes into buf: 0 = end of file, < 0 = failed. */
typedef long (*flac_read_fn)(void* ctx, u8* buf, u32 cap);

enum { FLAC_OK = 0, FLAC_ERR_IO, FLAC_ERR_NOT_FLAC, FLAC_ERR_UNSUPPORTED, FLAC_ERR_CORRUPT };

typedef struct {
    flac_read_fn read;
    void* ctx;
    u8 in[4096];
    u32 pos, len;
    u32 acc, nbits;                /* unread bits of the current byte */
    u16 crc16, crc_table[256];
    u8 crc8;
    int err, eof;
    u32 rate, channels, bps, max_block;
    u64 total;                     /* frames in the file, 0 = not stated */
    u64 at;                        /* where the decoded block starts, from its header */
    u32 have, used;                /* decoded block being handed out */
    int32_t ch[2][FLAC_MAX_BLOCK];
} flac_t;

static const char* flac_error_str(int e) {
    switch (e) {
        case FLAC_OK: return "ok";
        case FLAC_ERR_IO: return "could not read the file";
        case FLAC_ERR_NOT_FLAC: return "not a FLAC file";
        case FLAC_ERR_UNSUPPORTED: return "unsupported kind of FLAC file";
        default: return "the FLAC file is damaged";
    }
}

/* Next byte of the file, or -1 at the end. */
static int flac_getc(flac_t* f) {
    if (f->pos == f->len) {
        long n = f->eof ? 0 : f->read(f->ctx, f->in, sizeof f->in);
        if (n <= 0) { if (n < 0) f->err = FLAC_ERR_IO; f->eof = 1; return -1; }
        f->len = (u32)n; f->pos = 0;
    }
    return f->in[f->pos++];
}

/* A byte inside a frame: it belongs to both checksums. */
static u32 flac_byte(flac_t* f) {
    int c = flac_getc(f);
    if (c < 0) { if (!f->err) f->err = FLAC_ERR_CORRUPT; return 0; }
    f->crc16 = (u16)((f->crc16 << 8) ^ f->crc_table[((f->crc16 >> 8) ^ c) & 255]);
    u32 x = f->crc8 ^ (u32)c;
    for (int k = 0; k < 8; k++) x = (x << 1) ^ (x & 0x80 ? 0x07 : 0);
    f->crc8 = (u8)x;
    return (u32)c;
}

static u32 flac_bits(flac_t* f, u32 n) {       /* n <= 32 */
    u32 v = 0;
    while (n) {
        if (!f->nbits) { f->acc = flac_byte(f); f->nbits = 8; }
        u32 take = n < f->nbits ? n : f->nbits;
        v = (v << take) | ((f->acc >> (f->nbits - take)) & ((1u << take) - 1));
        f->nbits -= take;
        n -= take;
    }
    return v;
}

static int32_t flac_signed(flac_t* f, u32 n) {  /* 0 <= n <= 32 */
    if (!n) return 0;
    u32 v = flac_bits(f, n), sign = 1u << (n - 1);
    return (int32_t)((v ^ sign) - sign);
}

/* Number of zero bits before the next one bit. */
static u32 flac_unary(flac_t* f) {
    u32 q = 0;
    for (;;) {
        if (!f->nbits) { f->acc = flac_byte(f); f->nbits = 8; if (f->err) return q; }
        u32 rest = f->acc & ((1u << f->nbits) - 1);
        if (rest) {
            u32 top = 31u - (u32)__builtin_clz(rest);
            q += f->nbits - 1 - top;
            f->nbits = top;
            return q;
        }
        q += f->nbits;
        f->nbits = 0;
    }
}

/* Residuals of one subframe go straight into s[order..n-1]. */
static void flac_residual(flac_t* f, int32_t* s, u32 n, u32 order) {
    u32 method = flac_bits(f, 2);
    u32 po = flac_bits(f, 4);
    u32 pbits = method ? 5 : 4, escape = (1u << pbits) - 1;
    u32 per = n >> po;
    if (method > 1 || (per << po) != n || per < order) { f->err = FLAC_ERR_CORRUPT; return; }
    u32 i = order;
    for (u32 p = 0; p < (1u << po); p++) {
        u32 count = per - (p ? 0 : order);
        u32 k = flac_bits(f, pbits);
        if (k == escape) {
            u32 raw = flac_bits(f, 5);
            while (count--) s[i++] = flac_signed(f, raw);
        } else {
            while (count--) {
                u32 v = (flac_unary(f) << k) | flac_bits(f, k);
                s[i++] = (int32_t)((v >> 1) ^ (0u - (v & 1)));
            }
        }
        if (f->err) return;
    }
}

static void flac_subframe(flac_t* f, int32_t* s, u32 n, u32 bps) {
    if (flac_bits(f, 1)) { f->err = FLAC_ERR_CORRUPT; return; }
    u32 type = flac_bits(f, 6), wasted = 0;
    if (flac_bits(f, 1)) wasted = flac_unary(f) + 1;
    if (wasted >= bps) { f->err = FLAC_ERR_CORRUPT; return; }
    bps -= wasted;

    if (type == 0) {
        int32_t v = flac_signed(f, bps);
        for (u32 i = 0; i < n; i++) s[i] = v;
    } else if (type == 1) {
        for (u32 i = 0; i < n && !f->err; i++) s[i] = flac_signed(f, bps);
    } else if ((type >= 8 && type <= 12) || type >= 32) {
        u32 order = type >= 32 ? (type & 31) + 1 : type & 7;
        if (order > n) { f->err = FLAC_ERR_CORRUPT; return; }
        for (u32 i = 0; i < order; i++) s[i] = flac_signed(f, bps);
        int32_t coef[32];
        u32 shift = 0;
        if (type >= 32) {
            u32 precision = flac_bits(f, 4) + 1;
            int32_t sh = flac_signed(f, 5);
            if (precision == 16 || sh < 0) { f->err = FLAC_ERR_CORRUPT; return; }
            shift = (u32)sh;
            for (u32 i = 0; i < order; i++) coef[i] = flac_signed(f, precision);
        } else {
            static const signed char fixed[5][4] = { {0}, {1}, {2,-1}, {3,-3,1}, {4,-6,4,-1} };
            for (u32 i = 0; i < order; i++) coef[i] = fixed[order][i];
        }
        flac_residual(f, s, n, order);
        if (f->err) return;
        for (u32 i = order; i < n; i++) {
            s64 sum = 0;
            for (u32 j = 0; j < order; j++) sum += (s64)coef[j] * s[i - 1 - j];
            s[i] = (int32_t)((u32)s[i] + (u32)(u64)(sum >> shift));
        }
    } else {
        f->err = FLAC_ERR_CORRUPT;
        return;
    }
    if (wasted) for (u32 i = 0; i < n; i++) s[i] = (int32_t)((u32)s[i] << wasted);
}

/* Decode the next frame into f->ch. 1 = got one, 0 = end of file, < 0 = error. */
static int flac_frame(flac_t* f) {
    int first = flac_getc(f);
    if (first < 0) return f->err ? -f->err : 0;
    /* an ID3v1 tag may trail the audio */
    if (first == 'T') return 0;
    f->pos--;
    f->crc16 = 0; f->crc8 = 0; f->nbits = 0;

    if (flac_bits(f, 15) != 0x7FFC) return -FLAC_ERR_CORRUPT;
    u32 variable = flac_bits(f, 1);               /* numbered by sample, not by block */
    u32 bs_code = flac_bits(f, 4), rate_code = flac_bits(f, 4);
    u32 assign = flac_bits(f, 4), size_code = flac_bits(f, 3);
    if (flac_bits(f, 1) || !bs_code || rate_code == 15 || assign > 10) return -FLAC_ERR_CORRUPT;

    u32 lead = flac_bits(f, 8), more = 0;         /* frame or sample number */
    while (more < 7 && (lead & (0x80u >> more))) more++;
    if (more == 1 || lead == 0xFF) return -FLAC_ERR_CORRUPT;
    u64 number = lead & (0xFFu >> (more ? more + 1 : 1));
    for (u32 i = 1; i < more; i++) {
        u32 b = flac_bits(f, 8);
        if ((b & 0xC0) != 0x80) return -FLAC_ERR_CORRUPT;
        number = (number << 6) | (b & 63);
    }

    u32 n = bs_code == 1 ? 192 : bs_code <= 5 ? 576u << (bs_code - 2) : bs_code >= 8 ? 256u << (bs_code - 8) : 0;
    if (bs_code == 6) n = flac_bits(f, 8) + 1;
    if (bs_code == 7) n = flac_bits(f, 16) + 1;
    if (rate_code == 12) flac_bits(f, 8);
    else if (rate_code >= 13) flac_bits(f, 16);
    u32 want8 = f->crc8;
    if (flac_bits(f, 8) != want8 || f->err) return -(f->err ? f->err : FLAC_ERR_CORRUPT);

    static const u8 sizes[8] = { 0, 8, 12, 0, 16, 20, 24, 32 };
    u32 bps = size_code ? sizes[size_code] : f->bps;
    u32 channels = assign < 8 ? assign + 1 : 2;
    if (bps != f->bps || channels != f->channels) return -FLAC_ERR_UNSUPPORTED;
    if (n > f->max_block) return -FLAC_ERR_CORRUPT;

    for (u32 c = 0; c < channels && !f->err; c++) {
        /* the difference channel needs one bit more */
        u32 side = (assign == 8 && c == 1) || (assign == 9 && c == 0) || (assign == 10 && c == 1);
        flac_subframe(f, f->ch[c], n, bps + side);
    }
    if (f->err) return -f->err;
    f->nbits = 0;                                 /* padding to a whole byte */
    u32 want16 = f->crc16;
    if (flac_bits(f, 16) != want16 || f->err) return -(f->err ? f->err : FLAC_ERR_CORRUPT);

    if (assign >= 8) {
        for (u32 i = 0; i < n; i++) {
            s64 a = f->ch[0][i], b = f->ch[1][i];
            if (assign == 8) b = a - b;                     /* left, side */
            else if (assign == 9) a = a + b;                /* side, right */
            else {                                          /* mid, side */
                s64 mid = a * 2 + (b & 1);
                a = (mid + b) >> 1;
                b = (mid - b) >> 1;
            }
            f->ch[0][i] = (int32_t)a;
            f->ch[1][i] = (int32_t)b;
        }
    }
    f->at = variable ? number : number * f->max_block;   /* fixed: every block but the last is this long */
    f->have = n;
    f->used = 0;
    return 1;
}

/* Forget buffered input: the source was moved to where a frame may start. */
static void flac_restart(flac_t* f) {
    f->pos = f->len = f->nbits = f->have = f->used = 0;
    f->err = f->eof = 0;
}

static int flac_skip(flac_t* f, u32 n) {
    while (n--) if (flac_getc(f) < 0) return 0;
    return 1;
}

static int flac_open(flac_t* f, flac_read_fn read, void* ctx) {
    f->read = read; f->ctx = ctx;
    f->pos = f->len = f->nbits = f->have = f->used = 0;
    f->err = f->eof = 0;
    f->rate = f->channels = f->bps = f->max_block = 0;
    f->total = 0;
    for (u32 i = 0; i < 256; i++) {
        u32 c = i << 8;
        for (int k = 0; k < 8; k++) c = (c << 1) ^ (c & 0x8000 ? 0x8005 : 0);
        f->crc_table[i] = (u16)c;
    }

    u8 h[10];
    for (int i = 0; i < 4; i++) { int c = flac_getc(f); if (c < 0) return f->err ? f->err : FLAC_ERR_NOT_FLAC; h[i] = (u8)c; }
    if (h[0] == 'I' && h[1] == 'D' && h[2] == '3') {          /* a tag in front */
        for (int i = 4; i < 10; i++) { int c = flac_getc(f); if (c < 0) return FLAC_ERR_NOT_FLAC; h[i] = (u8)c; }
        u32 n = ((u32)(h[6] & 127) << 21) | ((u32)(h[7] & 127) << 14) | ((u32)(h[8] & 127) << 7) | (h[9] & 127);
        if (!flac_skip(f, n)) return FLAC_ERR_NOT_FLAC;
        for (int i = 0; i < 4; i++) { int c = flac_getc(f); if (c < 0) return FLAC_ERR_NOT_FLAC; h[i] = (u8)c; }
    }
    if (h[0] != 'f' || h[1] != 'L' || h[2] != 'a' || h[3] != 'C') return FLAC_ERR_NOT_FLAC;

    int info = 0, last = 0;
    while (!last) {
        u8 m[4];
        for (int i = 0; i < 4; i++) { int c = flac_getc(f); if (c < 0) return f->err ? f->err : FLAC_ERR_CORRUPT; m[i] = (u8)c; }
        last = m[0] >> 7;
        u32 type = m[0] & 127, n = ((u32)m[1] << 16) | ((u32)m[2] << 8) | m[3];
        if (type == 0 && n == 34 && !info) {
            u8 s[34];
            for (int i = 0; i < 34; i++) { int c = flac_getc(f); if (c < 0) return FLAC_ERR_CORRUPT; s[i] = (u8)c; }
            f->max_block = ((u32)s[2] << 8) | s[3];
            f->rate = ((u32)s[10] << 12) | ((u32)s[11] << 4) | (s[12] >> 4);
            f->channels = ((s[12] >> 1) & 7) + 1;
            f->bps = (((u32)(s[12] & 1) << 4) | (s[13] >> 4)) + 1;
            f->total = ((u64)(s[13] & 15) << 32) | ((u64)s[14] << 24) | ((u32)s[15] << 16) | ((u32)s[16] << 8) | s[17];
            info = 1;
        } else if (!flac_skip(f, n)) {
            return f->err ? f->err : FLAC_ERR_CORRUPT;
        }
    }
    if (!info || !f->rate || !f->max_block) return FLAC_ERR_CORRUPT;
    if (f->channels > 2 || f->bps < 8 || f->bps > 24 || f->max_block > FLAC_MAX_BLOCK) return FLAC_ERR_UNSUPPORTED;
    return FLAC_OK;
}

static long flac_read(flac_t* f, short* out, u32 max_frames) {
    u32 done = 0;
    while (done < max_frames) {
        if (f->used == f->have) {
            if (f->err) return done ? (long)done : -(long)f->err;
            int r = flac_frame(f);
            if (r < 0) { f->err = -r; f->have = f->used = 0; continue; }
            if (r == 0) break;
        }
        u32 i = f->used++;
        for (u32 c = 0; c < f->channels; c++) {
            int32_t v = f->ch[c][i];
            if (f->bps > 16) v >>= f->bps - 16;
            else v = (int32_t)((u32)v << (16 - f->bps));
            out[done * f->channels + c] = (short)v;
        }
        done++;
    }
    return (long)done;
}

#endif /* YOUOS_FLAC_H */
