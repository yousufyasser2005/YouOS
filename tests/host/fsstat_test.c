/* Host test for include/kernel/fsstat.h: the FsStat layout and the pure helpers (validity, bytes, items, percent, bar). */
#include <stdio.h>
#include <string.h>
#include <stddef.h>
#include "include/kernel/fsstat.h"
static int fails = 0, checks = 0;
static void ck(int c, const char *m) { checks++; if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); fails++; } }
static FsStat mk(unsigned long long total, unsigned long long free_, unsigned long long start, unsigned long long it, unsigned long long ifree) {
    FsStat s; memset(&s, 0, sizeof s); s.block_size = 4096; s.total_blocks = total; s.free_blocks = free_; s.data_start = start; s.total_inodes = it; s.free_inodes = ifree; return s;
}
int main(void) {
    ck(sizeof(FsStat) == 64 && offsetof(FsStat, block_size) == 0 && offsetof(FsStat, total_blocks) == 8 && offsetof(FsStat, free_blocks) == 16 && offsetof(FsStat, total_inodes) == 24 && offsetof(FsStat, free_inodes) == 32 && offsetof(FsStat, data_start) == 40 && offsetof(FsStat, reserved) == 48, "FsStat is 64 bytes with the documented field offsets (kernel and user programs share it)");

    /* ---- validity ---- */
    FsStat g = mk(245760, 244661, 1099, 30720, 30718);
    ck(fss_valid(&g), "numbers from a real fresh file system are valid");
    { FsStat z; memset(&z, 0, sizeof z); ck(!fss_valid(&z), "an all-zero answer is not valid"); }
    { FsStat b = g; b.block_size = 0; ck(!fss_valid(&b), "block size 0 is not valid"); b.block_size = 511; ck(!fss_valid(&b), "block size 511 is not valid"); b.block_size = 512; ck(fss_valid(&b), "block size 512 is valid"); b.block_size = 1048576; ck(fss_valid(&b), "block size 1 MiB is valid"); b.block_size = 1048577; ck(!fss_valid(&b), "block size above 1 MiB is not valid"); }
    { FsStat b = g; b.total_blocks = b.data_start; ck(!fss_valid(&b), "no data area (total == data_start) is not valid"); b.total_blocks = b.data_start + 1; b.free_blocks = 1; ck(fss_valid(&b), "a data area of one block, free, is valid"); b.free_blocks = 2; ck(!fss_valid(&b), "more free blocks than the data area has is not valid"); }
    { FsStat b = g; b.total_blocks = b.data_start; b.free_blocks = 0; ck(!fss_valid(&b), "no data area at all (total == data_start, nothing free) is not valid either"); }
    { FsStat b = g; b.free_blocks = g.total_blocks - g.data_start; ck(fss_valid(&b), "free == the whole data area is valid"); b.free_blocks++; ck(!fss_valid(&b), "one more than the data area is not valid"); }
    { FsStat b = g; b.total_inodes = 1; b.free_inodes = 0; ck(!fss_valid(&b), "fewer than 2 inodes is not valid"); b = g; b.free_inodes = b.total_inodes + 1; ck(!fss_valid(&b), "more free inodes than inodes is not valid"); b.free_inodes = b.total_inodes; ck(fss_valid(&b), "all inodes free is valid"); }

    /* ---- bytes and items ---- */
    ck(fss_total_bytes(&g) == 245760ULL * 4096 && fss_free_bytes(&g) == 244661ULL * 4096 && fss_used_bytes(&g) == 1099ULL * 4096 && fss_used_bytes(&g) + fss_free_bytes(&g) == fss_total_bytes(&g), "total, free and used bytes add up (and do not overflow 32 bits: 3.9 GB disk)");
    { FsStat k = mk(1000, 400, 10, 50, 40); k.block_size = 512; ck(fss_total_bytes(&k) == 512000 && fss_free_bytes(&k) == 204800 && fss_used_bytes(&k) == 307200, "the byte totals use the block size the kernel reports (512 here), not a fixed 4096"); }
    { FsStat big = mk(1032192, 765075, 4197, 129024, 128889); ck(fss_total_bytes(&big) == 4227858432ULL && fss_free_bytes(&big) == 3133747200ULL, "the 3.9 GB disk of the real machine: sizes beyond 4 GiB-ish do not wrap"); }
    { FsStat t = g; unsigned long long used[] = { 0, 1, 2, 3, 4, 135 }, want[] = { 0, 0, 0, 1, 2, 133 };
      int ok = 1; for (int i = 0; i < 6; i++) { t.free_inodes = t.total_inodes - used[i]; if (fss_items(&t) != want[i]) ok = 0; }
      ck(ok, "items = used inodes minus slot 0 and the root folder (never negative)"); }

    /* ---- percent ---- */
    ck(fss_used_permille(&g) == 4, "a fresh disk (1099 of 245760 blocks used) is 0.4%");
    { FsStat e = mk(1000, 1000, 0, 10, 8); ck(fss_used_permille(&e) == 0, "nothing used is exactly 0"); }
    { FsStat t = mk(1000000, 999999, 0, 10, 8); ck(fss_used_permille(&t) == 1, "one block of a million used still shows 0.1% (never 'empty' while something is used)"); }
    { FsStat f = mk(1000, 0, 10, 10, 8); ck(fss_used_permille(&f) == 1000, "nothing free is 100.0%"); }
    { FsStat f = mk(1000000, 1, 10, 10, 8); ck(fss_used_permille(&f) == 999, "one block free of a million is 99.9%, not 100"); }
    { FsStat h = mk(1000, 500, 0, 10, 8); ck(fss_used_permille(&h) == 500, "half used is 50.0%"); }
    { int ok = 1, prev = -1; FsStat s = mk(4000, 0, 0, 10, 8); for (unsigned long long fr = 4000;; fr--) { s.free_blocks = fr; int p = fss_used_permille(&s); if (p < prev || p < 0 || p > 1000) ok = 0; prev = p; if (fr == 0) break; } ck(ok && prev == 1000, "as the disk fills the percentage only goes up, from 0 to 1000"); }

    /* ---- the bar ---- */
    ck(fss_bar_px(0, 300) == 0 && fss_bar_px(1, 300) == 1 && fss_bar_px(500, 300) == 150 && fss_bar_px(999, 300) == 299 && fss_bar_px(1000, 300) == 300, "bar 300 px: 0 -> 0, 0.1% -> 1 px, 50% -> 150, 99.9% -> 299, 100% -> 300");
    ck(fss_bar_px(500, 0) == 0 && fss_bar_px(500, -5) == 0 && fss_bar_px(-3, 300) == 0 && fss_bar_px(5000, 300) == 300, "no width, negative values and out-of-range values are safe");
    { int ok = 1; for (int w = 1; w <= 400; w++) { int prev = 0; for (int pm = 0; pm <= 1000; pm++) { int px = fss_bar_px(pm, w); if (px < prev || px > w) ok = 0; if (pm > 0 && px < 1) ok = 0; if (pm < 1000 && w > 1 && px >= w) ok = 0; if (pm == 1000 && px != w) ok = 0; if (pm == 0 && px != 0) ok = 0; prev = px; } }
      ck(ok, "for every width 1..400 and every percentage: never more than the width, monotone, >=1 px when anything is used, never full while something is free, full at 100%"); }

    /* ---- warning level ---- */
    ck(fss_level(0) == 0 && fss_level(899) == 0 && fss_level(900) == 1 && fss_level(969) == 1 && fss_level(970) == 2 && fss_level(1000) == 2, "level: fine below 90.0%, getting full from 90.0%, nearly full from 97.0%");

    /* ---- the text ---- */
    { struct { int pm; const char *t; } c[] = { { 0, "0.0%" }, { 1, "0.1%" }, { 9, "0.9%" }, { 10, "1.0%" }, { 99, "9.9%" }, { 347, "34.7%" }, { 500, "50.0%" }, { 999, "99.9%" }, { 1000, "100.0%" } };
      int ok = 1; for (unsigned i = 0; i < sizeof c / sizeof *c; i++) { char b[16]; memset(b, 'Z', sizeof b); int n = fss_fmt_percent(b, c[i].pm); if (strcmp(b, c[i].t) || n != (int)strlen(c[i].t) || b[n + 1] != 'Z') ok = 0; }
      ck(ok, "percent text: 0.0%, 0.1%, 0.9%, 1.0%, 9.9%, 34.7%, 50.0%, 99.9%, 100.0% - exact length, no write past the end"); }
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
