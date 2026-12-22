/* v50: Settings -> Date & time -> Set date and time, in the real desktop.c. Harness from tz_ui_test.c. */
/* Host test for time zones (v42) in the REAL desktop.c (syscalls stubbed): the clock = hardware clock (UTC) + offset, the
 * yos.conf key, the Settings -> Date & time picker (pixels, buttons, disabled ends, saving) and the File Manager's file
 * times. The hardware clock is faked by fake_rtc (SYS_RTC). */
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
static unsigned long long fake_rtc = 0;
static int n_set, set_fail; static uint64_t last_set;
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
        out[0].mtime = fst_from_civil(2026, 12, 17, 10, 25, 0); out[0].ctime = fst_from_civil(2026, 12, 16, 23, 30, 0);   /* photo.PNG: created late the day before (UTC) */
        out[3].mtime = fst_from_civil(2027, 3, 1, 0, 10, 0);    out[3].ctime = 0;                                         /* lake.jpg: just after midnight (UTC), no created time */
        return 4;
    }
    if (n == 63) return 1;
    if (n == 66) { n_set++; last_set = a; if (set_fail) return (uint64_t)-1; fake_rtc = a; return 0; }   /* SYS_RTCSET */
    if (n == 51) return fake_rtc;                    /* SYS_RTC (also the debug modes): year<<40 | month<<32 | day<<24 | hour<<16 | min<<8 | sec */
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


static unsigned long long RTC(int y, int mo, int d, int h, int mi, int s) { return ((unsigned long long)y << 40) | ((unsigned long long)mo << 32) | ((unsigned long long)d << 24) | ((unsigned long long)h << 16) | ((unsigned long long)mi << 8) | (unsigned long long)s; }
static void refresh_now(void) { g_rtc_polled = 0; time_refresh(1000); }
/* Is the text s, drawn with the real font on the card colour, exactly what the page shows at (x, y)? */
static int text_at(int x, int y, const char* s, u32 col) {
    int n = (int)strlen(s) * 8; static u32 act[1200 * 16]; if (n > 1200 || n == 0) return 0;
    for (int r = 0; r < 16; r++) for (int c = 0; c < n; c++) act[r * n + c] = at(x + c, y + r);
    int sx = 1000, sy = 1000; for (int r = 0; r < 16; r++) for (int c = 0; c < n + 8; c++) px(sx + c, sy + r, SU_CARD);
    text(sx, sy, s, col, SU_CARD);
    for (int r = 0; r < 16; r++) for (int c = 0; c < n; c++) if (act[r * n + c] != at(sx + c, sy + r)) return 0;
    return 1;
}
typedef struct { int x0, y0, x1, y1; } Box;
static int count_col(int x0, int y0, int w, int h, u32 col) { int n = 0; for (int y = y0; y < y0 + h; y++) for (int x = x0; x < x0 + w; x++) if (at(x, y) == col) n++; return n; }
/* How many places inside the window show the text s in colour col (the glyph pixels match exactly; the background is ignored)? */
static int find_text(int wi, const char* s, u32 col) {
    int n = (int)strlen(s) * 8; static unsigned char fg[400 * 16]; if (n > 400) return 0;
    int sx = 1500, sy = 1000; for (int r = 0; r < 16; r++) for (int c = 0; c < n; c++) px(sx + c, sy + r, 0x000000);
    text(sx, sy, s, col, 0x000000); int nfg = 0;
    for (int r = 0; r < 16; r++) for (int c = 0; c < n; c++) { fg[r * n + c] = at(sx + c, sy + r) == col; nfg += fg[r * n + c]; }
    if (!nfg) return 0;
    Win* w = &wins[wi]; int found = 0;
    for (int y = w->y + TITLEBAR_H; y + 16 <= w->y + w->h; y++) for (int x = w->x; x + n <= w->x + w->w; x++) {
        int ok = 1; for (int r = 0; r < 16 && ok; r++) for (int c = 0; c < n; c++) if ((at(x + c, y + r) == col) != (fg[r * n + c] != 0)) { ok = 0; break; }
        if (ok) found++; }
    return found;
}
static Box body_box(void) { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); Box b; b.x0 = wins[SI].x + L.body.x; b.y0 = wins[SI].y + TITLEBAR_H + L.body.y; b.x1 = b.x0 + L.body.w - 1; b.y1 = b.y0 + L.body.h - 1; return b; }
/* the bottom card of the page (the Time zone card), as drawn after scrolling to the end: its real top-left and size */
typedef struct { int x, y, w, h; } Card;
static Card last_card(void) {
    sv_st.scroll[SV_P_DATETIME] = 100000; redraw(); Box b = body_box(); Card c = { 0, 0, 0, 0 };
    int rows[2], nr = 0;                                   /* the two lowest long horizontal border lines: the bottom and the top edge of the last card */
    for (int y = b.y1; y >= b.y0 && nr < 2; y--) { int n = 0; for (int x = b.x0; x <= b.x1; x++) if (at(x, y) == BORDER) n++; if (n > 250) rows[nr++] = y; }
    if (nr < 2) return c;
    int yb = rows[0], yt = rows[1], xl = -1, xr = -1;
    for (int x = b.x0; x <= b.x1; x++) if (at(x, yt + 40) == BORDER) { if (xl < 0) xl = x; xr = x; }
    c.x = xl; c.y = yt; c.w = xr - xl + 1; c.h = yb - yt + 1; return c;
}
/* the rectangle of a button: every pixel of its fill colour or border colour inside a search window */
static Box btn_box(int x0, int y0, int x1, int y1) { Box b = { 1 << 30, 1 << 30, -1, -1 }; for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) if (at(x, y) == 0x21262D || at(x, y) == BORDER) { if (x < b.x0) b.x0 = x; if (y < b.y0) b.y0 = y; if (x > b.x1) b.x1 = x; if (y > b.y1) b.y1 = y; } return b; }
/* the first card of the page (scrolled to the top): its top-left corner and size, from its border lines */
static Card first_card(void) {
    sv_st.scroll[SV_P_DATETIME] = 0; redraw(); Box b = body_box(); Card c = { 0, 0, 0, 0 }; int rows[2], nr = 0;
    for (int y = b.y0; y <= b.y1 && nr < 2; y++) { int n = 0; for (int x = b.x0; x <= b.x1; x++) if (at(x, y) == BORDER) n++; if (n > 250) rows[nr++] = y; }
    if (nr < 2) return c;
    int xl = -1, xr = -1; for (int x = b.x0; x <= b.x1; x++) if (at(x, rows[0] + 40) == BORDER) { if (xl < 0) xl = x; xr = x; }
    c.x = xl; c.y = rows[0]; c.w = xr - xl + 1; c.h = rows[1] - rows[0] + 1; return c;
}
static void press(Card c, int which) { click(c.x + 16 + (which ? 148 : 0) + 22, c.y + 50 + 14); }

/* the Set card is the fourth one: three 92 px cards and 12 px gaps above it */
static Card set_card(void) { Card f = first_card(); f.y += 3 * 104; return f; }
static void hit(int dx, int dy) { Card c = set_card(); click(c.x + 16 + dx, c.y + dy); redraw(); }
#define PACK(y, mo, d, h, mi) (((uint64_t)(y) << 40) | ((uint64_t)(mo) << 32) | ((uint64_t)(d) << 24) | ((uint64_t)(h) << 16) | ((uint64_t)(mi) << 8))
int main(void) {
    setbuf(stdout, 0); DUMP = getenv("FM_DUMP_DIR");
    FB_W = 1920; FB_H = 1080; g_now_ticks = 1000; cfg_accent = 0x58A6FF; cfg_24h = 1; cfg_showsecs = 1; cs_init(&g_cfg); cfg_tz_min = 120;
    fake_rtc = RTC(2026, 12, 22, 10, 25, 10); refresh_now();
    open_settings(); SI = settings_win_idx; sv_inited = 0; wins[SI].y = 20; wins[SI].h = 900; redraw(); goto_page(SV_P_DATETIME);
    expect(!g_ce.open, "the editor starts closed");
    hit(60, 66);
    expect(g_ce.open && g_ce.v[CE_YEAR] == 2026 && g_ce.v[CE_MONTH] == 12 && g_ce.v[CE_DAY] == 22 && g_ce.v[CE_HOUR] == 12 && g_ce.v[CE_MIN] == 25, "\"Change...\" opens it with the LOCAL date and time");
    { Card c = set_card(); expect(text_at(c.x + 16 + 24 - 16, c.y + 102, "2026", TEXT) && text_at(c.x + 16 + 180 + 24 - 8, c.y + 102, "12", TEXT), "the fields are drawn"); }
    redraw(); dump("clock_open"); expect(leak() == 0, "nothing is drawn outside the content area");
    hit(0 * 60 + 24, 84); expect(g_ce.v[CE_YEAR] == 2027, "Year +"); hit(0 * 60 + 24, 136); expect(g_ce.v[CE_YEAR] == 2026, "Year -");
    hit(1 * 60 + 24, 84); expect(g_ce.v[CE_MONTH] == 1, "Month + wraps to 1"); hit(2 * 60 + 24, 136); expect(g_ce.v[CE_DAY] == 21, "Day -");
    hit(3 * 60 + 24, 136); expect(g_ce.v[CE_HOUR] == 11, "Hour -"); hit(4 * 60 + 24, 84); expect(g_ce.v[CE_MIN] == 26, "Min +");
    expect(n_set == 0, "nothing is written while editing");
    set_fail = 1; hit(40, 172); expect(n_set == 1 && g_ce.open && g_ce.failed, "a refused write keeps the editor open");
    { Card c = set_card(); expect(text_at(c.x + 16 + 180, c.y + 164, "Refused", RED), "...and says so"); }
    set_fail = 0; hit(40, 172);
    expect(n_set == 2 && last_set == PACK(2026, 1, 21, 9, 26) && !g_ce.open && !g_rtc_polled, "\"Set\" writes UTC (11:26 at UTC+2 is 09:26), seconds 0, closes and re-reads the clock");
    refresh_now(); expect(g_yr == 2026 && g_mo == 1 && g_dy == 21 && g_hh == 11 && g_mi == 26, "the desktop clock shows the new local time");
    hit(60, 66); hit(130, 172); expect(!g_ce.open && n_set == 2, "Cancel closes without writing");
    hit(60, 66); expect(g_ce.open, "(open again)"); goto_page(SV_P_SOUND); redraw(); goto_page(SV_P_DATETIME); redraw(); expect(!g_ce.open, "leaving the page cancels the editor");
    fake_rtc = 0; refresh_now(); redraw(); hit(60, 66); expect(!g_ce.open, "an unreadable clock: the button is disabled");
    printf("\n%d failed\n", failures);
    return failures ? 1 : 0;
}
