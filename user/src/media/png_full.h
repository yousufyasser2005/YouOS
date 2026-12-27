/*
 * The whole of PNG's pixel formats: grey, RGB, palette, grey+alpha and RGBA at
 * every legal bit depth, tRNS transparency and Adam7 interlacing. Output is
 * RGBA8 like png_decoder.h (which stays as it is); 16-bit samples keep their
 * high byte. Animation (APNG) shows its still picture only.
 * Freestanding; the includer typedefs u8/u16/u32/u64/s64 first.
 *
 *   png_info_t i = pngx_decode_ex(data, len, rgba, scratch, cap, max_w, max_h);
 *
 * rgba needs max_w*max_h*4 bytes. scratch holds the unpacked rows (at most
 * max_w*max_h*8 + 3*max_h) plus, when the image data is split over several
 * chunks, a joined copy of them: PNGX_SCRATCH_FOR covers both.
 */
#ifndef YOUOS_PNG_FULL_H
#define YOUOS_PNG_FULL_H

#include "../png_decoder.h"

#define PNGX_SCRATCH_FOR(W, H) (2u * (8u * (W) * (H) + 3u * (H)) + 65536u)

static const char* pngx_error_str(u8 e) {
    if (e == PNG_ERR_UNSUPPORTED_TYPE) return "unsupported or damaged PNG header";
    return png_error_str(e);
}

static int pngx_is(const u8* type, const char* want) {
    return type[0] == (u8)want[0] && type[1] == (u8)want[1] &&
           type[2] == (u8)want[2] && type[3] == (u8)want[3];
}

static const u8 pngx_x0[7] = { 0, 4, 0, 2, 0, 1, 0 }, pngx_y0[7] = { 0, 0, 4, 0, 2, 0, 1 };
static const u8 pngx_dx[7] = { 8, 8, 4, 4, 2, 2, 1 }, pngx_dy[7] = { 8, 8, 8, 4, 4, 2, 2 };

typedef struct {
    u32 width, height, depth, type, channels;
    const u8* plte; u32 plte_n;
    const u8* trns; u32 trns_n;
} pngx_t;

/* Sample number i of a row, at the file's bit depth. */
static u32 pngx_sample(const u8* row, u32 i, u32 depth) {
    if (depth == 8) return row[i];
    if (depth == 16) return ((u32)row[2 * i] << 8) | row[2 * i + 1];
    u32 bit = i * depth;
    return (row[bit >> 3] >> (8 - depth - (bit & 7))) & ((1u << depth) - 1);
}

static u8 pngx_to8(u32 v, u32 depth) {
    if (depth == 16) return (u8)(v >> 8);
    return (u8)(v * 255u / ((1u << depth) - 1));
}

/* Returns 0, or 1 for a palette index outside the palette. */
static int pngx_pixel(const pngx_t* p, const u8* row, u32 x, u8* d) {
    u32 v[4];
    for (u32 k = 0; k < p->channels; k++) v[k] = pngx_sample(row, x * p->channels + k, p->depth);
    d[3] = 255;
    if (p->type == 3) {
        if (v[0] >= p->plte_n) return 1;
        d[0] = p->plte[v[0] * 3]; d[1] = p->plte[v[0] * 3 + 1]; d[2] = p->plte[v[0] * 3 + 2];
        if (v[0] < p->trns_n) d[3] = p->trns[v[0]];
    } else if (p->type == 0 || p->type == 4) {
        d[0] = d[1] = d[2] = pngx_to8(v[0], p->depth);
        if (p->type == 4) d[3] = pngx_to8(v[1], p->depth);
        else if (p->trns_n >= 2 && v[0] == (((u32)p->trns[0] << 8) | p->trns[1])) d[3] = 0;
    } else {
        for (int k = 0; k < 3; k++) d[k] = pngx_to8(v[k], p->depth);
        if (p->type == 6) d[3] = pngx_to8(v[3], p->depth);
        else if (p->trns_n >= 6 && v[0] == (((u32)p->trns[0] << 8) | p->trns[1]) &&
                 v[1] == (((u32)p->trns[2] << 8) | p->trns[3]) &&
                 v[2] == (((u32)p->trns[4] << 8) | p->trns[5])) d[3] = 0;
    }
    return 0;
}

static png_info_t pngx_decode_ex(const u8* data, u32 len, u8* out, u8* scratch, u32 cap,
                                 u32 max_w, u32 max_h) {
    png_info_t info; info.width = 0; info.height = 0; info.error = PNG_OK;
#define PNGX_FAIL(e) do { info.error = (e); return info; } while (0)
    static const u8 sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    if (len < 8) PNGX_FAIL(PNG_ERR_TRUNCATED);
    for (int i = 0; i < 8; i++) if (data[i] != sig[i]) PNGX_FAIL(PNG_ERR_SIG);

    pngx_t p;
    p.width = p.height = 0; p.plte = p.trns = 0; p.plte_n = p.trns_n = 0;
    p.depth = p.type = p.channels = 0;
    u32 interlace = 0, idat_total = 0, idat_chunks = 0;
    const u8* idat = 0;
    for (u32 at = 8; len - at >= 12; ) {
        u32 n = png_be32(data + at);
        const u8* type = data + at + 4;
        const u8* body = data + at + 8;
        if (n > len - at - 12) PNGX_FAIL(PNG_ERR_TRUNCATED);
        if (at == 8) {
            if (!pngx_is(type, "IHDR") || n != 13) PNGX_FAIL(PNG_ERR_NO_IHDR);
            p.width = png_be32(body); p.height = png_be32(body + 4);
            p.depth = body[8]; p.type = body[9]; interlace = body[12];
            if (body[10] || body[11] || interlace > 1) PNGX_FAIL(PNG_ERR_UNSUPPORTED_TYPE);
        } else if (pngx_is(type, "PLTE")) {
            if (n % 3 || n > 768) PNGX_FAIL(PNG_ERR_UNSUPPORTED_TYPE);
            p.plte = body; p.plte_n = n / 3;
        } else if (pngx_is(type, "tRNS")) {
            p.trns = body; p.trns_n = n;
        } else if (pngx_is(type, "IDAT")) {
            if (!idat_chunks++) idat = body;
            idat_total += n;               /* cannot exceed len */
        } else if (pngx_is(type, "IEND")) {
            break;
        }
        at += 12 + n;
    }
    if (!p.width || !p.height) PNGX_FAIL(PNG_ERR_NO_IHDR);
    u32 d = p.depth, t = p.type;
    int legal = (t == 0 && (d == 1 || d == 2 || d == 4 || d == 8 || d == 16)) ||
                (t == 3 && (d == 1 || d == 2 || d == 4 || d == 8)) ||
                ((t == 2 || t == 4 || t == 6) && (d == 8 || d == 16));
    if (!legal || (t == 3 && !p.plte_n)) PNGX_FAIL(PNG_ERR_UNSUPPORTED_TYPE);
    if (p.width > max_w || p.height > max_h) PNGX_FAIL(PNG_ERR_TOO_LARGE);
    if (!idat_total) PNGX_FAIL(PNG_ERR_NO_IDAT);
    p.channels = t == 2 ? 3 : t == 4 ? 2 : t == 6 ? 4 : 1;
    u32 bits = p.channels * d, bpp = (bits + 7) / 8;
    int passes = interlace ? 7 : 1;

    u64 need = 0;                          /* unpacked size, filter bytes included */
    for (int k = 0; k < passes; k++) {
        u32 x0 = interlace ? pngx_x0[k] : 0, dx = interlace ? pngx_dx[k] : 1;
        u32 y0 = interlace ? pngx_y0[k] : 0, dy = interlace ? pngx_dy[k] : 1;
        u32 w = (p.width + dx - 1 - x0) / dx, h = (p.height + dy - 1 - y0) / dy;
        if (w && h) need += (((u64)w * bits + 7) / 8 + 1) * h;
    }
    if (need > cap) PNGX_FAIL(PNG_ERR_TOO_LARGE);

    if (idat_chunks > 1) {                 /* join the pieces after the rows */
        if (idat_total > cap - (u32)need) PNGX_FAIL(PNG_ERR_TOO_LARGE);
        u8* join = scratch + need;
        u32 to = 0;
        for (u32 at = 8; len - at >= 12; ) {
            u32 n = png_be32(data + at);
            if (pngx_is(data + at + 4, "IEND")) break;
            if (pngx_is(data + at + 4, "IDAT"))
                for (u32 i = 0; i < n; i++) join[to++] = data[at + 8 + i];
            at += 12 + n;
        }
        idat = join;
    }
    if (idat_total < 6 || (idat[0] & 15) != 8 || (idat[1] & 32) ||
        (((u32)idat[0] << 8) | idat[1]) % 31) PNGX_FAIL(PNG_ERR_ZLIB_HEADER);
    if (inflate_raw(idat + 2, idat_total - 6, scratch, (u32)need) != (u32)need)
        PNGX_FAIL(PNG_ERR_INFLATE_FAILED);

    u8* row = scratch;
    for (int k = 0; k < passes; k++) {
        u32 x0 = interlace ? pngx_x0[k] : 0, dx = interlace ? pngx_dx[k] : 1;
        u32 y0 = interlace ? pngx_y0[k] : 0, dy = interlace ? pngx_dy[k] : 1;
        u32 w = (p.width + dx - 1 - x0) / dx, h = (p.height + dy - 1 - y0) / dy;
        if (!w || !h) continue;
        u32 stride = (w * bits + 7) / 8;
        const u8* prev = 0;
        for (u32 y = 0; y < h; y++) {
            u8 filter = row[0];
            u8* cur = row + 1;
            if (filter > 4) PNGX_FAIL(PNG_ERR_BAD_FILTER);
            for (u32 i = 0; filter && i < stride; i++) {
                u8 a = i >= bpp ? cur[i - bpp] : 0;
                u8 b = prev ? prev[i] : 0;
                u8 c = prev && i >= bpp ? prev[i - bpp] : 0;
                u8 add = filter == 1 ? a : filter == 2 ? b :
                         filter == 3 ? (u8)(((u32)a + b) / 2) : paeth_predictor(a, b, c);
                cur[i] = (u8)(cur[i] + add);
            }
            u8* line = out + (y0 + y * dy) * p.width * 4;
            for (u32 x = 0; x < w; x++)
                if (pngx_pixel(&p, cur, x, line + (x0 + x * dx) * 4))
                    PNGX_FAIL(PNG_ERR_UNSUPPORTED_TYPE);
            prev = cur;
            row += stride + 1;
        }
    }
    info.width = p.width;
    info.height = p.height;
    return info;
#undef PNGX_FAIL
}

#endif /* YOUOS_PNG_FULL_H */
