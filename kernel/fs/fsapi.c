/* fsapi.c -- SYS_FS (include/kernel/fsapi.h): each program's open files. A descriptor is an inode and a position;
 * it is closed when its program ends. Permissions are checked when the file is opened, as in POSIX. A file deleted
 * while open leaves its descriptors answering -EIO. System calls run with interrupts off on one processor, so the
 * table needs no lock; but the disk calls sleep, so a slot is looked at again (`serial`) after them. */
#include <kernel/fsapi.h>
#include <kernel/ycfs.h>

typedef struct {
    uint32_t pid;          /* 0 = free */
    uint32_t ino;          /* 0 = the file was deleted */
    uint32_t flags, serial;
    uint64_t pos;
} fsfd_t;
static fsfd_t table[FS_FD_TOTAL];
static int16_t slot_of[FS_FD_TOTAL];       /* the number the program knows, 3.. */
static uint32_t serials;

static void gone(uint32_t ino) {
    for (int i = 0; i < FS_FD_TOTAL; i++) if (table[i].pid && table[i].ino == ino) table[i].ino = 0;
}
void fs_init(void) { ycfs_inode_gone = gone; }
void fs_release(uint32_t pid) {
    for (int i = 0; i < FS_FD_TOTAL; i++) if (table[i].pid == pid) table[i].pid = 0;
}

static fsfd_t* lookup(uint32_t pid, uint64_t fd) {
    for (int i = 0; i < FS_FD_TOTAL; i++) if (table[i].pid == pid && (uint64_t)slot_of[i] == fd) return &table[i];
    return 0;
}

static int copy_path(uint64_t from, char* to) {
    const char* p = (const char*)from;
    if (!p) return -FSE_INVAL;
    int n = 0;
    while (p[n]) { if (n == FS_PATH_MAX - 1) return -FSE_NAMETOOLONG; to[n] = p[n]; n++; }
    to[n] = 0;
    const char* q = to[0] == '/' ? to + 1 : to;
    if (!(q[0] == 'y' && q[1] == 'c' && q[2] == 'f' && q[3] == 's' && (q[4] == '/' || !q[4]))) return -FSE_NOENT;
    return 0;
}

static int64_t do_open(uint32_t pid, uint64_t upath, uint32_t flags, int mode) {
    char path[FS_PATH_MAX];
    int r = copy_path(upath, path);
    if (r) return r;
    uint32_t ino = 0;
    r = ycfs_fs_open(path, (int)flags, mode, &ino);
    if (r) return r;
    /* a slot and the lowest free number, chosen after the disk work */
    int free_slot = -1, mine = 0, number = 3;
    for (int i = 0; i < FS_FD_TOTAL; i++) {
        if (!table[i].pid) { if (free_slot < 0) free_slot = i; }
        else if (table[i].pid == pid) mine++;
    }
    if (mine >= FS_FD_PER_PROGRAM) return -FSE_MFILE;
    if (free_slot < 0) return -FSE_NFILE;
    while (lookup(pid, (uint64_t)number)) number++;
    table[free_slot].pid = pid; table[free_slot].ino = ino; table[free_slot].flags = flags;
    table[free_slot].pos = 0; table[free_slot].serial = ++serials;
    slot_of[free_slot] = (int16_t)number;
    return number;
}

int64_t fs_call(uint32_t pid, uint64_t op, uint64_t a, uint64_t b, uint64_t c) {
    char path[FS_PATH_MAX];
    int r;
    switch (op) {
    case FS_OPEN: return do_open(pid, a, (uint32_t)b, (int)c);
    case FS_STAT: {
        if (!b) return -FSE_INVAL;
        if ((r = copy_path(a, path)) != 0) return r;
        uint32_t ino = 0;
        /* no permission on the file itself is needed to ask about it */
        r = ycfs_fs_lookup(path, &ino);
        return r ? r : ycfs_fs_stat(ino, (fs_stat_t*)b);
    }
    case FS_READDIR: {
        uint32_t max = (uint32_t)c, skip = (uint32_t)(c >> 32);
        if (!b || !max || max > 4096 || skip > 1000000) return -FSE_INVAL;
        if ((r = copy_path(a, path)) != 0) return r;
        return ycfs_fs_readdir(path, (fs_dirent_t*)b, (int)max, (int)skip);
    }
    }

    fsfd_t* f = lookup(pid, a);
    if (!f) return -FSE_BADF;
    if (op == FS_CLOSE) { f->pid = 0; return 0; }
    if (op == FS_GETFL) return f->flags & ~(uint32_t)(FSO_CREAT | FSO_EXCL | FSO_TRUNC);
    if (op == FS_SETFL) {
        f->flags = (f->flags & ~(uint32_t)(FSO_APPEND | FSO_NONBLOCK)) | ((uint32_t)b & (FSO_APPEND | FSO_NONBLOCK));
        return 0;
    }
    if (!f->ino) return -FSE_IO;
    uint32_t ino = f->ino, serial = f->serial, flags = f->flags;
    fs_stat_t st;
    switch (op) {
    case FS_FSTAT:
        return b ? ycfs_fs_stat(ino, (fs_stat_t*)b) : -FSE_INVAL;
    case FS_SEEK: {
        int64_t base = 0, off = (int64_t)b;
        if (c == 1) base = (int64_t)f->pos;
        else if (c == 2) {
            if ((r = ycfs_fs_stat(ino, &st)) != 0) return r;
            base = (int64_t)st.size;
        } else if (c != 0) return -FSE_INVAL;
        if (off < -base || off > (int64_t)FS_FILE_MAX) return -FSE_INVAL;
        if (f->serial == serial) f->pos = (uint64_t)(base + off);
        return base + off;
    }
    case FS_READ: {
        if ((flags & FSO_ACCMODE) == FSO_WRONLY) return -FSE_BADF;
        if ((r = ycfs_fs_stat(ino, &st)) != 0) return r;
        if ((st.mode & FS_MODE_DIR) == FS_MODE_DIR) return -FSE_ISDIR;
        uint32_t len = c > FS_IO_MAX ? FS_IO_MAX : (uint32_t)c;
        uint64_t pos = f->pos;
        if (!len || pos >= st.size) return 0;
        int64_t n = ycfs_read(ino, pos, len, (void*)b);
        if (n <= 0) return -FSE_IO;
        if (f->serial == serial) f->pos = pos + (uint64_t)n;
        return n;
    }
    case FS_WRITE: {
        if ((flags & FSO_ACCMODE) == 0) return -FSE_BADF;
        uint64_t pos = f->pos;
        if (flags & FSO_APPEND) {
            if ((r = ycfs_fs_stat(ino, &st)) != 0) return r;
            pos = st.size;
        }
        int64_t n = ycfs_fs_write(ino, pos, (const void*)b, c > FS_IO_MAX ? FS_IO_MAX : (uint32_t)c);
        if (n > 0 && f->serial == serial) f->pos = pos + (uint64_t)n;
        return n;
    }
    case FS_TRUNCATE:
        if ((flags & FSO_ACCMODE) == 0 || (int64_t)b < 0) return -FSE_INVAL;
        return ycfs_fs_truncate(ino, b);
    }
    return -FSE_INVAL;
}
