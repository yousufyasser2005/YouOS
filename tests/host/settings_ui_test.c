/* Host test for the new Settings window inside the REAL desktop.c (syscalls stubbed): every page is drawn and checked for
 * leaks, scrolled content is clipped, the drawn controls are the clickable ones, search and keys work.
 * (Based on the fake disk of wall_cfg_test.c.)
 * An in-memory disk serves files; the real decoders, the real cover-scaling, the real cfg_load / cfg_save and the real
 * File Manager menu run on top of it. Cannot prove how the pixels look on screen (use FM_DUMP_DIR) or kernel behaviour.
 * Usage: wall_cfg_test <data dir with the JPEG fixtures> */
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

int main(int argc, char** argv) {
    (void)argc; (void)argv; setbuf(stdout, 0); DUMP = getenv("FM_DUMP_DIR");
    FB_W = 1920; FB_H = 1080; g_now_ticks = 1000; cfg_accent = 0x58A6FF; cfg_24h = 1; cfg_showsecs = 1; cs_init(&g_cfg);
    open_settings(); SI = settings_win_idx;
    expect(SI >= 0 && wins[SI].w == SV_DEF_W && wins[SI].h == SV_DEF_H + TITLEBAR_H && wins[SI].min_w == SV_MIN_W && wins[SI].min_h == SV_MIN_H + TITLEBAR_H, "the Settings window opens at 760x520 (content) with a 640x420 minimum");
    sv_inited = 0; redraw();
    expect(sv_inited && sv_st.page == SV_P_PERSONAL, "first draw initialises the view model on Personalization");
    expect(clip_w == 0xFFFFFFFFu && clip_h == 0xFFFFFFFFu && clip_x == 0 && clip_y == 0, "the clip rectangle is back to 'no clip' after drawing");

    /* ---- the clip rectangle itself (px and px_alpha) ---- */
    { for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = SENT; clip_set(100, 100, 10, 8);
      for (int y = 96; y < 112; y++) for (int x = 96; x < 114; x++) { px(x, y, 0xAAAAAA); }
      for (int y = 120; y < 130; y++) for (int x = 96; x < 114; x++) { px_alpha(x, y + 0, 0xFFFFFF, 255); }
      for (int y = 96; y < 112; y++) for (int x = 120; x < 134; x++) { px_alpha(x, y, 0xFFFFFF, 255); }
      int inside = 0, outside = 0, alpha_out = 0; for (int y = 90; y < 140; y++) for (int x = 90; x < 140; x++) { u32 c = at(x, y); int in = x >= 100 && x < 110 && y >= 100 && y < 108; if (in && c == 0xAAAAAA) inside++; if (!in && c != SENT) outside++; }
      expect(inside == 80 && outside == 0, "px: exactly the 10x8 clip rectangle is painted, edges included, nothing outside");
      clip_set(100, 100, 10, 8); for (int y = 96; y < 112; y++) for (int x = 96; x < 114; x++) px_alpha(x, y, 0x000000, 255);
      for (int y = 90; y < 140; y++) for (int x = 90; x < 140; x++) { int in = x >= 100 && x < 110 && y >= 100 && y < 108; if (!in && at(x, y) == 0) alpha_out++; if (in && at(x, y) != 0) alpha_out += 1000; }
      expect(alpha_out == 0, "px_alpha: also painted only inside the clip rectangle");
      clip_set(100, 100, 0, 0); px(100, 100, 0x777777); px_alpha(100, 100, 0x777777, 255); expect(at(100, 100) == 0, "a clip of size 0 paints nothing");
      clip_set(100, 100, -5, -5); px(100, 100, 0x777777); expect(at(100, 100) == 0, "a negative clip size paints nothing");
      clip_reset(); for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = SENT; px(5, 5, 0x555555); px(-1, 5, 0x555555); px(5, -1, 0x555555); px((int)FB_W, 5, 0x555555); px_alpha(-3, 4, 0x555555, 255);
      expect(at(5, 5) == 0x555555 && at(0, 5) == SENT && at(0, 0) == SENT && at((int)FB_W - 1, 5) == SENT, "with no clip, pixels at negative coordinates or past the screen are still dropped"); }

    /* ---- small details: header rule, caret blink, empty-search message ---- */
    goto_page(SV_P_PERSONAL); redraw(); { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); Win* w = &wins[SI];
      expect(at(w->x + L.head.x + 60, w->y + TITLEBAR_H + L.head.h - 1) == BORDER, "a thin rule separates the header from the body");
      int tx = w->x + L.search.x + 32, sy = w->y + TITLEBAR_H + L.search.y; sv_st.q_focus = 0; g_now_ticks = 0; redraw(); expect(at(tx, sy + 12) != TEXT, "no caret while the search box is not focused");
      sv_st.q_focus = 1; g_now_ticks = 0; redraw(); expect(at(tx, sy + 12) == TEXT, "focused: the caret is visible in the first half of the blink");
      g_now_ticks = 50; redraw(); expect(at(tx, sy + 12) != TEXT, "...and hidden in the second half"); sv_st.q_focus = 0; g_now_ticks = 1000; }
    /* ---- every page: draws, nothing outside the window, measured height sane ---- */
    for (int p = 0; p < SV_P_COUNT; p++) {
        goto_page(p); redraw(); char m[120];
        { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); int ph = settings_page_height(&wins[SI], &L, p);
          snprintf(m, sizeof m, "page %d (%s): content height %d is positive and at most 1500", p, sv_page_label(p), ph); expect(ph > 60 && ph < 1500, m); }
        snprintf(m, sizeof m, "page %d (%s): nothing is drawn outside the window content area", p, sv_page_label(p)); expect(leak() == 0, m);
        char nm[40]; snprintf(nm, sizeof nm, "page_%d", p); dump(nm);
    }
    /* each page shows ITS OWN first card: the title row is compared with what the real text routine draws for that title */
    { static const char* const first[SV_P_COUNT] = { "Accent color", "Screen", "Output and volume", "Wi-Fi", "Current date and time", "System language", "Account", "Disk usage", "File size units", "YouOS updates", "About this device" };
      for (int p = 0; p < SV_P_COUNT; p++) { goto_page(p); redraw(); int tx = scx(16, 0), ty = scy(16 + 12, 0, 0) - 0; int tw = (int)strlen(first[p]) * 8; static u32 got[16 * 400];
          for (int y = 0; y < 16; y++) for (int x = 0; x < tw; x++) got[y * 400 + x] = at(tx + x, ty + y);
          for (int y = 0; y < 16; y++) for (int x = 0; x < tw + 8; x++) buf[(ty + y) * (int)FB_W + tx + x] = SU_CARD;
          text_bold(tx, ty, first[p], TEXT, SU_CARD); int same = 1; for (int y = 0; y < 16 && same; y++) for (int x = 0; x < tw; x++) if (got[y * 400 + x] != at(tx + x, ty + y)) { same = 0; break; }
          char m[120]; snprintf(m, sizeof m, "page %d (%s) starts with the card \"%s\"", p, sv_page_label(p), first[p]); expect(same, m); } }
    /* no page puts anything into the margin to the right of its cards, at the minimum or a wide window, at the top or the end */
    { int widths[3] = { SV_MIN_W, SV_DEF_W, 1100 }; int good = 1; char bad_what[100] = "";   /* with and without a (long, maybe unloadable) wallpaper path */
      for (int var = 0; var < 2 && good; var++) for (int wi = 0; wi < 3 && good; wi++) for (int p = 0; p < SV_P_COUNT && good; p++) { wins[SI].w = widths[wi]; wins[SI].h = SV_MIN_H + TITLEBAR_H; goto_page(p);
          if (var) snprintf(wall_path, sizeof wall_path, "/ycfs/a/very/long/folder/name/picture_with_a_long_name.jpg"); else wall_path[0] = 0; wallpaper_loaded = (var && wi == 1);
          for (int pass = 0; pass < 2 && good; pass++) { sv_st.scroll[p] = pass ? 100000 : 0; redraw(); SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); Win* w = &wins[SI];
              for (int y = w->y + TITLEBAR_H + L.body.y; y < w->y + TITLEBAR_H + L.body.y + L.body.h && good; y++) for (int x = w->x + L.body.x + L.body.w - 24 + 1; x < w->x + L.body.x + L.body.w; x++) if (at(x, y) != BG) { good = 0; snprintf(bad_what, sizeof bad_what, "page %d width %d scroll %s at %d,%d", p, widths[wi], pass ? "end" : "top", x - w->x, y - w->y); break; } } }
      expect(good, good ? "at 640, 760 and 1100 px wide, at the top and the end of every page: nothing crosses into the right margin" : bad_what); }
    wins[SI].w = SV_DEF_W; wins[SI].h = SV_DEF_H + TITLEBAR_H; sv_st.scroll[SV_P_DATETIME] = 0; wall_path[0] = 0; wallpaper_loaded = 0;
    /* a card description that is too long ends in "..." and stays inside the card (at the minimum width, ~42 columns fit) */
    { wins[SI].w = SV_MIN_W; wins[SI].h = SV_MIN_H + TITLEBAR_H; SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = BG;
      SetUI u; settings_ui_init(&u, &wins[SI], &L, 1, 0); u.y = 16; clip_set(wins[SI].x + L.body.x, wins[SI].y + TITLEBAR_H + L.body.y, L.body.w, L.body.h);
      su_card(&u, 60, "Title", "This description is far too long to fit one line of a narrow card, so it must be cut"); clip_reset();
      int right = 0, ink = 0, sy = u.oy + 16; for (int y = sy + 32; y < sy + 48; y++) { for (int x = u.x + u.w + 1; x < u.x + u.w + 40; x++) if (at(x, y) != BG) right++; for (int x = u.x + 16; x < u.x + u.w - 8; x++) if (at(x, y) == DIM) ink++; }
      expect(right == 0 && ink > 80, "an over-long description is cut to the card width (nothing to the right of the card) and still drawn");
      { TwOut tw; tw_wrap(&tw, "This description is far too long to fit one line of a narrow card, so it must be cut", (u.w - 32) / 8, 1); int n = (int)strlen(tw.line[0]); expect(tw.truncated && n >= 3 && !strcmp(tw.line[0] + n - 3, "...") && n * 8 <= u.w - 32, "(it ends in '...' and is at most the card's inner width)"); }
      wins[SI].w = SV_DEF_W; wins[SI].h = SV_DEF_H + TITLEBAR_H; }
    /* a small window with the long page scrolled to the end: still nothing outside, and the header/sidebar are not painted over */
    wins[SI].w = SV_MIN_W; wins[SI].h = SV_MIN_H + TITLEBAR_H; goto_page(SV_P_DATETIME); redraw();
    expect(leak() == 0, "minimum-size window, long page: nothing outside the window");
    sv_st.scroll[SV_P_DATETIME] = 100000; redraw(); SvLayout Lm; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &Lm);
    { int ph = settings_page_height(&wins[SI], &Lm, SV_P_DATETIME); expect(sv_st.scroll[SV_P_DATETIME] == sv_max_scroll(&Lm, ph) && sv_st.scroll[SV_P_DATETIME] > 0, "an over-large scroll is clamped to the end by the next draw"); }
    expect(leak() == 0, "scrolled to the end: nothing outside the window"); dump("scrolled_end");
    { /* header and sidebar must look the same whatever the scroll */
      sv_st.scroll[SV_P_DATETIME] = 0; redraw(); static u32 ref[1920 * 1080]; memcpy(ref, buf, sizeof(u32) * FB_W * FB_H);
      sv_st.scroll[SV_P_DATETIME] = 37; redraw(); long diff_head = 0, diff_side = 0; Win* w = &wins[SI]; int y0 = w->y + TITLEBAR_H;
      for (int y = y0; y < y0 + SV_HEAD_H; y++) for (int x = w->x + SV_SIDE_W; x < w->x + w->w; x++) if (buf[y * (int)FB_W + x] != ref[y * (int)FB_W + x]) diff_head++;
      for (int y = y0; y < y0 + Lm.ch; y++) for (int x = w->x; x < w->x + SV_SIDE_W; x++) if (buf[y * (int)FB_W + x] != ref[y * (int)FB_W + x]) diff_side++;
      expect(diff_head == 0, "scrolling does not change a single pixel of the header (content is clipped at the body's top)");
      expect(diff_side == 0, "scrolling does not change a single pixel of the sidebar");
      long diff_body = 0; for (int y = y0 + SV_HEAD_H; y < y0 + Lm.ch; y++) for (int x = w->x + SV_SIDE_W; x < w->x + w->w - SV_SCROLL_W; x++) if (buf[y * (int)FB_W + x] != ref[y * (int)FB_W + x]) diff_body++;
      expect(diff_body > 500, "(the body itself does change when scrolled)"); }
    wins[SI].w = SV_DEF_W; wins[SI].h = SV_DEF_H + TITLEBAR_H; sv_st.scroll[SV_P_DATETIME] = 0;

    /* ---- sidebar: the drawn page rows are the clickable ones ---- */
    for (int p = 0; p < SV_P_COUNT; p++) { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); SvRect r = sv_page_rect(&L, p); goto_page((p + 3) % SV_P_COUNT); redraw();
      int px0 = wins[SI].x + r.x + 12, py0 = wins[SI].y + TITLEBAR_H + r.y + 6; u32 badge = at(px0, py0);
      char m[100]; snprintf(m, sizeof m, "sidebar row %d: its coloured badge is drawn where the row is clickable", p); expect(badge == sv_page_col[p], m);
      { int letter = 0; for (int y = 0; y < 22; y++) for (int x = 0; x < 22; x++) if (at(px0 - 2 + x, py0 - 2 + y) == BG) letter++; snprintf(m, sizeof m, "sidebar row %d: the badge carries its initial letter", p); expect(letter >= 6, m); }
      click(wins[SI].x + r.x + r.w / 2, wins[SI].y + TITLEBAR_H + r.y + r.h / 2); snprintf(m, sizeof m, "clicking sidebar row %d opens page %d", p, p); expect(sv_st.page == p, m); }

    /* ---- Personalization: accent, wallpaper buttons ---- */
    goto_page(SV_P_PERSONAL); redraw();
    for (int i = 0; i < N_SW; i++) { int sx = scx(16 + i * 56, 40), sy = scy(16 + 54, 40, 0); u32 want = sw_col[i]; char m[100];
        snprintf(m, sizeof m, "accent swatch %d is drawn at the spot that is clickable", i); expect(at(sx, sy) == want, m);
        click(sx, sy); snprintf(m, sizeof m, "clicking swatch %d sets the accent", i); expect(cfg_accent == want, m); }
    expect(strstr(conf(), "accent=D29922") != 0, "the accent change was saved to yos.conf"); redraw();
    { int ns = n_saved; click(scx(16 + 0 * 56, 40), scy(16 + 54, 40, 0)); redraw(); expect(cfg_accent == sw_col[0] && n_saved == ns + 1, "(back to blue, one save)"); }
    /* wallpaper */
    wall_path[0] = 0; wallpaper_loaded = 0; redraw();
    { int bx = scx(16 + 158, 100), by = scy(152 + 172, 30, 0); u32 face = at(bx - 40, by - 10);
      expect(face == 0x565D66 || at(bx + 45, by - 13) != SENT, "(the 'Use default' button is drawn)"); int ns = n_saved; notif_count = 0; click(bx, by); expect(n_saved == ns && notif_count == 0, "'Use default' is disabled (greyed) while no wallpaper is set: clicking does nothing"); }
    snprintf(wall_path, sizeof wall_path, "/ycfs/x.png"); wallpaper_loaded = 0; redraw();
    { int bx = scx(16 + 158, 100), by = scy(152 + 172, 30, 0); click(bx, by); expect(wall_path[0] == 0 && notif_count >= 1 && !strcmp(notif_title[notif_count - 1], "Wallpaper"), "'Use default' with a wallpaper set resets it (and says so)"); }
    notif_count = 0; { int w0 = win_count; int bx = scx(16, 150), by = scy(152 + 172, 30, 0); redraw(); expect(at(bx - 60, by) != SENT, "(the 'Choose picture...' button is drawn)"); click(bx, by);
      int cw = 0, wi = -1; for (int k = 0; k < win_count; k++) if (wins[k].id == WIN_FILES && wins[k].visible && fm_states[k].chooser == CH_F_IMAGE) { cw++; wi = k; }
      expect(win_count == w0 + 1 && cw == 1 && !strcmp(wins[wi].title, "Choose a picture") && notif_count == 0, "'Choose picture...' opens the picture chooser (one window, titled 'Choose a picture'; no stop-gap notification)");
      click(bx, by); cw = 0; for (int k = 0; k < win_count; k++) if (wins[k].id == WIN_FILES && wins[k].visible && fm_states[k].chooser == CH_F_IMAGE) cw++; expect(cw == 1 && win_count == w0 + 1, "clicking it again does not open a second chooser"); }

    /* ---- Date & time ---- */
    goto_page(SV_P_DATETIME); redraw(); cfg_24h = 1; cfg_showsecs = 1;
    { int y = 120 + 52; int bx0 = scx(16, 110), bx1 = scx(16 + 114, 110), by = scy(y, 28, 0); redraw();
      expect(at(bx0 - 40, by - 10) == cfg_accent || at(bx0, by - 12) == cfg_accent, "24-hour is drawn selected (accent)"); click(bx1, by); expect(cfg_24h == 0 && strstr(conf(), "clock24=0") != 0, "clicking 12-hour switches the clock format (and saves it)"); click(bx0, by); expect(cfg_24h == 1, "clicking 24-hour switches back"); }
    { int y = 224 + 52; int bx0 = scx(16, 110), bx1 = scx(16 + 114, 110), by = scy(y, 28, 0); click(bx1, by); expect(cfg_showsecs == 0 && strstr(conf(), "clock_secs=0") != 0, "Hide seconds (saved)"); click(bx0, by); expect(cfg_showsecs == 1, "Show seconds"); }
    { int bx = scx(16, 120), by = scy(328 + 52, 28, 0); int ns = n_saved; click(bx, by); expect(n_saved == ns && notif_count == 0, "the disabled 'Change...' button does nothing"); }
    { g_yr = 2026; g_mo = 12; g_dy = 13; g_hh = 0; g_mi = 57; g_ss = 39; redraw();
      int found = 0; for (int y = scy(54, 32, 0) - 20; y < scy(54, 32, 0) + 20 && !found; y++) for (int x = scx(16, 0); x < scx(16, 0) + 330 && !found; x++) if (at(x, y) == TEXT) found = 1; expect(found, "the current time is drawn in big letters"); }

    /* ---- Files: units ---- */
    goto_page(SV_P_FILES); fmz_set_binary(0); redraw();
    { int by = scy(16 + 52, 28, 0), lx = scx(16, 184) - 80, rx = scx(16 + 188, 184) - 80;
      expect(at(lx, by - 10) == cfg_accent && at(rx, by - 10) != cfg_accent, "decimal units: the Decimal button is drawn selected (accent), Binary is not");
      fmz_set_binary(1); redraw(); expect(at(rx, by - 10) == cfg_accent && at(lx, by - 10) != cfg_accent, "binary units: the Binary button is drawn selected, Decimal is not"); fmz_set_binary(0); redraw(); }
    { int by = scy(16 + 52, 28, 0); click(scx(16 + 188, 184), by); expect(fmz_is_binary() == 1, "Binary units button"); expect(conf() && strstr(conf(), "\nunits=bin\n"), "...saved as units=bin in yos.conf");
      click(scx(16, 184), by); expect(fmz_is_binary() == 0 && conf() && strstr(conf(), "\nunits=dec\n"), "Decimal units button (units=dec in yos.conf)"); }

    /* ---- Users ---- */
    goto_page(SV_P_USERS); redraw(); current_uid = 1000; session_elevated = 0; youdo_open = 0; snprintf(current_username, sizeof current_username, "yousuf"); redraw();
    { int found = 0; for (int y = scy(54, 16, 0); y < scy(54, 16, 0) + 16; y++) for (int x = scx(16, 0); x < scx(16, 0) + 300; x++) if (at(x, y) == TEXT) found = 1; expect(found, "the user name line is drawn"); }
    click(scx(16, 150), scy(16 + 78, 28, 0)); expect(youdo_open == 1, "'Account setup...' for a normal user asks for the root password first (youdo)"); youdo_open = 0;

    /* ---- Updates ---- */
    goto_page(SV_P_UPDATES); redraw(); notif_count = 0;
    click(scx(16, 170), scy(16 + 80, 28, 0)); expect(notif_count == 1 && !strcmp(notif_title[0], "YouOS updates"), "'Check for updates' tells that no server exists yet");
    click(scx(16, 170), scy(152 + 56, 28, 0)); expect(notif_count == 2 && !strcmp(notif_title[1], "Driver updates"), "'Check for drivers' too");

    /* ---- Network: four error cards ---- */
    goto_page(SV_P_NETWORK); redraw(); { int reds = 0; for (int y = wins[SI].y + TITLEBAR_H + SV_HEAD_H; y < wins[SI].y + wins[SI].h; y++) for (int x = wins[SI].x + SV_SIDE_W; x < wins[SI].x + wins[SI].w; x++) if (at(x, y) == RED) reds++; expect(reds > 300, "Network: the four 'Cannot find ... hardware' errors are drawn in red"); }

    /* ---- Info: CPU ---- */
    sv_cpu_done = 0; sv_cpu_probe();
    expect(strlen(sv_cpu_vendor) == 12 && strlen(sv_cpu_brand) > 3 && strlen(sv_cpu_brand) < 56 && strlen(sv_hv_name) > 2, "CPUID: a 12-letter vendor, a model name and a hypervisor answer");
    { int ok = 1; for (const char* q = sv_cpu_brand; *q; q++) if (*q < 32 || *q > 126) ok = 0; for (const char* q = sv_cpu_vendor; *q; q++) if (*q < 32 || *q > 126) ok = 0; expect(ok && sv_cpu_brand[0] != ' ', "...printable ASCII, no leading blank"); }
    { u32 a, b, c, d; sv_cpuid(0x80000000u, 0, &a, &b, &c, &d); if (a >= 0x80000004u) expect(strcmp(sv_cpu_brand, sv_cpu_vendor) != 0, "this CPU reports a brand string: the model line shows it, not just the vendor"); }
    goto_page(SV_P_INFO); redraw(); expect(leak() == 0, "Info page draws inside the window");

    /* ---- search ---- */
    goto_page(SV_P_PERSONAL); redraw(); typ("wall"); redraw();
    expect(sv_searching(&sv_st) && sv_st.nres >= 1 && leak() == 0, "typing starts a search; the results page stays inside the window"); dump("search_wall");
    { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); SvRect r = sv_result_rect(&L, 0, 0); int rx = wins[SI].x + r.x + 20, ry = wins[SI].y + TITLEBAR_H + r.y + 20;
      expect(at(rx - 6, ry) != SENT && at(wins[SI].x + r.x + 12 + 5, wins[SI].y + TITLEBAR_H + r.y + 13 + 5) == sv_page_col[sv_st.res[0].page], "the first result row is drawn with its page colour at the clickable spot");
      sv_st.q_focus = 0; goto_page(SV_P_DISPLAY); typ("clock"); redraw(); SvRect r1 = sv_result_rect(&L, 1, 0); click(wins[SI].x + r1.x + 30, wins[SI].y + TITLEBAR_H + r1.y + 20);
      expect(!sv_searching(&sv_st) && sv_st.page == SV_P_DATETIME, "clicking a result opens its page (Show seconds -> Date & time)"); }
    typ("zzzzq"); redraw(); { int dim = 0; Win* w = &wins[SI]; for (int y = w->y + TITLEBAR_H + SV_HEAD_H + 48; y < w->y + TITLEBAR_H + SV_HEAD_H + 64; y++) for (int x = w->x + SV_SIDE_W; x < w->x + w->w; x++) if (at(x, y) == DIM) dim++; expect(dim > 60, "an empty result list explains itself ('No settings match your search')"); }
    expect(sv_st.nres == 0 && leak() == 0, "a search without a match draws the 'No settings match' message inside the window"); dump("search_none");
    key(27, 0, 0); redraw(); expect(!sv_searching(&sv_st), "Esc clears the search");
    { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); sv_st.q_focus = 0; click(wins[SI].x + L.search.x + 40, wins[SI].y + TITLEBAR_H + L.search.y + 10); expect(sv_st.q_focus == 1, "clicking the search box focuses it");
      typ("ab"); click(wins[SI].x + L.search.x + 32 + 8, wins[SI].y + TITLEBAR_H + L.search.y + 10); expect(sv_st.q.cursor == 1, "clicking inside the text puts the caret there");
      redraw(); dump("search_typing"); key(27, 0, 0); }

    /* clicking the page takes the keyboard away from the search box */
    goto_page(SV_P_PERSONAL); { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); click(wins[SI].x + L.search.x + 40, wins[SI].y + TITLEBAR_H + L.search.y + 10); expect(sv_st.q_focus == 1, "(search box focused)");
      click(scx(500, 0), scy(400, 0, 0)); expect(sv_st.q_focus == 0, "clicking an empty spot of the page takes the focus from the search box"); }
    /* ---- scrolling by wheel and by dragging the thumb ---- */
    goto_page(SV_P_DATETIME); redraw(); settings_wheel(SI, -1); expect(sv_st.scroll[SV_P_DATETIME] == SV_WHEEL_PX, "wheel down (negative report) scrolls the page down");
    settings_wheel(SI, 5); expect(sv_st.scroll[SV_P_DATETIME] == 0, "wheel up scrolls back, stops at the top");
    redraw(); { SvLayout L; sv_layout(wins[SI].w, wins[SI].h - TITLEBAR_H, &L); int ph = settings_page_height(&wins[SI], &L, SV_P_DATETIME); SvRect t; sv_thumb(&L, ph, 0, &t);
      int tx = wins[SI].x + t.x + 5, ty = wins[SI].y + TITLEBAR_H + t.y + t.h / 2; mouse_x = 5; mouse_y = 5; redraw(); expect(at(tx, ty) == BORDER, "the scrollbar thumb is drawn (grey) at the spot where pressing it starts a drag");
      mouse_x = tx; mouse_y = ty; redraw(); expect(at(tx, ty) == DIM, "...and lighter while the pointer is over it");
      click(tx, ty); expect(sv_drag == 1, "pressing on the thumb starts a drag");
      mouse_y = ty + 60; settings_drag_update(1); { int span = L.track.h - t.h, ms = sv_max_scroll(&L, ph); int want = (int)((long long)ms * 60 / span); expect(abs(sv_st.scroll[SV_P_DATETIME] - want) <= 2 && want > 50, "dragging the thumb 60 px down scrolls the page by the matching share of the content"); }
      int at_drag = sv_st.scroll[SV_P_DATETIME]; mouse_y = ty + 100000; settings_drag_update(1); expect(sv_st.scroll[SV_P_DATETIME] == sv_max_scroll(&L, ph) && sv_st.scroll[SV_P_DATETIME] > at_drag, "dragging far below stops at the end");
      settings_drag_update(0); expect(sv_drag == 0, "releasing the button ends the drag");
      mouse_y = ty - 5000; settings_drag_update(1); expect(sv_st.scroll[SV_P_DATETIME] == sv_max_scroll(&L, ph), "(no drag after release)"); }

    /* ---- keyboard focus goes to the page list: Up/Down switch pages ---- */
    goto_page(SV_P_PERSONAL); key(1002, 0, 0); expect(sv_st.page == SV_P_DISPLAY, "Down arrow goes to the next page");

    /* ---- maximize / restore, and the screenshot bug: a window smaller than its minimum ---- */
    { Win* w = &wins[SI]; w->x = 160; w->y = 90; w->w = SV_DEF_W; w->h = SV_DEF_H + TITLEBAR_H; w->maxed = 0;
      wm_toggle_max(w); expect(w->maxed == 1 && w->x == 0 && w->y == 0 && w->w == (int)FB_W && w->h == (int)FB_H - TBAR_H, "maximize fills the screen above the taskbar");
      wm_toggle_max(w); expect(w->maxed == 0 && w->x == 160 && w->y == 90 && w->w == SV_DEF_W && w->h == SV_DEF_H + TITLEBAR_H, "restore goes back to EXACTLY the geometry before maximizing");
      w->x = 300; w->y = 200; w->w = 400; w->h = 300; wm_toggle_max(w); wm_toggle_max(w);
      expect(w->w == w->min_w && w->h == w->min_h && w->x == 300 && w->y == 200, "a window that was below its minimum is restored at its minimum size (the old fixed 560x420 was below it)");
      w->x = 1800; w->y = 1000; w->w = 760; w->h = 548; wm_toggle_max(w); wm_toggle_max(w);
      expect(w->x + w->w <= (int)FB_W && w->y + w->h <= (int)FB_H - TBAR_H && w->x >= 0 && w->y >= 0 && w->w == 760 && w->h == 548, "a window saved partly off-screen is restored fully on screen");
      w->x = -120; w->y = -40; w->w = 760; w->h = 548; wm_toggle_max(w); wm_toggle_max(w); expect(w->x == 0 && w->y == 0, "a window saved partly off the top-left corner is restored at 0,0");
      w->x = 0; w->y = 0; w->w = 3000; w->h = 2000; wm_toggle_max(w); wm_toggle_max(w); expect(w->w <= (int)FB_W && w->h <= (int)FB_H - TBAR_H, "a saved size larger than the screen is limited to the screen");
      w->x = 160; w->y = 90; w->w = SV_DEF_W; w->h = SV_DEF_H + TITLEBAR_H; w->maxed = 0; w->anim = 0;
      /* the screenshot: the window is 560x420 (what the old restore produced) */
      w->w = 560; w->h = 420; w->anim = 0; goto_page(SV_P_PERSONAL); for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = SENT; focused = SI; wm_draw_frame(SI);
      expect(w->w == SV_MIN_W && w->h == SV_MIN_H + TITLEBAR_H, "drawing a window below its minimum size lifts it to the minimum");
      redraw(); expect(leak() == 0, "...so the Settings content is laid out inside the window frame (the bug in the screenshot: the header stuck out on the right)");
      { for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = 0x2A3A55; wm_draw_frame(SI); draw_settings_content(SI); dump("restored_min"); }
      { SvLayout L; sv_layout(w->w, w->h - TITLEBAR_H, &L); int ph = settings_page_height(w, &L, SV_P_PERSONAL); sv_st.scroll[SV_P_PERSONAL] = 99999; redraw();
        int ms = sv_max_scroll(&L, ph); expect(ms > 0 && sv_st.scroll[SV_P_PERSONAL] == ms, "at the minimum size the page scrolls to its end");
        int last_bottom = w->y + TITLEBAR_H + L.body.y + (388 + 92 - 1) - ms, cxp = scx(16 + 100, 0);   /* the card's bottom border is its last row */
        expect(last_bottom <= w->y + TITLEBAR_H + L.ch && at(cxp, last_bottom) == BORDER, "...and the bottom edge of the last card (Fonts) is then visible inside the window"); }
      w->w = SV_DEF_W; w->h = SV_DEF_H + TITLEBAR_H; sv_st.scroll[SV_P_PERSONAL] = 0; }

    /* a slot that held a maximized window is clean when it is reused */
    { open_files(); int fi = focused; wm_toggle_max(&wins[fi]); expect(wins[fi].maxed == 1, "(a File Manager window is maximized)"); wins[fi].id = WIN_FREE; wins[fi].visible = 0;
      open_files(); int ni = focused; expect(ni == fi && wins[ni].maxed == 0, "its reused slot starts not-maximized (a new window's first click on maximize maximizes)");
      int rw = wins[ni].w; wm_toggle_max(&wins[ni]); expect(wins[ni].maxed == 1 && wins[ni].w == (int)FB_W && rw != (int)FB_W, "...and does maximize on the first press");
      wins[ni].id = WIN_FREE; wins[ni].visible = 0; fm_current = -1; focused = SI; }
    /* ---- the wheel reaches the window under the pointer ---- */
    for (int i = 0; i < win_count; i++) if (i != SI) wins[i].visible = 0;            /* windows left over from earlier steps must not sit on top */
    { Win* w = &wins[SI]; w->x = 160; w->y = 90; w->visible = 1; w->minimized = 0; goto_page(SV_P_DATETIME); notif_center_open = 0; g_cbp_open = 0; redraw();
      mouse_x = w->x + 500; mouse_y = w->y + 300; wheel_dispatch(-1); expect(sv_st.scroll[SV_P_DATETIME] == SV_WHEEL_PX, "wheel down over the Settings window scrolls its page");
      wheel_dispatch(-3); expect(sv_st.scroll[SV_P_DATETIME] == 4 * SV_WHEEL_PX, "...by SV_WHEEL_PX per notch");
      wheel_dispatch(2); expect(sv_st.scroll[SV_P_DATETIME] == 2 * SV_WHEEL_PX, "wheel up scrolls back");
      wheel_dispatch(0); expect(sv_st.scroll[SV_P_DATETIME] == 2 * SV_WHEEL_PX, "a zero report does nothing");
      mouse_x = w->x + w->w + 20; mouse_y = w->y + 300; wheel_dispatch(-1); expect(sv_st.scroll[SV_P_DATETIME] == 2 * SV_WHEEL_PX, "wheel with the pointer outside the window does nothing");
      mouse_x = w->x + 20; mouse_y = w->y + 300; wheel_dispatch(-1); expect(sv_st.scroll[SV_P_DATETIME] == 3 * SV_WHEEL_PX, "wheel over the sidebar also scrolls the page (the window is the target)");
      mouse_x = w->x + 500; mouse_y = w->y + 300; w->minimized = 1; wheel_dispatch(-1); expect(sv_st.scroll[SV_P_DATETIME] == 3 * SV_WHEEL_PX, "a minimized Settings window gets no wheel"); w->minimized = 0;
      notif_center_open = 1; wheel_dispatch(-1); expect(sv_st.scroll[SV_P_DATETIME] == 3 * SV_WHEEL_PX, "with the notification panel open the wheel belongs to the panel"); notif_center_open = 0;
      { int before = win_count; open_files(); int fi = focused; wins[fi].x = w->x + 100; wins[fi].y = w->y + 100; wins[fi].w = 300; wins[fi].h = 200; wins[fi].z = w->z + 5;
        mouse_x = wins[fi].x + 50; mouse_y = wins[fi].y + 50; wheel_dispatch(-1); expect(sv_st.scroll[SV_P_DATETIME] == 3 * SV_WHEEL_PX, "another window on top takes the wheel: Settings underneath does not scroll");
        mouse_x = w->x + 50; mouse_y = w->y + 50; wheel_dispatch(-1); expect(sv_st.scroll[SV_P_DATETIME] == 4 * SV_WHEEL_PX, "...but where Settings is not covered it does");
        wins[fi].id = WIN_FREE; (void)before; fm_current = -1; }
      sv_st.scroll[SV_P_DATETIME] = 0; }

    /* ---- the accent colour reaches every window (frames, title line), also windows opened later ---- */
    { Win* w = &wins[SI]; w->anim = 0; goto_page(SV_P_PERSONAL); w->x = 160; w->y = 90; w->w = SV_DEF_W; w->h = SV_DEF_H + TITLEBAR_H; redraw();
      int fi = -1; { open_files(); fi = focused; wins[fi].anim = 0; wins[fi].x = 900; wins[fi].y = 120; wins[fi].w = 600; wins[fi].h = 400; }
      focused = SI; click(scx(16 + 4 * 56, 40), scy(16 + 54, 40, 0));               /* red swatch */
      expect(cfg_accent == sw_col[4], "(red chosen in Settings)");
      int all = 1; for (int i = 0; i < win_count; i++) if (wins[i].id != WIN_FREE && wins[i].accent != cfg_accent) all = 0; expect(all, "choosing an accent changes the accent of EVERY open window, not just Settings and terminals");
      for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = SENT; focused = fi; wm_draw_frame(fi);
      expect(at(wins[fi].x + wins[fi].w / 2, wins[fi].y) == sw_col[4], "the focused File Manager's title-bar top line is drawn in the new accent");
      for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = SENT; focused = SI; wm_draw_frame(SI); expect(at(wins[SI].x + wins[SI].w / 2, wins[SI].y) == sw_col[4], "...and Settings' own");
      { int before = win_count; open_files(); int ni = focused; wins[ni].anim = 0; expect(wins[ni].accent == sw_col[4], "a window opened after the change starts with the current accent"); wins[ni].id = WIN_FREE; (void)before; }
      wins[fi].id = WIN_FREE; fm_current = -1; focused = SI;
      click(scx(16 + 0 * 56, 40), scy(16 + 54, 40, 0)); expect(cfg_accent == sw_col[0] && wins[SI].accent == sw_col[0], "(back to blue)"); }

    /* ---- the youdo password overlay still draws on top ---- */
    youdo_open = 0; redraw(); static u32 base[1920 * 1080]; memcpy(base, buf, sizeof(u32) * FB_W * FB_H);
    youdo_open = 1; redraw(); { long d = 0; for (u64 i = 0; i < FB_W * FB_H; i++) if (buf[i] != base[i]) d++; expect(d > 3000, "the youdo password box is drawn over the page when it is open"); }
    expect(leak() == 0, "...and stays inside the Settings window"); dump("youdo"); youdo_open = 0;
    printf("%d checks\n", checks);
    return failures != 0;
}
