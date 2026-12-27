/*
 * Progressive JPEG (SOF2), added on top of jpeg_decoder.h, which stays the
 * baseline decoder. One entry point takes both kinds. Freestanding, integer
 * only, no allocation; the includer typedefs u8/u16/u32/u64/s64 first.
 *
 *   jpeg_info_t i = jpegx_decode_ex(data, len, rgba, scratch, cap, max_w, max_h);
 *
 * rgba needs max_w*max_h*4 bytes, scratch JPEGX_SCRATCH_FOR(max_w, max_h).
 * A progressive file that stops early returns JPEG_ERR_TRUNCATED with width and
 * height set: rgba then holds the coarser picture from the scans that arrived.
 *
 * Headers are checked here before anything reaches the baseline decoder.
 * Supported layouts: grey or YCbCr with sampling factors 1 or 2.
 */
#ifndef YOUOS_JPEG_FULL_H
#define YOUOS_JPEG_FULL_H

#include "../jpeg_decoder.h"

/* coefficients (2 bytes each) plus planes, worst case 4:4:4 */
#define JPEGX_SCRATCH_FOR(W, H) (9u * (((W) + 15u) & ~15u) * (((H) + 15u) & ~15u) + 4096u)
#define JPEGX_MAX_SCANS 256

typedef signed short jpegx_s16;

typedef struct {
    jpeg__ctx_t c;
    jpegx_s16* coef[3];
    u32 stride[3], rows[3];        /* size in blocks, padded to whole MCUs */
    u16 q[3][64];                  /* quant table as of the component's first scan */
    u8 seen[3];
    u32 eobrun;
} jpegx_t;

/* One scan's parameters. */
typedef struct { int n, ci[3], ss, se, ah, al; } jpegx_scan_t;

static int jpegx_sof(jpeg__ctx_t* c, int seglen) {
    int rc = jpeg__read_sof0(c, seglen);
    if (rc != JPEG_OK) return rc;
    for (int i = 0; i < c->ncomp; i++) {
        if (c->comp[i].h > 2 || c->comp[i].v > 2 || c->comp[i].tq > 3) return JPEG_ERR_BAD_COMPONENTS;
    }
    return JPEG_OK;
}

static int jpegx_sos(jpeg__ctx_t* c, jpegx_scan_t* s) {
    s->n = jpeg__byte(c);
    if (s->n < 1 || s->n > c->ncomp) return JPEG_ERR_BAD_COMPONENTS;
    for (int i = 0; i < s->n; i++) {
        int cs = jpeg__byte(c), t = jpeg__byte(c);
        if (cs < 0 || t < 0) return JPEG_ERR_TRUNCATED;
        int found = -1;
        for (int j = 0; j < c->ncomp; j++) if (c->comp[j].id == cs) { found = j; break; }
        if (found < 0 || (t >> 4) > 3 || (t & 15) > 3) return JPEG_ERR_BAD_COMPONENTS;
        s->ci[i] = found;
        c->comp[found].td = t >> 4;
        c->comp[found].ta = t & 15;
    }
    int ss = jpeg__byte(c), se = jpeg__byte(c), a = jpeg__byte(c);
    if (a < 0 || ss < 0 || se < 0) return JPEG_ERR_TRUNCATED;
    s->ss = ss; s->se = se; s->ah = a >> 4; s->al = a & 15;
    return JPEG_OK;
}

static int jpegx_dc(jpegx_t* j, const jpegx_scan_t* s, int ci, jpegx_s16* b) {
    jpeg__ctx_t* c = &j->c;
    jpeg__comp_t* comp = &c->comp[ci];
    if (s->ah) {                                   /* refinement: one more bit */
        if (jpeg__get_bit(c)) b[0] = (jpegx_s16)(b[0] | (1 << s->al));
        return JPEG_OK;
    }
    if (!c->huff_dc_present[comp->td]) return JPEG_ERR_BAD_HUFFMAN;
    int t = jpeg__decode_huff(c, &c->huff_dc[comp->td]);
    if (t < 0 || t > 15) return JPEG_ERR_BAD_HUFFMAN;
    if (t) comp->dc_pred += jpeg__extend(jpeg__get_bits(c, t), t);
    if (comp->dc_pred < -32768 || comp->dc_pred > 32767) return JPEG_ERR_BAD_HUFFMAN;
    b[0] = (jpegx_s16)(comp->dc_pred * (1 << s->al));
    return JPEG_OK;
}

static int jpegx_ac_first(jpegx_t* j, const jpegx_scan_t* s, int ci, jpegx_s16* b) {
    jpeg__ctx_t* c = &j->c;
    if (j->eobrun) { j->eobrun--; return JPEG_OK; }
    for (int k = s->ss; k <= s->se; k++) {
        int rs = jpeg__decode_huff(c, &c->huff_ac[c->comp[ci].ta]);
        if (rs < 0) return JPEG_ERR_BAD_HUFFMAN;
        int r = rs >> 4, n = rs & 15;
        if (n) {
            k += r;
            if (k > s->se) return JPEG_ERR_BAD_HUFFMAN;
            b[jpeg__zigzag[k]] = (jpegx_s16)(jpeg__extend(jpeg__get_bits(c, n), n) * (1 << s->al));
        } else if (r == 15) {
            k += 15;
        } else {                                   /* this and more blocks are done */
            j->eobrun = (1u << r) + (u32)jpeg__get_bits(c, r) - 1;
            break;
        }
    }
    return JPEG_OK;
}

/* A coefficient that is already nonzero gets one correction bit. */
static void jpegx_correct(jpeg__ctx_t* c, jpegx_s16* v, int bit) {
    if (jpeg__get_bit(c) && !(*v & bit)) *v = (jpegx_s16)(*v + (*v >= 0 ? bit : -bit));
}

static int jpegx_ac_refine(jpegx_t* j, const jpegx_scan_t* s, int ci, jpegx_s16* b) {
    jpeg__ctx_t* c = &j->c;
    int bit = 1 << s->al, k = s->ss;
    if (!j->eobrun) {
        for (; k <= s->se; k++) {
            int rs = jpeg__decode_huff(c, &c->huff_ac[c->comp[ci].ta]);
            if (rs < 0) return JPEG_ERR_BAD_HUFFMAN;
            int r = rs >> 4, n = rs & 15, value = 0;
            if (n) {
                if (n != 1) return JPEG_ERR_BAD_HUFFMAN;
                value = jpeg__get_bit(c) ? bit : -bit;
            } else if (r != 15) {
                j->eobrun = (1u << r) + (u32)jpeg__get_bits(c, r);
                break;
            }
            /* pass r zero coefficients, correcting the nonzero ones on the way */
            for (; k <= s->se; k++) {
                jpegx_s16* v = &b[jpeg__zigzag[k]];
                if (*v) jpegx_correct(c, v, bit);
                else if (--r < 0) break;
            }
            if (value && k <= s->se) b[jpeg__zigzag[k]] = (jpegx_s16)value;
        }
    }
    if (j->eobrun) {
        for (; k <= s->se; k++) {
            jpegx_s16* v = &b[jpeg__zigzag[k]];
            if (*v) jpegx_correct(c, v, bit);
        }
        j->eobrun--;
    }
    return JPEG_OK;
}

static int jpegx_block(jpegx_t* j, const jpegx_scan_t* s, int ci, u32 bx, u32 by) {
    jpegx_s16* b = j->coef[ci] + (by * j->stride[ci] + bx) * 64;
    if (!s->ss) return jpegx_dc(j, s, ci, b);
    return s->ah ? jpegx_ac_refine(j, s, ci, b) : jpegx_ac_first(j, s, ci, b);
}

static void jpegx_restart(jpegx_t* j) {
    jpeg__ctx_t* c = &j->c;
    c->bitbuf = 0; c->bitcnt = 0; c->marker_hit = 0;
    while (c->pos + 1 < c->len && !(c->data[c->pos] == 0xFF && c->data[c->pos + 1] != 0x00 &&
                                    c->data[c->pos + 1] != 0xFF)) c->pos++;
    if (c->pos + 1 < c->len && c->data[c->pos + 1] >= 0xD0 && c->data[c->pos + 1] <= 0xD7) c->pos += 2;
    for (int i = 0; i < c->ncomp; i++) c->comp[i].dc_pred = 0;
    j->eobrun = 0;
}

static int jpegx_scan(jpegx_t* j, const jpegx_scan_t* s) {
    jpeg__ctx_t* c = &j->c;
    if (s->ss ? (s->n != 1 || s->se < s->ss || s->se > 63) : s->se != 0) return JPEG_ERR_BADMARKER;
    if (s->al > 13 || (s->ah && s->ah != s->al + 1)) return JPEG_ERR_BADMARKER;
    for (int i = 0; i < s->n; i++) {
        int ci = s->ci[i];
        if (s->ss && !c->huff_ac_present[c->comp[ci].ta]) return JPEG_ERR_BAD_HUFFMAN;
        c->comp[ci].dc_pred = 0;
        if (!j->seen[ci]) {
            j->seen[ci] = 1;
            for (int k = 0; k < 64; k++) j->q[ci][k] = c->qtab[c->comp[ci].tq][k];
        }
    }
    c->bitbuf = 0; c->bitcnt = 0; c->marker_hit = 0;
    j->eobrun = 0;

    /* one component: its own blocks only; several: whole MCUs */
    u32 nx, ny;
    if (s->n == 1) {
        const jpeg__comp_t* comp = &c->comp[s->ci[0]];
        u32 w = (c->width * (u32)comp->h + (u32)c->max_h - 1) / (u32)c->max_h;
        u32 h = (c->height * (u32)comp->v + (u32)c->max_v - 1) / (u32)c->max_v;
        nx = (w + 7) / 8; ny = (h + 7) / 8;
    } else {
        nx = (c->width + 8u * (u32)c->max_h - 1) / (8u * (u32)c->max_h);
        ny = (c->height + 8u * (u32)c->max_v - 1) / (8u * (u32)c->max_v);
    }
    int left = c->restart_interval;
    for (u32 y = 0; y < ny; y++) {
        for (u32 x = 0; x < nx; x++) {
            if (c->restart_interval && !left) { jpegx_restart(j); left = c->restart_interval; }
            left--;
            if (s->n == 1) {
                int rc = jpegx_block(j, s, s->ci[0], x, y);
                if (rc != JPEG_OK) return rc;
                continue;
            }
            for (int i = 0; i < s->n; i++) {
                const jpeg__comp_t* comp = &c->comp[s->ci[i]];
                for (int by = 0; by < comp->v; by++)
                    for (int bx = 0; bx < comp->h; bx++) {
                        int rc = jpegx_block(j, s, s->ci[i], x * (u32)comp->h + (u32)bx,
                                             y * (u32)comp->v + (u32)by);
                        if (rc != JPEG_OK) return rc;
                    }
            }
        }
    }
    return JPEG_OK;
}

static int jpegx_alloc(jpegx_t* j) {
    jpeg__ctx_t* c = &j->c;
    u32 mx = (c->width + 8u * (u32)c->max_h - 1) / (8u * (u32)c->max_h);
    u32 my = (c->height + 8u * (u32)c->max_v - 1) / (8u * (u32)c->max_v);
    if ((u64)c->scratch & 1) { if (!jpeg__alloc(c, 1)) return JPEG_ERR_NOMEM; }
    for (int i = 0; i < c->ncomp; i++) {
        j->stride[i] = mx * (u32)c->comp[i].h;
        j->rows[i] = my * (u32)c->comp[i].v;
        u32 n = j->stride[i] * j->rows[i] * 64u;
        j->coef[i] = (jpegx_s16*)jpeg__alloc(c, n * 2u);
        if (!j->coef[i]) return JPEG_ERR_NOMEM;
        for (u32 k = 0; k < n; k++) j->coef[i][k] = 0;
    }
    return JPEG_OK;
}

/* Coefficients to pixels, then the baseline decoder's upsampling and colour. */
static int jpegx_render(jpegx_t* j, u8* out) {
    jpeg__ctx_t* c = &j->c;
    jpeg__planes_t pl;
    for (int i = 0; i < c->ncomp; i++) {
        u32 pw = j->stride[i] * 8, ph = j->rows[i] * 8;
        pl.comp_planes_w[i] = pw;
        pl.comp_planes_h[i] = ph;
        pl.plane[i] = jpeg__alloc(c, pw * ph);
        if (!pl.plane[i]) return JPEG_ERR_NOMEM;
        for (u32 by = 0; by < j->rows[i]; by++)
            for (u32 bx = 0; bx < j->stride[i]; bx++) {
                const jpegx_s16* b = j->coef[i] + (by * j->stride[i] + bx) * 64;
                int block[64];
                for (int k = 0; k < 64; k++) {
                    s64 v = j->seen[i] ? (s64)b[k] * j->q[i][k] : 0;
                    if (v > 1 << 20) v = 1 << 20;          /* only damaged files get here */
                    if (v < -(1 << 20)) v = -(1 << 20);
                    block[k] = (int)v;
                }
                jpeg__idct_8x8(block, pl.plane[i] + by * 8 * pw + bx * 8, (int)pw);
            }
    }

    u8* full[3]; u32 full_w[3], full_h[3];
    for (int i = 0; i < c->ncomp; i++) {
        full[i] = jpeg__get_full_plane(c, &pl, i, c->width, c->height, &full_w[i], &full_h[i]);
        if (!full[i]) return JPEG_ERR_NOMEM;
    }
    for (u32 y = 0; y < c->height; y++) {
        u8* d = out + y * c->width * 4;
        for (u32 x = 0; x < c->width; x++, d += 4) {
            if (c->ncomp == 1) {
                d[0] = d[1] = d[2] = full[0][y * full_w[0] + x];
            } else {
                jpeg__ycbcr_to_rgb(full[0][y * full_w[0] + x], full[1][y * full_w[1] + x],
                                   full[2][y * full_w[2] + x], d);
            }
            d[3] = 255;
        }
    }
    return JPEG_OK;
}

static jpeg_info_t jpegx_decode_ex(const u8* data, u32 len, u8* out_rgba,
                                   u8* scratch, u32 scratch_cap, u32 max_w, u32 max_h) {
    jpeg_info_t info; info.width = 0; info.height = 0; info.error = JPEG_OK;
    jpegx_t j;
    jpeg__ctx_t* c = &j.c;
    c->data = data; c->len = len; c->pos = 2;
    c->scratch = scratch; c->scratch_cap = scratch_cap; c->scratch_used = 0;
    c->restart_interval = 0; c->lim_w = max_w; c->lim_h = max_h;
    c->bitbuf = 0; c->bitcnt = 0; c->marker_hit = 0;
    c->width = 0; c->height = 0; c->ncomp = 0; c->max_h = 1; c->max_v = 1;
    for (int i = 0; i < 4; i++) {
        c->huff_dc_present[i] = 0; c->huff_ac_present[i] = 0;
        for (int k = 0; k < 64; k++) c->qtab[i][k] = 0;
    }
    j.seen[0] = j.seen[1] = j.seen[2] = 0;

    if (len < 4) { info.error = JPEG_ERR_TRUNCATED; return info; }
    if (data[0] != 0xFF || data[1] != 0xD8) { info.error = JPEG_ERR_BADMARKER; return info; }

    int sof = 0, scans = 0, rc = JPEG_OK, complete = 0;
    for (;;) {
        int m = jpeg__byte(c);
        if (m < 0) break;
        if (m != 0xFF) continue;
        do { m = jpeg__byte(c); } while (m == 0xFF);
        if (m < 0) break;
        if (m == 0x00 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
        if (m == 0xD9) { complete = 1; break; }

        int seglen = jpeg__u16(c);
        if (seglen < 2 || (u32)(seglen - 2) > c->len - c->pos) break;
        u32 next = c->pos + (u32)seglen - 2;

        if (m == 0xDB) rc = jpeg__read_dqt(c, seglen);
        else if (m == 0xC4) rc = jpeg__read_dht(c, seglen);
        else if (m == 0xDD) { int ri = jpeg__u16(c); c->restart_interval = ri < 0 ? 0 : ri; }
        else if (m == 0xC0 || m == 0xC2) {
            if (sof) rc = JPEG_ERR_BADMARKER;
            else {
                sof = m;
                rc = jpegx_sof(c, seglen);
                if (rc == JPEG_OK && m == 0xC2) rc = jpegx_alloc(&j);
            }
        } else if (m >= 0xC1 && m <= 0xCF && m != 0xC8 && m != 0xCC) {
            rc = JPEG_ERR_UNSUPPORTED;
        } else if (m == 0xDA) {
            jpegx_scan_t s;
            if (!sof) rc = JPEG_ERR_BADMARKER;
            else rc = jpegx_sos(c, &s);
            if (rc == JPEG_OK && sof == 0xC0) {
                if (s.n != c->ncomp) { info.error = JPEG_ERR_BAD_COMPONENTS; return info; }
                return jpeg_decode_ex(data, len, out_rgba, scratch, scratch_cap, max_w, max_h);
            }
            if (rc == JPEG_OK && ++scans > JPEGX_MAX_SCANS) rc = JPEG_ERR_UNSUPPORTED;
            if (rc == JPEG_OK) rc = jpegx_scan(&j, &s);
            if (rc != JPEG_OK) break;
            continue;                  /* the marker search skips the scan's tail */
        }
        if (rc != JPEG_OK) break;
        c->pos = next;
    }

    if (rc == JPEG_OK && !complete) rc = JPEG_ERR_TRUNCATED;
    if (rc != JPEG_OK && c->pos + 1 >= c->len) rc = JPEG_ERR_TRUNCATED;   /* ran out of data */
    if (sof != 0xC2 || !scans) {
        info.error = (u8)(rc != JPEG_OK ? rc : JPEG_ERR_TRUNCATED);
        return info;
    }
    int drawn = jpegx_render(&j, out_rgba);
    if (drawn != JPEG_OK) { info.error = (u8)drawn; return info; }
    info.width = c->width; info.height = c->height;
    info.error = (u8)rc;
    return info;
}

#endif /* YOUOS_JPEG_FULL_H */
