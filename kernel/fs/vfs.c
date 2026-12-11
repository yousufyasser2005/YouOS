#include <kernel/vfs.h>
#include <kernel/vga.h>
#include <kernel/heap.h>

static vfs_node_t* vfs_root = 0;
static vfs_fd_t    fd_table[MAX_OPEN_FILES];
/* How many of the system-wide (not per process) file descriptors are in use: for the freeze detective's report. */
int vfs_open_count(void) { int n = 0; for (int i = 0; i < MAX_OPEN_FILES; i++) if (fd_table[i].used) n++; return n; }

void vfs_init(void) {
    for (int i = 0; i < MAX_OPEN_FILES; i++) fd_table[i].used = 0;
    vga_puts_color("  [OK] VFS initialized\n", VGA_LIGHT_GREEN, VGA_BLACK);
}

void vfs_mount_root(vfs_node_t* root) {
    vfs_root = root;
    vga_puts_color("  [OK] Root filesystem mounted\n", VGA_LIGHT_GREEN, VGA_BLACK);
}

/* Resolve a path to a vfs_node */
vfs_node_t* vfs_resolve(const char* path) {
    if (!vfs_root) return 0;
    if (path[0] == '/') path++;  /* skip leading slash */

    /* Empty path = root */
    if (path[0] == 0) return vfs_root;

    /* Walk directories */
    vfs_node_t* node = vfs_root;
    char part[VFS_NAME_MAX];

    while (*path) {
        /* Extract next path component */
        int i = 0;
        while (*path && *path != '/') part[i++] = *path++;
        part[i] = 0;
        if (*path == '/') path++;

        /* Find child */
        if (!node->finddir) return 0;
        vfs_node_t* next = node->finddir(node, part);
        /* Free the node we just walked through if it was a dynamically
         * allocated intermediate directory node (never the mount root or
         * a static mount-point node — those have dynamic == 0). The final
         * resolved node (next, once the loop ends) is left for the caller
         * (vfs_open) to free later via vfs_close(). */
        if (node != vfs_root && node->dynamic) kfree(node);
        node = next;
        if (!node) return 0;
    }
    return node;
}

int vfs_open(const char* path, int flags) {
    (void)flags;
    vfs_node_t* node = vfs_resolve(path);
    if (!node) return -1;

    /* Find free fd slot */
    for (int i = 0; i < MAX_OPEN_FILES; i++) {
        if (!fd_table[i].used) {
            fd_table[i].node   = node;
            fd_table[i].offset = 0;
            fd_table[i].used   = 1;
            return i;
        }
    }
    return -1;  /* too many open files */
}

int vfs_close(int fd) {
    if (fd < 0 || fd >= MAX_OPEN_FILES || !fd_table[fd].used) return -1;
    vfs_node_t* node = fd_table[fd].node;
    fd_table[fd].used = 0;
    if (node && node->close) {
        node->close(node);
        kfree(node);
    }
    return 0;
}

uint64_t vfs_read(int fd, void* buf, uint64_t size) {
    if (fd < 0 || fd >= MAX_OPEN_FILES || !fd_table[fd].used) return 0;
    vfs_fd_t*   f    = &fd_table[fd];
    vfs_node_t* node = f->node;
    if (!node->read) return 0;
    uint64_t n = node->read(node, f->offset, size, (uint8_t*)buf);
    f->offset += n;
    return n;
}

uint64_t vfs_write(int fd, const void* buf, uint64_t size) {
    if (fd < 0 || fd >= MAX_OPEN_FILES || !fd_table[fd].used) return 0;
    vfs_fd_t*   f    = &fd_table[fd];
    vfs_node_t* node = f->node;
    if (!node->write) return 0;
    uint64_t n = node->write(node, f->offset, size, (const uint8_t*)buf);
    f->offset += n;
    return n;
}

int64_t vfs_size(int fd) {
    if (fd < 0 || fd >= MAX_OPEN_FILES || !fd_table[fd].used) return -1;
    return (int64_t)fd_table[fd].node->size;
}

int64_t vfs_seek(int fd, int64_t offset, int whence) {
    if (fd < 0 || fd >= MAX_OPEN_FILES || !fd_table[fd].used) return -1;
    vfs_fd_t*   f    = &fd_table[fd];
    vfs_node_t* node = f->node;
    int64_t size = (int64_t)node->size;
    int64_t base;
    if      (whence == VFS_SEEK_SET) base = 0;
    else if (whence == VFS_SEEK_CUR) base = (int64_t)f->offset;
    else if (whence == VFS_SEEK_END) base = size;
    else return -1;

    int64_t target = base + offset;
    if (target < 0) return -1;
    if (target > size) target = size;

    if (node->seek && node->seek(node, (uint64_t)target) != 0) return -1;
    f->offset = (uint64_t)target;
    return target;
}
