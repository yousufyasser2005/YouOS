/* foldersize.h -- how big is a folder (File Manager side panel and Properties), measured in the background.
 *
 * A folder has no size of its own: its size is the sum of everything inside it, found by walking the tree. A big folder
 * has thousands of entries and the desktop must not freeze, so the walk is a state machine: fsz_run() does a few
 * directory-listing calls (SYS_READDIR3, 32 entries each) per frame and the totals grow while the panel shows
 * "Calculating...". Same idea as the delete job in fs_tree.h: an explicit stack of frames, one page of entries per depth.
 *
 *   fsz_start(z, path, seq, now)        begin (RUN); `seq` = the /ycfs change counter (sys_fsseq) at the start
 *   fsz_run(z, max_calls, now)          advance by at most `max_calls` listing calls; returns the state
 *   fsz_cancel(z)                       forget it (IDLE)
 *   fsz_matches(z, path)                is this the folder z is measuring / has measured?
 *   fsz_wants_restart(z, path, seq, now) must a request for `path` (re)start the walk?
 *   fsz_detail(z, out, cap)             "220 files, 12 folders" / "12345 items so far" / ...
 *
 * Totals: bytes (64-bit), files, folders (all levels, the folder itself not counted), entries seen. `truncated` means the
 * numbers are a lower bound: a folder deeper than FSZ_DEPTH was not entered, a subfolder could not be read, or the walk
 * hit FSZ_MAX_ENTRIES. An unreadable top folder (or a path that is not a folder, or not on /ycfs) is FSZ_ERROR.
 *
 * Pure code: it needs only sys_readdir3 and FsEnt (fsent.h), so tests/host/foldersize_test.c runs it on a fake tree and
 * the kernel harness runs it on a real YCFS image. No libc: the user stack is 64 KB, so the pages are static. */
#pragma once
#pragma GCC optimize ("no-tree-loop-distribute-patterns")

#define FSZ_PATH          224                 /* longest path walked (the File Manager's own limit is 220) */
#define FSZ_DEPTH         24                  /* folders nested deeper than this are counted but not entered */
#define FSZ_PAGE          32                  /* entries per listing call */
#ifndef FSZ_MAX_ENTRIES
#define FSZ_MAX_ENTRIES   4000000UL           /* a runaway guard (a test may define a smaller one before including this file) */
#endif
#define FSZ_REFRESH_TICKS 100                 /* a finished result is re-measured at most this often when the disk changed */

enum { FSZ_IDLE = 0, FSZ_RUN, FSZ_DONE, FSZ_ERROR };

typedef struct { char sp[FSZ_PATH]; long skip; int n, pos, last; } FszFrame;   /* last: the page just read was short, so it was the final one */
typedef struct {
    int state, depth, truncated;
    char root[FSZ_PATH];
    unsigned long long bytes, seq, done_tick;
    unsigned long files, dirs, entries, calls;
    FszFrame fr[FSZ_DEPTH];
} FolderSize;

static FsEnt fsz_page[FSZ_DEPTH][FSZ_PAGE];   /* the listing pages, one per depth (kept while the walk is inside a subfolder) */

static int fsz_copy(char* dst, const char* src, int cap) {
    int i = 0;
    while (src[i]) { if (i + 1 >= cap) { dst[0] = 0; return -1; } dst[i] = src[i]; i++; }
    dst[i] = 0;
    return 0;
}
static int fsz_join(char* out, int cap, const char* dir, const char* name) {
    int n = 0;
    while (dir[n]) { if (n + 1 >= cap) return -1; out[n] = dir[n]; n++; }
    if (n > 0 && out[n - 1] != '/') { if (n + 1 >= cap) return -1; out[n++] = '/'; }
    for (int i = 0; name[i]; i++) { if (n + 1 >= cap) return -1; out[n++] = name[i]; }
    out[n] = 0;
    return 0;
}
static int fsz_same(const char* a, const char* b) {
    int i = 0;
    while (a[i] && a[i] == b[i]) i++;
    return a[i] == b[i];
}

static void fsz_cancel(FolderSize* z) { z->state = FSZ_IDLE; z->root[0] = 0; z->depth = 0; }

static void fsz_start(FolderSize* z, const char* path, unsigned long long seq, unsigned long long now) {
    z->bytes = 0; z->files = z->dirs = z->entries = z->calls = 0; z->truncated = 0;
    z->seq = seq; z->done_tick = now; z->depth = 0; z->root[0] = 0;
    if (!path[0] || fsz_copy(z->root, path, FSZ_PATH) != 0) { z->root[0] = 0; z->state = FSZ_ERROR; return; }
    fsz_copy(z->fr[0].sp, path, FSZ_PATH);
    z->fr[0].skip = 0; z->fr[0].n = 0; z->fr[0].pos = 0; z->fr[0].last = 0;
    z->state = FSZ_RUN;
}

/* One unit of work: read a page of the current folder, or look at one entry of the page. */
static int fsz_step(FolderSize* z) {
    if (z->state != FSZ_RUN) return z->state;
    FszFrame* f = &z->fr[z->depth];
    if (f->pos >= f->n) {                                          /* the page is used up: the next one */
        if (f->last) {                                             /* ... but the last page was short: the folder is finished (no empty "end" call) */
            if (z->depth == 0) z->state = FSZ_DONE; else z->depth--;
            return z->state;
        }
        long n = sys_readdir3(f->sp, fsz_page[z->depth], FSZ_PAGE, f->skip);
        z->calls++;
        if (n < 0) {
            if (z->depth == 0) { z->state = FSZ_ERROR; return z->state; }   /* the folder asked for cannot be read */
            z->truncated = 1; z->depth--;                                   /* a subfolder cannot: skip it, the totals are a lower bound */
            return z->state;
        }
        if (n == 0) {                                              /* this folder is finished */
            if (z->depth == 0) z->state = FSZ_DONE; else z->depth--;
            return z->state;
        }
        f->n = (int)n; f->pos = 0; f->skip += n; f->last = (n < FSZ_PAGE);
        return z->state;
    }
    const FsEnt* e = &fsz_page[z->depth][f->pos++];
    if (++z->entries > FSZ_MAX_ENTRIES) { z->truncated = 1; z->state = FSZ_DONE; return z->state; }
    if (!e->is_dir) { z->files++; z->bytes += e->size; return z->state; }
    z->dirs++;
    if (z->depth + 1 >= FSZ_DEPTH) { z->truncated = 1; return z->state; }  /* too deep: counted, not entered */
    char c[FSZ_PATH];
    if (fsz_join(c, (int)sizeof c, f->sp, e->name) != 0) { z->truncated = 1; return z->state; }
    z->depth++;
    FszFrame* g = &z->fr[z->depth];
    fsz_copy(g->sp, c, FSZ_PATH); g->skip = 0; g->n = 0; g->pos = 0; g->last = 0;
    return z->state;
}

/* Would the next step make a listing call? (No when it only looks at an entry of a page already read, or leaves a finished folder.) */
static int fsz_needs_call(const FolderSize* z) {
    const FszFrame* f = &z->fr[z->depth];
    return f->pos >= f->n && !f->last;
}
/* Advance by at most `max_calls` listing calls. Work that makes no call is free: the entries of a page already read are
 * all looked at, and a finished folder is left, before fsz_run returns -- so a small folder is done in one go. */
static int fsz_run(FolderSize* z, unsigned long max_calls, unsigned long long now) {
    unsigned long c0 = z->calls;
    while (z->state == FSZ_RUN && (z->calls - c0 < max_calls || !fsz_needs_call(z))) fsz_step(z);
    if (z->state != FSZ_RUN) z->done_tick = now;
    return z->state;
}

static int fsz_matches(const FolderSize* z, const char* path) { return z->state != FSZ_IDLE && fsz_same(z->root, path); }

/* A request for the size of `path`: start (or restart) the walk? Yes for another folder; for the same folder only after a
 * finished walk, when the disk has changed since, and at most every FSZ_REFRESH_TICKS (a copy running into the folder
 * changes the disk all the time). A walk in progress is never interrupted for the same folder. */
static int fsz_wants_restart(const FolderSize* z, const char* path, unsigned long long seq_now, unsigned long long now) {
    if (!fsz_matches(z, path)) return 1;
    if (z->state == FSZ_RUN) return 0;
    return seq_now != z->seq && now >= z->done_tick && now - z->done_tick >= FSZ_REFRESH_TICKS;
}

/* ---- the second line of the display ---- */
static int fsz_u64(char* out, unsigned long long v) {
    char t[24]; int n = 0, k = 0;
    do { t[n++] = (char)('0' + (int)(v % 10)); v /= 10; } while (v);
    while (n) out[k++] = t[--n];
    out[k] = 0;
    return k;
}
static void fsz_put(char* out, int cap, int* len, const char* s) {
    for (int i = 0; s[i] && *len + 1 < cap; i++) out[(*len)++] = s[i];
    out[*len] = 0;
}
static void fsz_put_n(char* out, int cap, int* len, unsigned long long v, const char* one, const char* many) {
    char d[24]; fsz_u64(d, v);
    fsz_put(out, cap, len, d); fsz_put(out, cap, len, v == 1 ? one : many);
}
/* "220 files, 12 folders", "empty folder", "at least ..." when the totals are a lower bound; while walking "N items so far". */
static void fsz_detail(const FolderSize* z, char* out, int cap) {
    int len = 0; out[0] = 0;
    if (z->state == FSZ_RUN) { fsz_put_n(out, cap, &len, z->entries, " item so far", " items so far"); return; }
    if (z->state == FSZ_ERROR) { fsz_put(out, cap, &len, "cannot read this folder"); return; }
    if (z->state != FSZ_DONE) return;
    if (z->files == 0 && z->dirs == 0 && !z->truncated) { fsz_put(out, cap, &len, "empty folder"); return; }
    if (z->truncated) fsz_put(out, cap, &len, "at least ");
    fsz_put_n(out, cap, &len, z->files, " file, ", " files, ");
    fsz_put_n(out, cap, &len, z->dirs, " folder", " folders");
}
