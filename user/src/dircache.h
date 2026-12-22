/* dircache.h -- measured folder sizes, shared by the side panel, Properties and the Size column.
 * Drawing calls dc_request() for every folder size it shows; the one walker (foldersize.h) measures the wanted ones
 * one at a time and dc_store()s each result. A stale number stays on screen until its new one is ready. Pure code;
 * include after foldersize.h. Test: tests/host/thumbs_test.c. */
#pragma once
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#define DC_N 128                                  /* more than the folders that can be on screen */
typedef struct {
    char path[FSZ_PATH];                          /* "" = free slot */
    int state, truncated;                         /* state: 0 not measured yet, FSZ_DONE, FSZ_ERROR */
    unsigned long long bytes, seq, done_tick, seen;
    unsigned long files, dirs;
} DcEnt;
typedef struct { DcEnt e[DC_N]; } DirCache;

static DcEnt* dc_find(DirCache* c, const char* path) {
    for (int i = 0; i < DC_N; i++) if (c->e[i].path[0] && fsz_same(c->e[i].path, path)) return &c->e[i];
    return 0;
}
/* The entry for `path`, marked as wanted now. A new one takes a free slot, else the one unseen longest; 0 if every
 * slot was wanted this very tick, or the path is empty or too long. */
static DcEnt* dc_request(DirCache* c, const char* path, unsigned long long now) {
    DcEnt* d = dc_find(c, path);
    if (!d) {
        for (int i = 0; i < DC_N; i++) {
            DcEnt* x = &c->e[i];
            if (!x->path[0]) { d = x; break; }
            if (x->seen != now && (!d || x->seen < d->seen)) d = x;
        }
        if (!d || !path[0] || fsz_copy(d->path, path, FSZ_PATH) != 0) return 0;
        d->state = 0; d->truncated = 0; d->bytes = d->seq = d->done_tick = 0; d->files = d->dirs = 0;
    }
    d->seen = now;
    return d;
}
static int dc_wanted(const DcEnt* d, unsigned long long now, unsigned long long ttl) { return d->path[0] && now >= d->seen && now - d->seen <= ttl; }
/* Not measured, or measured before the disk changed (at most one re-measure per FSZ_REFRESH_TICKS). */
static int dc_needs(const DcEnt* d, unsigned long long seq, unsigned long long now) {
    if (!d->state) return 1;
    return seq != d->seq && now >= d->done_tick && now - d->done_tick >= FSZ_REFRESH_TICKS;
}
/* What to measure next: a wanted folder without a number first, else the oldest stale one. */
static DcEnt* dc_pick(DirCache* c, unsigned long long seq, unsigned long long now, unsigned long long ttl) {
    DcEnt* best = 0;
    for (int i = 0; i < DC_N; i++) {
        DcEnt* d = &c->e[i];
        if (!dc_wanted(d, now, ttl) || !dc_needs(d, seq, now)) continue;
        if (!d->state) return d;
        if (!best || d->done_tick < best->done_tick) best = d;
    }
    return best;
}
/* Keep a finished walk's result (ignored while it runs, or if its folder has no slot). */
static void dc_store(DirCache* c, const FolderSize* z) {
    if (z->state != FSZ_DONE && z->state != FSZ_ERROR) return;
    DcEnt* d = dc_find(c, z->root);
    if (!d) return;
    d->state = z->state; d->truncated = z->truncated; d->bytes = z->bytes; d->files = z->files; d->dirs = z->dirs;
    d->seq = z->seq; d->done_tick = z->done_tick;
}
