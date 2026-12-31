#ifndef KERNEL_YCFS_H
#define KERNEL_YCFS_H

#include <stdint.h>
#include <kernel/fsent.h>
#include <kernel/fsstat.h>

/*
 * YCFS — Yousuf-Claude File System
 * Phase 1: read-only, real nested directories, bitmap-based free space.
 *
 * Starts 64MB into the disk (well past FAT16's own extent) and runs to
 * the end of the disk -- its size comes from the superblock, so the same
 * driver handles anything from a 16MB test image to a multi-TB drive.
 * No second physical drive needed, since the ATA driver only supports
 * one. Mounted at /ycfs alongside FAT16's /disk.
 *
 * Format versions:
 *   v1  one-block bitmaps (max 128MB), files up to 12 direct + 1 indirect
 *       block (~4MB).
 *   v2  multi-block bitmaps (any size up to 16TB), persistent allocation
 *       hints, plus a double-indirect block per inode (files up to ~4GB).
 * The driver reads both; v1 superblocks simply have zeros in the new
 * fields, which mean "one bitmap block, hint 0".
 */

#define YCFS_MAGIC          0x59434653u   /* "YCFS" */
#define YCFS_BLOCK_SIZE     4096
#define YCFS_START_LBA      131072u       /* 64MB / 512 */

#define YCFS_TYPE_FILE      1
#define YCFS_TYPE_DIR       2

#define YCFS_DIRECT_BLOCKS  12
#define YCFS_NAME_MAX       55             /* +1 for NUL = 56 */

typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t block_size;
    uint32_t total_blocks;
    uint32_t total_inodes;
    uint32_t free_blocks;
    uint32_t free_inodes;
    uint32_t inode_bitmap_block;
    uint32_t block_bitmap_block;
    uint32_t inode_table_block;
    uint32_t inode_table_blocks;
    uint32_t data_start_block;
    uint32_t root_inode;
    uint32_t journal_start_block;  /* phase 3 */
    uint32_t journal_num_blocks;   /* 0 = no journal (old/unformatted) */
    /* ---- v2 fields (all zero in a v1 image) ---- */
    uint32_t block_bitmap_blocks;  /* length of the block bitmap in blocks; 0 = 1 */
    uint32_t inode_bitmap_blocks;  /* length of the inode bitmap in blocks; 0 = 1 */
    uint32_t block_hint;           /* where the next free-block search starts */
    uint32_t inode_hint;           /* where the next free-inode search starts */
    /* ---- crash safety (all zero in an older image = "clean") ---- */
    uint32_t state;                /* YCFS_STATE_CLEAN after a proper shutdown, YCFS_STATE_MOUNTED while in use */
    uint32_t mount_count;          /* how many times the disk has been mounted */
    uint32_t recovered_blocks;     /* leaked blocks the boot-time recovery has freed, all boots together */
    uint8_t  reserved[4096 - 76 - 12];
} __attribute__((packed)) ycfs_superblock_t;
_Static_assert(sizeof(ycfs_superblock_t) == 4096, "the superblock is one 4096 byte block");

#define YCFS_STATE_CLEAN    0u
#define YCFS_STATE_MOUNTED  1u

/* What the boot-time recovery did (it only runs when the previous session did not end with a clean shutdown). */
typedef struct {
    int      ran;               /* 1 = the disk was found "in use" at mount and the recovery sweep ran */
    uint32_t inodes;            /* files and folders examined */
    uint32_t leaked_freed;      /* blocks marked used that no file owns: freed */
    uint32_t remarked;          /* blocks a file owns that were marked free: marked used again */
    uint32_t double_claimed;    /* blocks two files both claim (reported, never changed) */
    uint32_t bad_pointers;      /* pointers outside the disk (ignored) */
    int      counter_fixed;     /* the free-block counter in the superblock was wrong */
    uint32_t orphans_relinked;  /* real files nobody named (a delete cut short): linked into /lost+found */
    uint32_t orphans_discarded; /* inode bits set for something that is not an inode: cleared */
    uint32_t inode_bits_fixed;  /* inodes a name leads to but that were marked free: marked used again */
    uint32_t counts_fixed;      /* files whose own block count was wrong */
    int      inode_counter_fixed;
    uint32_t dup_names_removed; /* a second name for the same file (a rename cut short): the extra entry removed */
    int      names_checked;     /* the directory tree could be walked (steps 1, 2, 4 ran) */
} ycfs_recovery_t;
const ycfs_recovery_t* ycfs_recovery_info(void);
uint32_t ycfs_state(void);                 /* the flag as stored in the superblock */
uint32_t ycfs_mount_count(void);
uint32_t ycfs_recovered_total(void);
/* Flushes everything and marks the disk clean. Takes the storage lock and never gives it back: nothing may write
 * after the flag says "clean". Call it last, right before powering off or resetting. */
void ycfs_shutdown_prepare(void);
int ycfs_recovery_summary(char* out, int cap);   /* a line for the system log; 0 when no recovery ran */

/* ---- journaling ----
 * A redo journal (kernel/fs/ycfs.c, docs/atomic_metadata.md): an operation's changed blocks are held in memory, written
 * to the journal, committed by one record with a checksum, and only then put in place. At mount a committed
 * transaction is applied; anything else is dropped, and the blocks in place were never touched. */
int ycfs_journal_self_test(void);
/* 256 sectors (first LBA, a multiple of 256) inside the journal that hold nothing right now, or 0. */
uint64_t ycfs_dma_scratch_lba(void);

/* Owner/group/permission bits, added for Phase 3.5 item 4 (multi-user
 * + POSIX-style permissions). uid 0 = root; every user gets a private
 * group by default (uid == gid), matching common Unix convention.
 * perm is a standard 9-bit rwxrwxrwx field (owner/group/other), same
 * bit layout as a traditional Unix mode (e.g. 0644, 0755). */
#define YCFS_PERM_R(shift) (0x4 << (shift))
#define YCFS_PERM_W(shift) (0x2 << (shift))
#define YCFS_PERM_X(shift) (0x1 << (shift))
#define YCFS_PERM_OWNER_SHIFT 6
#define YCFS_PERM_GROUP_SHIFT 3
#define YCFS_PERM_OTHER_SHIFT 0
#define YCFS_ROOT_UID 0
#define YCFS_ROOT_GID 0

typedef struct {
    uint32_t mode;          /* YCFS_TYPE_FILE or YCFS_TYPE_DIR */
    uint64_t size;
    uint32_t links_count;
    uint32_t blocks_used;
    uint32_t direct[YCFS_DIRECT_BLOCKS];
    uint32_t indirect;
    uint64_t mtime;
    uint32_t uid;            /* owner user ID (0 = root) */
    uint32_t gid;            /* owner group ID (0 = root group) */
    uint16_t perm;           /* rwxrwxrwx permission bits */
    uint32_t dindirect;      /* v2: block of pointers to indirect blocks (0 = none) */
    uint64_t ctime;          /* created (seconds since 1970, fstime.h); 0 on files made before this field existed */
    uint8_t  reserved[128 - (4+8+4+4+48+4+8+4+4+2+4+8)];
} __attribute__((packed)) ycfs_inode_t;
_Static_assert(sizeof(ycfs_inode_t) == 128, "the inode is 128 bytes on disk");

typedef struct {
    uint32_t inode;          /* 0 = unused slot */
    uint16_t rec_len;        /* reserved for future variable-length use */
    uint8_t  name_len;
    uint8_t  file_type;      /* YCFS_TYPE_FILE or YCFS_TYPE_DIR */
    char     name[56];
} __attribute__((packed)) ycfs_dirent_t;

int      ycfs_init(void);
/* Give the file system `blocks` * 4 KB of memory to cache the blocks it reads (NULL: no cache). */
void ycfs_cache_enable(void* mem, uint32_t blocks);
uint32_t ycfs_root_inode(void);
int      ycfs_lookup(uint32_t dir_inode, const char* name,
                      uint32_t* out_inode, uint32_t* out_type, uint64_t* out_size);
int64_t  ycfs_read(uint32_t inode_num, uint64_t offset, uint32_t size, void* buf);

/* Phase 2: writes */
int64_t  ycfs_write(uint32_t inode_num, uint64_t offset, uint32_t size, const void* buf);
int      ycfs_create(uint32_t dir_inode, const char* name, uint32_t type, uint32_t* out_inode);
int      ycfs_check_access(uint32_t inode_num, int want);
int      ycfs_get_owner(const char* path, uint32_t* uid_out, uint32_t* gid_out, uint16_t* perm_out);
int      ycfs_chmod(const char* path, uint16_t perm);
int      ycfs_chown(const char* path, uint32_t new_uid, uint32_t new_gid);
#define YCFS_WANT_R 0x4
#define YCFS_WANT_W 0x2
#define YCFS_WANT_X 0x1

/* Same field layout as fat16_entry_t (char name[32]; uint32_t size;
 * uint8_t is_dir;) so listings look identical to callers regardless of
 * which filesystem backs a path. */
typedef struct {
    char     name[32];
    uint32_t size;
    uint8_t  is_dir;
} ycfs_entry_t;
typedef FsEnt ycfs_entry3_t;

/* Path-based ops, mirroring fat16's own convention: accept a full path
 * (leading "/ycfs/" or bare "ycfs/" prefix optional, stripped internally)
 * and resolve real nested directories via repeated ycfs_lookup(). */
int ycfs_unlink(const char* path);
/* Delete up to 32 paths (files or empty folders) in one go, with far fewer disk writes than 32 ycfs_unlink calls: one
 * atomic transaction for the whole list (split only if it would not fit). Returns how many paths from the start
 * of the list were removed; the next one (if any) was refused as ycfs_unlink would refuse it and nothing after it was
 * touched. (SYS_UNLINKV, syscall 65.) */
int ycfs_unlink_many(const char* const* paths, int n);
int ycfs_mkdir(const char* path);
int ycfs_rename(const char* old_path, const char* new_path);
int ycfs_stat(const char* path, uint32_t* size_out, uint8_t* is_dir_out);
int ycfs_list_dir(const char* path, ycfs_entry_t* entries, int max_entries);
/* Extended listing: 64-bit size and both time stamps (SYS_READDIR3). Same entries, same order, as ycfs_list_dir.
 * The first `skip` entries are left out, so a folder of any size can be read a page at a time
 * (skip = entries already read; the order does not change while nothing is created or deleted). */
int ycfs_list_dir3(const char* path, ycfs_entry3_t* entries, int max_entries, int skip);
/* Counts every change to the file system (create, write, delete, rename ...). Starts at 1 and only grows; a
 * program that cached a listing re-reads it when this number moved (SYS_FSSEQ). */
uint64_t ycfs_change_seq(void);
/* How full the file system is (SYS_FSSTAT). A snapshot taken without the storage lock, so it never blocks behind a long
 * write: blocks a running write has set aside count as free, and the numbers may be off by a few blocks of that write. */
void ycfs_get_stats(FsStat* out);
int64_t ycfs_savefile(const char* path, const void* buf, uint32_t size);
/* A file of the kernel's own in the root folder (the system log): written whoever is logged in, owned by root, 0644. */
int64_t ycfs_save_system(const char* name, const void* buf, uint32_t size);
/* One short line about this boot's repair, for the desktop's notification; 0 if no repair sweep ran. */
const char* ycfs_recovery_note(void);
/* Piecewise write: offset 0 creates/empties the file, later offsets append. */
int64_t ycfs_write_chunk(const char* path, uint64_t offset, const void* buf, uint32_t len);
int64_t ycfs_read_file(const char* path, void* buf, uint32_t max_size);

/* By inode, for SYS_FS (kernel/fsapi.h): 0 or a count, or minus an errno value. */
#include <kernel/fsapi.h>
extern void (*ycfs_inode_gone)(uint32_t inode_num);
int     ycfs_fs_open(const char* path, int flags, int mode, uint32_t* ino);
int     ycfs_fs_lookup(const char* path, uint32_t* ino);
int     ycfs_fs_stat(uint32_t ino, fs_stat_t* out);
int64_t ycfs_fs_write(uint32_t ino, uint64_t off, const void* buf, uint32_t len);
int     ycfs_fs_truncate(uint32_t ino, uint64_t len);
int     ycfs_fs_readdir(const char* path, fs_dirent_t* out, int max, int skip);

#endif
