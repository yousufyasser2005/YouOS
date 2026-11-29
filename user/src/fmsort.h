/* fmsort.h -- sorting a folder listing (or a library) for the file manager. Pure and allocation-free: the caller
 * owns an index array `order[]`; the entries themselves are never moved or copied (userspace has no memcpy, and
 * indices are cheaper anyway). The sort is STABLE: entries that compare equal keep their listing order.
 *
 * Name order is "natural" and ignores case: file2 < File10 (digits compare as numbers), and "a" vs "A" is only
 * broken by the plain byte order so the result is always deterministic. Folders can be kept before files. */
#ifndef FMSORT_H
#define FMSORT_H

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif

enum { FMS_NAME = 0, FMS_SIZE, FMS_MODIFIED, FMS_CREATED, FMS_TYPE };

typedef struct { int key; int desc; int dirs_first; } FmSort;

/* What the sort needs to know about one entry; filled by an accessor so the same sort serves FsEnt listings and
 * the library index. */
typedef struct {
    const char* name; unsigned long long size, mtime, ctime; int is_dir;
} FmKey;
typedef void (*FmKeyFn)(const void* base, int idx, FmKey* out);

static inline int fms_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static inline int fms_isdigit(int c) { return c >= '0' && c <= '9'; }

/* Natural, case-insensitive name comparison; <0, 0, >0. Equal names that differ only in case, or in leading zeros
 * of a number, are ordered by plain byte order so the answer is never 0 for two different strings. */
static inline int fms_name_cmp(const char* a, const char* b) {
    const char* pa = a; const char* pb = b;
    while (*pa && *pb) {
        if (fms_isdigit(*pa) && fms_isdigit(*pb)) {
            const char* ea = pa; const char* eb = pb;
            while (*pa == '0' && fms_isdigit(pa[1])) pa++;          /* leading zeros do not count */
            while (*pb == '0' && fms_isdigit(pb[1])) pb++;
            int la = 0, lb = 0;
            while (fms_isdigit(pa[la])) la++;
            while (fms_isdigit(pb[lb])) lb++;
            if (la != lb) return la < lb ? -1 : 1;                  /* fewer digits = smaller number */
            for (int i = 0; i < la; i++) if (pa[i] != pb[i]) return pa[i] < pb[i] ? -1 : 1;
            pa += la; pb += lb;
            (void)ea; (void)eb;
            continue;
        }
        int ca = fms_lower((unsigned char)*pa), cb = fms_lower((unsigned char)*pb);
        if (ca != cb) return ca < cb ? -1 : 1;
        pa++; pb++;
    }
    if (*pa || *pb) return *pa ? 1 : -1;                            /* the shorter one first */
    for (;; a++, b++) {                                             /* same ignoring case and zeros: byte order */
        if (*a != *b) return (unsigned char)*a < (unsigned char)*b ? -1 : 1;
        if (!*a) return 0;
    }
}

/* The extension (text after the last dot, none for ".bashrc" or "x."), as a pointer into the name. */
static inline const char* fms_ext(const char* name) {
    const char* dot = 0;
    for (const char* p = name; *p; p++) if (*p == '.') dot = p;
    if (!dot || dot == name || !dot[1]) return "";
    return dot + 1;
}

static inline int fms_cmp_u64(unsigned long long a, unsigned long long b) { return a < b ? -1 : (a > b ? 1 : 0); }

/* Order of two entries under `s`: <0 when a goes first. */
static inline int fms_compare(const FmKey* a, const FmKey* b, const FmSort* s) {
    if (s->dirs_first && a->is_dir != b->is_dir) return a->is_dir ? -1 : 1;     /* not affected by `desc` */
    int c = 0;
    switch (s->key) {
        case FMS_SIZE:     c = fms_cmp_u64(a->size, b->size); break;
        case FMS_MODIFIED: c = fms_cmp_u64(a->mtime, b->mtime); break;
        case FMS_CREATED:  c = fms_cmp_u64(a->ctime ? a->ctime : a->mtime, b->ctime ? b->ctime : b->mtime); break;
        case FMS_TYPE:     c = fms_name_cmp(fms_ext(a->name), fms_ext(b->name)); break;
        default:           c = fms_name_cmp(a->name, b->name); break;
    }
    if (s->desc) c = -c;
    if (c == 0 && s->key != FMS_NAME) c = fms_name_cmp(a->name, b->name);        /* ties: by name, always ascending */
    return c;
}

/* Sorts order[0..n) (indices into the caller's entries) with a stable bottom-up merge sort; tmp[] must hold n
 * indices. n up to 65535. */
static inline void fm_sort(const void* base, FmKeyFn key, unsigned short* order, int n, FmSort s, unsigned short* tmp) {
    for (int width = 1; width < n; width *= 2) {
        for (int lo = 0; lo < n; lo += 2 * width) {
            int mid = lo + width < n ? lo + width : n, hi = lo + 2 * width < n ? lo + 2 * width : n;
            int i = lo, j = mid, k = lo;
            while (i < mid && j < hi) {
                FmKey ka, kb; key(base, order[i], &ka); key(base, order[j], &kb);
                if (fms_compare(&kb, &ka, &s) < 0) tmp[k++] = order[j++];            /* strictly smaller: take right */
                else tmp[k++] = order[i++];                                          /* equal: keep left first (stable) */
            }
            while (i < mid) tmp[k++] = order[i++];
            while (j < hi)  tmp[k++] = order[j++];
        }
        for (int i = 0; i < n; i++) order[i] = tmp[i];
    }
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#endif
