/* fsent.h -- one directory entry as the extended listing (SYS_READDIR3) returns it. 64 bytes, the same layout
 * in the kernel (ycfs_entry3_t) and in user programs (FsEnt), checked at compile time. Plain C types only. */
#ifndef FSENT_H
#define FSENT_H

typedef struct {
    char               name[32];    /* NUL-terminated, at most 31 characters */
    unsigned long long size;        /* bytes; 0 for a directory */
    unsigned long long mtime;       /* modified, seconds since 1970 (fstime.h); 0 = unknown */
    unsigned long long ctime;       /* created, same units; 0 = unknown (older files: the desktop shows mtime) */
    unsigned char      is_dir;
    unsigned char      pad[7];
} FsEnt;

_Static_assert(sizeof(FsEnt) == 64, "FsEnt must stay 64 bytes: kernel and user programs share this layout");

#endif
