/* thumbs.h -- the thumbnail cache of the File Manager's grid view. Drawing calls th_request() for each visible
 * picture; once per frame the desktop decodes at most one of the wanted ones (th_pick) and th_store()s a small copy.
 * A changed size or time makes a new thumbnail. Pure code. Test: tests/host/thumbs_test.c. */
#pragma once
#pragma GCC optimize ("no-tree-loop-distribute-patterns")
#define TH_W    96
#define TH_H    60
#define TH_N    144                               /* more than the cells of a maximized window */
#define TH_PATH 224
enum { TH_FREE = 0, TH_WANTED, TH_READY, TH_FAILED };
typedef struct { char path[TH_PATH]; unsigned long long size, mtime, seen; int state, w, h; unsigned int pix[TH_W * TH_H]; } ThEnt;
typedef struct { ThEnt e[TH_N]; } ThumbCache;

static int th_same(const char* a, const char* b) { int i = 0; while (a[i] && a[i] == b[i]) i++; return a[i] == b[i]; }
static ThEnt* th_request(ThumbCache* c, const char* path, unsigned long long size, unsigned long long mtime, unsigned long long now) {
    ThEnt* d = 0;
    for (int i = 0; i < TH_N; i++) if (c->e[i].state && th_same(c->e[i].path, path)) { d = &c->e[i]; break; }
    if (!d) {
        for (int i = 0; i < TH_N; i++) {
            ThEnt* x = &c->e[i];
            if (!x->state) { d = x; break; }
            if (x->seen != now && (!d || x->seen < d->seen)) d = x;
        }
        int n = 0; while (path[n] && n < TH_PATH - 1) n++;
        if (!d || !n || path[n]) return 0;
        for (int i = 0; i <= n; i++) d->path[i] = path[i];
        d->state = TH_WANTED; d->size = size; d->mtime = mtime;
    } else if (d->size != size || d->mtime != mtime) { d->state = TH_WANTED; d->size = size; d->mtime = mtime; }
    d->seen = now;
    return d;
}
static ThEnt* th_pick(ThumbCache* c, unsigned long long now, unsigned long long ttl) {
    for (int i = 0; i < TH_N; i++) { ThEnt* d = &c->e[i]; if (d->state == TH_WANTED && now >= d->seen && now - d->seen <= ttl) return d; }
    return 0;
}
/* Fit sw x sh into TH_W x TH_H (same shape, never enlarged); each pixel is the average of the block it covers. */
static void th_store(ThEnt* d, const unsigned int* src, int sw, int sh) {
    if (sw <= 0 || sh <= 0) { d->state = TH_FAILED; return; }
    int w = sw, h = sh;
    if (w > TH_W) { h = (int)((long long)sh * TH_W / sw); w = TH_W; }
    if (h > TH_H) { w = (int)((long long)sw * TH_H / sh); h = TH_H; }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    for (int y = 0; y < h; y++) {
        int y0 = (int)((long long)y * sh / h), y1 = (int)((long long)(y + 1) * sh / h);
        for (int x = 0; x < w; x++) {
            int x0 = (int)((long long)x * sw / w), x1 = (int)((long long)(x + 1) * sw / w);
            unsigned long r = 0, g = 0, b = 0, n = 0;
            for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) {
                unsigned int p = src[(long)j * sw + i]; r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255; n++;
            }
            d->pix[y * TH_W + x] = (unsigned int)(((r / n) << 16) | ((g / n) << 8) | (b / n));
        }
    }
    d->w = w; d->h = h; d->state = TH_READY;
}
