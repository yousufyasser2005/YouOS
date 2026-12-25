/* Stage 3: YouOS's own keyboard layouts (kblayout.h), what typing in Arabic puts into the real text targets, and
 * the input language button and list as the real desktop.c draws them. */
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
    (void)a; (void)b; (void)c; (void)d; (void)e; return n == 15 ? fake_ticks : 0;
}
#define main desktop_real_main
#include DESKTOP_SRC
#undef main

static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
#define B "\xD8\xA8"
#define U "\xE4\xB8\x80"          /* a character the font does not have: a box */
#define BG 0x000000u
#define FG 0xFFFFFFu
static u32 CBG = BG;
static void wipe(void) { for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = BG; }
/* what is in the 8x16 cell at column c: 0 blank, 1 the box, 2 something else */
static int cell(int x, int y, int c) {
    int box = 1, blank = 1;
    for (int r = 0; r < 16; r++) for (int k = 0; k < 8; k++) {
        int on = buf[(y + r) * (int)FB_W + x + c * 8 + k] != CBG, want = (font_box[r] >> (7 - k)) & 1;
        if (on) blank = 0;
        if (on != want) box = 0;
    }
    return blank ? 0 : box ? 1 : 2;
}
static u32 at_px(int x, int y) { return buf[y * (int)FB_W + x]; }
static const char* row(int x, int y, int n) { static char s[64]; for (int i = 0; i < n; i++) s[i] = ".#a"[cell(x, y, i)]; s[n] = 0; return s; }

/* press the key with this scancode as the main loop does: returns the number of code points */
static int T[2];
static int press(int sc, int shift, int us) { return kb_typed(input_ar, 0, sc, shift, kb_english(sc, shift, us, cfg_kbd_gb), T); }
static void type_le(LineEdit* e, const int* sc, int n) { for (int i = 0; i < n; i++) { int k = press(sc[i], 0, 'x'); for (int j = 0; j < k; j++) le_key(e, T[j], 0, 0); } }

int main(void) {
    FB_W = 1024; FB_H = 600; cfg_accent = 0x58A6FF;
    cfg_kbd_gb = 0; input_ar = 0;
    expect(press(0x10, 0, 'q') == 1 && T[0] == 'q' && press(0x03, 1, '@') == 1 && T[0] == '@' && press(0x2B, 0, '\\') == 1 && T[0] == '\\', "US: what the driver says");
    expect(kb_english(0x56, 0, 0, 0) == '<' && kb_english(0x56, 1, 0, 0) == '>', "US: the extra ISO key");
    cfg_kbd_gb = 1;
    expect(press(0x03, 1, '@') == 1 && T[0] == '"' && press(0x28, 1, '"') == 1 && T[0] == '@' && press(0x04, 1, '#') == 1 && T[0] == 0xA3 &&
           press(0x2B, 0, '\\') == 1 && T[0] == '#' && press(0x56, 0, 0) == 1 && T[0] == '\\' && press(0x10, 1, 'Q') == 1 && T[0] == 'Q', "UK: quote, at, pound, hash and backslash keys; letters unchanged");
    cfg_kbd_gb = 0; input_ar = 1;
    expect(press(0x21, 0, 'f') == 1 && T[0] == 0x628 && press(0x21, 0, 'F') == 1 && T[0] == 0x628, "Arabic: the F key types beh, Caps Lock or not");
    expect(press(0x30, 0, 'b') == 2 && T[0] == 0x644 && T[1] == 0x627, "the B key types lam and alef");
    expect(press(0x10, 1, 'Q') == 1 && T[0] == 0x64E && press(0x03, 0, '2') == 1 && T[0] == '2', "harakat with Shift; digits stay Western");
    expect(press(0x39, 0, ' ') == 1 && T[0] == ' ' && press(0x1C, 0, '\n') == 1 && T[0] == '\n' && press(0x0E, 0, '\b') == 1 && T[0] == '\b' && press(0x4B, 0, 1003) == 1 && T[0] == 1003, "space, Enter, Backspace and arrows are the same in both");
    expect(kb_typed(1, 1, 0x2E, 0, 'c', T) == 1 && T[0] == 'c', "Ctrl+C stays Ctrl+C");
    { int ok = 1; for (int sc = 0; sc < 128; sc++) for (int s = 0; s < 2; s++) { int o[2], n = kb_arabic(sc, s, o); for (int i = 0; i < n; i++) if (!le_is_text(o[i]) || !(o[i] < 128 || arf_find(o[i]))) ok = 0; }
      expect(ok, "every Arabic key gives typeable characters that the font can draw"); }

    KbHot h = {0, 0};
    expect(!kb_hotkey(&h, 4, 0) && !kb_hotkey(&h, 5, 0) && !kb_hotkey(&h, 5, 0) && kb_hotkey(&h, 4, 0) && !kb_hotkey(&h, 0, 0), "Alt+Shift switches once, when let go");
    expect(!kb_hotkey(&h, 5, 0) && !kb_hotkey(&h, 5, 1) && !kb_hotkey(&h, 5, 0) && !kb_hotkey(&h, 0, 0), "not when a key or click came in between");
    expect(!kb_hotkey(&h, 7, 0) && !kb_hotkey(&h, 0, 0) && !kb_hotkey(&h, 1, 0) && !kb_hotkey(&h, 0, 0), "not with Ctrl, not Shift alone");
    expect(!kb_hotkey(&h, 5, 0) && kb_hotkey(&h, 0, 0), "and works again afterwards");

    /* ---- the text targets ---- */
    { static char nm[64]; LineEdit e; le_init(&e, nm, sizeof nm, 0); static const int k[] = { 0x21, 0x30 }; type_le(&e, k, 2);
      expect(!strcmp(nm, "\xD8\xA8\xD9\x84\xD8\xA7") && e.cursor == 6, "a name field receives Arabic");
      le_key(&e, '\b', 0, 0); expect(!strcmp(nm, "\xD8\xA8\xD9\x84"), "Backspace removes the alef of a lam-alef first");
      le_init(&e, nm, sizeof nm, 1); type_le(&e, k, 2); expect(!nm[0], "a password field takes none of it");
      le_init(&e, nm, sizeof nm, 0); le_key(&e, 1001, 0, 0); le_key(&e, 1009, 0, 0); le_key(&e, 0xA3, 0, 0); expect(!strcmp(nm, "\xC2\xA3"), "special key codes are not text; a pound sign is"); }
    { open_notepad(0); int wi = -1; for (int i = 0; i < win_count; i++) if (wins[i].id == WIN_NOTEPAD) wi = i;
      wins[wi].x = 40; wins[wi].y = 40; wins[wi].w = 600; wins[wi].h = 400; focused = wi;
      TxDoc* d = &npx_tab(wi)->doc;
      static const int k[] = { 0x22, 0x23, 0x30 };                                   /* lam, alef, lam-alef */
      for (int i = 0; i < 3; i++) { int n = press(k[i], 0, 'x'); for (int j = 0; j < n; j++) npx_key(wi, T[j], 0, 0); }
      expect(d->len == 8 && !memcmp(tx_data(d), "\xD9\x84\xD8\xA7\xD9\x84\xD8\xA7", 8), "Notepad receives Arabic");
      npx_key(wi, '\b', 0, 0); npx_key(wi, '\b', 0, 0); expect(d->len == 4, "Backspace takes one letter at a time");
      tx_undo(d); expect(d->len == 8 && !memcmp(tx_data(d), "\xD9\x84\xD8\xA7\xD9\x84\xD8\xA7", 8), "one Undo brings back the whole run of Backspaces, byte for byte");
      tx_undo(d); expect(d->len == 0, "and one Undo takes away the typed word"); tx_redo(d); expect(d->len == 8, "Redo too");
      tx_load(d, "", 0); tx_insert(d, "\xD8\xA8\xD8\xAA", 4, TXK_OTHER); tx_set_cursor(d, 0, 0); npx_key(wi, 1007, 0, 0); npx_key(wi, 1007, 0, 0); tx_undo(d);
      expect(d->len == 4 && !memcmp(tx_data(d), "\xD8\xA8\xD8\xAA", 4), "a run of Delete is one Undo step too"); }

    { fm_dialog = 3; fm_dlg_has_err = 0; le_init(&fm_dlg_le, fm_dlg_buf, FM_NAME_CAP, 0);
      for (int i = 0; i < 16; i++) le_key(&fm_dlg_le, 0x628, 0, 0);                /* 32 bytes */
      fm_dlg_commit(); expect(fm_dialog == 3 && fm_dlg_has_err, "New Folder refuses a name longer than a listing can carry");
      le_key(&fm_dlg_le, '\b', 0, 0); fm_dlg_commit(); expect(fm_dialog == 0 && !fm_dlg_has_err, "and accepts one that fits"); }

    /* ---- stage 4: fields and Notepad on screen ---- */
    { static char nm[64]; LineEdit e; le_init(&e, nm, sizeof nm, 0); le_set(&e, "\xD9\x8A\xD9\x88\xD8\xB3\xD9\x81");   /* Yousuf, 4 letters */
      for (u64 i = 0; i < FB_W * FB_H; i++) buf[i] = 0; CBG = 0x0D1117; cursor_blink = 0;
      fld_draw(100, 100, 208, &e, 1);                              /* 25 columns from x = 104 */
      expect(cell(104, 102, 0) == 0 && cell(104, 102, 21) == 2 && cell(104, 102, 24) == 2, "a name field shows Arabic from the right");
      { int n = line_glyphs(nm), same = n == 4; for (int k = 0; same && k < 4; k++) { const u8* g = glyph_rows(line_v[k]);
          for (int r = 0; r < 16; r++) for (int b = 0; b < 8; b++) if (((g[r] >> (7 - b)) & 1) != (at_px(104 + (21 + k) * 8 + b, 102 + r) != CBG && at_px(104 + (21 + k) * 8 + b, 102 + r) != cfg_accent)) { if (!(k == 0 && b < 2)) same = 0; } }
        expect(same, "with the same joined letters, in the same order, as everywhere else"); }
      expect(at_px(104, 110) != cfg_accent && at_px(104 + 21 * 8, 110) == cfg_accent, "the cursor at the end is on the left of the word");
      mouse_x = 104 + 24 * 8 + 6; fld_click(100, 208, &e); expect(e.cursor == 0, "a click on the right edge puts it at the start"); }
    { open_notepad(0); int wi = -1; for (int i = 0; i < win_count; i++) if (wins[i].id == WIN_NOTEPAD) wi = i;
      wins[wi].x = 40; wins[wi].y = 40; wins[wi].w = 600; wins[wi].h = 400; focused = wi;
      TxDoc* d = &npx_tab(wi)->doc; const char* src = "\xD8\xA8\xD8\xA8\xD8\xA8\xD8\xA8\n" "abcdefgh\n" "\xD8\xA8\xD8\xA8";
      tx_load(d, src, (int)strlen(src)); NpGeom g; npx_geom(&wins[wi], &g);
      tx_set_cursor(d, 0, 0); npx_key(wi, 1003, 0, 0); expect(d->cursor == 2, "Notepad: Left moves forward on an Arabic line");
      npx_key(wi, 1004, 0, 0); expect(d->cursor == 0, "and Right back");
      tx_set_cursor(d, 9 + 2, 0); npx_key(wi, 1003, 0, 0); expect(d->cursor == 10, "an English line is as before");
      /* Down from the start of an Arabic line (its right edge) lands at the right end of the screen position */
      tx_set_cursor(d, 0, 0); npx_key(wi, 1002, 0, 0); expect(d->cursor == 9 + 8, "Down keeps the place on screen: far right of an English line is its end");
      npx_key(wi, 1002, 0, 0); expect(d->cursor == 18, "and on into the next Arabic line, at its right edge");
      npx_key(wi, 1001, 0, 0); npx_key(wi, 1001, 0, 0); expect(d->cursor == 0, "Up comes back to where it started");
      tx_set_cursor(d, 9 + 2, 0); npx_key(wi, 1002, 0, 0); expect(d->cursor == 22, "from column 2 on the left, Down reaches the left end of a right-aligned line"); }

    /* ---- the taskbar ---- */
    for (int ar = 0; ar < 2; ar++) {
        input_ar = ar; lang_menu_open = 1; mouse_x = 0; mouse_y = 0; CBG = 0x161B22;
        wipe(); draw_lang_menu(); int ex = LANG_X + 22, ey = LANG_Y + 4 + 10;
        if (!ar) expect(cell(ex, ey, 0) == 2 && at_px(LANG_X + 11, ey + 2) == cfg_accent && at_px(LANG_X + 11, ey + LANG_ROW_H + 2) != cfg_accent, "the list marks English");
        else expect(cell(ex, ey + LANG_ROW_H, 0) == 2 && at_px(LANG_X + 11, ey + LANG_ROW_H + 2) == cfg_accent && at_px(LANG_X + 11, ey + 2) != cfg_accent, "the list marks Arabic");
    }
    expect(TBAR_LANG_X + TBAR_LANG_W < TBAR_BELL_X && TBAR_LANG_X > TBAR_WINBTN_X0 + 8 * (TBAR_WINBTN_W + TBAR_WINBTN_GAP) && LANG_X >= 0 && LANG_X + LANG_W <= (int)FB_W, "the button fits between eight app groups and the bell");
    { wipe(); CBG = 0x1F2630; draw_taskbar(0); int lit = 0; for (int y = 0; y < TBAR_BELL_SZ; y++) for (int x = 0; x < TBAR_LANG_W; x++) if (at_px(TBAR_LANG_X + x, TBAR_BELL_Y + y) != 0) lit++;
      expect(lit > 500, "the taskbar draws the button"); }
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
