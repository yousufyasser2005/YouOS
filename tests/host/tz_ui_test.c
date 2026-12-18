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

int main(int argc, char** argv) {
    (void)argc; (void)argv; setbuf(stdout, 0); DUMP = getenv("FM_DUMP_DIR");
    FB_W = 1920; FB_H = 1080; g_now_ticks = 1000; cfg_accent = 0x58A6FF; cfg_24h = 1; cfg_showsecs = 1; cs_init(&g_cfg); cfg_tz_min = 0;

    /* ---- the clock: hardware clock (UTC) + offset ---- */
    fake_rtc = RTC(2026, 12, 17, 10, 25, 10); cfg_tz_min = 0; refresh_now();
    expect(g_rtc_ok && g_yr == 2026 && g_mo == 12 && g_dy == 17 && g_hh == 10 && g_mi == 25 && g_ss == 10, "offset 0: the clock shows the hardware clock as it is");
    cfg_tz_min = 120; refresh_now();
    expect(g_yr == 2026 && g_mo == 12 && g_dy == 17 && g_hh == 12 && g_mi == 25 && g_ss == 10, "UTC+02:00 (Cairo): 10:25:10 becomes 12:25:10");
    expect(clock_secs(1000) == 12 * 3600 + 25 * 60 + 10, "clock_secs (taskbar, widget) is the local time of day");
    { char o[16]; fmt_clock(o, clock_secs(1000), 0); expect(!strcmp(o, "12:25:10"), "the taskbar text is 12:25:10"); cfg_24h = 0; fmt_clock(o, clock_secs(1000), 1); expect(!strcmp(o, "12:25:10 PM"), "12-hour format uses the local hour too: 12:25:10 PM"); cfg_24h = 1; }
    fake_rtc = RTC(2026, 12, 31, 23, 30, 0); cfg_tz_min = 120; refresh_now();
    expect(g_yr == 2027 && g_mo == 1 && g_dy == 1 && g_hh == 1 && g_mi == 30 && g_ss == 0 && day_of_week(g_yr, g_mo, g_dy) == 5, "the date rolls over with the clock: 2026-12-31 23:30 UTC at +2 is Friday 2027-01-01 01:30 (the calendar follows)");
    fake_rtc = RTC(2027, 3, 1, 0, 10, 0); cfg_tz_min = -60; refresh_now();
    expect(g_yr == 2027 && g_mo == 2 && g_dy == 28 && g_hh == 23 && g_mi == 10, "backwards too: 2027-03-01 00:10 UTC at -1 is 2027-02-28 23:10");
    fake_rtc = RTC(2028, 3, 1, 0, 10, 0); cfg_tz_min = -60; refresh_now();
    expect(g_yr == 2028 && g_mo == 2 && g_dy == 29 && g_hh == 23, "...and into a leap day: 2028-03-01 00:10 UTC at -1 is 2028-02-29 23:10");
    fake_rtc = RTC(2026, 6, 15, 12, 0, 0); cfg_tz_min = 345; refresh_now(); expect(g_hh == 17 && g_mi == 45, "a quarter-hour zone: Nepal UTC+05:45 -> 17:45");
    fake_rtc = RTC(2026, 6, 15, 12, 0, 0); cfg_tz_min = -210; refresh_now(); expect(g_hh == 8 && g_mi == 30, "a half-hour zone behind UTC: Newfoundland UTC-03:30 -> 08:30");
    { fake_rtc = RTC(2026, 6, 15, 12, 0, 0); cfg_tz_min = 120; g_rtc_polled = 0; time_refresh(5000); expect(g_hh == 14, "(12:00 UTC at +2 is 14:00)");
      fake_rtc = RTC(2026, 6, 15, 13, 0, 0); time_refresh(5010); expect(g_hh == 14, "the clock is only re-read every 25 ticks: 10 ticks later the old reading is kept");
      time_refresh(5025); expect(g_hh == 15, "...and after 25 ticks the new reading is converted with the current offset (13:00 UTC at +2 = 15:00)"); }
    fake_rtc = RTC(2026, 13, 5, 1, 2, 3); cfg_tz_min = 120; refresh_now(); expect(g_mo == 13 && g_hh == 1, "a garbage clock reading (month 13) is shown as it is, never 'corrected' into a wrong time");
    fake_rtc = 0; refresh_now(); expect(!g_rtc_ok, "a clock that cannot be read still falls back to uptime");
    fake_rtc = RTC(2026, 12, 17, 10, 25, 10);

    /* ---- the settings file ---- */
    drop("/ycfs/yos.conf"); cs_init(&g_cfg); cfg_tz_min = 77; cfg_load(); expect(cfg_tz_min == 0, "no yos.conf: UTC");
    put("/ycfs/yos.conf", "version=1\ntz_offset_min=120\n#end\n", 34); cfg_load(); expect(cfg_tz_min == 120, "tz_offset_min=120 is loaded");
    put("/ycfs/yos.conf", "version=1\ntz_offset_min=-330\n#end\n", 35); cfg_load(); expect(cfg_tz_min == -330, "a negative offset is loaded: -330");
    put("/ycfs/yos.conf", "version=1\ntz_offset_min=840\n#end\n", 34); cfg_load(); expect(cfg_tz_min == 840, "the top of the range (+14:00) is accepted");
    put("/ycfs/yos.conf", "version=1\ntz_offset_min=-720\n#end\n", 35); cfg_load(); expect(cfg_tz_min == -720, "the bottom of the range (-12:00) is accepted");
    put("/ycfs/yos.conf", "version=1\ntz_offset_min=841\n#end\n", 34); cfg_load(); expect(cfg_tz_min == 0, "just above the range: UTC (not a wrong zone)");
    put("/ycfs/yos.conf", "version=1\ntz_offset_min=-721\n#end\n", 35); cfg_load(); expect(cfg_tz_min == 0, "just below the range: UTC");
    put("/ycfs/yos.conf", "version=1\ntz_offset_min=banana\n#end\n", 36); cfg_load(); expect(cfg_tz_min == 0, "an unreadable value: UTC");
    put("/ycfs/yos.conf", "version=1\ntz_offset_min=\n#end\n", 30); cfg_load(); expect(cfg_tz_min == 0, "an empty value: UTC");
    put("/ycfs/yos.conf", "version=1\ntz_offset_min=120\n#end\n", 34); cfg_load(); cfg_tz_min = -180; cfg_save(); expect(strstr(conf(), "\ntz_offset_min=-180\n") != 0, "saving writes tz_offset_min with the current value");
    cfg_tz_min = 55; cfg_load(); expect(cfg_tz_min == -180, "...and loading it back restores it");
    { int ns = n_saved; cfg_save(); expect(n_saved == ns, "saving again without a change writes nothing"); }
    expect(tz_file_time(1000000) == 1000000 + (unsigned long long)(-180 * 60) && tz_file_time(0) == 0, "tz_file_time: a time stamp moves by the offset, 'no stamp' stays 0");

    /* ---- the Date & time page ---- */
    cfg_tz_min = 0; fake_rtc = RTC(2026, 12, 17, 10, 25, 10); refresh_now(); cfg_save();
    open_settings(); SI = settings_win_idx; sv_inited = 0; redraw(); goto_page(SV_P_DATETIME);
    { Card c = last_card(); dump("tz_page_utc");
      expect(leak() == 0, "drawing the Date & time page touches nothing outside the content area");
      expect(c.w > 300 && c.h == 150, "the Time zone card is the last card, 150 px high");
      int cx = c.x + 16, sy = c.y;
      expect(text_at(cx + 96 - 12, sy + 56, "UTC", TEXT), "UTC is labelled 'UTC'");
      expect(text_at(cx, sy + 90, "London, Lisbon, Reykjavik", DIM), "...with its example places");
      { TwOut tw; tw_wrap(&tw, "Daylight saving is not automatic: in summer choose the next offset up.", (c.w - 32) / 8, 2); int ok = tw.n >= 1; for (int i = 0; i < tw.n; i++) if (!text_at(cx, sy + 110 + i * 16, tw.line[i], DIM)) ok = 0; expect(ok && sy + 110 + tw.n * 16 <= c.y + c.h - 4, "the daylight-saving note is drawn under the places, inside the card"); }
      { Box m = btn_box(cx - 6, sy + 40, cx + 54, sy + 90), p2 = btn_box(cx + 142, sy + 40, cx + 202, sy + 90);
        expect(m.x0 == cx && m.x1 == cx + 43 && m.y0 == sy + 50 && m.y1 == sy + 77, "the '-' button is drawn 44 x 28 px at the card's left margin, 50 px below the card's top");
        expect(p2.x0 == cx + 148 && p2.x1 == cx + 191 && p2.y0 == sy + 50 && p2.y1 == sy + 77, "the '+' button is drawn 44 x 28 px, 148 px to the right of the '-' button's left edge, on the same row"); }
      expect(body_box().y1 - (c.y + c.h - 1) == 20, "scrolled to the end, the last card ends 20 px above the page's bottom edge (12 px gap + margin): the page height matches the cards");
      expect(count_col(cx + 4, sy + 52, 40, 24, TEXT) > 5 && count_col(cx + 152, sy + 52, 40, 24, TEXT) > 5, "both buttons are drawn as enabled (normal text colour)");
      expect(at(cx + 22, sy + 52) == 0x21262D || at(cx + 22, sy + 50) == BORDER, "the '-' button has the normal button look"); }

    /* ---- clicking + and - ---- */
    { Card c = last_card(); int ns = n_saved; press(c, 1);
      expect(cfg_tz_min == 60 && n_saved == ns + 1 && strstr(conf(), "\ntz_offset_min=60\n"), "'+' goes UTC -> UTC+01:00 and saves yos.conf (one write)");
      expect(g_rtc_polled == 0, "the choice invalidates the clock poll, so the very next frame re-reads it (no waiting up to 250 ms)"); time_refresh(1000); expect(g_hh == 11 && g_mi == 25, "...and the clock then shows 11:25 (10:25 UTC at +1)");
      c = last_card(); expect(text_at(c.x + 16 + 96 - 36, c.y + 56, "UTC+01:00", TEXT) && text_at(c.x + 16, c.y + 90, "Paris, Berlin, Lagos", DIM), "the label and the places update: 'UTC+01:00', 'Paris, Berlin, Lagos'");
      press(c, 1); expect(cfg_tz_min == 120, "'+' again: UTC+02:00");
      c = last_card(); dump("tz_page_cairo"); expect(text_at(c.x + 16 + 96 - 36, c.y + 56, "UTC+02:00", TEXT) && text_at(c.x + 16, c.y + 90, "Cairo, Athens, Johannesburg", DIM), "UTC+02:00 says 'Cairo, Athens, Johannesburg'");
      press(c, 0); press(last_card(), 0); expect(cfg_tz_min == 0, "'-' twice: back to UTC");
      press(last_card(), 0); expect(cfg_tz_min == -60, "'-' from UTC: UTC-01:00 (negative zones work)");
      c = last_card(); expect(text_at(c.x + 16 + 96 - 36, c.y + 56, "UTC-01:00", TEXT) && text_at(c.x + 16, c.y + 90, "Azores", DIM), "UTC-01:00 says 'Azores'");
      for (int k = 0; k < 9; k++) press(last_card(), 1);
      expect(cfg_tz_min == 330, "(+ 9 times from UTC-01:00: UTC, +1, +2, +3, +3:30 Tehran, +4, +4:30 Kabul, +5, +5:30 India)");
      c = last_card(); expect(text_at(c.x + 16 + 96 - 36, c.y + 56, "UTC+05:30", TEXT) && text_at(c.x + 16, c.y + 90, "Mumbai, Colombo", DIM), "UTC+05:30 says 'Mumbai, Colombo'");
      press(c, 1); expect(cfg_tz_min == 345, "...the next step is the quarter-hour zone UTC+05:45 (Nepal)"); press(last_card(), 1); expect(cfg_tz_min == 360, "...then UTC+06:00"); }

    /* ---- tz_pick itself ---- */
    { cfg_tz_min = 120; cfg_save(); int ns = n_saved; tz_pick(5000); tz_pick(-5000); tz_pick(841); tz_pick(-721); tz_pick(120);
      expect(cfg_tz_min == 120 && n_saved == ns, "tz_pick refuses offsets outside -720..840 and does nothing for the offset already chosen (no write)");
      tz_pick(-720); expect(cfg_tz_min == -720 && n_saved == ns + 1, "tz_pick accepts the bottom of the range"); tz_pick(840); expect(cfg_tz_min == 840 && n_saved == ns + 2, "...and the top of the range"); }

    /* ---- the first card ---- */
    { Card f = first_card(); expect(f.w > 300 && f.h == 92, "the first card ('Current date and time') is 92 px high");
      expect(text_at(f.x + 16, f.y + 32, "Hardware clock plus your time zone", DIM), "its description says 'Hardware clock plus your time zone'"); }

    /* ---- the ends of the list ---- */
    { cfg_tz_min = 780; cfg_save(); Card c = last_card(); int ns = n_saved; press(c, 1); expect(cfg_tz_min == 840 && n_saved == ns + 1, "UTC+13:00 -> UTC+14:00");
      c = last_card(); expect(count_col(c.x + 16 + 152, c.y + 52, 36, 24, TEXT) == 0 && count_col(c.x + 16 + 152, c.y + 52, 36, 24, 0x565D66) > 5, "at UTC+14:00 the '+' button is greyed out (no normal-coloured text, grey text)");
      ns = n_saved; press(c, 1); press(c, 1); expect(cfg_tz_min == 840 && n_saved == ns, "...and clicking it does nothing (no change, no write)");
      expect(count_col(c.x + 16 + 4, c.y + 52, 36, 24, TEXT) > 5, "(the '-' button is still enabled)");
      cfg_tz_min = -660; cfg_save(); c = last_card(); ns = n_saved; press(c, 0); expect(cfg_tz_min == -720 && n_saved == ns + 1, "UTC-11:00 -> UTC-12:00");
      c = last_card(); expect(count_col(c.x + 16 + 4, c.y + 52, 36, 24, TEXT) == 0 && count_col(c.x + 16 + 4, c.y + 52, 36, 24, 0x565D66) > 5, "at UTC-12:00 the '-' button is greyed out");
      ns = n_saved; press(c, 0); expect(cfg_tz_min == -720 && n_saved == ns, "...and does nothing when clicked");
      expect(text_at(c.x + 16 + 96 - 36, c.y + 56, "UTC-12:00", TEXT) && text_at(c.x + 16, c.y + 90, "Baker Island", DIM), "UTC-12:00 says 'Baker Island'"); }
    { int ns = n_saved; cfg_tz_min = -720; cfg_save(); ns = n_saved; int steps = 0; while (tz_can_step(cfg_tz_min, 1) && steps < 100) { press(last_card(), 1); steps++; }
      expect(steps == TZ_COUNT - 1 && cfg_tz_min == 840 && n_saved == ns + steps, "clicking '+' from the bottom reaches the top in exactly 37 clicks, each one saved"); }

    /* ---- an offset that is not in the list (edited by hand) ---- */
    { cfg_tz_min = 20; cfg_save(); Card c = last_card(); redraw();
      expect(text_at(c.x + 16 + 96 - 36, c.y + 56, "UTC+00:20", TEXT) && text_at(c.x + 16, c.y + 90, "Custom offset (from yos.conf)", DIM), "an unlisted offset is shown as it is: 'UTC+00:20', 'Custom offset (from yos.conf)'");
      press(c, 1); expect(cfg_tz_min == 60, "'+' from an unlisted offset goes to the next listed one");
      cfg_tz_min = 20; press(last_card(), 0); expect(cfg_tz_min == 0, "'-' goes to the next listed one below"); }

    /* ---- at the smallest window ---- */
    { cfg_tz_min = 345; cfg_save(); Win* w = &wins[SI]; w->w = SV_MIN_W; w->h = SV_MIN_H + TITLEBAR_H; Card c = last_card(); dump("tz_page_min");
      expect(leak() == 0, "at the minimum window size nothing is drawn outside the window");
      int cx = c.x + 16; expect(c.w >= 16 + 192 + 16 && text_at(cx + 96 - 36, c.y + 56, "UTC+05:45", TEXT) && text_at(cx, c.y + 90, "Kathmandu", DIM), "label, places and both buttons fit the narrowest card");
      TwOut tw; tw_wrap(&tw, "Daylight saving is not automatic: in summer choose the next offset up.", (c.w - 32) / 8, 2); int ok = tw.n >= 1; for (int i = 0; i < tw.n; i++) if (!text_at(cx, c.y + 110 + i * 16, tw.line[i], DIM)) ok = 0;
      expect(ok && c.y + 110 + tw.n * 16 <= c.y + c.h - 4, "the note still fits inside the card at the narrowest width");
      w->w = SV_DEF_W; w->h = SV_DEF_H + TITLEBAR_H; }

    /* ---- the current-time card follows the zone ---- */
    { cfg_tz_min = 120; fake_rtc = RTC(2026, 12, 31, 23, 30, 5); refresh_now(); sv_st.scroll[SV_P_DATETIME] = 0; redraw(); dump("tz_page_top");
      Box b = body_box(); int found = 0; { char s[40]; int p = fmz_put_u64(s, 0, 2027); s[p++] = '-'; su_put2(s, &p, 1); s[p++] = '-'; su_put2(s, &p, 1); s[p++] = ' '; s[p++] = ' '; su_put2(s, &p, 1); s[p++] = ':'; su_put2(s, &p, 30); s[p++] = ':'; su_put2(s, &p, 5); s[p] = 0;
        int sx = 1000, sy = 1000; for (int r = 0; r < 40; r++) for (int c2 = 0; c2 < 400; c2++) px(sx + c2, sy + r, SU_CARD); text_big(sx, sy, s, TEXT, SU_CARD);
        int n = 8 * (int)strlen(s) * 2; static u32 ref[400 * 40]; for (int r = 0; r < 40; r++) for (int c2 = 0; c2 < n && c2 < 400; c2++) ref[r * 400 + c2] = at(sx + c2, sy + r);
        for (int y = b.y0; y + 32 <= b.y1 && !found; y++) for (int x = b.x0; x + n <= b.x1 && !found; x++) { int ok = 1; for (int r = 0; r < 32 && ok; r++) for (int c2 = 0; c2 < n; c2++) if (at(x + c2, y + r) != ref[r * 400 + c2]) { ok = 0; break; } if (ok) found = 1; } }
      expect(found, "the 'Current date and time' card shows the LOCAL time: 2027-01-01  01:30:05 (UTC 2026-12-31 23:30:05 at +2)"); }

    /* ---- file times in the File Manager ---- */
    { cfg_tz_min = 0; open_files(); int NI = win_count - 1; while (NI >= 0 && !(wins[NI].id == WIN_FILES && wins[NI].visible)) NI--; fm_current = NI; fm_load();
      for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = SENT; draw_files_content(NI); dump("tz_files_utc");
      expect(find_text(NI, "2026-12-17 10:25", DIM) == 1 && find_text(NI, "2026-12-16 23:30", DIM) == 1 && find_text(NI, "2027-03-01 00:10", DIM) == 2, "UTC: Modified 2026-12-17 10:25, Created 2026-12-16 23:30; lake.jpg has no created time so its Created column repeats Modified (2027-03-01 00:10 twice)");
      cfg_tz_min = 120; for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = SENT; draw_files_content(NI); dump("tz_files_cairo");
      expect(find_text(NI, "2026-12-17 12:25", DIM) == 1 && find_text(NI, "2026-12-17 01:30", DIM) == 1 && find_text(NI, "2027-03-01 02:10", DIM) == 2, "UTC+02:00: Modified 12:25, Created rolls over to the next day 2026-12-17 01:30, lake.jpg 2027-03-01 02:10 twice");
      expect(find_text(NI, "2026-12-17 10:25", DIM) == 0 && find_text(NI, "2026-12-16 23:30", DIM) == 0 && find_text(NI, "2027-03-01 00:10", DIM) == 0, "...and the UTC times are gone from the list");
      cfg_tz_min = -300; for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = SENT; draw_files_content(NI);
      expect(find_text(NI, "2026-12-17 05:25", DIM) == 1 && find_text(NI, "2026-12-16 18:30", DIM) == 1 && find_text(NI, "2027-02-28 19:10", DIM) == 2, "UTC-05:00: 05:25, 2026-12-16 18:30, and lake.jpg goes back over the month end to 2027-02-28 19:10");
      cfg_tz_min = 0; }

    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
