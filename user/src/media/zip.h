/*
 * ZIP archive reader (list and extract). Freestanding: no libc, no allocation.
 * The includer typedefs u8/u16/u32/u64/s64 first, as for png_decoder.h.
 *
 * The archive is read through a callback, so it never has to be in memory as a
 * whole. One member does: its compressed and its unpacked bytes each need a
 * caller buffer, because inflate.h works on whole buffers.
 *
 * Supported: methods 0 (stored) and 8 (deflate), CRC-32 checked, data placed in
 * front of the archive (self-extracting files). Reported as unsupported: ZIP64,
 * encryption, multi-disk archives, other methods.
 *
 * Names are untrusted. Call zip_name_check() before creating any file from one.
 */
#ifndef YOUOS_ZIP_H
#define YOUOS_ZIP_H

#include "../inflate.h"

#define ZIP_NAME_MAX 256           /* name buffer, including the final NUL */

enum {
    ZIP_OK = 0,
    ZIP_END,                       /* zip_next: no more entries */
    ZIP_ERR_IO,
    ZIP_ERR_NOT_ZIP,
    ZIP_ERR_CORRUPT,
    ZIP_ERR_ZIP64,
    ZIP_ERR_MULTIDISK,
    ZIP_ERR_ENCRYPTED,
    ZIP_ERR_METHOD,
    ZIP_ERR_TOO_LARGE,
    ZIP_ERR_CRC
};

enum { ZIP_NAME_OK = 0, ZIP_NAME_UNSAFE, ZIP_NAME_TOO_LONG };

/* Read exactly n bytes at off. Return 0 on success, nonzero on failure. */
typedef int (*zip_read_fn)(void* ctx, u32 off, u8* buf, u32 n);

typedef struct {
    zip_read_fn read;
    void* ctx;
    u32 size;                      /* archive file size */
    u32 base;                      /* bytes in front of the archive */
    u32 cd_start, cd_end;          /* central directory, file offsets */
    u32 count;                     /* entries according to the end record */
    u32 next_off, next_index;      /* iterator */
} zip_t;

typedef struct {
    char name[ZIP_NAME_MAX];       /* cut short if name_cut */
    u32 name_len;                  /* real length in the archive */
    u8  name_cut;                  /* did not fit in name[] */
    u8  name_has_nul;
    u8  is_dir;
    u8  is_utf8;                   /* otherwise usually ASCII or CP437 */
    u16 flags, method;
    u16 dos_time, dos_date;
    u32 crc, csize, usize;
    u32 local_off;                 /* as stored, without base */
} zip_entry_t;

static const char* zip_error_str(int e) {
    switch (e) {
        case ZIP_OK: return "ok";
        case ZIP_END: return "no more entries";
        case ZIP_ERR_IO: return "could not read the archive";
        case ZIP_ERR_NOT_ZIP: return "not a ZIP archive";
        case ZIP_ERR_CORRUPT: return "the archive is damaged";
        case ZIP_ERR_ZIP64: return "ZIP64 archives are not supported";
        case ZIP_ERR_MULTIDISK: return "split archives are not supported";
        case ZIP_ERR_ENCRYPTED: return "password-protected files are not supported";
        case ZIP_ERR_METHOD: return "unsupported compression method";
        case ZIP_ERR_TOO_LARGE: return "file is too large to extract";
        case ZIP_ERR_CRC: return "file is damaged (checksum mismatch)";
        default: return "unknown error";
    }
}

static u16 zip_le16(const u8* p) { return (u16)(p[0] | (p[1] << 8)); }
static u32 zip_le32(const u8* p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

/* crc is 0 for the first piece */
static u32 zip_crc32_more(u32 before, const u8* p, u32 n) {
    u32 table[16];
    for (u32 i = 0; i < 16; i++) {
        u32 c = i;
        for (int k = 0; k < 4; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
        table[i] = c;
    }
    u32 crc = before ^ 0xFFFFFFFFu;
    for (u32 i = 0; i < n; i++) {
        crc ^= p[i];
        crc = (crc >> 4) ^ table[crc & 15];
        crc = (crc >> 4) ^ table[crc & 15];
    }
    return crc ^ 0xFFFFFFFFu;
}
static u32 zip_crc32(const u8* p, u32 n) { return zip_crc32_more(0, p, n); }

static int zip_read_at(zip_t* z, u32 off, u8* buf, u32 n) {
    if (off > z->size || n > z->size - off) return ZIP_ERR_CORRUPT;
    return z->read(z->ctx, off, buf, n) ? ZIP_ERR_IO : ZIP_OK;
}

static void zip_rewind(zip_t* z) { z->next_off = z->cd_start; z->next_index = 0; }

/* Find the end-of-central-directory record and set up the iterator. */
static int zip_open(zip_t* z, zip_read_fn read, void* ctx, u32 size) {
    u8 w[1024];
    z->read = read; z->ctx = ctx; z->size = size;
    z->base = z->cd_start = z->cd_end = z->count = 0;
    zip_rewind(z);
    if (size < 22) return ZIP_ERR_NOT_ZIP;

    /* The record is 22 bytes plus a comment of up to 65535, at the very end.
     * Search backwards; its comment length must reach exactly to the end. */
    u32 lowest = size > 22 + 65535 ? size - 22 - 65535 : 0;
    u32 top = size;                /* window is [start, top) */
    u32 eocd = 0; int found = 0;
    while (!found) {
        u32 start = top - lowest > sizeof w ? top - (u32)sizeof w : lowest;
        u32 n = top - start;
        if (n < 22) break;
        if (zip_read_at(z, start, w, n) != ZIP_OK) return ZIP_ERR_IO;
        for (u32 i = n - 21; i-- > 0; ) {
            if (zip_le32(w + i) == 0x06054B50u &&
                (u32)zip_le16(w + i + 20) == size - (start + i) - 22) {
                eocd = start + i; found = 1; break;
            }
        }
        if (found || start == lowest) break;
        top = start + 21;          /* overlap, so a split record is seen */
    }
    if (!found) return ZIP_ERR_NOT_ZIP;

    u8 r[22];
    if (zip_read_at(z, eocd, r, 22) != ZIP_OK) return ZIP_ERR_IO;
    u16 disk = zip_le16(r + 4), cd_disk = zip_le16(r + 6);
    u16 here = zip_le16(r + 8), total = zip_le16(r + 10);
    u32 cd_size = zip_le32(r + 12), cd_off = zip_le32(r + 16);
    if (total == 0xFFFF || cd_size == 0xFFFFFFFFu || cd_off == 0xFFFFFFFFu) return ZIP_ERR_ZIP64;
    if (disk != 0 || cd_disk != 0 || here != total) return ZIP_ERR_MULTIDISK;
    if (cd_size > eocd || cd_off > eocd - cd_size) return ZIP_ERR_CORRUPT;
    if ((u32)total * 46u > cd_size) return ZIP_ERR_CORRUPT;

    z->base = eocd - cd_size - cd_off;
    z->cd_start = z->base + cd_off;
    z->cd_end = eocd;
    z->count = total;
    zip_rewind(z);
    return ZIP_OK;
}

/* Read the next central directory entry. ZIP_OK, ZIP_END or an error. */
static int zip_next(zip_t* z, zip_entry_t* e) {
    u8 h[46];
    if (z->next_index >= z->count) return ZIP_END;
    if (z->cd_end - z->next_off < 46) return ZIP_ERR_CORRUPT;
    int rc = zip_read_at(z, z->next_off, h, 46);
    if (rc != ZIP_OK) return rc;
    if (zip_le32(h) != 0x02014B50u) return ZIP_ERR_CORRUPT;

    u32 nlen = zip_le16(h + 28), xlen = zip_le16(h + 30), clen = zip_le16(h + 32);
    u32 rec = 46 + nlen + xlen + clen;
    if (rec > z->cd_end - z->next_off) return ZIP_ERR_CORRUPT;

    e->flags = zip_le16(h + 8);
    e->method = zip_le16(h + 10);
    e->dos_time = zip_le16(h + 12);
    e->dos_date = zip_le16(h + 14);
    e->crc = zip_le32(h + 16);
    e->csize = zip_le32(h + 20);
    e->usize = zip_le32(h + 24);
    e->local_off = zip_le32(h + 42);
    if (e->csize == 0xFFFFFFFFu || e->usize == 0xFFFFFFFFu || e->local_off == 0xFFFFFFFFu)
        return ZIP_ERR_ZIP64;
    e->is_utf8 = (e->flags >> 11) & 1;

    u32 take = nlen < ZIP_NAME_MAX - 1 ? nlen : ZIP_NAME_MAX - 1;
    if (take) {
        rc = zip_read_at(z, z->next_off + 46, (u8*)e->name, take);
        if (rc != ZIP_OK) return rc;
    }
    e->name[take] = 0;
    e->name_len = nlen;
    e->name_cut = take != nlen;
    e->name_has_nul = 0;
    for (u32 i = 0; i < take; i++) if (!e->name[i]) e->name_has_nul = 1;
    e->is_dir = 0;
    if (nlen) {
        u8 last;
        rc = zip_read_at(z, z->next_off + 46 + nlen - 1, &last, 1);
        if (rc != ZIP_OK) return rc;
        e->is_dir = last == '/';
    }

    z->next_off += rec;
    z->next_index++;
    return ZIP_OK;
}

/* Is this a relative path that stays inside the destination folder?
 * max_part is the longest file name the filesystem lists (31 on YouOS).
 * One final '/' (a folder entry) is accepted. */
static int zip_name_check(const zip_entry_t* e, u32 max_part) {
    const u8* s = (const u8*)e->name;
    if (e->name_has_nul || e->name_len == 0) return ZIP_NAME_UNSAFE;
    /* a leading '/' is caught below as an empty first part */
    if (e->name_cut) return ZIP_NAME_TOO_LONG;
    u32 start = 0; int too_long = 0;
    for (u32 i = 0; i <= e->name_len; i++) {
        u8 c = i < e->name_len ? s[i] : 0;
        if (c == '/' || c == 0) {
            u32 n = i - start;
            if (n == 0 && !(i == e->name_len && e->is_dir)) return ZIP_NAME_UNSAFE;
            if (n == 1 && s[start] == '.') return ZIP_NAME_UNSAFE;
            if (n == 2 && s[start] == '.' && s[start + 1] == '.') return ZIP_NAME_UNSAFE;
            if (n > max_part) too_long = 1;
            start = i + 1;
        } else if (c < 32 || c == 127 || c == '\\') {
            return ZIP_NAME_UNSAFE;
        }
    }
    return too_long ? ZIP_NAME_TOO_LONG : ZIP_NAME_OK;
}

/* Where an entry's compressed data starts, checked to lie before the directory. */
static int zip_locate(zip_t* z, const zip_entry_t* e, u32* data) {
    u8 h[30];
    if (e->local_off > z->cd_start - z->base) return ZIP_ERR_CORRUPT;
    u32 lh = z->base + e->local_off;
    int rc = zip_read_at(z, lh, h, 30);
    if (rc != ZIP_OK) return rc;
    if (zip_le32(h) != 0x04034B50u) return ZIP_ERR_CORRUPT;
    /* the local name and extra lengths may differ from the central ones */
    u32 skip = 30u + zip_le16(h + 26) + zip_le16(h + 28);
    if (skip > z->cd_start - lh || e->csize > z->cd_start - lh - skip) return ZIP_ERR_CORRUPT;
    *data = lh + skip;
    return ZIP_OK;
}

/* Unpack one entry into out (at least e->usize bytes). comp is work space of at
 * least e->csize bytes for deflated entries; stored entries do not use it.
 * On any error the contents of out must not be used. */
static int zip_extract(zip_t* z, const zip_entry_t* e, u8* comp, u32 comp_cap,
                       u8* out, u32 out_cap) {
    u32 data;
    if (e->flags & 1) return ZIP_ERR_ENCRYPTED;
    if (e->method != 0 && e->method != 8) return ZIP_ERR_METHOD;
    if (e->usize > out_cap || (e->method == 8 && e->csize > comp_cap)) return ZIP_ERR_TOO_LARGE;
    int rc = zip_locate(z, e, &data);
    if (rc != ZIP_OK) return rc;

    if (e->method == 0) {
        if (e->csize != e->usize) return ZIP_ERR_CORRUPT;
        if (e->usize) { rc = zip_read_at(z, data, out, e->usize); if (rc != ZIP_OK) return rc; }
    } else {
        if (e->csize) { rc = zip_read_at(z, data, comp, e->csize); if (rc != ZIP_OK) return rc; }
        if (inflate_raw(comp, e->csize, out, e->usize) != e->usize) return ZIP_ERR_CORRUPT;
    }
    return zip_crc32(out, e->usize) == e->crc ? ZIP_OK : ZIP_ERR_CRC;
}

#endif /* YOUOS_ZIP_H */
