/* stdout and stderr, and the putc family (musl's own find the thread through fs and call Linux). */
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "stdio_impl.h"
#include "sys.h"
#undef stdout
#undef stderr
#undef stdin

size_t __stdio_write(FILE* f, const unsigned char* buf, size_t len) {
    size_t held = (size_t)(f->wpos - f->wbase);
    if ((held && write(f->fd, f->wbase, held) != (ssize_t)held) || (len && write(f->fd, buf, len) != (ssize_t)len)) {
        f->wpos = f->wbase = f->wend = 0;
        f->flags |= F_ERR;
        return 0;
    }
    f->wend = f->buf + f->buf_size;
    f->wpos = f->wbase = f->buf;
    return len;
}
off_t __stdio_seek(FILE* f, off_t off, int whence) { return lseek(f->fd, off, whence); }
int __stdio_close(FILE* f) { return f->fd > 2 ? close(f->fd) : 0; }
size_t __stdio_read(FILE* f, unsigned char* buf, size_t len) {
    /* what is asked for, and then the stream's own buffer for the reads that follow */
    unsigned char* into = len > f->buf_size ? buf : f->buf;
    ssize_t n = read(f->fd, into, into == buf ? len : f->buf_size);
    if (n <= 0) { f->flags |= n ? F_ERR : F_EOF; return 0; }
    if (into == buf) return (size_t)n;
    size_t give = (size_t)n < len ? (size_t)n : len;
    memcpy(buf, f->buf, give);
    f->rpos = f->buf + give;
    f->rend = f->buf + n;
    return give;
}

static unsigned char out_buf[BUFSIZ + UNGET], err_buf[UNGET];
hidden FILE __stdout_FILE = { .buf = out_buf + UNGET, .buf_size = sizeof(out_buf) - UNGET, .fd = 1,
    .flags = F_PERM | F_NORD, .lbf = '\n', .write = __stdio_write, .seek = __stdio_seek, .close = __stdio_close };
hidden FILE __stderr_FILE = { .buf = err_buf + UNGET, .buf_size = 0, .fd = 2,
    .flags = F_PERM | F_NORD, .lbf = -1, .write = __stdio_write, .seek = __stdio_seek, .close = __stdio_close };
static unsigned char in_buf[BUFSIZ + UNGET];
hidden FILE __stdin_FILE = { .buf = in_buf + UNGET, .buf_size = sizeof(in_buf) - UNGET, .fd = 0,
    .flags = F_PERM | F_NOWR, .read = __stdio_read, .seek = __stdio_seek, .close = __stdio_close };
FILE* const stdin = &__stdin_FILE;
FILE* volatile __stdin_used = &__stdin_FILE;
FILE* const stdout = &__stdout_FILE;
FILE* const stderr = &__stderr_FILE;
FILE* volatile __stdout_used = &__stdout_FILE;
FILE* volatile __stderr_used = &__stderr_FILE;

static int put(int c, FILE* f) {
    FLOCK(f);
    c = putc_unlocked(c, f);
    FUNLOCK(f);
    return c;
}
int fputc(int c, FILE* f) { return put(c, f); }
int (putc)(int c, FILE* f) { return put(c, f); }
int putchar(int c) { return put(c, stdout); }
int fgetc(FILE* f) {
    FLOCK(f);
    int c = getc_unlocked(f);
    FUNLOCK(f);
    return c;
}
int (getc)(FILE* f) { return fgetc(f); }
int getchar(void) { return fgetc(stdin); }

#define FILE_BUF 32768            /* each write is a transaction on the disk: few large ones */
FILE* __fdopen(int fd, const char* mode) {
    if (!strchr("rwa", *mode)) { errno = EINVAL; return 0; }
    FILE* f = malloc(sizeof *f + UNGET + FILE_BUF);
    if (!f) return 0;
    memset(f, 0, sizeof *f);
    if (!strchr(mode, '+')) f->flags = *mode == 'r' ? F_NOWR : F_NORD;
    if (*mode == 'a') {
        int fl = fcntl(fd, F_GETFL);
        if (fl >= 0 && !(fl & O_APPEND)) fcntl(fd, F_SETFL, fl | O_APPEND);
        f->flags |= F_APP;
    }
    f->fd = fd;
    f->buf = (unsigned char*)f + sizeof *f + UNGET;
    f->buf_size = FILE_BUF;
    f->lbf = fd <= 2 ? '\n' : EOF;
    f->read = __stdio_read;
    f->write = __stdio_write;
    f->seek = __stdio_seek;
    f->close = __stdio_close;
    return __ofl_add(f);
}
weak_alias(__fdopen, fdopen);

FILE* fopen(const char* restrict name, const char* restrict mode) {
    if (!strchr("rwa", *mode)) { errno = EINVAL; return 0; }
    int fd = open(name, __fmodeflags(mode), 0666);
    if (fd < 0) return 0;
    FILE* f = __fdopen(fd, mode);
    if (!f) close(fd);
    return f;
}
