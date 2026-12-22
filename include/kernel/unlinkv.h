/* unlinkv.h -- the argument format of SYS_UNLINKV (syscall 65): delete several files or empty folders in one call.
 *
 *   SYS_UNLINKV(packed, len, count) -> how many paths, counted from the start of the list, were removed (0 .. count);
 *   the next one was refused (as SYS_UNLINK would refuse it) and nothing after it was touched. -1 for bad arguments
 *   (unlinkv_split fails) or when nothing could be done at all.
 *
 * `packed` holds `count` paths, each ending in a NUL byte, one right after the other, `len` bytes in all (bytes after
 * the last path are ignored). At most UNLINKV_MAX_PATHS paths and UNLINKV_MAX_BYTES bytes per call. /ycfs paths are
 * deleted together with far fewer disk writes (ycfs_unlink_many); any other path is deleted on its own.
 *
 * Pure code, no kernel or libc calls: the kernel parses with unlinkv_split, programs pack with unlinkv_add, and
 * tests/host/unlinkv_test.c runs both. */
#pragma once
#include <stdint.h>

#define UNLINKV_MAX_PATHS 32
#define UNLINKV_MAX_BYTES 8192

/* Split `count` NUL-terminated paths packed in `len` bytes into out[0..count-1]. Returns count, or -1 when `packed` is
 * NULL, len is 0 or above UNLINKV_MAX_BYTES, count is 0 or above UNLINKV_MAX_PATHS, a path is not terminated inside
 * `len` bytes, there are fewer than `count` paths, or a path is empty. */
static inline int unlinkv_split(const char* packed, uint64_t len, uint64_t count, const char** out) {
    if (!packed || len == 0 || len > UNLINKV_MAX_BYTES || count == 0 || count > UNLINKV_MAX_PATHS) return -1;
    uint64_t off = 0;
    for (uint64_t n = 0; n < count; n++) {
        if (off >= len) return -1;                       /* ran out of bytes before the n-th path */
        if (packed[off] == 0) return -1;                 /* an empty path */
        out[n] = packed + off;
        while (off < len && packed[off]) off++;
        if (off >= len) return -1;                       /* no NUL inside len bytes */
        off++;                                           /* step over the NUL */
    }
    return (int)count;
}

/* Append `path` (and its NUL) to the packed list `buf` of capacity `cap`, whose length so far is *len.
 * Returns 0, or -1 (the list is left as it was) when the path is empty or does not fit. */
static inline int unlinkv_add(char* buf, uint64_t cap, uint64_t* len, const char* path) {
    if (!path || !path[0]) return -1;
    uint64_t n = 0;
    while (path[n]) n++;
    if (*len + n + 1 > cap || *len + n + 1 > UNLINKV_MAX_BYTES) return -1;
    for (uint64_t i = 0; i <= n; i++) buf[*len + i] = path[i];
    *len += n + 1;
    return 0;
}
