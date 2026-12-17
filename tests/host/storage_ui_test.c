/* Host test for Settings -> Storage in the REAL desktop.c (syscalls stubbed): the bar, its colours, every text line (compared
 * pixel for pixel with the same font), the unavailable state, units, live updates and the minimum window width.
 * The kernel answer (SYS_FSSTAT, syscall 64) is faked by fake_fs / fake_fs_ret. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "include/kernel/fsent.h"
#include "include/kernel/fstime.h"

typedef struct { char path[160]; unsigned char* data; int len; } MemFile;
static MemFile MF[64]; static int NMF;
typedef struct { int f, pos, used; } Fd;
static Fd FDS[8];
static uint64_t fake_ticks = 1000; static int n_saved; static int fake_chunk = 65536; static int n_reads;
static char dbg_all[16384]; static int dbg_len;
static void put(const char* path, const void* data, int len) {
    int slot = -1;
    for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) { slot = i; break; }
    if (slot < 0) for (int i = 0; i < NMF; i++) if (!MF[i].path[0]) { slot = i; break; }          /* reuse a dropped slot */
    if (slot < 0) { if (NMF >= (int)(sizeof MF / sizeof MF[0])) { printf("  FAIL  (test setup) fake disk full\n"); exit(2); } slot = NMF++; MF[slot].data = 0; }
    free(MF[slot].data); MF[slot].data = malloc((size_t)len + 1); memcpy(MF[slot].data, data, (size_t)len); MF[slot].len = len;
    snprintf(MF[slot].path, sizeof MF[slot].path, "%s", path);
}
static MemFile* get(const char* path) { for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) return &MF[i]; return 0; }
static void drop(const char* path) { for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) { MF[i].path[0] = 0; } }
#include "include/kernel/fsstat.h"
static FsStat fake_fs; static long fake_fs_ret = 0; static int fs_calls = 0;
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)d; (void)e;
    if (n == 6) { const char* p = (const char*)a; for (int i = 0; i < NMF; i++) if (MF[i].path[0] && !strcmp(MF[i].path, p)) { for (int q = 0; q < 8; q++) if (!FDS[q].used) { FDS[q].used = 1; FDS[q].f = i; FDS[q].pos = 0; return (uint64_t)(50 + q); } } return (uint64_t)-1; }
    if (n == 7) { if (a >= 50 && a < 58) FDS[a - 50].used = 0; return 0; }
    if (n == 8) { if (a < 50 || a >= 58 || !FDS[a - 50].used) return 0; n_reads++; Fd* f = &FDS[a - 50]; MemFile* m = &MF[f->f]; int left = m->len - f->pos, c2 = (int)c < left ? (int)c : left; if (c2 > fake_chunk) c2 = fake_chunk; /* a real read may return less than asked */ if (c2 > 0) { memcpy((void*)b, m->data + f->pos, (size_t)c2); f->pos += c2; } fake_ticks += 1; return (uint64_t)c2; }
    if (n == 18) { put((const char*)a, (const void*)b, (int)c); n_saved++; return 0; }
    if (n == 15) return fake_ticks;
    if (n == 55) { int c2 = (int)b; if (dbg_len + c2 < (int)sizeof dbg_all - 1) { memcpy(dbg_all + dbg_len, (const char*)a, (size_t)c2); dbg_len += c2; dbg_all[dbg_len] = 0; } return 0; }
    if (n == 62) {                                   /* SYS_READDIR3: /ycfs holds one folder and three files */
        FsEnt* out = (FsEnt*)b; if (strcmp((const char*)a, "/ycfs") || (int)d > 0) return 0;
        const char* nm[] = { "photo.PNG", "notes.txt", "folder.png", "lake.jpg" }; int isd[] = { 0, 0, 1, 0 };
        for (int i = 0; i < 4; i++) { memset(&out[i], 0, sizeof(FsEnt)); strncpy(out[i].name, nm[i], 31); out[i].is_dir = (unsigned char)isd[i]; out[i].size = 100; }
        return 4;
    }
    if (n == 63) return 1;
    if (n == 64) { fs_calls++; if (fake_fs_ret) return (uint64_t)fake_fs_ret; if (!a) return (uint64_t)-1; memcpy((void*)a, &fake_fs, sizeof fake_fs); return 0; }
    if (n == 26) return (uint64_t)-1;
    return 0;
}
#define main desktop_real_main
#include DESKTOP_SRC
#undef main

static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
#define SENT 0x123456u
static const char* DUMP;
static void dump(const char* name) {
    if (!DUMP) return; char p[300]; snprintf(p, sizeof p, "%s/%s.ppm", DUMP, name); FILE* f = fopen(p, "wb"); if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", (int)FB_W, (int)FB_H); for (u64 i = 0; i < FB_W * FB_H; i++) { u32 c = buf[i]; fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f); } fclose(f);
}
static int SI;                                            /* the settings window */
static const char* conf(void) { MemFile* m = get("/ycfs/yos.conf"); static char t[CS_TEXT_MAX + 16]; if (!m) return ""; memcpy(t, m->data, (size_t)m->len); t[m->len] = 0; return t; }
static void redraw(void) { for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = SENT; draw_settings_content(SI); }
/* screen position of a control: `cx`,`cy` are relative to the page column (content coordinates, scroll 0) */
static int scx(int cx, int w) { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); return wins[SI].x + L.body.x + 24 + cx + w / 2; }
static int scy(int cy, int h, int scroll) { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); return wins[SI].y + TITLEBAR_H + L.body.y + cy - scroll + h / 2; }
static u32 at(int x, int y) { return buf[y * (int)FB_W + x]; }
static void click(int x, int y) { mouse_x = x; mouse_y = y; settings_click(&wins[SI]); }
static void goto_page(int p) { sv_open_page(&sv_st, p); }
static void key(int ch, int shift, int ctrl) { settings_key(SI, ch, shift, ctrl); }
static void typ(const char* t) { for (; *t; t++) key((unsigned char)*t, 0, 0); }
/* every pixel outside the content area must still be the sentinel */
static long leak(void) { Win* w = &wins[SI]; long n = 0; int x0 = w->x, y0 = w->y + TITLEBAR_H, x1 = w->x + w->w, y1 = w->y + w->h;
    for (int y = 0; y < (int)FB_H; y++) for (int x = 0; x < (int)FB_W; x++) if ((x < x0 || x >= x1 || y < y0 || y >= y1) && at(x, y) != SENT) n++; return n; }


static FsStat mkfs_(unsigned long long total, unsigned long long free_, unsigned long long start, unsigned long long it, unsigned long long ifree) {
    FsStat s; memset(&s, 0, sizeof s); s.block_size = 4096; s.total_blocks = total; s.free_blocks = free_; s.data_start = start; s.total_inodes = it; s.free_inodes = ifree; return s;
}
typedef struct { int x0, y0, x1, y1; } Box;
static Box region = { -1, -1, -1, -1 };               /* when set (x1 >= 0): scans stay inside it (the card) */
static Box bbox(u32 c) { Box b = { 1 << 30, 1 << 30, -1, -1 }; Win* w = &wins[SI]; int X0 = w->x, X1 = w->x + w->w - 1, Y0 = w->y + TITLEBAR_H, Y1 = w->y + w->h - 1;
    if (region.x1 >= 0) { X0 = region.x0; X1 = region.x1; Y0 = region.y0; Y1 = region.y1; }
    for (int y = Y0; y <= Y1; y++) for (int x = X0; x <= X1; x++) if (at(x, y) == c) { if (x < b.x0) b.x0 = x; if (y < b.y0) b.y0 = y; if (x > b.x1) b.x1 = x; if (y > b.y1) b.y1 = y; } return b; }
/* the page area (right of the page list, below the header), in screen coordinates */
static Box body_box(void) { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); Box b; b.x0 = wins[SI].x + L.body.x; b.y0 = wins[SI].y + TITLEBAR_H + L.body.y; b.x1 = b.x0 + L.body.w - 1; b.y1 = b.y0 + L.body.h - 1; return b; }
static Box find_card(void) { region = body_box(); Box c = bbox(SU_CARD); region.x1 = -1; return c; }
static int count_in(Box b, u32 c) { int n = 0; if (b.x1 < 0) return 0; for (int y = b.y0; y <= b.y1; y++) for (int x = b.x0; x <= b.x1; x++) if (at(x, y) == c) n++; return n; }
/* Is the text s, drawn with the real font on the card colour, exactly what the page shows at (x, y)? */
static int text_at(int x, int y, const char* s, u32 col) {
    int n = (int)strlen(s) * 8; static u32 act[1200 * 16]; if (n > 1200) return 0;
    for (int r = 0; r < 16; r++) for (int c = 0; c < n; c++) act[r * n + c] = at(x + c, y + r);
    int sx = 1000, sy = 1000; for (int r = 0; r < 16; r++) for (int c = 0; c < n + 8; c++) px(sx + c, sy + r, SU_CARD);
    text(sx, sy, s, col, SU_CARD);
    for (int r = 0; r < 16; r++) for (int c = 0; c < n; c++) if (act[r * n + c] != at(sx + c, sy + r)) return 0;
    return 1;
}
/* Is the bar the page shows exactly a track of width bw with px filled in col, drawn with the same rounded-rectangle routine? */
static int bar_matches(int cx_, int by_, int bw_, int px_, u32 col) {
    static u32 act[1000 * 20]; int W = bw_ + 4; if (W > 1000) return 0;
    for (int r = 0; r < 18; r++) for (int c = 0; c < W; c++) act[r * W + c] = at(cx_ - 2 + c, by_ - 2 + r);
    int sx = 1200, sy = 1000; for (int r = 0; r < 18; r++) for (int c = 0; c < W; c++) px(sx + c, sy + r, SU_CARD);
    rect_round(sx + 2, sy + 2, bw_, 14, 7, 0x21262D); if (px_ > 0) rect_round(sx + 2, sy + 2, px_, 14, px_ < 14 ? px_ / 2 : 7, col);
    for (int r = 0; r < 18; r++) for (int c = 0; c < W; c++) if (act[r * W + c] != at(sx + c, sy + r)) return 0;
    return 1;
}
static int count_set(int x, int y, int w) { int n = 0; for (int r = 0; r < 16; r++) for (int c = 0; c < w; c++) if (at(x + c, y + r) != SU_CARD) n++; return n; }
static void show(FsStat f) { fake_fs = f; fake_fs_ret = 0; redraw(); }

int main(int argc, char** argv) {
    (void)argc; (void)argv; setbuf(stdout, 0); DUMP = getenv("FM_DUMP_DIR");
    FB_W = 1920; FB_H = 1080; g_now_ticks = 1000; cfg_accent = 0x58A6FF; cfg_24h = 1; cfg_showsecs = 1; cs_init(&g_cfg); fmz_set_binary(0);
    open_settings(); SI = settings_win_idx; sv_inited = 0; redraw(); goto_page(SV_P_STORAGE);

    /* ---- a normal, nearly empty disk (the real fresh numbers) ---- */
    FsStat fresh = mkfs_(245760, 244661, 1099, 30720, 30718);
    show(fresh); dump("storage_fresh");
    expect(leak() == 0, "drawing the Storage page touches nothing outside the content area");
    Box card = find_card(); int cardx = card.x0 - 1, cardy = card.y0 - 1, cardW = card.x1 - card.x0 + 3;   /* the card as drawn: its 1 px border all round is not card-coloured */
    int cx = cardx + 16, sy = cardy, cardw = cardW; region = card;
    expect(card.x1 > card.x0 + 300 && card.y1 - card.y0 >= 150, "the card is drawn");
    Box tr = bbox(0x21262D), fl = bbox(cfg_accent);
    int bw = cardW - 32;
    expect(tr.y1 - tr.y0 + 1 == 14 && tr.x1 <= cx + bw - 1 && tr.x1 >= cx + bw - 2 && fl.x0 == cx, "the bar is 14 px high and spans the card minus its 16 px margins: from the text's left edge to 16 px before the right edge");
    { int pm = fss_used_permille(&fresh), want = fss_bar_px(pm, bw);
      expect(pm == 4 && want == 1 && fl.x0 == cx && bar_matches(cx, sy + 80, bw, want, cfg_accent), "the whole bar is exactly a track plus fss_bar_px(0.4%, width) = 1 pixel of accent colour, pixel for pixel"); }
    expect(at(cx, tr.y0 + 7) == cfg_accent && at(cx + bw - 4, tr.y0 + 7) == 0x21262D && at(cx + 1, tr.y0 + 7) == 0x21262D, "filled (a sliver) at the left end, empty track after it and at the right end");

    char t[96], a[32], b[32]; int p;
    fmz_size(fss_used_bytes(&fresh), a); fmz_size(fss_total_bytes(&fresh), b); p = fmz_put_str(t, 0, a); p = fmz_put_str(t, p, " used of "); p = fmz_put_str(t, p, b); t[p] = 0;
    expect(!strcmp(t, "4.5 MB used of 1.0 GB") && text_at(cx, sy + 54, t, TEXT), "text line 1: '4.5 MB used of 1.0 GB' (decimal units), drawn at the right place");
    show(fresh);
    { char pc[24]; int pl = fss_fmt_percent(pc, fss_used_permille(&fresh)); pl = fmz_put_str(pc, pl, " used"); pc[pl] = 0;
      expect(!strcmp(pc, "0.4% used") && text_at(cardx + cardW - 16 - pl * 8, sy + 54, pc, DIM), "the percentage '0.4% used' is right-aligned on the same line"); }
    show(fresh);
    fmz_size(fss_free_bytes(&fresh), a); p = fmz_put_str(t, 0, a); p = fmz_put_str(t, p, " free"); t[p] = 0;
    expect(!strcmp(t, "1.0 GB free") && text_at(cx, sy + 102, t, TEXT), "text line 3: '1.0 GB free'");
    show(fresh);
    p = fmz_put_str(t, 0, "Files and folders: "); p = fmz_put_u64(t, p, fss_items(&fresh)); t[p] = 0;
    expect(!strcmp(t, "Files and folders: 0") && text_at(cardx + cardW - 16 - p * 8, sy + 102, t, DIM), "'Files and folders: 0' is right-aligned on the free-space line");
    show(fresh); expect(text_at(cx, sy + 124, "Sizes follow the unit chosen under Files.", DIM), "the note about units is drawn under the bar");

    /* ---- units follow the File Manager's choice ---- */
    fmz_set_binary(1); show(fresh);
    fmz_size(fss_used_bytes(&fresh), a); fmz_size(fss_total_bytes(&fresh), b); p = fmz_put_str(t, 0, a); p = fmz_put_str(t, p, " used of "); p = fmz_put_str(t, p, b); t[p] = 0;
    expect(!strcmp(t, "4.2 MiB used of 960.0 MiB") && text_at(cx, sy + 54, t, TEXT), "binary units: '4.2 MiB used of 960.0 MiB'");
    fmz_set_binary(0);

    /* ---- colours by level, fill by percentage ---- */
    { FsStat f = mkfs_(100000, 10001, 0, 100, 50); show(f); Box t2 = bbox(0x21262D); expect(fss_used_permille(&f) == 899 && at(t2.x0 + 2, t2.y0 + 7) == cfg_accent && count_in(bbox(0xD29922), 0xD29922) == 0 && count_in(bbox(RED), RED) == 0, "89.9% used: the bar is in the accent colour"); }
    { FsStat f = mkfs_(100000, 10000, 0, 100, 50); show(f); Box t2 = bbox(0x21262D); expect(fss_used_permille(&f) == 900 && at(t2.x0 + 2, t2.y0 + 7) == 0xD29922 && count_in(bbox(cfg_accent), cfg_accent) == 0, "90.0% used: the bar turns amber (no accent colour left in the card's bar)"); }
    { FsStat f = mkfs_(100000, 3001, 0, 100, 50); show(f); Box t2 = bbox(0x21262D); expect(fss_used_permille(&f) == 969 && at(t2.x0 + 2, t2.y0 + 7) == 0xD29922, "96.9% used: still amber"); }
    { FsStat f = mkfs_(100000, 3000, 0, 100, 50); show(f); Box t2 = bbox(0x21262D); expect(fss_used_permille(&f) == 970 && at(t2.x0 + 2, t2.y0 + 7) == RED && count_in(bbox(0xD29922), 0xD29922) == 0, "97.0% used: the bar turns red"); dump("storage_red"); }
    { FsStat f = mkfs_(100000, 3000, 0, 100, 50); cfg_accent = 0xE0457B; show(f); expect(count_in(bbox(0xE0457B), 0xE0457B) == 0, "(a red bar does not use the accent colour)"); show(mkfs_(100000, 60000, 0, 100, 50)); Box t2 = bbox(0x21262D); expect(at(t2.x0 + 2, t2.y0 + 7) == 0xE0457B, "a normal bar follows the system accent colour"); cfg_accent = 0x58A6FF; }
    { FsStat f = mkfs_(100000, 0, 0, 100, 50); show(f); Box tr2 = bbox(0x21262D);
      expect(fss_used_permille(&f) == 1000 && bar_matches(cx, sy + 80, bw, bw, RED) && count_in(tr2, 0x21262D) == 0, "a full disk: the bar is red over its whole width, no track left"); }
    { FsStat f = mkfs_(1000000, 1000000, 0, 100, 98); show(f);
      expect(fss_used_permille(&f) == 0 && bar_matches(cx, sy + 80, bw, 0, cfg_accent) && count_in(bbox(cfg_accent), cfg_accent) == 0, "nothing used: an empty track, no accent pixel"); }
    { FsStat f = mkfs_(1000000, 999999, 0, 100, 98); show(f);
      expect(fss_used_permille(&f) == 1 && fss_bar_px(1, bw) == 1 && bar_matches(cx, sy + 80, bw, 1, cfg_accent), "one block of a million used: the bar still shows a 1 px sliver (never looks empty)"); }
    { FsStat f = mkfs_(100000, 99000, 0, 100, 98); show(f);
      expect(fss_used_permille(&f) == 10 && fss_bar_px(10, bw) == 4 && bar_matches(cx, sy + 80, bw, 4, cfg_accent), "1.0% used: a 4 px fill (narrower than the bar's height) is drawn with its own small corner radius"); }
    { FsStat f = mkfs_(100000, 97000, 0, 100, 98); show(f);
      expect(fss_used_permille(&f) == 30 && fss_bar_px(30, bw) == 13 && bar_matches(cx, sy + 80, bw, 13, cfg_accent), "3.0% used: a 13 px fill, the widest one that still uses the small radius"); }
    { FsStat f = mkfs_(100000, 96000, 0, 100, 98); show(f);
      expect(fss_used_permille(&f) == 40 && fss_bar_px(40, bw) == 18 && bar_matches(cx, sy + 80, bw, 18, cfg_accent), "4.0% used: an 18 px fill uses the full corner radius"); }
    { FsStat f = mkfs_(1000000, 1, 0, 100, 98); show(f);
      expect(fss_bar_px(fss_used_permille(&f), bw) == bw - 1 && bar_matches(cx, sy + 80, bw, bw - 1, RED) && count_in(bbox(0x21262D), 0x21262D) > 0, "one block free: the bar is one pixel short of full (a sliver of track stays visible)"); }

    /* ---- the bar tracks the number, on every draw ---- */
    { int c0 = fs_calls; show(mkfs_(100000, 75000, 0, 100, 50)); int m1 = bar_matches(cx, sy + 80, bw, fss_bar_px(250, bw), cfg_accent);
      show(mkfs_(100000, 25000, 0, 100, 50)); int m2 = bar_matches(cx, sy + 80, bw, fss_bar_px(750, bw), cfg_accent);
      expect(fs_calls >= c0 + 2 && m1 && m2 && fss_bar_px(750, bw) > 2 * fss_bar_px(250, bw), "every redraw asks the kernel again: the bar goes from 25% to 75% as the numbers change"); }

    /* ---- not available ---- */
    fake_fs_ret = -1; redraw(); dump("storage_unavailable");
    { region.x1 = -1; Box c2 = find_card(); region = card; expect(c2.x0 == card.x0 && c2.y0 == card.y0 && count_in(bbox(0x21262D), 0x21262D) == 0 && count_in(bbox(cfg_accent), cfg_accent) == 0, "kernel answer -1: no bar, a shorter card"); expect(c2.y1 - c2.y0 + 3 == 96 && c2.y1 - c2.y0 < card.y1 - card.y0, "(the unavailable card is 96 px high, shorter than the full one)");
      TwOut tw; tw_wrap(&tw, "Disk usage is not available: the system did not report it.", (cardw - 32) / 8, 3); int ok = tw.n >= 1; for (int i = 0; i < tw.n; i++) if (!text_at(cx, sy + 54 + i * 16, tw.line[i], DIM)) ok = 0;
      expect(ok, "...and it says so, in words, wrapped to the card"); }
    { fake_fs_ret = 0; memset(&fake_fs, 0, sizeof fake_fs); redraw(); expect(count_in(bbox(0x21262D), 0x21262D) == 0, "an all-zero answer is treated as not available too (no bar)");
      FsStat bad = fresh; bad.free_blocks = bad.total_blocks; show(bad); expect(count_in(bbox(0x21262D), 0x21262D) == 0, "free blocks beyond the data area: not available (never a wrong bar)");
      show(fresh); expect(count_in(bbox(0x21262D), 0x21262D) > 100, "the next good answer brings the bar back"); }

    /* ---- the page's height (the scroll range) matches the card it draws ---- */
    { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); fake_fs = fresh; fake_fs_ret = 0; int ph = settings_page_height(&wins[SI], &L, SV_P_STORAGE); fake_fs_ret = -1; int pu = settings_page_height(&wins[SI], &L, SV_P_STORAGE); fake_fs_ret = 0;
      expect(card.y1 - card.y0 + 3 == 160 && ph - pu == 160 - 96 && ph >= 160 + 12 && pu >= 96 + 12, "the page height follows the card: 160 px for the full card, 96 for the unavailable one, each plus the 12 px gap (and the page's top margin)"); }

    /* ---- nothing on the page can be clicked ---- */
    { show(fresh); notif_count = 0; int ns = n_saved, wc = win_count; int xs[] = { cx + 5, tr.x0 + 40, tr.x1 - 4, card.x1 - 5 }; int ys[] = { sy + 10, sy + 58, tr.y0 + 7, sy + 105, sy + 128 };
      for (unsigned i = 0; i < 4; i++) for (unsigned j = 0; j < 5; j++) click(xs[i], ys[j]);
      expect(notif_count == 0 && n_saved == ns && win_count == wc && sv_st.page == SV_P_STORAGE, "clicking the card, the bar or the text does nothing"); }

    /* ---- narrowest window and widest numbers ---- */
    { Win* w = &wins[SI]; w->w = SV_MIN_W; w->h = SV_MIN_H + TITLEBAR_H; region.x1 = -1;
      FsStat worst = mkfs_(244110000ULL, 1000, 0, 4294967295ULL, 0); show(worst); dump("storage_min");
      expect(leak() == 0, "at the minimum window size nothing is drawn outside the window");
      Box c2 = find_card(); int cw2 = c2.x1 - c2.x0 + 3; region = c2; int cx2 = c2.x0 - 1 + 16, sy2 = c2.y0 - 1;
      fmz_size(fss_used_bytes(&worst), a); fmz_size(fss_total_bytes(&worst), b); p = fmz_put_str(t, 0, a); p = fmz_put_str(t, p, " used of "); p = fmz_put_str(t, p, b); t[p] = 0; int l1 = p;
      char pc[24]; int pl = fss_fmt_percent(pc, fss_used_permille(&worst)); pl = fmz_put_str(pc, pl, " used"); pc[pl] = 0;
      expect(!strcmp(t, "999.8 GB used of 999.8 GB") && !strcmp(pc, "99.9% used") && (l1 + 1 + pl) * 8 <= cw2 - 32, "widest first line ('999.8 GB used of 999.8 GB' + '99.9% used') fits the narrowest card with a gap");
      show(worst); expect(text_at(cx2, sy2 + 54, t, TEXT) && text_at(c2.x0 - 1 + cw2 - 16 - pl * 8, sy2 + 54, pc, DIM), "...and both texts are drawn where expected");
      fmz_size(fss_free_bytes(&worst), a); int f1 = fmz_put_str(t, 0, a); f1 = fmz_put_str(t, f1, " free"); t[f1] = 0; char it[48]; int il = fmz_put_str(it, 0, "Files and folders: "); il = fmz_put_u64(it, il, fss_items(&worst)); it[il] = 0;
      expect(!strcmp(it, "Files and folders: 4294967293") && (f1 + 1 + il) * 8 <= cw2 - 32, "widest second line ('4.0 MB free' + 'Files and folders: 4294967293') fits the narrowest card with a gap");
      show(worst); expect(text_at(cx2, sy2 + 102, t, TEXT) && text_at(c2.x0 - 1 + cw2 - 16 - il * 8, sy2 + 102, it, DIM), "...and both texts are drawn where expected");
      show(worst); { TwOut tw; tw_wrap(&tw, "Sizes follow the unit chosen under Files.", (cw2 - 32) / 8, 2); expect(tw.n >= 1 && text_at(cx2, sy2 + 124, tw.line[0], DIM) && sy2 + 124 + tw.n * 16 <= c2.y1 - 4, "the note fits inside the card's bottom edge at the narrowest width"); } }

    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
