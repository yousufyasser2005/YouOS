/* Host test for user/src/media/zip.h. Usage: zip_test <fixture dir> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64;
#include "user/src/media/zip.h"

static int fails = 0;
static void ck(int c, const char* m) { printf("  %s  %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }

typedef struct { u8* p; u32 n; int fail_after; } mem_t;
static int mem_read(void* ctx, u32 off, u8* buf, u32 n) {
    mem_t* m = ctx;
    if (off > m->n || n > m->n - off) { printf("  FAIL  read outside the file\n"); exit(1); }
    if (m->fail_after == 0) return 1;
    if (m->fail_after > 0) m->fail_after--;
    memcpy(buf, m->p + off, n);
    return 0;
}
static const char* dir;
static mem_t load(const char* name) {
    char path[512]; snprintf(path, sizeof path, "%s/%s", dir, name);
    FILE* f = fopen(path, "rb"); if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f);
    mem_t m = { malloc(n ? n : 1), (u32)n, -1 };
    if (fread(m.p, 1, n, f) != (size_t)n) exit(1);
    fclose(f);
    return m;
}

#define CAP (1u << 20)

/* Extract every entry and compare with expect<i>. Buffers are exact-size, so
 * the sanitizer sees any byte written past them. */
static void good(const char* name) {
    mem_t m = load(name); zip_t z; zip_entry_t e; char msg[128];
    int ok = zip_open(&z, mem_read, &m, m.n) == ZIP_OK && z.count == 6;
    int i = 0, rc = ZIP_OK;
    while (ok && (rc = zip_next(&z, &e)) == ZIP_OK) {
        char x[32]; snprintf(x, sizeof x, "expect%d", i);
        mem_t want = load(x);
        u8* comp = malloc(e.csize ? e.csize : 1); u8* out = malloc(e.usize ? e.usize : 1);
        ok = e.usize == want.n && zip_extract(&z, &e, comp, e.csize, out, e.usize) == ZIP_OK
             && !memcmp(out, want.p, want.n) && zip_name_check(&e, 31) == ZIP_NAME_OK
             && e.is_dir == (i == 2);
        if (i == 3) ok = ok && !strcmp(e.name, "dir/text.txt");
        free(comp); free(out); free(want.p); i++;
    }
    ok = ok && rc == ZIP_END && i == 6;
    snprintf(msg, sizeof msg, "%s: six entries list and extract byte for byte", name);
    ck(ok, msg);
    free(m.p);
}

/* Open and extract the first entry; return the first error. */
static int first(const char* name, u32 cap) {
    static u8 comp[CAP], out[CAP];
    mem_t m = load(name); zip_t z; zip_entry_t e;
    int rc = zip_open(&z, mem_read, &m, m.n);
    if (rc == ZIP_OK) rc = zip_next(&z, &e);
    if (rc == ZIP_OK) rc = zip_extract(&z, &e, comp, CAP, out, cap);
    free(m.p);
    return rc;
}

static void walk(mem_t* m) {       /* whatever happens, stay inside the buffers */
    static u8 comp[CAP], out[CAP];
    zip_t z; zip_entry_t e;
    if (zip_open(&z, mem_read, m, m->n) != ZIP_OK) return;
    while (zip_next(&z, &e) == ZIP_OK) {
        zip_name_check(&e, 31);
        zip_extract(&z, &e, comp, CAP, out, CAP);
    }
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    dir = argv[1];

    ck(zip_crc32((const u8*)"123456789", 9) == 0xCBF43926u, "CRC-32 check value");
    good("deflated.zip");
    good("stored.zip");
    good("descriptor.zip");
    good("comment.zip");
    good("prefixed.zip");
    good("fakeend.zip");
    {
        int ok = 1;
        for (int n = 990; n <= 1030; n++) {
            char x[32]; snprintf(x, sizeof x, "split%d.zip", n);
            mem_t m = load(x); zip_t z;
            if (zip_open(&z, mem_read, &m, m.n) != ZIP_OK || z.count != 6) ok = 0;
            free(m.p);
        }
        ck(ok, "end record is found wherever it falls in the search window");
    }
    ck(first("overrun.zip", CAP) == ZIP_ERR_CORRUPT, "data running into the directory is refused");
    {
        mem_t m = load("overlong.zip"); zip_t z; zip_entry_t e;
        int rc = zip_open(&z, mem_read, &m, m.n), n = 0;
        while (rc == ZIP_OK && (rc = zip_next(&z, &e)) == ZIP_OK) n++;
        ck(n == 5 && rc == ZIP_ERR_CORRUPT, "record running past the directory is refused");
        free(m.p);
    }

    ck(first("encrypted.zip", CAP) == ZIP_ERR_ENCRYPTED, "encrypted entry is refused");
    ck(first("method.zip", CAP) == ZIP_ERR_METHOD, "unknown method is refused");
    ck(first("badcrc.zip", CAP) == ZIP_ERR_CRC, "wrong checksum is detected");
    ck(first("zip64.zip", CAP) == ZIP_ERR_ZIP64, "ZIP64 is reported");
    ck(first("multidisk.zip", CAP) == ZIP_ERR_MULTIDISK, "split archive is reported");
    ck(first("badoffset.zip", CAP) == ZIP_ERR_CORRUPT, "bad local header offset is refused");
    ck(first("hugesize.zip", CAP) == ZIP_ERR_TOO_LARGE, "oversized compressed size is refused");
    ck(first("deflated.zip", 16) == ZIP_ERR_TOO_LARGE, "output cap is respected");
    ck(first("expect3", CAP) == ZIP_ERR_NOT_ZIP, "a text file is not a ZIP");
    ck(first("expect1", CAP) == ZIP_ERR_NOT_ZIP, "an empty file is not a ZIP");

    {
        mem_t m = load("names.zip"); zip_t z; zip_entry_t e;
        static const int want[11] = { 1, 1, 1, 1, 1, 1, 1, 2, 0, 2, 0 };
        int ok = zip_open(&z, mem_read, &m, m.n) == ZIP_OK && z.count == 11, i = 0;
        while (ok && zip_next(&z, &e) == ZIP_OK) {
            if (zip_name_check(&e, 31) != want[i]) { printf("        name %d: %s\n", i, e.name); ok = 0; }
            i++;
        }
        ck(ok && i == 11, "unsafe and too-long names are classified");
        free(m.p);
    }
    {
        int ok = 1;
        for (int k = 0; k < 6 && ok; k++) {
            mem_t m = load("deflated.zip"); zip_t z; zip_entry_t e;
            static u8 comp[CAP], out[CAP];
            m.fail_after = k;
            int rc = zip_open(&z, mem_read, &m, m.n);
            while (rc == ZIP_OK) {
                rc = zip_next(&z, &e);
                if (rc == ZIP_OK) rc = zip_extract(&z, &e, comp, CAP, out, CAP);
            }
            if (rc != ZIP_ERR_IO) ok = 0;
            free(m.p);
        }
        ck(ok, "read failures are reported as read errors");
    }
    {
        mem_t m = load("deflated.zip");
        u8* orig = malloc(m.n); memcpy(orig, m.p, m.n);
        u32 full = m.n;
        for (u32 n = 0; n < full; n += n < 200 || n + 700 > full ? 1 : 397) {
            mem_t t = { malloc(n ? n : 1), n, -1 };
            memcpy(t.p, orig + (full - n), n); walk(&t);          /* head cut off */
            memcpy(t.p, orig, n); walk(&t);                       /* tail cut off */
            free(t.p);
        }
        u32 s = 1;
        for (int i = 0; i < 3000; i++) {
            memcpy(m.p, orig, full);
            for (int k = 0; k < 4; k++) {
                s = s * 1103515245u + 12345u;
                u32 at = (s >> 4) % full;
                if (i & 1) at = full - 1 - (s >> 4) % 500;        /* aim at the directory */
                m.p[at] ^= (u8)(s >> 24);
            }
            walk(&m);
        }
        ck(1, "truncated and bit-flipped archives stay in bounds");
        free(m.p); free(orig);
    }
    printf(fails ? "zip_test: %d FAILED\n" : "zip_test: all passed\n", fails);
    return fails != 0;
}
