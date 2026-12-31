/* fsapi.h -- SYS_FS(op, a, b, c): files as POSIX programs expect them, on /ycfs. SYS_CLOCK(op): time since boot.
 * Shared by the kernel (kernel/fs/fsapi.c, ycfs.c) and the C library. Every call returns >= 0, or minus an errno
 * value (the same numbers as Linux and musl). Paths are full ("/ycfs/..."), with no "." or ".." in them. */
#ifndef KERNEL_FSAPI_H
#define KERNEL_FSAPI_H
#include <stdint.h>

#define FS_OPEN      0   /* (path, flags, mode) -> descriptor, from 3 */
#define FS_CLOSE     1   /* (fd) */
#define FS_READ      2   /* (fd, buf, len) -> bytes read, 0 = end; at most FS_IO_MAX a call */
#define FS_WRITE     3   /* (fd, buf, len) -> bytes written, at most FS_IO_MAX a call. -EAGAIN: call again (a gap
                          * before the position is still being filled with zeros) */
#define FS_SEEK      4   /* (fd, int64 offset, whence 0=SET 1=CUR 2=END) -> position; past the end is allowed */
#define FS_FSTAT     5   /* (fd, fs_stat_t*) */
#define FS_STAT      6   /* (path, fs_stat_t*) */
#define FS_TRUNCATE  7   /* (fd, length); -EAGAIN as above */
#define FS_READDIR   8   /* (path, fs_dirent_t*, max | skip << 32) -> entries */
#define FS_GETFL     9   /* (fd) -> the open flags */
#define FS_SETFL    10   /* (fd, flags): only FSO_APPEND and FSO_NONBLOCK change */

#define FSO_ACCMODE   3
#define FSO_WRONLY    1
#define FSO_RDWR      2
#define FSO_CREAT     0100
#define FSO_EXCL      0200
#define FSO_TRUNC     01000
#define FSO_APPEND    02000
#define FSO_NONBLOCK  04000
#define FSO_DIRECTORY 0200000

#define FSE_PERM 1
#define FSE_NOENT 2
#define FSE_IO 5
#define FSE_BADF 9
#define FSE_AGAIN 11
#define FSE_ACCES 13
#define FSE_EXIST 17
#define FSE_NOTDIR 20
#define FSE_ISDIR 21
#define FSE_INVAL 22
#define FSE_NFILE 23
#define FSE_MFILE 24
#define FSE_FBIG 27
#define FSE_NOSPC 28
#define FSE_NAMETOOLONG 36

#define FS_PATH_MAX   512
#define FS_NAME_MAX   55
#define FS_IO_MAX     (1u << 20)
#define FS_FD_PER_PROGRAM 32
#define FS_FD_TOTAL   128
#define FS_FILE_MAX   ((12ull + 1024 + 1024 * 1024) * 4096)

#define FS_MODE_DIR   040000
#define FS_MODE_FILE  0100000

typedef struct {
    uint64_t size, mtime, ctime;          /* seconds since 1970 (fstime.h) */
    uint32_t ino, mode, uid, gid;         /* mode: FS_MODE_DIR or FS_MODE_FILE | permission bits */
    uint32_t blocks, pad;                 /* 4 KB blocks */
} fs_stat_t;

typedef struct {
    uint32_t ino;
    uint8_t  is_dir;
    char     name[FS_NAME_MAX + 4];       /* NUL-terminated */
} fs_dirent_t;
_Static_assert(sizeof(fs_stat_t) == 48 && sizeof(fs_dirent_t) == 64, "shared by kernel and programs");

#define CLOCK_OP_UPTIME 0   /* ticks since boot (100 a second) */
#define CLOCK_OP_CPU    1   /* ticks the program's main thread has run */

/* ---- kernel side ---- */
int64_t fs_call(uint32_t pid, uint64_t op, uint64_t a, uint64_t b, uint64_t c);
void    fs_release(uint32_t pid);         /* the program is gone: close what it left open */
void    fs_init(void);
#endif
