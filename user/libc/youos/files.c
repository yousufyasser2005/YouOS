/* Files and folders, as POSIX has them, over SYS_FS (include/kernel/fsapi.h). Only /ycfs; a name that does not
 * start with "/" is taken from /ycfs, as there is no current folder. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../../../include/kernel/fsapi.h"
#include "sys.h"

static long check(long r) {
    if (r < 0) { errno = (int)-r; return -1; }
    return r;
}

/* "a//b/./c/.." -> "/ycfs/a//b" without ".", ".." or doubled "/" */
static int full_path(const char* in, char out[FS_PATH_MAX]) {
    if (!in || !*in) { errno = ENOENT; return -1; }
    int n = 0;
    if (*in != '/') { strcpy(out, "/ycfs"); n = 5; }
    for (const char* p = in; *p; ) {
        while (*p == '/') p++;
        int len = 0;
        while (p[len] && p[len] != '/') len++;
        if (len == 2 && p[0] == '.' && p[1] == '.') { while (n > 0 && out[--n] != '/') { } }
        else if (len && !(len == 1 && p[0] == '.')) {
            if (len > FS_NAME_MAX || n + len + 2 > FS_PATH_MAX) { errno = ENAMETOOLONG; return -1; }
            out[n++] = '/';
            memcpy(out + n, p, (size_t)len);
            n += len;
        }
        p += len;
    }
    out[n] = 0;
    if (strncmp(out, "/ycfs", 5) || (out[5] && out[5] != '/')) { errno = ENOENT; return -1; }
    return 0;
}

int open(const char* name, int flags, ...) {
    mode_t mode = 0;
    if (flags & O_CREAT) { va_list ap; va_start(ap, flags); mode = va_arg(ap, mode_t); va_end(ap); }
    char path[FS_PATH_MAX];
    if (full_path(name, path)) return -1;
    return (int)check(__yos_fs(FS_OPEN, (unsigned long)path, (unsigned long)flags, mode));
}
int creat(const char* name, mode_t mode) { return open(name, O_CREAT | O_WRONLY | O_TRUNC, mode); }

int close(int fd) {
    if (YOS_IS_SOCK(fd)) return __yos_sock_close(fd);
    return fd >= 0 && fd <= 2 ? 0 : (int)check(__yos_fs(FS_CLOSE, (unsigned long)fd, 0, 0));
}

ssize_t read(int fd, void* buf, size_t len) {
    if (YOS_IS_SOCK(fd)) return recv(fd, buf, len, 0);
    if (fd == 0) { long n = __yos_read_term(buf, len); if (n < 0) errno = EIO; return n < 0 ? -1 : n; }
    size_t done = 0;
    while (done < len) {
        long n = __yos_fs(FS_READ, (unsigned long)fd, (unsigned long)((char*)buf + done), len - done);
        if (n < 0) return done ? (ssize_t)done : (ssize_t)check(n);
        if (!n) break;
        done += (size_t)n;
    }
    return (ssize_t)done;
}

ssize_t write(int fd, const void* buf, size_t len) {
    if (YOS_IS_SOCK(fd)) return send(fd, buf, len, 0);
    if (fd == 1 || fd == 2) { long n = __yos_write(fd, buf, len); if (n < 0) errno = EIO; return n; }
    size_t done = 0;
    while (done < len) {
        long n = __yos_fs(FS_WRITE, (unsigned long)fd, (unsigned long)((const char*)buf + done), len - done);
        if (n == -EAGAIN) continue;                     /* the kernel is still filling a gap */
        if (n <= 0) return done ? (ssize_t)done : (ssize_t)check(n ? n : -ENOSPC);
        done += (size_t)n;
    }
    return (ssize_t)done;
}

off_t __lseek(int fd, off_t off, int whence) {
    if ((fd >= 0 && fd <= 2) || YOS_IS_SOCK(fd)) { errno = ESPIPE; return -1; }
    return check(__yos_fs(FS_SEEK, (unsigned long)fd, (unsigned long)off, (unsigned long)whence));
}
off_t lseek(int fd, off_t off, int whence) { return __lseek(fd, off, whence); }

int ftruncate(int fd, off_t len) {
    long r;
    do r = __yos_fs(FS_TRUNCATE, (unsigned long)fd, (unsigned long)len, 0); while (r == -EAGAIN);
    return (int)check(r);
}
int truncate(const char* name, off_t len) {
    int fd = open(name, O_WRONLY);
    if (fd < 0) return -1;
    int r = ftruncate(fd, len), e = errno;
    close(fd);
    errno = e;
    return r;
}
int fsync(int fd) { (void)fd; return 0; }        /* a write is on the disk when it returns */
int fdatasync(int fd) { (void)fd; return 0; }

int fcntl(int fd, int cmd, ...) {
    va_list ap; va_start(ap, cmd); long arg = va_arg(ap, long); va_end(ap);
    if (cmd == F_GETFD || cmd == F_SETFD) return 0;          /* nothing is inherited */
    if (YOS_IS_SOCK(fd) && cmd == F_GETFL) return __yos_sock_getfl(fd);
    if (YOS_IS_SOCK(fd) && cmd == F_SETFL) return __yos_sock_setfl(fd, arg);
    if (cmd == F_GETFL) return fd >= 0 && fd <= 2 ? O_RDWR : (int)check(__yos_fs(FS_GETFL, (unsigned long)fd, 0, 0));
    if (cmd == F_SETFL) return fd >= 0 && fd <= 2 ? 0 : (int)check(__yos_fs(FS_SETFL, (unsigned long)fd, (unsigned long)arg, 0));
    errno = EINVAL;
    return -1;
}
int isatty(int fd) {
    if (fd >= 0 && fd <= 2) return 1;
    errno = ENOTTY;
    return 0;
}

static void to_stat(const fs_stat_t* in, struct stat* st) {
    memset(st, 0, sizeof(*st));
    st->st_dev = 1;
    st->st_ino = in->ino;
    st->st_nlink = 1;
    st->st_mode = in->mode;
    st->st_uid = in->uid;
    st->st_gid = in->gid;
    st->st_size = (off_t)in->size;
    st->st_blksize = 32768;
    st->st_blocks = (blkcnt_t)in->blocks * 8;
    st->st_mtim.tv_sec = st->st_atim.tv_sec = (time_t)in->mtime;
    st->st_ctim.tv_sec = (time_t)in->ctime;
}
int fstat(int fd, struct stat* st) {
    if (YOS_IS_SOCK(fd)) {
        if (__yos_sock_getfl(fd) < 0) return -1;
        memset(st, 0, sizeof(*st)); st->st_mode = S_IFSOCK | 0600; return 0;
    }
    if (fd >= 0 && fd <= 2) { memset(st, 0, sizeof(*st)); st->st_mode = S_IFCHR | 0600; return 0; }
    fs_stat_t s;
    if (check(__yos_fs(FS_FSTAT, (unsigned long)fd, (unsigned long)&s, 0)) < 0) return -1;
    to_stat(&s, st);
    return 0;
}
static int stat_full(const char* path, struct stat* st) {
    fs_stat_t s;
    if (check(__yos_fs(FS_STAT, (unsigned long)path, (unsigned long)&s, 0)) < 0) return -1;
    to_stat(&s, st);
    return 0;
}
int stat(const char* restrict name, struct stat* restrict st) {
    char path[FS_PATH_MAX];
    return full_path(name, path) ? -1 : stat_full(path, st);
}
int lstat(const char* restrict name, struct stat* restrict st) { return stat(name, st); }     /* no links */

int access(const char* name, int want) {
    struct stat st;
    if (stat(name, &st)) return -1;
    if (want & X_OK && !(st.st_mode & 0111)) { errno = EACCES; return -1; }
    if (S_ISDIR(st.st_mode) || !(want & (R_OK | W_OK))) return 0;
    int fd = open(name, (want & W_OK) ? (want & R_OK ? O_RDWR : O_WRONLY) : O_RDONLY);
    if (fd < 0) return -1;
    close(fd);
    return 0;
}

int mkdir(const char* name, mode_t mode) {
    (void)mode;
    char path[FS_PATH_MAX]; struct stat st;
    if (full_path(name, path)) return -1;
    if (!stat_full(path, &st)) { errno = EEXIST; return -1; }
    if (__yos_mkdir(path) >= 0) return 0;
    char* cut = strrchr(path, '/');
    *cut = 0;
    errno = stat_full(path, &st) ? ENOENT : EACCES;
    return -1;
}
/* what both kinds of removal share; folder: what the name must be */
static int remove_one(const char* name, int folder) {
    char path[FS_PATH_MAX]; struct stat st;
    if (full_path(name, path) || stat_full(path, &st)) return -1;
    if (!!S_ISDIR(st.st_mode) != folder) { errno = folder ? ENOTDIR : EISDIR; return -1; }
    if (__yos_unlink(path) >= 0) return 0;
    errno = EACCES;
    if (folder) {
        fs_dirent_t one;
        if (__yos_fs(FS_READDIR, (unsigned long)path, (unsigned long)&one, 1) == 1) errno = ENOTEMPTY;
    }
    return -1;
}
int unlink(const char* name) { return remove_one(name, 0); }
int rmdir(const char* name) { return remove_one(name, 1); }
int remove(const char* name) {
    struct stat st;
    if (stat(name, &st)) return -1;
    return remove_one(name, S_ISDIR(st.st_mode));
}
/* unlike POSIX, a name that exists is not replaced: EEXIST */
int rename(const char* from, const char* to) {
    char a[FS_PATH_MAX], b[FS_PATH_MAX]; struct stat st;
    if (full_path(from, a) || full_path(to, b) || stat_full(a, &st)) return -1;
    if (!strcmp(a, b)) return 0;
    if (!stat_full(b, &st)) { errno = EEXIST; return -1; }
    if (__yos_rename(a, b) >= 0) return 0;
    errno = EACCES;
    return -1;
}

char* getcwd(char* buf, size_t size) {
    if (!buf) return strdup("/ycfs");
    if (size < 6) { errno = ERANGE; return 0; }
    return strcpy(buf, "/ycfs");
}

/* ---- folders ("." and ".." are not listed) ---- */
struct __dirstream {
    char path[FS_PATH_MAX];
    unsigned skip;              /* entries already fetched */
    int n, i;
    fs_dirent_t batch[32];
    struct dirent entry;
};
DIR* opendir(const char* name) {
    DIR* d = calloc(1, sizeof(*d));
    if (!d) return 0;
    struct stat st;
    if (full_path(name, d->path) || stat_full(d->path, &st)) { free(d); return 0; }
    if (!S_ISDIR(st.st_mode)) { free(d); errno = ENOTDIR; return 0; }
    return d;
}
struct dirent* readdir(DIR* d) {
    if (d->i == d->n) {
        long n = __yos_fs(FS_READDIR, (unsigned long)d->path, (unsigned long)d->batch, 32 | (unsigned long)d->skip << 32);
        if (n <= 0) { if (n < 0) errno = (int)-n; return 0; }
        d->n = (int)n; d->i = 0; d->skip += (unsigned)n;
    }
    fs_dirent_t* e = &d->batch[d->i++];
    d->entry.d_ino = e->ino;
    d->entry.d_off = (off_t)(d->skip - (unsigned)(d->n - d->i));
    d->entry.d_reclen = sizeof(d->entry);
    d->entry.d_type = e->is_dir ? DT_DIR : DT_REG;
    strcpy(d->entry.d_name, e->name);
    return &d->entry;
}
void rewinddir(DIR* d) { d->skip = 0; d->n = d->i = 0; }
int closedir(DIR* d) { free(d); return 0; }
