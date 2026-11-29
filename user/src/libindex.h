/* libindex.h -- the library index: a list of every file on the disk, tagged with the libraries it belongs to, built
 * a little at a time so the desktop never stalls, and rebuilt when the file system says something changed.
 *
 * HOW IT WORKS
 *  - li_step() reads ONE page of ONE folder through a callback (the desktop passes SYS_READDIR3; the host test
 *    passes a fake disk), stores the files it sees (name, size, modified time, library bits from libclass.h) and
 *    queues the sub-folders. Folders are walked breadth-first through the folder table itself; folders that start
 *    with '.' and "lost+found" are not entered. The desktop calls li_step a few times per frame.
 *  - Files are queried at any time, even while the walk is still going: li_query() returns the indices of the
 *    files of one library that also match the search box.
 *  - li_poll() is called every frame with the file system's change counter (SYS_FSSEQ). A change marks the index
 *    dirty; once the running walk has finished, at most once per LI_RESCAN_TICKS and never while `hold` is set
 *    (a copy or delete is running), the walk restarts. A walk in progress is never thrown away half-built.
 *
 * LIMITS (reported, never silent): LI_MAX_FILES files and LI_MAX_DIRS folders; anything beyond is counted in
 * `lost_files` / `lost_dirs` so the screen can say "showing the first N". No libc, no allocation. */
#ifndef LIBINDEX_H
#define LIBINDEX_H

#include "../../include/kernel/fsent.h"
#include "libclass.h"
#include "fmsearch.h"
#include "fmsort.h"

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#endif

#define LI_MAX_FILES    4096
#define LI_MAX_DIRS     512
#define LI_PAGE         64                /* entries read per step */
#define LI_RESCAN_TICKS 300               /* at least 3 s between two rescans (100 ticks per second) */
#define LI_NONE         0xFFFF
#define LI_DEPTH_MAX    32                /* deepest folder level indexed; deeper folders are counted in lost_dirs */

typedef struct {
    char name[32];
    unsigned long long size, mtime, ctime;
    unsigned short parent;                /* index into dirs[] */
    unsigned short mask;                  /* libclass bits; 0 = in no library (still listed under Recent) */
} LiFile;

typedef struct { char name[32]; unsigned short parent; unsigned short depth; } LiDir;   /* depth: 0 for the root */

enum { LI_IDLE = 0, LI_SCANNING, LI_DONE };

/* Lists up to `max` entries of `path`, leaving out the first `skip`; returns the count or -1. */
typedef int (*LiListFn)(const char* path, FsEnt* out, int max, int skip, void* ctx);

typedef struct {
    LiFile files[LI_MAX_FILES];
    LiDir  dirs[LI_MAX_DIRS];
    FsEnt  page[LI_PAGE];
    int nfiles, ndirs;
    int cur_dir, cur_skip;                /* the folder being read and how many of its entries are done */
    int state;
    int lost_files, lost_dirs;            /* things that did not fit */
    int failed_dirs;                      /* folders that could not be read (permission, removed meanwhile) */
    unsigned long long seen_seq;          /* change counter when the current walk started */
    unsigned long long last_start;        /* tick of the last restart */
    int dirty;                            /* a change was seen after the walk started */
    int walks;                            /* how many walks have been started (for tests and the status line) */
} LibIndex;

static inline void li_cstr_copy32(char* dst, const char* src) {
    int i = 0;
    while (src[i] && i < 31) { dst[i] = src[i]; i++; }
    while (i < 32) dst[i++] = 0;
}

static inline void li_init(LibIndex* li) {
    li->nfiles = 0; li->ndirs = 0; li->cur_dir = 0; li->cur_skip = 0; li->state = LI_IDLE;
    li->lost_files = 0; li->lost_dirs = 0; li->failed_dirs = 0;
    li->seen_seq = 0; li->last_start = 0; li->dirty = 0; li->walks = 0;
}

/* Begins a fresh walk at "/ycfs" (the root has parent LI_NONE and an empty name). */
static inline void li_start(LibIndex* li, unsigned long long seq, unsigned long long now) {
    li->nfiles = 0; li->ndirs = 1; li->cur_dir = 0; li->cur_skip = 0; li->state = LI_SCANNING;
    li->lost_files = 0; li->lost_dirs = 0; li->failed_dirs = 0;
    li->dirs[0].name[0] = 0; li->dirs[0].parent = LI_NONE; li->dirs[0].depth = 0;
    li->seen_seq = seq; li->last_start = now; li->dirty = 0; li->walks++;
}

/* Writes the full path of folder `d` ("/ycfs", "/ycfs/Pictures/2026") into out[cap]; returns its length. */
static inline int li_path(const LibIndex* li, int d, char* out, int cap) {
    int chain[LI_DEPTH_MAX], n = 0;
    while (d >= 0 && d < li->ndirs && li->dirs[d].parent != LI_NONE && n < LI_DEPTH_MAX) { chain[n++] = d; d = li->dirs[d].parent; }
    int pos = 0;
    const char* root = "/ycfs";
    for (int i = 0; root[i] && pos < cap - 1; i++) out[pos++] = root[i];
    for (int c = n - 1; c >= 0; c--) {
        if (pos < cap - 1) out[pos++] = '/';
        for (int i = 0; li->dirs[chain[c]].name[i] && pos < cap - 1; i++) out[pos++] = li->dirs[chain[c]].name[i];
    }
    out[pos] = 0;
    return pos;
}

/* Full path of file `f` (its folder, a slash, its name). */
static inline int li_file_path(const LibIndex* li, int f, char* out, int cap) {
    int pos = li_path(li, li->files[f].parent, out, cap);
    if (pos < cap - 1) out[pos++] = '/';
    for (int i = 0; li->files[f].name[i] && pos < cap - 1; i++) out[pos++] = li->files[f].name[i];
    out[pos] = 0;
    return pos;
}

static inline int li_skip_dir(const char* name) {
    if (name[0] == '.') return 1;
    const char* lf = "lost+found"; int i = 0;
    while (lf[i] && name[i] == lf[i]) i++;
    return lf[i] == 0 && name[i] == 0;
}

/* Reads one page. Returns 1 while there is more to do, 0 when the walk is finished (or was not running). */
static inline int li_step(LibIndex* li, LiListFn fn, void* ctx) {
    if (li->state != LI_SCANNING) return 0;
    if (li->cur_dir >= li->ndirs) { li->state = LI_DONE; return 0; }
    char path[160]; li_path(li, li->cur_dir, path, (int)sizeof path);
    int n = fn(path, li->page, LI_PAGE, li->cur_skip, ctx);
    if (n < 0) { li->failed_dirs++; li->cur_dir++; li->cur_skip = 0; return li->cur_dir < li->ndirs ? 1 : (li->state = LI_DONE, 0); }
    for (int i = 0; i < n; i++) {
        FsEnt* e = &li->page[i];
        if (e->is_dir) {
            if (li_skip_dir(e->name)) continue;
            if (li->ndirs >= LI_MAX_DIRS || li->dirs[li->cur_dir].depth >= LI_DEPTH_MAX) { li->lost_dirs++; continue; }   /* too many, or too deep to name */
            li_cstr_copy32(li->dirs[li->ndirs].name, e->name);
            li->dirs[li->ndirs].parent = (unsigned short)li->cur_dir;
            li->dirs[li->ndirs].depth = (unsigned short)(li->dirs[li->cur_dir].depth + 1);
            li->ndirs++;
        } else {
            if (li->nfiles >= LI_MAX_FILES) { li->lost_files++; continue; }
            LiFile* f = &li->files[li->nfiles++];
            li_cstr_copy32(f->name, e->name);
            f->size = e->size; f->mtime = e->mtime; f->ctime = e->ctime;
            f->parent = (unsigned short)li->cur_dir;
            f->mask = (unsigned short)lib_classify(e->name);
        }
    }
    if (n < LI_PAGE) { li->cur_dir++; li->cur_skip = 0; }              /* a short page is the end of this folder */
    else li->cur_skip += n;
    if (li->cur_dir >= li->ndirs) { li->state = LI_DONE; return 0; }
    return 1;
}

/* Runs the walk to the end (tests, the terminal command); `guard` bounds the steps so a broken callback cannot
 * loop forever. Returns the steps taken. */
static inline int li_run(LibIndex* li, LiListFn fn, void* ctx, int guard) {
    int steps = 0;
    while (steps < guard && li_step(li, fn, ctx)) steps++;
    return steps;
}

/* Called every frame. Starts the first walk, notices changes, restarts when allowed. */
static inline void li_poll(LibIndex* li, unsigned long long seq, unsigned long long now, int hold) {
    if (li->state == LI_IDLE) { li_start(li, seq, now); return; }
    if (seq != li->seen_seq) li->dirty = 1;
    if (li->dirty && !hold && li->state == LI_DONE && now - li->last_start >= LI_RESCAN_TICKS) li_start(li, seq, now);
}

static inline int li_member(const LibIndex* li, int f, int lib) {
    if (lib == LIB_RECENT) return 1;                                   /* Recent: every file */
    if (lib < 0 || lib >= LIB_KINDS) return 0;
    return (li->files[f].mask >> lib) & 1;
}

/* Collects the files of `lib` whose name matches `query` ("" = all) into out[0..max); returns how many were
 * found in total (may exceed max: then only the first max were stored). */
static inline int li_query(const LibIndex* li, int lib, const char* query, unsigned short* out, int max) {
    int found = 0, active = fm_query_active(query);
    for (int f = 0; f < li->nfiles; f++) {
        if (!li_member(li, f, lib)) continue;
        if (active && !fm_match(query, li->files[f].name)) continue;
        if (found < max) out[found] = (unsigned short)f;
        found++;
    }
    return found;
}

/* Accessor so fm_sort can order library results (base = the LibIndex). */
static inline void li_key(const void* base, int idx, FmKey* out) {
    const LibIndex* li = (const LibIndex*)base;
    out->name = li->files[idx].name; out->size = li->files[idx].size;
    out->mtime = li->files[idx].mtime; out->ctime = li->files[idx].ctime; out->is_dir = 0;
}

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif
#endif
