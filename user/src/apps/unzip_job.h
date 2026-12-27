/*
 * "Extract here": the engine behind the File Manager's third kind of transfer
 * job. fs_tree.h drives it (copyd, or the desktop when there is no worker),
 * creates the destination folder first and removes it if anything fails.
 *
 * The whole directory of the archive is checked before anything is created:
 * unsafe or over-long names, passwords, unknown compression and lack of space
 * refuse the archive as a whole.
 *
 * Needs the sys_* wrappers. Error texts fit XferMsg.err (35 characters).
 */
#ifndef APPS_UNZIP_JOB_H
#define APPS_UNZIP_JOB_H

typedef unsigned char  u8;         /* the same types desktop.c declares */
typedef unsigned short u16;
typedef unsigned int   u32;
typedef unsigned long  u64;
typedef signed long    s64;

#include "../media/zip_stream.h"
#include "../../../include/kernel/fsstat.h"

#define UZ_PATH_MAX 220            /* FT_PATH_MAX */
#define UZ_NAME_MAX 31             /* what a folder listing carries */

typedef struct {
    int fd, in_file;
    zip_t zip;
    zip_entry_t e;
    zip_stream_t stream;
    char dst[UZ_PATH_MAX], path[UZ_PATH_MAX];
    u64 off, total_bytes, done_bytes;
    u32 total_files, done_files;
    const char* err;
} uz_job_t;

static uz_job_t uz = { .fd = -1 };

static const char* uz_zip_msg(int rc) {
    switch (rc) {
        case ZIP_ERR_IO: return "could not read the archive";
        case ZIP_ERR_NOT_ZIP: return "not a ZIP archive";
        case ZIP_ERR_ZIP64: return "ZIP64 is not supported";
        case ZIP_ERR_MULTIDISK: return "split archives are not supported";
        case ZIP_ERR_ENCRYPTED: return "password-protected ZIP";
        case ZIP_ERR_METHOD: return "unsupported compression method";
        case ZIP_ERR_CRC: return "a file inside is damaged";
        default: return "the archive is damaged";
    }
}

static int uz_read(void* ctx, u32 off, u8* buf, u32 n) {
    int fd = *(int*)ctx;
    if (sys_fseek(fd, off, 0) != (int64_t)off) return 1;
    while (n) {
        int64_t got = sys_fread(fd, buf, n);
        if (got <= 0) return 1;
        buf += got;
        n -= (u32)got;
    }
    return 0;
}

static void uz_close(void) {
    if (uz.fd >= 0) sys_close(uz.fd);
    uz.fd = -1;
    uz.in_file = 0;
}

static int uz_fail(const char* msg) { uz.err = msg; uz_close(); return -1; }

/* Open the archive and check all of it. 0, or -1 with uz.err set. */
static int uz_start(const char* archive, const char* dst) {
    uz_close();
    uz.err = "";
    uz.total_bytes = uz.done_bytes = 0;
    uz.total_files = uz.done_files = 0;
    int k = 0;
    while (dst[k] && k < UZ_PATH_MAX - 1) { uz.dst[k] = dst[k]; k++; }
    uz.dst[k] = 0;
    if (dst[k]) return uz_fail("path too long");

    uz.fd = sys_open(archive, 0);
    if (uz.fd < 0) return uz_fail("cannot open the archive");
    int64_t size = sys_fsize(uz.fd);
    if (size < 0 || (u64)size > 0xFFFFFFFFu) return uz_fail("could not read the archive");
    int rc = zip_open(&uz.zip, uz_read, &uz.fd, (u32)size);
    if (rc != ZIP_OK) return uz_fail(uz_zip_msg(rc));

    u64 blocks = 0;
    while ((rc = zip_next(&uz.zip, &uz.e)) == ZIP_OK) {
        int bad = zip_name_check(&uz.e, UZ_NAME_MAX);
        if (bad == ZIP_NAME_UNSAFE) return uz_fail("unsafe file name in the archive");
        if (bad == ZIP_NAME_TOO_LONG) return uz_fail("a name in it is over 31 characters");
        if ((u32)k + 1 + uz.e.name_len >= UZ_PATH_MAX) return uz_fail("path too long");
        if (uz.e.is_dir) continue;
        if (uz.e.flags & 1) return uz_fail(uz_zip_msg(ZIP_ERR_ENCRYPTED));
        if (uz.e.method != 0 && uz.e.method != 8) return uz_fail(uz_zip_msg(ZIP_ERR_METHOD));
        uz.total_files++;
        uz.total_bytes += uz.e.usize;
        blocks += ((u64)uz.e.usize + 4095) / 4096;
    }
    if (rc != ZIP_END) return uz_fail(uz_zip_msg(rc));

    FsStat fs;
    if (sys_fsstat(&fs) == 0 && fss_valid(&fs) && blocks > fs.free_blocks)
        return uz_fail("not enough free space");
    zip_rewind(&uz.zip);
    return 0;
}

/* One piece of work: a folder, the start of a file, or one buffer of its
 * data. 1 = more to do, 0 = finished, -1 = failed (uz.err). */
static int uz_step(u8* buf, u32 cap) {
    if (uz.fd < 0) return -1;
    if (uz.in_file) {
        /* a whole buffer per call: each write has a high fixed cost on disk */
        long n = zip_stream_read(&uz.stream, buf, cap);
        if (n < 0) return uz_fail(uz_zip_msg((int)-n));
        if (n || !uz.off) {                /* an empty file still has to be created */
            if (sys_save_chunk(uz.path, buf, (u64)n, uz.off) != n)
                return uz_fail(uz.off ? "write failed (disk full?)" : "cannot create a file");
            uz.off += (u64)n;
            uz.done_bytes += (u64)n;
        }
        if (n == 0) { uz.in_file = 0; uz.done_files++; }
        return 1;
    }
    int rc = zip_next(&uz.zip, &uz.e);
    if (rc == ZIP_END) { uz_close(); return 0; }
    if (rc != ZIP_OK) return uz_fail(uz_zip_msg(rc));
    if (zip_name_check(&uz.e, UZ_NAME_MAX) != ZIP_NAME_OK) return uz_fail("unsafe file name in the archive");

    u32 k = 0;
    while (uz.dst[k]) { uz.path[k] = uz.dst[k]; k++; }
    uz.path[k++] = '/';
    /* make the folders on the way; one that exists already is fine */
    for (u32 i = 0; i < uz.e.name_len && k < UZ_PATH_MAX - 1; i++) {
        if (uz.e.name[i] == '/') { uz.path[k] = 0; sys_mkdir(uz.path); }
        uz.path[k++] = uz.e.name[i];
    }
    uz.path[k] = 0;
    if (uz.e.is_dir) return 1;

    int old = sys_open(uz.path, 0);
    if (old >= 0) { sys_close(old); return uz_fail("same name twice in the archive"); }
    rc = zip_stream_open(&uz.stream, &uz.zip, &uz.e);
    if (rc != ZIP_OK) return uz_fail(uz_zip_msg(rc));
    uz.off = 0;
    uz.in_file = 1;
    return 1;
}

#endif /* APPS_UNZIP_JOB_H */
