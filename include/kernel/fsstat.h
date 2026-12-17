/* fsstat.h -- how full the /ycfs file system is (SYS_FSSTAT, syscall 64). 64 bytes, the same layout in the kernel
 * and in user programs, checked at compile time. Plain C types only; the helpers are pure integer code so the
 * kernel harness and the host tests can use them too. */
#ifndef FSSTAT_H
#define FSSTAT_H

typedef struct {
    unsigned long long block_size;     /* bytes per block (4096) */
    unsigned long long total_blocks;   /* the whole file system, metadata included (the same number `ycfs.py info` calls size) */
    unsigned long long free_blocks;    /* blocks nobody uses; blocks a running write has set aside but not yet used count as free */
    unsigned long long total_inodes;   /* inode slots, as the superblock has them (slot 0 is never used) */
    unsigned long long free_inodes;
    unsigned long long data_start;     /* blocks before the data area: superblock, bitmaps, inode table, journal */
    unsigned long long reserved[2];    /* zero */
} FsStat;

_Static_assert(sizeof(FsStat) == 64, "FsStat must stay 64 bytes: kernel and user programs share this layout");

/* Can these numbers be believed? (A zeroed or garbled answer must show as "not available", never as a bar.) */
static inline int fss_valid(const FsStat *s) {
    return s->block_size >= 512 && s->block_size <= 1048576ULL
        && s->total_blocks > s->data_start
        && s->free_blocks <= s->total_blocks - s->data_start
        && s->total_inodes >= 2 && s->free_inodes <= s->total_inodes;
}
static inline unsigned long long fss_total_bytes(const FsStat *s) { return s->total_blocks * s->block_size; }
static inline unsigned long long fss_free_bytes(const FsStat *s)  { return s->free_blocks * s->block_size; }
static inline unsigned long long fss_used_bytes(const FsStat *s)  { return (s->total_blocks - s->free_blocks) * s->block_size; }
/* Files and folders: every used inode except slot 0 and the root folder. */
static inline unsigned long long fss_items(const FsStat *s) {
    unsigned long long used = s->total_inodes - s->free_inodes;
    return used > 2 ? used - 2 : 0;
}
/* Used part in tenths of a percent, 0..1000. Rounded down (so it is 1000 only when nothing is free), but never 0 while
 * anything is used, so the bar and the text cannot claim "empty" or "full" wrongly. */
static inline int fss_used_permille(const FsStat *s) {
    unsigned long long used = s->total_blocks - s->free_blocks;
    int p = (int)(used * 1000ULL / s->total_blocks);
    if (used > 0 && p == 0) p = 1;
    return p;
}
/* Width in pixels of the filled part of a bar w pixels wide: at least 1 while anything is used, never the full width
 * while something is free. */
static inline int fss_bar_px(int permille, int w) {
    if (w <= 0 || permille <= 0) return 0;
    if (permille >= 1000) return w;
    int px = (int)((long long)w * permille / 1000);
    if (px < 1) px = 1;
    return px;
}
/* 0 = fine, 1 = getting full (90%), 2 = nearly full (97%) */
static inline int fss_level(int permille) { return permille >= 970 ? 2 : permille >= 900 ? 1 : 0; }
/* "34.7%" into out (at least 8 bytes); returns the length. */
static inline int fss_fmt_percent(char *out, int permille) {
    int n = 0, whole = permille / 10, frac = permille % 10;
    char t[8]; int k = 0;
    if (whole == 0) t[k++] = '0'; else while (whole > 0) { t[k++] = (char)('0' + whole % 10); whole /= 10; }
    while (k > 0) out[n++] = t[--k];
    out[n++] = '.'; out[n++] = (char)('0' + frac); out[n++] = '%'; out[n] = 0;
    return n;
}

#endif
