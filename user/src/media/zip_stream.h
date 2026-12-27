/*
 * Unpack one ZIP member a piece at a time, so its size is not limited by
 * memory. Uses the listing side of zip.h.
 *
 *   zip_stream_open(&s, &z, &entry);
 *   while ((n = zip_stream_read(&s, buf, cap)) > 0) write n bytes;
 *   n == 0: complete and the checksum matched.  n < 0: -ZIP_ERR_*.
 * What was written before an error must be thrown away.
 */
#ifndef YOUOS_ZIP_STREAM_H
#define YOUOS_ZIP_STREAM_H

#include "zip.h"
#include "inflate_stream.h"

typedef struct {
    zip_t* z;
    u32 method, usize, crc_want;
    u32 at, left;                  /* compressed bytes still to read */
    u32 done, crc;
    int io_failed;
    zinf_t inf;
} zip_stream_t;

static int zip_stream_fill(void* ctx, u8* buf, u32 cap) {
    zip_stream_t* s = (zip_stream_t*)ctx;
    u32 n = s->left < cap ? s->left : cap;
    if (!n) return 0;
    if (zip_read_at(s->z, s->at, buf, n) != ZIP_OK) { s->io_failed = 1; return -1; }
    s->at += n;
    s->left -= n;
    return (int)n;
}

static int zip_stream_open(zip_stream_t* s, zip_t* z, const zip_entry_t* e) {
    u32 data;
    if (e->flags & 1) return ZIP_ERR_ENCRYPTED;
    if (e->method != 0 && e->method != 8) return ZIP_ERR_METHOD;
    int rc = zip_locate(z, e, &data);
    if (rc != ZIP_OK) return rc;
    if (e->method == 0 && e->csize != e->usize) return ZIP_ERR_CORRUPT;
    s->z = z; s->method = e->method; s->usize = e->usize; s->crc_want = e->crc;
    s->at = data; s->left = e->csize;
    s->done = 0; s->crc = 0; s->io_failed = 0;
    zinf_init(&s->inf, zip_stream_fill, s);
    return ZIP_OK;
}

static long zip_stream_read(zip_stream_t* s, u8* out, u32 cap) {
    long n = s->method == 0 ? zip_stream_fill(s, out, cap) : zinf_read(&s->inf, out, cap);
    if (s->io_failed) return -ZIP_ERR_IO;
    if (n < 0 || (u32)n > s->usize - s->done) return -ZIP_ERR_CORRUPT;
    if (n == 0) {
        if (s->done != s->usize) return -ZIP_ERR_CORRUPT;
        return s->crc == s->crc_want ? 0 : -ZIP_ERR_CRC;
    }
    s->crc = zip_crc32_more(s->crc, out, (u32)n);
    s->done += (u32)n;
    return n;
}

#endif /* YOUOS_ZIP_STREAM_H */
