/* Host test for thumbs.h (thumbnail cache) and dircache.h (measured folder sizes). */
#include <stdio.h>
#include <string.h>
#include "include/kernel/fsent.h"
static long sys_readdir3(const char* p, FsEnt* o, long max, long skip) { (void)p; (void)o; (void)max; (void)skip; return 0; }
#include "user/src/foldersize.h"
#include "user/src/dircache.h"
#include "user/src/thumbs.h"
static int failures;
#define expect(c, m) do { if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); failures++; } } while (0)
static DirCache dc; static ThumbCache tc; static unsigned src[400 * 400];
static void done(FolderSize* z, const char* p, unsigned long long b, unsigned long long seq, unsigned long long t) {
    fsz_start(z, p, seq, t); z->state = FSZ_DONE; z->bytes = b; z->files = 3; z->dirs = 2; z->done_tick = t;
}
int main(void) {
    static FolderSize z; char n[32];
    DcEnt* a = dc_request(&dc, "/a", 10);
    expect(a && !a->state && dc_request(&dc, "/a", 11) == a && a->seen == 11, "dircache: one slot per path, seen is renewed");
    expect(!dc_request(&dc, "", 11), "dircache: an empty path is refused");
    DcEnt* b = dc_request(&dc, "/b", 11);
    expect(dc_pick(&dc, 1, 11, 30) == a, "dircache: the first unmeasured folder is picked");
    done(&z, "/a", 500, 1, 11); dc_store(&dc, &z);
    expect(a->state == FSZ_DONE && a->bytes == 500 && a->files == 3 && a->dirs == 2 && a->seq == 1, "dircache: a finished walk is kept");
    z.state = FSZ_RUN; z.bytes = 9; dc_store(&dc, &z); expect(a->bytes == 500, "dircache: a running walk is not stored");
    expect(dc_pick(&dc, 1, 11, 30) == b, "dircache: measured folders are skipped");
    expect(!dc_pick(&dc, 1, 42, 30), "dircache: a request older than the limit is not picked");
    done(&z, "/b", 7, 1, 5); dc_store(&dc, &z);
    expect(!dc_needs(a, 1, 500) && !dc_needs(a, 2, 110) && dc_needs(a, 2, 111), "dircache: stale only after a disk change and 100 ticks");
    a->seen = b->seen = 200; expect(dc_pick(&dc, 2, 200, 30) == b, "dircache: the oldest stale number is redone first");
    DcEnt* c = dc_request(&dc, "/c", 200); expect(dc_pick(&dc, 2, 200, 30) == c, "dircache: a folder with no number beats a stale one");
    memset(&dc, 0, sizeof dc);
    for (int i = 0; i < DC_N; i++) { snprintf(n, sizeof n, "/d%d", i); dc_request(&dc, n, 100 + (i == 5 ? 0 : 1)); }
    DcEnt* x = dc_request(&dc, "/new", 101);
    expect(x && !dc_find(&dc, "/d5") && dc_find(&dc, "/d0") && !x->state, "dircache: a full cache drops the longest-unseen entry");
    expect(!dc_request(&dc, "/more", 101), "dircache: entries wanted this tick are never dropped");

    ThEnt* t = th_request(&tc, "/p", 10, 20, 1);
    expect(t && t->state == TH_WANTED && th_request(&tc, "/p", 10, 20, 2) == t && th_pick(&tc, 2, 30) == t, "thumbs: a new picture is wanted");
    expect(!th_pick(&tc, 40, 30), "thumbs: a picture no longer on screen is not decoded");
    for (int y = 0; y < 100; y++) for (int i = 0; i < 200; i++) src[y * 200 + i] = (i & 1) ? 0x204060 : 0x000000;
    th_store(t, src, 200, 100);
    expect(t->state == TH_READY && t->w == 96 && t->h == 48 && !th_pick(&tc, 2, 30), "thumbs: 200x100 fits as 96x48");
    expect(t->pix[1] == 0x102030, "thumbs: each pixel is the average of its block");
    th_store(t, src, 100, 400); expect(t->w == 15 && t->h == 60, "thumbs: a tall picture is limited by the height");
    th_store(t, src, 8, 8); expect(t->w == 8 && t->h == 8, "thumbs: a small picture is not enlarged");
    th_store(t, src, 400, 1); expect(t->w == 96 && t->h == 1, "thumbs: a very thin picture keeps one row");
    th_store(t, src, 0, 5); expect(t->state == TH_FAILED, "thumbs: an empty picture fails");
    expect(th_request(&tc, "/p", 10, 20, 3)->state == TH_FAILED, "thumbs: a failure is remembered");
    expect(th_request(&tc, "/p", 11, 20, 3)->state == TH_WANTED, "thumbs: a new size is decoded again");
    t->state = TH_READY; expect(th_request(&tc, "/p", 11, 21, 3)->state == TH_WANTED, "thumbs: a new time is decoded again");
    memset(&tc, 0, sizeof tc);
    for (int i = 0; i < TH_N; i++) { snprintf(n, sizeof n, "/t%d", i); th_request(&tc, n, 1, 1, i == 7 ? 4 : 5); }
    ThEnt* y = th_request(&tc, "/new", 1, 1, 5);
    expect(y == &tc.e[7] && y->state == TH_WANTED, "thumbs: a full cache reuses the longest-unseen slot");
    expect(!th_request(&tc, "/more", 1, 1, 5), "thumbs: pictures on screen are never dropped");
    static char lp[300]; memset(lp, 'a', 299); expect(!th_request(&tc, lp, 1, 1, 9) && !th_request(&tc, "", 1, 1, 9), "thumbs: too long or empty paths are refused");
    return failures ? 1 : 0;
}
