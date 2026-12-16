/* Host test for user/src/chooser.h: footer layout, the image filter, picking rules, labels, keys, start folder. */
#include <stdio.h>
#include <string.h>
#include "user/src/chooser.h"
static int fails = 0, checks = 0;
static void ck(int c, const char *m) { checks++; if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); fails++; } }
#define DEL 1099
int main(void) {
    /* ---- layout ---- */
    ChLayout L; ch_layout(900, 580 - 30, &L);
    ck(ch_body_h(550) == 550 - CH_FOOTER_H && L.footer.y == ch_body_h(550) && L.footer.h == CH_FOOTER_H && L.footer.w == 900 && L.footer.x == 0, "the footer is the bottom CH_FOOTER_H rows; the file area is everything above");
    ck(L.cancel.x + L.cancel.w == 900 - CH_PAD && L.pick.x + L.pick.w + CH_GAP == L.cancel.x, "Cancel is at the right edge, Select just left of it");
    ck(L.pick.y == L.cancel.y && L.pick.y >= L.footer.y && L.pick.y + L.pick.h <= L.footer.y + L.footer.h && L.pick.y - L.footer.y == L.footer.y + CH_FOOTER_H - (L.pick.y + L.pick.h), "the buttons sit vertically centred inside the footer");
    ck(L.label.x == CH_PAD && L.label.x + L.label.w + CH_GAP == L.pick.x && L.label_cols == L.label.w / 8, "the label fills the space left of Select");
    { ChLayout n; ch_layout(600, 330, &n); ck(n.label.w >= 300 && n.label_cols >= 40, "at the 600 px minimum width the label still has 40+ columns"); }
    { ChLayout t; ch_layout(100, 20, &t); ck(ch_body_h(20) == 0 && t.footer.h == 20 && t.label.w == 0 && t.label_cols == 0, "a tiny window: no negative sizes, the label closes up"); }
    /* hit-testing */
    ck(ch_hit(&L, L.pick.x + 1, L.pick.y + 1) == CH_H_PICK && ch_hit(&L, L.pick.x + L.pick.w - 1, L.pick.y + L.pick.h - 1) == CH_H_PICK, "Select: first and last pixel");
    ck(ch_hit(&L, L.pick.x - 1, L.pick.y + 1) == CH_H_FOOTER && ch_hit(&L, L.pick.x + L.pick.w, L.pick.y + 1) == CH_H_FOOTER, "just outside Select is the footer (swallowed), not a button");
    ck(ch_hit(&L, L.cancel.x + 1, L.cancel.y + 1) == CH_H_CANCEL && ch_hit(&L, L.cancel.x + L.cancel.w - 1, L.cancel.y) == CH_H_CANCEL, "Cancel: first and last pixel");
    ck(ch_hit(&L, 5, L.footer.y) == CH_H_FOOTER && ch_hit(&L, 5, L.footer.y - 1) == CH_H_NONE && ch_hit(&L, 5, L.footer.y + L.footer.h) == CH_H_NONE, "the footer starts and ends exactly at its rectangle");
    ck(ch_hit(&L, -1, L.footer.y + 3) == CH_H_NONE && ch_hit(&L, 900, L.footer.y + 3) == CH_H_NONE, "left and right of the footer: nothing");
    { int ov = 0; for (int y = 0; y < 600; y++) for (int x = 0; x < 900; x++) { int a = ch_in(&L.pick, x, y), b = ch_in(&L.cancel, x, y); if (a && b) ov++; } ck(ov == 0, "the two buttons never overlap"); }

    /* ---- the image filter ---- */
    ck(ch_is_image_name("a.bmp") && ch_is_image_name("a.png") && ch_is_image_name("a.jpg") && ch_is_image_name("a.jpeg"), "bmp, png, jpg, jpeg are images");
    ck(ch_is_image_name("A.BMP") && ch_is_image_name("x.PnG") && ch_is_image_name("p.JPEG") && ch_is_image_name("my.photo.JpG"), "case does not matter; only the last dot counts");
    ck(!ch_is_image_name("a.gif") && !ch_is_image_name("a.txt") && !ch_is_image_name("a.bmp.txt") && !ch_is_image_name("a.pngx") && !ch_is_image_name("a.jp") && !ch_is_image_name("a.jpegg") && !ch_is_image_name("a.bm"), "other extensions, prefixes and suffixes of the right ones are not images");
    ck(!ch_is_image_name("bmp") && !ch_is_image_name(".png") && !ch_is_image_name("a.") && !ch_is_image_name("") && !ch_is_image_name("."), "a name with no real extension is not an image (bmp, .png, a., empty)");
    { static const char *names[] = { "x.png", "x.PNG", "x.jpeg", "x.bmp", "x.gif", ".png", "png", "a.b.jpg", "a.", "x.jpgg", "", "x.tiff", "x.ymjp", "x.wav" };
      const char *dyn[] = { "png", "jpg", "jpeg", "bmp" }; (void)dyn;
      int ok = 1; for (unsigned i = 0; i < sizeof names / sizeof *names; i++) { int a = ch_is_image_name(names[i]); int b = ch_name_ok(CH_F_IMAGE, names[i]); if (a != b) ok = 0; }
      ck(ok, "ch_name_ok(IMAGE) is exactly ch_is_image_name"); }
    ck(ch_keep(CH_F_IMAGE, 1, "docs") && ch_keep(CH_F_IMAGE, 1, "pics.png"), "folders are always listed, whatever they are called");
    ck(ch_keep(CH_F_IMAGE, 0, "a.png") && !ch_keep(CH_F_IMAGE, 0, "a.txt") && !ch_keep(CH_F_IMAGE, 0, "big.bin"), "files are listed only when the filter accepts them");
    ck(ch_keep(CH_F_NONE, 0, "a.txt") && ch_keep(CH_F_NONE, 1, "d"), "no filter (a normal File Manager): everything is listed");
    ck(ch_can_pick(CH_F_IMAGE, 1, 0, "a.jpg") && !ch_can_pick(CH_F_IMAGE, 0, 0, "a.jpg") && !ch_can_pick(CH_F_IMAGE, 1, 1, "a.jpg") && !ch_can_pick(CH_F_IMAGE, 1, 0, "a.txt") && !ch_can_pick(CH_F_NONE, 1, 0, "a.jpg"),
       "pick needs: a chooser, a selection, a file, an accepted name");

    /* ---- label ---- */
    char b[CH_LABEL_MAX + 1];
    ch_label(b, sizeof b, CH_F_IMAGE, 0, 0, "", 40); ck(!strcmp(b, "Pick a picture (BMP, PNG or JPEG)"), "nothing selected: the hint");
    ch_label(b, sizeof b, CH_F_IMAGE, 1, 1, "docs", 40); ck(!strcmp(b, "Double-click a folder to open it"), "a folder selected: how to open it");
    ch_label(b, sizeof b, CH_F_IMAGE, 1, 0, "a.txt", 40); ck(!strcmp(b, "This file type cannot be chosen"), "a wrong file selected (e.g. found by search): says so");
    ch_label(b, sizeof b, CH_F_IMAGE, 1, 0, "dusk.jpg", 40); ck(!strcmp(b, "Selected: dusk.jpg"), "a picture: 'Selected: name'");
    ch_label(b, sizeof b, CH_F_IMAGE, 1, 0, "dusk.jpg", 18); ck(!strcmp(b, "Selected: dusk.jpg"), "exactly as wide as the columns: not shortened");
    ch_label(b, sizeof b, CH_F_IMAGE, 1, 0, "dusk.jpg", 17); ck(strlen(b) <= 17 && !strncmp(b, "Selected: ", 10) && strstr(b, "...") && b[strlen(b) - 1] == 'g', "one column too narrow: shortened in the middle, still ends with the extension");
    { const char *nm = "a_really_long_picture_name_1920.jpeg"; ch_label(b, sizeof b, CH_F_IMAGE, 1, 0, nm, 30); ck(strlen(b) == 30 && !strncmp(b, "Selected: a_r", 13) && !strcmp(b + 30 - 5, ".jpeg") && !strncmp(b + 10, "a_r", 3), "a long name keeps its start and its ending"); }
    { int ok = 1; for (int cols = 0; cols <= CH_LABEL_MAX; cols++) { memset(b, 'Z', sizeof b); ch_label(b, sizeof b, CH_F_IMAGE, 1, 0, "a_really_long_picture_name_1920.jpeg", cols); int n = (int)strlen(b); if (n > cols || b[sizeof b - 1] != 'Z') ok = 0; if (cols >= 4 && n == 0) ok = 0; }
      ck(ok, "for every column count 0..64: the label fits, is never empty from 4 columns up, and writes nothing past the buffer"); }
    { int ok = 1; for (int cols = 0; cols <= 70; cols++) for (int st = 0; st < 4; st++) { memset(b, 'Z', sizeof b); ch_label(b, sizeof b, CH_F_IMAGE, st != 0, st == 2, st == 3 ? "q.txt" : "pic.png", cols); if ((int)strlen(b) > cols || (int)strlen(b) > CH_LABEL_MAX) ok = 0; }
      ck(ok, "hint texts also fit any column count (cut, never overflowing)"); }
    ch_label(b, 1, CH_F_IMAGE, 1, 0, "a.png", 40); ck(b[0] == 0, "a one-byte buffer gets an empty string");
    ch_label(b, 0, CH_F_IMAGE, 1, 0, "a.png", 40); ck(1, "a zero-byte buffer is not touched (no crash)");

    /* ---- keys ---- */
    ck(ch_key(CH_F_IMAGE, 27, 0, 0, DEL) == CH_A_CANCEL && ch_key(CH_F_IMAGE, 27, 0, 1, DEL) == CH_A_CANCEL, "Esc cancels");
    ck(ch_key(CH_F_IMAGE, '\n', 0, 1, DEL) == CH_A_PICK && ch_key(CH_F_IMAGE, '\r', 0, 1, DEL) == CH_A_PICK, "Enter picks a pickable selection");
    ck(ch_key(CH_F_IMAGE, '\n', 0, 0, DEL) == CH_A_PASS, "Enter on a folder / nothing: the File Manager opens the folder as usual");
    ck(ch_key(CH_F_IMAGE, DEL, 0, 1, DEL) == CH_A_SWALLOW, "Delete is swallowed");
    ck(ch_key(CH_F_IMAGE, 'c', 1, 1, DEL) == CH_A_SWALLOW && ch_key(CH_F_IMAGE, 'X', 1, 1, DEL) == CH_A_SWALLOW && ch_key(CH_F_IMAGE, 'v', 1, 1, DEL) == CH_A_SWALLOW, "Ctrl+C / X / V are swallowed");
    ck(ch_key(CH_F_IMAGE, 'f', 1, 0, DEL) == CH_A_PASS && ch_key(CH_F_IMAGE, 'r', 1, 0, DEL) == CH_A_PASS, "Ctrl+F (search) and Ctrl+R (reload) still work");
    ck(ch_key(CH_F_IMAGE, 'c', 0, 0, DEL) == CH_A_PASS && ch_key(CH_F_IMAGE, 8, 0, 0, DEL) == CH_A_PASS && ch_key(CH_F_IMAGE, 'a', 0, 0, DEL) == CH_A_PASS, "plain letters and Backspace pass (type to search, go up)");
    ck(ch_key(CH_F_NONE, 27, 0, 1, DEL) == CH_A_PASS && ch_key(CH_F_NONE, DEL, 0, 1, DEL) == CH_A_PASS && ch_key(CH_F_NONE, 'c', 1, 1, DEL) == CH_A_PASS, "a normal File Manager window: every key passes untouched");
    ck(ch_dblclick(CH_F_IMAGE, 1) == CH_A_PICK && ch_dblclick(CH_F_IMAGE, 0) == CH_A_PASS && ch_dblclick(CH_F_NONE, 1) == CH_A_PASS, "double-click picks a pickable entry, otherwise opens as usual; normal windows unaffected");

    /* ---- start folder ---- */
    char d[64];
    ch_start_dir("/ycfs/pics/wall/dusk.jpg", d, sizeof d); ck(!strcmp(d, "pics/wall"), "starts in the folder of the current wallpaper");
    ch_start_dir("/ycfs/test/a.bmp", d, sizeof d); ck(!strcmp(d, "test"), "one folder deep");
    ch_start_dir("/ycfs/wall.bmp", d, sizeof d); ck(d[0] == 0, "a wallpaper in the disk root: start at the disk");
    ch_start_dir("", d, sizeof d); ck(d[0] == 0, "no wallpaper chosen: start at the disk");
    ch_start_dir("/other/x/a.png", d, sizeof d); ck(d[0] == 0, "a path outside /ycfs: start at the disk");
    ch_start_dir("/ycfs", d, sizeof d); ck(d[0] == 0, "'/ycfs' alone: start at the disk");
    ch_start_dir("/ycfs/aaaaaaaaaa/b.png", d, 5); ck(d[0] == 0, "a folder name that does not fit the buffer: start at the disk (no overflow)");
    { char big[40]; memset(big, 'Z', sizeof big); ch_start_dir("/ycfs/ab/c.png", big, 3); ck(!strcmp(big, "ab"), "exact fit: 2 characters + terminator in 3 bytes"); }

    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
