/* msel.h -- the File Manager's multi-selection: a set of 64-bit hashes of full paths, so it survives re-sorting and
 * reloading of a listing. The set only counts while the "primary" selected item is one of its members (the desktop
 * checks that); anything that selects some other item thereby drops it. Pure code. Test: tests/host/msel_ui_test.c. */
#pragma once
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#define MS_MAX 1024
typedef struct { int n; unsigned long long anchor; unsigned long long h[MS_MAX]; } MSel;
static unsigned long long ms_hash(const char* s) {
    unsigned long long h = 14695981039346656037ULL;
    while (*s) { h ^= (unsigned char)*s++; h *= 1099511628211ULL; }
    return h;
}
static int ms_find(const MSel* m, unsigned long long h) { for (int i = 0; i < m->n; i++) if (m->h[i] == h) return i; return -1; }
static int ms_has(const MSel* m, unsigned long long h) { return ms_find(m, h) >= 0; }
static void ms_add(MSel* m, unsigned long long h) { if (!ms_has(m, h) && m->n < MS_MAX) m->h[m->n++] = h; }
static void ms_remove(MSel* m, unsigned long long h) { int i = ms_find(m, h); if (i >= 0) m->h[i] = m->h[--m->n]; }
static void ms_clear(MSel* m) { m->n = 0; }
