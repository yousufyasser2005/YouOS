/* stdout and stderr, and the putc family (musl's own find the thread through fs and call Linux). */
#include <errno.h>
#include "stdio_impl.h"
#include "sys.h"
#undef stdout
#undef stderr

size_t __stdio_write(FILE* f, const unsigned char* buf, size_t len) {
    size_t held = (size_t)(f->wpos - f->wbase);
    if ((held && __yos_write(f->fd, f->wbase, held) < 0) || (len && __yos_write(f->fd, buf, len) < 0)) {
        f->wpos = f->wbase = f->wend = 0;
        f->flags |= F_ERR;
        return 0;
    }
    f->wend = f->buf + f->buf_size;
    f->wpos = f->wbase = f->buf;
    return len;
}
off_t __stdio_seek(FILE* f, off_t off, int whence) { (void)f; (void)off; (void)whence; errno = ESPIPE; return -1; }
int __stdio_close(FILE* f) { (void)f; return 0; }

static unsigned char out_buf[BUFSIZ + UNGET], err_buf[UNGET];
hidden FILE __stdout_FILE = { .buf = out_buf + UNGET, .buf_size = sizeof(out_buf) - UNGET, .fd = 1,
    .flags = F_PERM | F_NORD, .lbf = '\n', .write = __stdio_write, .seek = __stdio_seek, .close = __stdio_close };
hidden FILE __stderr_FILE = { .buf = err_buf + UNGET, .buf_size = 0, .fd = 2,
    .flags = F_PERM | F_NORD, .lbf = -1, .write = __stdio_write, .seek = __stdio_seek, .close = __stdio_close };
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
